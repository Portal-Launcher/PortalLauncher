// SPDX-License-Identifier: GPL-3.0-only
#include "SelfUpdatePort.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <mutex>
#include <thread>

#include "Application.h"
#include "net/NetworkAccess.h"
#include "settings/SettingsObject.h"
// libraries/portal-update, on Windows with MSVC: its header is there only where the engine is linked. (Not a
// definition from CMake, which the launcher's shared precompiled header would not agree with.)
#if __has_include("portal/update.h")
#include "portal/update.h"
#define PORTAL_UPDATE_ENGINE 1
#endif
#include "portalsettings/UpdateProbe.h"
#include "translations/TranslationsModel.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace SelfUpdate {

// Where a worker thread leaves its answers. Once the port is gone nothing is delivered: the
// thread finishes on its own and its answer goes nowhere.
struct EnginePort::Mailbox {
    std::mutex lock;
    QObject* receiver = nullptr;

    template <class F>
    void post(F&& f)
    {
        const std::lock_guard<std::mutex> guard(lock);
        if (receiver)
            QMetaObject::invokeMethod(receiver, std::forward<F>(f), Qt::QueuedConnection);
    }
};

namespace {

#ifdef Q_OS_WIN
// "v2.2.1" and "2.2.1" are one version.
bool sameVersion(QString a, QString b)
{
    for (QString* v : { &a, &b }) {
        *v = v->trimmed();
        if (v->startsWith(QLatin1Char('v')) || v->startsWith(QLatin1Char('V')))
            v->remove(0, 1);
    }
    return !a.isEmpty() && a == b;
}
#endif

#ifdef PORTAL_UPDATE_ENGINE
std::filesystem::path pathOf(const QString& path)
{
    return std::filesystem::path(QDir::toNativeSeparators(path).toStdU16String());
}

QString text(const std::string& utf8)
{
    return QString::fromStdString(utf8);
}

Release fromEngine(const portal::update::Release& r)
{
    Release out;
    out.version = text(r.version);
    out.published = text(r.published);
    out.notes = text(r.notes);
    out.manifestUrl = text(r.manifestUrl);
    out.manifestSha256 = text(r.manifestSha256);
    out.prerelease = r.prerelease;
    out.page = text(r.page);
    out.archiveUrl = text(r.archiveUrl);
    out.archiveSha256 = text(r.archiveSha256);
    out.archiveSize = static_cast<qint64>(r.archiveSize);
    return out;
}

portal::update::Release toEngine(const Release& r)
{
    portal::update::Release out;
    out.version = r.version.toStdString();
    out.published = r.published.toStdString();
    out.notes = r.notes.toStdString();
    out.page = r.page.toStdString();
    out.prerelease = r.prerelease;
    out.manifestUrl = r.manifestUrl.toStdString();
    out.manifestSha256 = r.manifestSha256.toStdString();
    out.archiveUrl = r.archiveUrl.toStdString();
    out.archiveSha256 = r.archiveSha256.toStdString();
    out.archiveSize = static_cast<uint64_t>(std::max<qint64>(0, r.archiveSize));
    return out;
}

// The options with the HTTP proxy set up in Settings, read on the launcher's own thread. Anything else is left to the
// engine, which uses what Windows has: "None" is where everybody starts, and on a network that only lets a proxy out
// updates come through Windows's; and the engine speaks no SOCKS5 (the settings page says so).
portal::update::Options proxied()
{
    portal::update::Options options;
    Application* app = APPLICATION_DYN;
    if (!app || !app->settings())
        return options;
    SettingsObject* s = app->settings();
    const QNetworkProxy proxy = Net::proxyFor(s->get("ProxyType").toString(), s->get("ProxyAddr").toString(), s->get("ProxyPort").toInt(),
                                              s->get("ProxyUser").toString(), s->get("ProxyPass").toString());
    if (proxy.type() != QNetworkProxy::HttpProxy)
        return options;
    QString host = proxy.hostName();
    if (host.contains(QLatin1Char(':')) && !host.startsWith(QLatin1Char('[')))
        host = QStringLiteral("[%1]").arg(host);  // an IPv6 address
    options.proxy = QStringLiteral("%1:%2").arg(host).arg(proxy.port()).toStdString();
    options.proxyUser = proxy.user().toStdString();
    options.proxyPassword = proxy.password().toStdString();
    return options;
}

// The engine as the launcher uses it: written down as the launcher's work, and in the background
// at the lowest priority there is when nobody waits on it.
portal::update::Engine engineFor(const QString& installDir, portal::update::Options options, bool background, bool beta)
{
    options.background = background;
    options.by = "launcher";
    options.channel = beta ? "beta" : "stable";
    return portal::update::Engine(pathOf(installDir), std::move(options));
}

QString words(const portal::update::Error& error)
{
    qWarning().noquote() << "Update engine:" << text(error.code) << text(error.detail);
    return error.message.empty() ? text(error.code) : text(error.message);
}

QString stepOf(portal::update::Phase phase)
{
    switch (phase) {
        case portal::update::Phase::Resolving:
            return QStringLiteral("resolving");
        case portal::update::Phase::Scanning:
            return QStringLiteral("scanning");
        case portal::update::Phase::Downloading:
            return QStringLiteral("downloading");
        case portal::update::Phase::Verifying:
        case portal::update::Phase::Waiting:
        case portal::update::Phase::Applying:
        case portal::update::Phase::Done:
            return QStringLiteral("verifying");
    }
    return QStringLiteral("downloading");
}

// A fetch nobody waits on asks for no more than what is left over: the lowest CPU, disk and
// memory priority Windows has. One asked for runs a step below normal, so the window stays quick.
void lowerPriority(bool background)
{
#ifdef Q_OS_WIN
    if (background)
        SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
    else
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#else
    Q_UNUSED(background)
#endif
}
#endif

}  // namespace

EnginePort::EnginePort(QString installDir, QString helper, QString oldUpdater, QString dataDir, QObject* parent)
    : QObject(parent)
    , m_installDir(std::move(installDir))
    , m_helper(std::move(helper))
    , m_oldUpdater(std::move(oldUpdater))
    , m_dataDir(std::move(dataDir))
    , m_mail(std::make_shared<Mailbox>())
{
    m_mail->receiver = this;
}

EnginePort::~EnginePort()
{
    m_stop.request_stop();
    m_checkStop.request_stop();
    const std::lock_guard<std::mutex> guard(m_mail->lock);
    m_mail->receiver = nullptr;
}

void EnginePort::releases(bool beta, std::function<void(const QList<Release>&, const QString& error)> done)
{
    if (!m_helper.isEmpty() && exists(m_helper))
        engineReleases(beta, std::move(done));
    else
        oldUpdaterReleases(beta, std::move(done));
}

void EnginePort::engineReleases(bool beta, std::function<void(const QList<Release>&, const QString& error)> done)
{
#ifndef PORTAL_UPDATE_ENGINE
    // No engine on this system: Portal updates through the system's own package here.
    Q_UNUSED(beta)
    QTimer::singleShot(0, this, [done = std::move(done)] { done({}, tr("Portal updates through this system's own packages.")); });
#else
    auto mail = m_mail;
    const QString installDir = m_installDir;
    const std::stop_token stop = m_checkStop.get_token();
    std::thread([mail, installDir, options = proxied(), beta, stop, done = std::move(done)]() mutable {
        portal::update::Engine engine = engineFor(installDir, std::move(options), false, beta);
        auto answer = engine.releases(beta, stop);
        QList<Release> list;
        QString error;
        if (answer) {
            for (const auto& r : *answer)
                list.append(fromEngine(r));
        } else {
            error = words(answer.error());
        }
        mail->post([done = std::move(done), list = std::move(list), error = std::move(error)] { done(list, error); });
    }).detach();
#endif
}

void EnginePort::oldUpdaterReleases(bool beta, std::function<void(const QList<Release>&, const QString& error)> done)
{
    // The old updater checks GitHub itself and prints what it found.
    if (m_probe) {
        // One check at a time: a second one only says the same thing later.
        QTimer::singleShot(0, this, [done = std::move(done)] { done({}, tr("A check is already running.")); });
        return;
    }
    m_probe = new PortalSettings::UpdateProbe(this);
    connect(m_probe, &PortalSettings::UpdateProbe::finished, this,
            [this, done = std::move(done)](const PortalSettings::UpdateAnswer& answer) {
                if (PortalSettings::UpdateProbe* probe = m_probe.data()) {
                    m_probe.clear();
                    probe->deleteLater();
                }
                using Kind = PortalSettings::UpdateAnswer::Kind;
                if (answer.kind == Kind::Failed) {
                    const QStringList lines = answer.error.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                    done({}, lines.isEmpty() ? tr("The check for updates did not finish.") : lines.constLast().trimmed().left(200));
                    return;
                }
                QList<Release> list;
                if (answer.kind == Kind::Available)
                    list.append(Release{ answer.versionTag.isEmpty() ? answer.versionName : answer.versionTag, QString(), answer.notes,
                                         QString(), QString(), false });
                done(list, QString());
            });
    m_probe->start(m_oldUpdater, m_dataDir, beta);
}

void EnginePort::stage(const Release& release,
                       const QString& staging,
                       bool background,
                       std::function<void(const Progress&)> progress,
                       std::function<void(const QString& error, bool stopped)> done)
{
#ifndef PORTAL_UPDATE_ENGINE
    Q_UNUSED(release)
    Q_UNUSED(staging)
    Q_UNUSED(background)
    Q_UNUSED(progress)
    QTimer::singleShot(0, this, [done = std::move(done)] { done(tr("Portal updates through this system's own packages."), false); });
#else
    m_stop = std::stop_source();
    const int run = ++m_run;
    m_progress = std::move(progress);
    m_done = std::move(done);
    auto mail = m_mail;
    const std::stop_token stop = m_stop.get_token();
    const QString installDir = m_installDir;
    const portal::update::Release to = toEngine(release);
    std::thread([this, mail, run, stop, installDir, options = proxied(), staging, background, to] {
        lowerPriority(background);
        portal::update::Engine engine = engineFor(installDir, options, background, to.prerelease);
        QString error;
        // A stop (Auto turned off, a game, the channel) is heard while the plan is made too.
        if (auto plan = engine.plan(to, false, {}, stop); !plan) {
            if (plan.error().code != portal::update::codes::cancelled)
                error = words(plan.error());
        } else {
            QElapsedTimer since;
            since.start();
            qint64 lastSaid = -1000;
            const auto said = [&](const portal::update::Progress& p) {
                // Thirty times a second is plenty for a bar; the last word always gets through.
                const bool last = p.phase == portal::update::Phase::Done || (p.total > 0 && p.done >= p.total);
                if (!last && since.elapsed() - lastSaid < 33)
                    return;
                lastSaid = since.elapsed();
                Progress out{ static_cast<qint64>(p.done), static_cast<qint64>(p.total), p.bytesPerSecond, stepOf(p.phase) };
                mail->post([this, run, out] {
                    if (run == m_run && m_progress)
                        m_progress(out);
                });
            };
            if (auto staged = engine.stage(*plan, pathOf(staging), said, stop);
                !staged && staged.error().code != portal::update::codes::cancelled)
                error = words(staged.error());
        }
        const bool stopped = stop.stop_requested();
        mail->post([this, run, error, stopped] {
            if (run != m_run || !m_done)
                return;
            auto finished = std::move(m_done);
            m_done = nullptr;
            m_progress = nullptr;
            finished(stopped ? QString() : error, stopped);
        });
    }).detach();
#endif
}

void EnginePort::stop()
{
    m_stop.request_stop();
}

bool EnginePort::start(const QString& program, const QStringList& args)
{
    QProcess process;
    process.setProgram(program);
    process.setArguments(args);
    process.setWorkingDirectory(QFileInfo(program).absolutePath());
#ifdef Q_OS_WIN
    // The installer and the old updater both run as the person who started them: without this a
    // program with "install" or "update" in its name makes Windows ask for an administrator.
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("__COMPAT_LAYER"), QStringLiteral("RUNASINVOKER"));
    process.setProcessEnvironment(env);
#endif
    return process.startDetached();
}

bool EnginePort::exists(const QString& path) const
{
    return QFileInfo(path).isFile();
}

bool EnginePort::complete(const QString& staging) const
{
#ifdef PORTAL_UPDATE_ENGINE
    const auto staged = portal::update::Engine(pathOf(m_installDir)).staged(pathOf(staging));
    return staged && staged->complete;
#else
    Q_UNUSED(staging)
    return false;
#endif
}

void EnginePort::discard(const QString& path)
{
    const QString installDir = m_installDir;
    std::thread([installDir, path] {
#ifdef PORTAL_UPDATE_ENGINE
        if (auto gone = portal::update::Engine(pathOf(installDir)).discard(pathOf(path)); gone)
            return;
#endif
        QDir(path).removeRecursively();
    }).detach();
}

void EnginePort::quit()
{
    // After the current event, so the window says what it is doing first.
    QTimer::singleShot(0, qApp, [] { QCoreApplication::quit(); });
}

qint64 EnginePort::now() const
{
    return QDateTime::currentSecsSinceEpoch();
}

QString EnginePort::startup() const
{
#ifdef Q_OS_WIN
    // StartupGuard's note (tools/dev/INSTALLER.md, "Opening Portal afterwards"): state, what it was doing, pid, code.
    const QString local = qEnvironmentVariable("LOCALAPPDATA");
    if (local.isEmpty())
        return {};
    QFile file(QDir(local).filePath(QStringLiteral("PortalLauncher/startup.txt")));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    const QStringList lines = QString::fromUtf8(file.read(4096)).split(QLatin1Char('\n'));
    // Another start's note says nothing about this one.
    if (lines.size() < 3 || lines.at(2).trimmed().toLongLong() != QCoreApplication::applicationPid())
        return {};
    return lines.at(0).trimmed();
#else
    return {};
#endif
}

QString EnginePort::language() const
{
    // Not the launcher (a test): English.
    Application* app = APPLICATION_DYN;
    if (!app || !app->translations())
        return {};
    // as a BCP 47 tag (pt-BR, zh-CN), the way apply-words.json names it
    return app->translations()->selectedLanguage().replace('_', '-');
}

int EnginePort::applyExit(qint64 launcherPid, const QString& to, qint64 handedAt) const
{
#ifdef Q_OS_WIN
    // A run that began before this launcher handed over is another launcher's, with the same pid long ago.
    const qint64 since = handedAt > 0 ? handedAt - 5 : 0;

    // First the result PortalUpdate.exe writes as the last thing it does, whole or not at all (a .part moved into
    // place): %LOCALAPPDATA%\PortalLauncher\result-<launcher pid>.json,
    // { "format": 1, "pid", "to", "exit", "finished" (UTC), "error" }. Ours only when the pid and the version agree
    // and it finished after the hand-over; read once, then deleted.
    const QString local = qEnvironmentVariable("LOCALAPPDATA");
    QFile result(local.isEmpty() ? QString() : QDir(local).filePath(QStringLiteral("PortalLauncher/result-%1.json").arg(launcherPid)));
    if (!local.isEmpty() && result.exists()) {
        QJsonObject r;
        if (result.open(QIODevice::ReadOnly)) {
            r = QJsonDocument::fromJson(result.read(64 * 1024)).object();
            result.close();
        }
        QDateTime finished = QDateTime::fromString(r.value(QStringLiteral("finished")).toString(), Qt::ISODate);
        if (!finished.isValid())
            finished = QFileInfo(result).lastModified();
        const bool fresh = finished.isValid() && finished.toSecsSinceEpoch() >= since;
        const QJsonValue code = r.value(QStringLiteral("exit"));
        if (fresh && r.value(QStringLiteral("pid")).toInteger() == launcherPid &&
            sameVersion(r.value(QStringLiteral("to")).toString(), to) && code.isDouble()) {
            result.remove();
            // 7 is two things: Portal stayed open, so nothing was tried, or another program held a file and it was undone.
            if (code.toInt() == 7 && r.value(QStringLiteral("error")).toString() == QLatin1String("launcher.running"))
                return 3;
            return code.toInt();
        }
        if (!fresh)
            result.remove();  // another launcher's with the same pid, long ago: PortalUpdate never sweeps them
    }

    // Else (a PortalUpdate from before the result file) its log, in %TEMP% (installer/host/src/util.cpp): every line
    // is "<local time> [<its pid>] <text>". Its "started:" line carries the command line, ours with "--pid
    // <launcherPid>"; its "exit <code>" line ends it. The log starts over past 256 KB, so a run can be missing from
    // it: then nothing is known.
    QFile file(QDir(QDir::tempPath()).filePath(QStringLiteral("PortalUpdate.log")));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return -1;
    static const QRegularExpression line(QStringLiteral(R"(^(\S+ \S+) \[(\d+)\] (.*)$)"));
    const QRegularExpression ours(QStringLiteral(R"(started: .*--pid\s+%1(\s|$))").arg(launcherPid),
                                  QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression exitLine(QStringLiteral(R"(^exit (-?\d+)\s*$)"));
    QString helper;
    int code = -1;
    const QStringList lines = QString::fromUtf8(file.read(512 * 1024)).split(QLatin1Char('\n'));
    for (const QString& raw : lines) {
        const QRegularExpressionMatch m = line.match(raw.trimmed());
        if (!m.hasMatch())
            continue;
        const QString text = m.captured(3);
        if (ours.match(text).hasMatch()) {
            const QDateTime at = QDateTime::fromString(m.captured(1), QStringLiteral("yyyy-MM-dd hh:mm:ss.zzz"));
            if (since > 0 && (!at.isValid() || at.toSecsSinceEpoch() < since))
                continue;
            helper = m.captured(2);  // the last run for this launcher is the one that counts
            code = -1;
        } else if (!helper.isEmpty() && m.captured(2) == helper) {
            const QRegularExpressionMatch e = exitLine.match(text);
            if (e.hasMatch())
                code = e.captured(1).toInt();
        }
    }
    return code;
#else
    Q_UNUSED(launcherPid)
    Q_UNUSED(to)
    Q_UNUSED(handedAt)
    return -1;
#endif
}

bool EnginePort::sessionEnding() const
{
    if (m_endingAt > 0 && QDateTime::currentSecsSinceEpoch() - m_endingAt < 60)
        return true;
#ifdef Q_OS_WIN
    return GetSystemMetrics(SM_SHUTTINGDOWN) != 0;
#else
    return false;
#endif
}

bool EnginePort::installerOpen() const
{
#ifdef Q_OS_WIN
    // The installer holds this for as long as it runs (installer/host/src/places.cpp, installerMutexName).
    if (HANDLE held = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\PortalLauncherInstaller")) {
        CloseHandle(held);
        return true;
    }
    return GetLastError() == ERROR_ACCESS_DENIED;  // one that runs as administrator
#else
    return false;
#endif
}

void EnginePort::noteSessionEnding()
{
    // A logoff that is cancelled lets updates go in again a minute later.
    m_endingAt = QDateTime::currentSecsSinceEpoch();
}

void forgetInheritedCompatLayer()
{
#ifdef Q_OS_WIN
    // __COMPAT_LAYER=RUNASINVOKER is put on the installer and the old updater only (EnginePort::start); a Portal they
    // open again inherits it, and would pass it on to Java and to anything a mod starts. It goes, here, at start.
    QStringList layers = qEnvironmentVariable("__COMPAT_LAYER").split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (layers.removeAll(QStringLiteral("RUNASINVOKER")) == 0)
        return;
    if (layers.isEmpty())
        qunsetenv("__COMPAT_LAYER");
    else
        qputenv("__COMPAT_LAYER", layers.join(QLatin1Char(' ')).toUtf8());
#endif
}

}  // namespace SelfUpdate

namespace {

// As the application object is made, before any window, game or installer: whichever window Portal opens.
void forgetCompatLayerAtStart()
{
    SelfUpdate::forgetInheritedCompatLayer();
}

}  // namespace

Q_COREAPP_STARTUP_FUNCTION(forgetCompatLayerAtStart)
