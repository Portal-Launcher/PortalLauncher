// SPDX-License-Identifier: GPL-3.0-only
#include "DiagnosticsBackend.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QProcess>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include "Application.h"
#include "BuildConfig.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceLogUpload.h"
#include "ShellWindow.h"
#include "archive/ArchiveWriter.h"
#include "crashfix/LogScrub.h"
#include "diag/CrashReport.h"
#include "net/PasteUpload.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

// mclo.gs keeps this many lines; the other services take what they are given.
int keptLines()
{
    const PasteUpload::Type type(APPLICATION->settings()->get("PastebinType").toInt());
    return !type.isValid() || type == PasteUpload::Type::Mclogs ? 25000 : 0;
}

QString readText(const QString& path, qint64 limit = 32 * 1024 * 1024)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    // A log far larger than this is cut to its end, where whatever went wrong is.
    if (file.size() > limit)
        file.seek(file.size() - limit);
    return QString::fromUtf8(file.read(limit));
}

QString logName(int session)
{
    return BuildConfig.LAUNCHER_NAME + QStringLiteral("-%1.log").arg(session);
}

// The text behind `what`, as it is on disk: this session's log, or a report with the log of its session.
QString rawOf(const QString& what, const QString& logs, const QString& crashes, QString* error)
{
    if (what == QLatin1String("log")) {
        const QString text = readText(QDir(logs).filePath(logName(0)));
        if (text.isEmpty() && error)
            *error = QObject::tr("Portal's log could not be read.");
        return text;
    }
    // A report's id is a plain file name; anything else is not one.
    if (what.contains(QLatin1Char('/')) || what.contains(QLatin1Char('\\')) || !what.startsWith(QLatin1String("portal-"))) {
        if (error)
            *error = QObject::tr("There is no such report.");
        return {};
    }
    const CrashReport::Report report = CrashReport::read(QDir(crashes).filePath(what + QStringLiteral(".txt")));
    if (!report.valid()) {
        if (error)
            *error = QObject::tr("The report could not be read. It may have been removed.");
        return {};
    }
    QString text = CrashReport::summaryText(report);
    if (!report.logPath.isEmpty()) {
        const QString log = readText(report.logPath);
        if (!log.isEmpty())
            text += QStringLiteral("\n\n===== Portal's log of that session =====\n") + log;
    }
    return text;
}

QVariantMap describe(const CrashReport::Report& report)
{
    return { { QStringLiteral("id"), report.id },
             { QStringLiteral("when"), static_cast<double>(report.when.toMSecsSinceEpoch()) },
             { QStringLiteral("kind"), report.kind },
             { QStringLiteral("maker"), report.maker },
             { QStringLiteral("cause"), report.cause },
             { QStringLiteral("advice"), report.advice },
             { QStringLiteral("what"), report.what },
             { QStringLiteral("module"), report.module },
             { QStringLiteral("version"), report.version },
             { QStringLiteral("sameVersion"), report.version.isEmpty() || report.version == BuildConfig.printableVersionString() },
             { QStringLiteral("hasLog"), !report.logPath.isEmpty() },
             { QStringLiteral("uptime"), static_cast<double>(report.uptimeSeconds) } };
}

QString seenFile(const QString& crashes)
{
    return QDir(crashes).filePath(QStringLiteral(".seen"));
}

}  // namespace

Diagnostics::Diagnostics(QObject* parent) : QObject(parent)
{
    refresh();
}

Diagnostics* Diagnostics::of(Window* window)
{
    if (!window)
        return nullptr;
    if (auto* there = window->findChild<Diagnostics*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new Diagnostics(window);
}

QString Diagnostics::crashFolder() const
{
    return FS::PathCombine(APPLICATION->dataRoot(), "crashes");
}

QString Diagnostics::logFolder() const
{
    return FS::PathCombine(APPLICATION->dataRoot(), "logs");
}

QString Diagnostics::shareHost() const
{
    return LogUpload::host();
}

bool Diagnostics::sharing() const
{
    return m_upload && m_upload->busy();
}

void Diagnostics::refresh()
{
    const QList<CrashReport::Report> reports = CrashReport::list(crashFolder());
    QFile seen(seenFile(crashFolder()));
    const QString seenId = seen.open(QIODevice::ReadOnly) ? QString::fromUtf8(seen.readAll()).trimmed() : QString();

    m_crashes.clear();
    for (const CrashReport::Report& report : reports)
        m_crashes.append(describe(report));
    // Only a crash of the last few days is news; an old one is in the list and nowhere else.
    m_lastCrash.clear();
    if (!reports.isEmpty() && reports.first().id != seenId && reports.first().when > QDateTime::currentDateTime().addDays(-7))
        m_lastCrash = describe(reports.first());

    m_logBytes = 0;
    m_logCount = 0;
    for (const QFileInfo& info : QDir(logFolder()).entryInfoList({ BuildConfig.LAUNCHER_NAME + QStringLiteral("-*.log") }, QDir::Files)) {
        m_logBytes += static_cast<double>(info.size());
        m_logCount++;
    }
    emit changed();
}

void Diagnostics::dismissCrash()
{
    if (m_lastCrash.isEmpty())
        return;
    QFile seen(seenFile(crashFolder()));
    if (seen.open(QIODevice::WriteOnly | QIODevice::Truncate))
        seen.write(m_lastCrash.value(QStringLiteral("id")).toString().toUtf8());
    m_lastCrash.clear();
    emit changed();
}

void Diagnostics::prepare(const QString& what)
{
    // What this session wrote so far is on disk before it is read.
    if (what == QLatin1String("log") && APPLICATION->logFile)
        APPLICATION->logFile->flush();
    auto* watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher, what] {
        watcher->deleteLater();
        const QStringList result = watcher->result();
        const QString& text = result.value(0);
        if (!text.isEmpty())
            m_prepared.insert(what, text);
        emit prepared(what, text, text.isEmpty() ? 0 : static_cast<int>(text.count(QLatin1Char('\n')) + 1), result.value(1));
    });
    watcher->setFuture(QtConcurrent::run([what, logs = logFolder(), crashes = crashFolder(), known = LogUpload::known(), keep = keptLines()] {
        QString error;
        const QString raw = rawOf(what, logs, crashes, &error);
        if (raw.isEmpty())
            return QStringList{ QString(), error };
        return QStringList{ LogScrub::fit(LogScrub::scrub(raw, known), keep), QString() };
    }));
}

void Diagnostics::copy(const QString& what)
{
    const QString text = m_prepared.value(what);
    if (text.isEmpty())
        return;
    if (QClipboard* clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
    emit copied(what);
}

void Diagnostics::share(const QString& what)
{
    const QString text = m_prepared.value(what);
    if (text.isEmpty() || sharing())
        return;
    if (!m_upload) {
        m_upload = new LogUpload(this);
        connect(m_upload.data(), &LogUpload::finished, this, [this](const QString& link, const QString& error) {
            if (!link.isEmpty()) {
                if (QClipboard* clipboard = QGuiApplication::clipboard())
                    clipboard->setText(link);
            }
            emit sharingChanged();
            emit shared(m_sharingWhat, link, error);
        });
    }
    m_sharingWhat = what;
    // The same text the person saw: start() takes names out again, which changes nothing in text already without them.
    m_upload->start(text, QStringLiteral("portal:") + what);
    emit sharingChanged();
}

void Diagnostics::saveReport()
{
    if (m_saving)
        return;
    if (APPLICATION->logFile)
        APPLICATION->logFile->flush();

    QString folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QDir::homePath();
    const QString path =
        QDir(folder).filePath(QStringLiteral("Portal report %1.zip").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH-mm"))));

    QStringList ids;
    for (const QVariant& crash : m_crashes) {
        if (ids.size() >= 5)
            break;
        ids.append(crash.toMap().value(QStringLiteral("id")).toString());
    }

    m_saving = true;
    emit savingChanged();
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, path] {
        watcher->deleteLater();
        const QString error = watcher->result();
        m_saving = false;
        emit savingChanged();
        emit saved(error.isEmpty() ? path : QString(), error);
    });
    watcher->setFuture(QtConcurrent::run([path, ids, logs = logFolder(), crashes = crashFolder(), known = LogUpload::known()]() -> QString {
        const QString part = path + QStringLiteral(".part");
        {
            MMCZip::ArchiveWriter zip(part);
            if (!zip.open())
                return QObject::tr("The report could not be written to %1.").arg(QFileInfo(path).absolutePath());
            const auto add = [&zip, &known](const QString& name, const QString& text) {
                return static_cast<bool>(zip.addFile(name, LogScrub::scrub(text, known).toUtf8()));
            };
            bool ok = add(QStringLiteral("README.txt"),
                          QStringLiteral("Portal Launcher problem report, made %1 by Portal %2.\n\n"
                                         "portal-log.txt is the session that made this report; portal-log-1.txt and on are the ones before it.\n"
                                         "crashes/ has Portal's own crash reports, each with the log of the session that crashed.\n\n"
                                         "Sign-in tokens, account names, the name of this PC's user, email addresses and network addresses\n"
                                         "were taken out of every file before it was written here. Nothing was sent anywhere.\n")
                              .arg(QDateTime::currentDateTime().toString(Qt::ISODate), BuildConfig.printableVersionString()));
            for (int session = 0; ok && session <= 4; session++) {
                const QString text = readText(QDir(logs).filePath(logName(session)), 8 * 1024 * 1024);
                if (!text.isEmpty())
                    ok = add(session == 0 ? QStringLiteral("portal-log.txt") : QStringLiteral("portal-log-%1.txt").arg(session), text);
            }
            for (const QString& id : ids) {
                if (!ok)
                    break;
                const QString text = rawOf(id, logs, crashes, nullptr);
                if (!text.isEmpty())
                    ok = add(QStringLiteral("crashes/%1.txt").arg(id), text);
            }
            // Closed before anything is removed: Windows keeps an open file.
            const bool closed = static_cast<bool>(zip.close());
            if (!ok || !closed) {
                QFile::remove(part);
                return QObject::tr("The report could not be written to %1.").arg(QFileInfo(path).absolutePath());
            }
        }
        QFile::remove(path);
        if (!QFile::rename(part, path)) {
            QFile::remove(part);
            return QObject::tr("The report could not be written to %1.").arg(QFileInfo(path).absolutePath());
        }
        return QString();
    }));
}

void Diagnostics::open(const QString& which)
{
    if (which == QLatin1String("logs"))
        DesktopServices::openPath(logFolder(), true);
    else if (which == QLatin1String("crashes"))
        DesktopServices::openPath(crashFolder(), true);
}

void Diagnostics::reveal(const QString& path)
{
    if (path.isEmpty() || !QFileInfo::exists(path))
        return;
#ifdef Q_OS_WIN
    QProcess::startDetached(QStringLiteral("explorer.exe"), { QStringLiteral("/select,"), QDir::toNativeSeparators(path) });
#else
    DesktopServices::openPath(QFileInfo(path).absolutePath());
#endif
}

}  // namespace Portal
