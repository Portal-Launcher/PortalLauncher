// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceHealth.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>

#include "Application.h"
#include "BaseInstance.h"
#include "CrashJava.h"
#include "FileSystem.h"
#include "InstanceContent.h"
#include "InstanceHunt.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "InstanceLogUpload.h"
#include "InstanceSettings.h"
#include "InstanceSharing.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellNotice.h"
#include "ShellStore.h"
#include "Version.h"
#include "crashfix/CrashLadder.h"
#include "crashfix/ModHold.h"
#include "crashfix/RunStage.h"
#include "java/JavaInstall.h"
#include "java/JavaInstallList.h"
#include "logs/CrashAnalyzer.h"
#include "logs/GameLogText.h"
#include "launch/LaunchTask.h"
#include "minecraft/LaunchProfile.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "settings/SettingsObject.h"
#include "tasks/Task.h"
#include "updates/UpdateFacts.h"

namespace Portal {

namespace {

QString tailOf(const QString& path, qint64 bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    if (file.size() > bytes)
        file.seek(file.size() - bytes);
    return gameLogText(file.readAll());
}

// "accelerated_decay", "Accelerated Decay" and "accelerated-decay-neoforge-1.0.jar" all name the same thing.
QString flat(const QString& text)
{
    QString out;
    out.reserve(text.size());
    for (const QChar c : text.toLower()) {
        if (c.isLetterOrNumber())
            out.append(c);
    }
    return out;
}

QString gigabytes(int mb)
{
    const double gb = mb / 1024.0;
    return gb == static_cast<int>(gb) ? QObject::tr("%1 GB").arg(static_cast<int>(gb)) : QObject::tr("%1 GB").arg(gb, 0, 'f', 1);
}

struct Raw {
    bool found = false;
    QString identity;
    double when = 0;
    QString log;
    QString report;
    // A JVM fatal error file from the run, when Java itself died.
    QString fatal;
};

// Runs on a worker thread.
// quietFrom to quietTo is when a search for a broken mod ran: its tests crash on purpose, and what they
// leave behind is not the crash the player had.
Raw readLastRun(const QString& gameRoot, double launchedAt, double quietFrom, double quietTo)
{
    Raw raw;
    if (launchedAt <= 0)
        return raw;
    // The stamp is made before the game does anything, so nothing older is of this run: a report from a minute ago is the
    // run before. Two seconds, because some drives keep the time of a file no finer than that.
    const double since = launchedAt - 2000;
    const auto quiet = [quietFrom, quietTo](const QFileInfo& file) {
        const double at = static_cast<double>(file.lastModified().toMSecsSinceEpoch());
        return quietFrom > 0 && at >= quietFrom && (quietTo <= 0 || at <= quietTo + 5000);
    };

    const QDir reports(QDir(gameRoot).filePath(QStringLiteral("crash-reports")));
    const QFileInfoList list = reports.entryInfoList({ QStringLiteral("crash-*.txt") }, QDir::Files, QDir::Time);
    // The newest report that is not one a search's test left behind.
    QFileInfo report;
    for (const QFileInfo& file : list) {
        if (static_cast<double>(file.lastModified().toMSecsSinceEpoch()) < since)
            break;
        if (!quiet(file)) {
            report = file;
            break;
        }
    }

    const QFileInfo log(QDir(gameRoot).filePath(QStringLiteral("logs/latest.log")));
    const bool logIsFromTheRun = log.exists() && static_cast<double>(log.lastModified().toMSecsSinceEpoch()) >= since && !quiet(log);

    // Java writes its fatal error file where the game runs: the newest one is the one that counts.
    const QFileInfoList fatals = QDir(gameRoot).entryInfoList({ QStringLiteral("hs_err_pid*.log") }, QDir::Files, QDir::Time);
    if (!fatals.isEmpty()) {
        const QFileInfo& file = fatals.first();
        if (static_cast<double>(file.lastModified().toMSecsSinceEpoch()) >= since && !quiet(file)) {
            raw.fatal = tailOf(file.absoluteFilePath(), 256 * 1024);
            raw.identity = file.absoluteFilePath();
            raw.when = static_cast<double>(file.lastModified().toMSecsSinceEpoch());
            raw.found = true;
        }
    }
    if (report.exists() && !raw.found) {
        if (report.size() < 2 * 1024 * 1024)
            raw.report = tailOf(report.absoluteFilePath(), 2 * 1024 * 1024);
        raw.identity = report.absoluteFilePath();
        raw.when = static_cast<double>(report.lastModified().toMSecsSinceEpoch());
        raw.found = true;
    }
    if (logIsFromTheRun) {
        raw.log = tailOf(log.absoluteFilePath(), 1536 * 1024);
        if (!raw.found) {
            raw.identity = log.absoluteFilePath();
            raw.when = static_cast<double>(log.lastModified().toMSecsSinceEpoch());
        }
    }
    return raw;
}

// The game said goodbye: whatever the log mentions on the way, this run did not crash.
bool closedCleanly(const QString& log)
{
    return log.right(4000).contains(QLatin1String("Stopping!")) && !CrashAnalyzer::endsInError(log);
}

QVariantMap describe(const CrashAnalyzer::Finding& f)
{
    QVariantMap out;
    QString cause = f.title.trimmed();
    if (!cause.endsWith(QLatin1Char('.')))
        cause += QLatin1Char('.');
    out.insert(QStringLiteral("cause"), cause + QLatin1Char(' ') + f.explanation.trimmed());
    out.insert(QStringLiteral("title"), cause);
    out.insert(QStringLiteral("trigger"), f.suggestion.trimmed());
    out.insert(QStringLiteral("kind"), f.kind);
    out.insert(QStringLiteral("javaNeeded"), f.javaNeeded);
    out.insert(QStringLiteral("culpritFile"), f.culpritFile);
    out.insert(QStringLiteral("culprits"), f.culprits);
    out.insert(QStringLiteral("namedCause"), f.namedCause);
    out.insert(QStringLiteral("driverMaker"), f.driverMaker);
    QVariantList needs;
    for (const CrashAnalyzer::Requirement& r : f.requirements)
        needs.append(QVariantMap{ { "requesterId", r.requesterId }, { "requesterName", r.requesterName }, { "id", r.id },
                                  { "name", r.name }, { "minimum", r.minimum }, { "present", r.present } });
    out.insert(QStringLiteral("requirements"), needs);
    return out;
}

}  // namespace

InstanceHealth::InstanceHealth(QObject* parent) : QObject(parent), m_hunt(new InstanceHunt(this))
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(120);
    connect(&m_soon, &QTimer::timeout, this, &InstanceHealth::rebuild);
    connect(m_hunt, &InstanceHunt::changed, this, [this] {
        // When a search runs is written down, so what its tests leave behind is never taken for the player's crash.
        if (m_hunt->live() != m_huntWasLive && m_item && m_item->library()) {
            m_huntWasLive = m_hunt->live();
            const QString key = QStringLiteral("huntWindow:") + m_item->instanceId();
            const QString now = QString::number(QDateTime::currentMSecsSinceEpoch());
            const QString from = m_huntWasLive ? now : m_item->library()->store()->value(key).toString().section(QLatin1Char('|'), 0, 0);
            m_item->library()->store()->setValue(key, from + QLatin1Char('|') + (m_huntWasLive ? QStringLiteral("0") : now));
            m_huntUpAt = 0;
        }
        // And when each test's game came up, for a launcher that is closed before the search ends.
        if (m_huntWasLive && m_hunt->upAt() > m_huntUpAt && m_item && m_item->library()) {
            m_huntUpAt = m_hunt->upAt();
            const QString key = QStringLiteral("huntWindow:") + m_item->instanceId();
            const QString from = m_item->library()->store()->value(key).toString().section(QLatin1Char('|'), 0, 0);
            m_item->library()->store()->setValue(key, from + QStringLiteral("|0|") + QString::number(static_cast<qint64>(m_huntUpAt)));
        }
        emit huntChanged();
        // A search left half way is one of the ways out, and without a crash a row of its own.
        findWaysOut();
        m_soon.start();
    });
    // The Java fetch is the launcher's, not this page's: it goes on when the page closes, and another
    // instance that needs the same Java shares it.
    CrashJava* java = CrashJava::instance();
    // Another crash can ask for another Java.
    connect(this, &InstanceHealth::crashChanged, this, &InstanceHealth::javaFetchChanged);
    connect(java, &CrashJava::changed, this, [this](int major) {
        if (major == javaWanted())
            emit javaFetchChanged();
        // The row about a Java 25 with a bug says when the fixed one is on its way.
        if (major == 25 && std::any_of(m_problems.cbegin(), m_problems.cend(), [](const QVariant& one) {
                return one.toMap().value(QStringLiteral("kind")).toString() == QLatin1String("javaBug");
            }))
            m_soon.start();
    });
    connect(java, &CrashJava::applied, this, [this](const QString& instanceId, const QString&) {
        if (!m_item || m_item->instanceId() != instanceId)
            return;
        // The settings tab reads the new Java, and the crash row it answered goes.
        if (m_settings)
            m_settings->reread();
        readCrash();
        emit javaFetchChanged();
    });
}

int InstanceHealth::javaWanted() const
{
    const int asked = m_crash.value(QStringLiteral("javaNeeded")).toInt();
    if (asked > 0)
        return asked;
    // The log did not name a version; the game version's own does.
    auto* inst = m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr;
    if (!inst || m_crash.value(QStringLiteral("kind")).toString() != QLatin1String("java"))
        return 0;
    const auto profile = inst->getPackProfile() ? inst->getPackProfile()->getProfile() : nullptr;
    const QList<int> majors = profile ? profile->getCompatibleJavaMajors() : QList<int>();
    return majors.isEmpty() ? 0 : majors.first();
}

QVariantMap InstanceHealth::javaFetch() const
{
    const int major = javaWanted();
    return m_item && major > 0 ? CrashJava::instance()->view(major, m_item->instanceId()) : QVariantMap();
}

void InstanceHealth::getJava()
{
    const int major = javaWanted();
    if (!m_item || major <= 0)
        return;
    CrashJava::instance()->get(major, m_item, m_crash.value(QStringLiteral("identity")).toString());
}

void InstanceHealth::cancelJava()
{
    const int major = javaWanted();
    if (m_item && major > 0)
        CrashJava::instance()->cancel(major, m_item->instanceId());
}

QObject* InstanceHealth::instance() const
{
    return m_item;
}

QObject* InstanceHealth::content() const
{
    return m_content;
}

QVariant InstanceHealth::hunt() const
{
    return m_hunt->view();
}

void InstanceHealth::setSharing(InstanceSharing* sharing)
{
    m_sharing = sharing;
    if (m_sharing)
        connect(m_sharing, &InstanceSharing::changed, &m_soon, qOverload<>(&QTimer::start));
}

void InstanceHealth::setContent(QObject* content)
{
    auto* c = qobject_cast<InstanceContent*>(content);
    if (c == m_content)
        return;
    if (m_content)
        disconnect(m_content, nullptr, this, nullptr);
    m_content = c;
    m_hunt->setContent(c);
    if (m_content) {
        connect(m_content, &InstanceContent::changed, &m_soon, qOverload<>(&QTimer::start));
        connect(m_content, &InstanceContent::loadingChanged, &m_soon, qOverload<>(&QTimer::start));
        // Names are read from the files a little after the list appears, and a switch can end a duplicate.
        connect(m_content, &InstanceContent::settled, &m_soon, qOverload<>(&QTimer::start));
        connect(m_content, &InstanceContent::enabledCountChanged, &m_soon, qOverload<>(&QTimer::start));
        // A set saved at a clean exit, or a pin, changes what going back would do.
        connect(m_content, &InstanceContent::snapshotsChanged, &m_soon, qOverload<>(&QTimer::start));
        connect(m_content, &InstanceContent::historyChanged, &m_soon, qOverload<>(&QTimer::start));
        // A check that found a newer version of the suspect turns "look" into "update".
        connect(m_content, &InstanceContent::updateCountChanged, &m_soon, qOverload<>(&QTimer::start));
        connect(m_content, &InstanceContent::checkingChanged, &m_soon, qOverload<>(&QTimer::start));
    }
    emit contentChanged();
    m_soon.start();
}

void InstanceHealth::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    // Before the instance changes here, so a search left on the old one is closed against the old one.
    m_hunt->setInstance(item);
    m_item = item;
    m_huntWasLive = m_hunt->live();
    m_problems.clear();
    m_crash.clear();
    m_stops = {};
    m_fixing.clear();
    m_lastGood.clear();
    m_lastGoodDiff.clear();
    m_crashActions.clear();
    emit instanceChanged();
    emit problemsChanged();
    emit crashChanged();
    emit wayOutChanged();
    if (!m_item)
        return;
    // A run that just ended may have crashed.
    connect(m_item, &InstanceItem::activityChanged, this, [this] {
        if (m_item && !m_item->running() && !m_item->launching())
            readCrash();
    });
    readCrash();
}

QString InstanceHealth::dismissKey() const
{
    return QStringLiteral("dismissedCrash:") + (m_item ? m_item->instanceId() : QString());
}

QVariantMap InstanceHealth::explain(const QString& logText, const QString& crashReport, const QStringList& installedIds)
{
    QVariantMap out;
    const QList<CrashAnalyzer::Finding> findings = CrashAnalyzer::analyze(logText + QLatin1Char('\n') + crashReport);
    if (!findings.isEmpty()) {
        const CrashAnalyzer::Finding& f = findings.first();
        out = describe(f);
        QString suspect;
        for (const QString& culprit : f.culprits) {
            for (const QString& id : installedIds) {
                if (QString::compare(id, culprit, Qt::CaseInsensitive) == 0 || id.toLower().contains(culprit.toLower())) {
                    suspect = culprit;
                    break;
                }
            }
            if (!suspect.isEmpty())
                break;
        }
        if (suspect.isEmpty() && !f.culprits.isEmpty())
            suspect = f.culprits.first();
        out.insert(QStringLiteral("suspect"), suspect);
        return out;
    }
    static const QRegularExpression description(QStringLiteral("^Description: (.+)$"), QRegularExpression::MultilineOption);
    const auto match = description.match(crashReport);
    if (match.hasMatch()) {
        QString said = match.captured(1).trimmed();
        while (said.endsWith(QLatin1Char('.')))
            said.chop(1);
        out.insert(QStringLiteral("cause"), tr("Minecraft reported: %1.").arg(said));
        out.insert(QStringLiteral("trigger"), tr("Nothing in the report names a mod."));
        out.insert(QStringLiteral("suspect"), QString());
        out.insert(QStringLiteral("kind"), QString());
    }
    return out;
}

QVariantMap InstanceHealth::explainFatal(const QString& hsErrText)
{
    const QList<CrashAnalyzer::Finding> findings = CrashAnalyzer::analyzeFatalError(hsErrText);
    if (findings.isEmpty())
        return {};
    QVariantMap out = describe(findings.first());
    out.insert(QStringLiteral("suspect"), QString());
    return out;
}

QVariantMap InstanceHealth::lastCrashOf(const QString& gameRoot, double launchedAt, const QStringList& installedIds)
{
    const Raw raw = readLastRun(gameRoot, launchedAt, 0, 0);
    if (!raw.fatal.isEmpty())
        return explainFatal(raw.fatal);
    if (raw.found)
        return explain(raw.log, raw.report, installedIds);
    if (!raw.log.isEmpty() && !closedCleanly(raw.log))
        return explain(raw.log, QString(), installedIds);
    return {};
}

void InstanceHealth::readCrash()
{
    if (!m_item || !m_item->instance())
        return;
    const int generation = ++m_generation;
    const QString root = m_item->instance()->gameRoot();
    const double launched = m_item->lastPlayed();
    const QStringList window = m_item->library() ? m_item->library()->store()->value(QStringLiteral("huntWindow:") + m_item->instanceId()).toString().split(QLatin1Char('|')) : QStringList();
    const double quietFrom = window.value(0).toDouble();
    double quietTo = window.value(1).toDouble();
    // The launcher was closed during that search, so nothing wrote down its end. It was over by the first start that
    // was not one of its tests.
    if (quietFrom > 0 && quietTo <= 0 && !ModHold::live(m_item->instance()->instanceRoot()) && launched > window.value(2).toDouble() + 10000)
        quietTo = launched - 5001;
    QPointer<InstanceHealth> self(this);
    (void)QtConcurrent::run([self, root, launched, generation, quietFrom, quietTo] {
        const Raw raw = readLastRun(root, launched, quietFrom, quietTo);
        QVariantMap said;
        if (!raw.fatal.isEmpty()) {
            said = explainFatal(raw.fatal);
        } else if (raw.found) {
            said = explain(raw.log, raw.report, {});
            // A report that names nothing still says where it happened, and that it crashed.
            if (said.isEmpty())
                said = QVariantMap{ { "cause", tr("The game crashed.") }, { "trigger", QString() }, { "suspect", QString() }, { "kind", QString() } };
        } else if (!raw.log.isEmpty() && !closedCleanly(raw.log)) {
            // No report: only a log that stops in an error, or says something only a crash says, counts.
            said = explain(raw.log, QString(), {});
        }
        if (!said.isEmpty())
            said.insert(QStringLiteral("stage"), RunStage::reached(raw.log));
        QMetaObject::invokeMethod(
            qApp,
            [self, raw, said, generation] {
                if (!self || generation != self->m_generation)
                    return;
                QVariantMap crash;
                if (!said.isEmpty()) {
                    crash = said;
                    crash.insert(QStringLiteral("when"), raw.when);
                    crash.insert(QStringLiteral("afterSeconds"), -1);
                    crash.insert(QStringLiteral("suspectVersion"), QString());
                    crash.insert(QStringLiteral("suspectNote"), QString());
                    crash.insert(QStringLiteral("suspectFileId"), QString());
                    crash.insert(QStringLiteral("fixLabel"), QString());
                    crash.insert(QStringLiteral("culprit"), QString());
                    crash.insert(QStringLiteral("identity"), raw.identity + QLatin1Char('|') + QString::number(static_cast<qint64>(raw.when)));
                    // Dismissed once, stays dismissed until the next crash.
                    if (self->m_item && self->m_item->library() &&
                        self->m_item->library()->store()->value(self->dismissKey()).toString() == crash.value(QStringLiteral("identity")).toString())
                        crash.clear();
                }
                // While a search runs, its tests crash on purpose; the crash it is looking into stays the one shown.
                if (self->m_hunt->live() && !self->m_crash.isEmpty())
                    return;
                if (crash != self->m_crash) {
                    self->m_crash = crash;
                    emit self->crashChanged();
                    self->rebuild();
                }
            },
            Qt::QueuedConnection);
    });
}

ContentItem* InstanceHealth::modItem(const QString& id) const
{
    const QString wanted = flat(id);
    if (wanted.isEmpty() || !m_content)
        return nullptr;
    for (ContentItem* item : m_content->all()) {
        if (item->kind() == QLatin1String("mod") && (flat(item->modId()) == wanted || flat(item->name()) == wanted))
            return item;
    }
    return nullptr;
}

// The mod the last crash points at, among the files now there: by the jar a stack frame named, by the id the log
// gave, or the mod that carries a part the log named.
ContentItem* InstanceHealth::suspectItem() const
{
    if (!m_content)
        return nullptr;
    const QString file = m_crash.value(QStringLiteral("culpritFile")).toString();
    if (!file.isEmpty()) {
        for (ContentItem* item : m_content->all()) {
            if (item->kind() == QLatin1String("mod") && item->resourceId().compare(file, Qt::CaseInsensitive) == 0)
                return item;
        }
    }
    const QString id = m_crash.value(QStringLiteral("suspectId")).toString();
    const QString wanted = flat(id);
    if (wanted.isEmpty())
        return nullptr;
    for (ContentItem* item : m_content->all()) {
        if (item->kind() == QLatin1String("mod") &&
            (flat(item->modId()) == wanted || flat(item->name()) == wanted || (wanted.size() >= 4 && flat(item->fileName()).contains(wanted))))
            return item;
    }
    QStringList ids;
    for (ContentItem* item : m_content->all()) {
        if (item->kind() == QLatin1String("mod") && !item->modId().isEmpty())
            ids.append(item->modId());
    }
    const QString owner = CrashLadder::bundledIn(id, ids);
    return owner.isEmpty() ? nullptr : modItem(owner);
}

void InstanceHealth::dismissCrash()
{
    if (m_item && m_item->library() && !m_crash.isEmpty())
        m_item->library()->store()->setValue(dismissKey(), m_crash.value(QStringLiteral("identity")).toString());
    m_crash.clear();
    emit crashChanged();
    rebuild();
}

void InstanceHealth::check()
{
    if (m_checking)
        return;
    m_checking = true;
    emit checkingChanged();
    readCrash();
    rebuild();
    QTimer::singleShot(450, this, [this] {
        m_checking = false;
        emit checkingChanged();
    });
}

void InstanceHealth::rebuild()
{
    QVariantList problems;
    const QVariantMap crashBefore = m_crash;

    // The suspect the analyzer named is looked up among the files, to say which version it is.
    if (!m_crash.isEmpty() && m_content) {
        // What the log said stays what the log said; the name shown for it changes as the files are read.
        if (!m_crash.contains(QStringLiteral("suspectId")))
            m_crash[QStringLiteral("suspectId")] = m_crash.value(QStringLiteral("suspect")).toString();
        const QString said = m_crash.value(QStringLiteral("suspectId")).toString();
        ContentItem* item = m_content->loading() ? nullptr : suspectItem();
        if (item) {
            m_crash[QStringLiteral("suspect")] = item->name();
            m_crash[QStringLiteral("suspectVersion")] = item->version();
            m_crash[QStringLiteral("suspectFileId")] = item->fileId();
            m_crash[QStringLiteral("fixLabel")] = item->enabled() ? tr("Turn off %1").arg(item->name()) : QString();
            // A part bundled inside a mod is named by the mod that carries it.
            const bool bundled = !said.isEmpty() && flat(item->modId()) != flat(said) && flat(item->name()) != flat(said) &&
                                 m_crash.value(QStringLiteral("culpritFile")).toString().isEmpty();
            m_crash[QStringLiteral("suspectNote")] = bundled ? tr("The log names %1, which is part of %2.").arg(said, item->name()) : QString();
            // An update the launcher made before the crash is the first thing to take back.
            if (item->lastUpdated() > 0 && item->lastUpdated() < m_crash.value(QStringLiteral("when")).toDouble())
                m_crash[QStringLiteral("culprit")] = item->name();
        } else if (!said.isEmpty() && !m_content->loading()) {
            m_crash[QStringLiteral("suspectFileId")] = QString();
            m_crash[QStringLiteral("fixLabel")] = QString();
            m_crash[QStringLiteral("suspectNote")] =
                tr("The log names %1, which is not a file in the mods folder. It is probably bundled inside another mod.").arg(said);
        }
    }
    if (m_crash != crashBefore)
        emit crashChanged();
    findWaysOut();

    // Without its component list the instance has no game version and cannot start; nothing below means much until it is fixed.
    if (auto* inst = m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr) {
        if (QString error; !inst->loadedPackProfile(&error)) {
            problems.append(QVariantMap{ { "problemId", "pack" },
                                         { "kind", "pack" },
                                         { "severity", "error" },
                                         { "title", tr("mmc-pack.json cannot be read") },
                                         { "detail", tr("It says which Minecraft version and loader this instance runs, so it cannot start until the file is "
                                                        "fixed or replaced. %1")
                                                         .arg(error) },
                                         { "fixLabel", tr("Open the folder") } });
        }
    }

    // A Java the person picked is theirs to change; the launcher only says what is wrong with it.
    if (const QString version = m_item ? CrashJava::buggyVersion(m_item->instance()) : QString(); !version.isEmpty()) {
        const QString state = CrashJava::instance()->view(25, m_item->instanceId()).value(QStringLiteral("state")).toString();
        const bool coming = state == QLatin1String("listing") || state == QLatin1String("downloading");
        problems.append(QVariantMap{ { "problemId", "javaBug" },
                                     { "kind", "javaBug" },
                                     { "severity", "warning" },
                                     { "title", tr("Java %1 can crash the game").arg(version) },
                                     { "detail", coming ? tr("The fixed Java is on its way.") : tr("It has a bug in how it clears memory. A newer Java 25 fixes it.") },
                                     { "fixLabel", coming ? QString() : tr("Get the fixed one") } });
    }

    if (!m_crash.isEmpty()) {
        // The row has three lines: with a note about the suspect, the headline and the note say more than the explanation.
        QString detail = m_crash.value(QStringLiteral("cause")).toString();
        const QString note = m_crash.value(QStringLiteral("suspectNote")).toString();
        if (!note.isEmpty())
            detail = m_crash.value(QStringLiteral("title"), detail).toString() + QLatin1Char(' ') + note;
        problems.append(QVariantMap{ { "problemId", "crash" },
                                     { "kind", "crash" },
                                     { "severity", "error" },
                                     { "title", tr("Crashed the last time you played") },
                                     { "detail", detail },
                                     { "fixLabel", m_crash.value(QStringLiteral("fixLabel")) } });
    }

    // With a crash to show, picking it up is the first of that row's ways out.
    if (m_crash.isEmpty() && m_hunt->paused()) {
        problems.append(QVariantMap{ { "problemId", "hunt" },
                                     { "kind", "hunt" },
                                     { "severity", "warning" },
                                     { "title", tr("The search for a broken mod is not finished") },
                                     { "detail", (ModHold::held(m_item->instance()->instanceRoot())
                                                      ? tr("It stopped before test %1. Some mods are still off; they are switched back on before you play.")
                                                      : tr("It stopped before test %1. Your mods are all back on."))
                                                     .arg(m_hunt->pausedTest()) },
                                     { "fixLabel", tr("Pick up the search") } });
    }

    if (m_content && !m_content->loading()) {
        // Two enabled copies of the same mod: the game refuses to start with both.
        QHash<QString, QList<ContentItem*>> byName;
        QList<ContentItem*> wrong;
        // What the look at the mods found switched off gets its row from there, so it is said and put right the same way
        // here and when Play is pressed.
        const auto toldBelow = [this](const ContentItem* item) {
            return std::any_of(m_stops.list.cbegin(), m_stops.list.cend(), [item](const ModTrouble& one) {
                return one.stop.kind == ::Runtime::ModStop::Kind::SwitchedOff && one.stop.byFiles.contains(item->fileName());
            });
        };
        for (ContentItem* item : m_content->all()) {
            if (item->kind() != QLatin1String("mod") || !item->enabled())
                continue;
            if (!item->name().isEmpty())
                byName[item->name().toLower()].append(item);
            // What the content list itself found wrong with one file: a mod it needs is off, or the file is empty.
            if (item->trouble() == QLatin1String("needsOff") && !toldBelow(item)) {
                problems.append(QVariantMap{ { "problemId", QStringLiteral("needs:") + item->fileId() },
                                             { "kind", "needs" },
                                             { "severity", "warning" },
                                             { "title", tr("%1 will not load").arg(item->name()) },
                                             { "detail", item->troubleText() },
                                             { "fixLabel", tr("Turn it on") } });
            } else if (item->trouble() == QLatin1String("empty")) {
                problems.append(QVariantMap{ { "problemId", QStringLiteral("empty:") + item->fileId() },
                                             { "kind", "empty" },
                                             { "severity", "error" },
                                             { "title", tr("%1 is an empty file").arg(item->fileName()) },
                                             { "detail", item->troubleText() },
                                             { "fixLabel", tr("Remove it") } });
            }
            if (!item->issue().isEmpty())
                wrong.append(item);
        }
        QStringList keys = byName.keys();
        keys.sort();
        for (const QString& key : std::as_const(keys)) {
            const QList<ContentItem*>& copies = byName.value(key);
            if (copies.size() < 2)
                continue;
            QStringList versions;
            for (ContentItem* copy : copies)
                versions.append(copy->version().isEmpty() ? copy->fileName() : copy->version());
            problems.append(QVariantMap{ { "problemId", QStringLiteral("duplicate:") + key },
                                         { "kind", "duplicate" },
                                         { "severity", "error" },
                                         { "title", tr("Two copies of %1").arg(copies.first()->name()) },
                                         { "detail", tr("%1 are all in the mods folder.").arg(versions.join(QLatin1String(", "))) },
                                         { "fixLabel", tr("Keep the newer one") } });
        }
        // What keeps the game from opening.
        for (const ModTrouble& one : std::as_const(m_stops.list)) {
            // One mod, one row.
            if (one.stop.kind == ::Runtime::ModStop::Kind::Refuses)
                wrong.removeIf([&one](const ContentItem* item) { return one.stop.byFiles.contains(item->fileName()); });
            problems.append(QVariantMap{ { "problemId", QStringLiteral("stops:") + one.key },
                                         { "kind", "stops" },
                                         { "severity", "warning" },
                                         { "title", one.title },
                                         { "detail", one.detail + QLatin1Char(' ') + tr("The game would stop before it opens.") },
                                         { "fixLabel", one.fixLabel } });
        }
        readMods();
        if (!wrong.isEmpty()) {
            QStringList names;
            for (ContentItem* item : std::as_const(wrong))
                names.append(item->name());
            problems.append(QVariantMap{
                { "problemId", "mismatch" },
                { "kind", "mismatch" },
                { "severity", "warning" },
                { "title", wrong.size() == 1 ? tr("%1 may not match this instance").arg(names.first()) : tr("%1 mods may not match this instance").arg(wrong.size()) },
                { "detail", wrong.size() == 1 ? wrong.first()->issue() : tr("Among them %1.").arg(names.mid(0, 3).join(QLatin1String(", "))) },
                { "fixLabel", QString() } });
        }
    }

    m_lastChecked = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    emit lastCheckedChanged();
    // The same list again would only make the page build its rows again.
    if (problems != m_problems) {
        m_problems = problems;
        emit problemsChanged();
    }
}

QStringList InstanceHealth::crashFixOrder(bool canUndoUpdate, bool canGoBack, bool canTurnOff)
{
    CrashLadder::Facts facts;
    facts.kind = QStringLiteral("mixin");
    facts.canUndoUpdate = canUndoUpdate;
    facts.canGoBack = canGoBack;
    facts.suspectIsFile = canTurnOff;
    facts.suspectEnabled = canTurnOff;
    return CrashLadder::order(facts);
}

QVariantMap InstanceHealth::javaIn(const QString& javaRoot, int major)
{
    if (major <= 0)
        return {};
    QVariantMap best;
    int bestMajor = 0;
    for (const QFileInfo& dir : QDir(javaRoot).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        QFile release(QDir(dir.absoluteFilePath()).filePath(QStringLiteral("release")));
        if (!release.open(QIODevice::ReadOnly))
            continue;
        const int found = CrashLadder::javaMajorOf(QString::fromUtf8(release.readAll()));
        const QString exe = QDir(dir.absoluteFilePath()).filePath(QStringLiteral("bin/javaw.exe"));
        const QString other = QDir(dir.absoluteFilePath()).filePath(QStringLiteral("bin/java"));
        const QString path = QFileInfo::exists(exe) ? exe : QFileInfo::exists(other) ? other : QString();
        // The same release is best; a newer one only where Java keeps its promises (17 and later run what 17 runs).
        const bool fits = found == major || (major >= 17 && found > major);
        if (path.isEmpty() || !fits)
            continue;
        if (bestMajor == 0 || (found == major && bestMajor != major) || (bestMajor != major && found < bestMajor)) {
            best = QVariantMap{ { "path", QDir::fromNativeSeparators(path) }, { "major", found }, { "folder", dir.fileName() } };
            bestMajor = found;
        }
    }
    return best;
}

QVariantMap InstanceHealth::javaChoice(int major) const
{
    QVariantMap here = javaIn(QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("java")), major);
    if (!here.isEmpty())
        return here;
    // The Java list the settings page scanned, when it has been: nothing is started here to ask.
    JavaInstallList* list = APPLICATION->javalist();
    if (list && list->isLoaded()) {
        for (int i = 0; i < list->count(); i++) {
            const auto java = std::dynamic_pointer_cast<JavaInstall>(list->at(i));
            if (java && !java->path.isEmpty() && java->id.major() == major)
                return QVariantMap{ { "path", java->path }, { "major", major }, { "folder", QFileInfo(java->path).dir().dirName() } };
        }
    }
    return {};
}

QString InstanceHealth::ownerName() const
{
    return m_sharing ? m_sharing->ownerName() : QString();
}

void InstanceHealth::findWaysOut()
{
    const QString noteBefore = m_crash.value(QStringLiteral("suspectNote")).toString();
    QVariantMap good;
    QVariantList diff;
    QVariantList actions;
    if (!m_crash.isEmpty() && m_content && !m_content->loading()) {
        const double when = m_crash.value(QStringLiteral("when")).toDouble();
        const QVariant set = m_content->lastGoodBefore(when);
        if (!set.isNull()) {
            diff = m_content->snapshotDiff(set);
            if (!diff.isEmpty())
                good = set.toMap();
        }
        // A member's files are the owner's to change; an update they got is not theirs to take back.
        const bool member = m_item && m_item->shareRole() == QLatin1String("member");
        const QString culpritName = m_crash.value(QStringLiteral("culprit")).toString();
        auto* culprit = culpritName.isEmpty() ? nullptr : qobject_cast<ContentItem*>(m_content->find(culpritName));
        ContentItem* suspect = suspectItem();
        const QString kind = m_crash.value(QStringLiteral("kind")).toString();
        int modsOn = 0;
        for (ContentItem* item : m_content->all())
            modsOn += item->kind() == QLatin1String("mod") && item->enabled() ? 1 : 0;

        CrashLadder::Facts facts;
        facts.kind = kind;
        facts.member = member;
        facts.modsOn = modsOn;
        facts.searchPaused = m_hunt->paused();
        facts.canUndoUpdate = culprit && !member && !culprit->previousVersion().isEmpty() && culprit->lastUpdated() > 0 && culprit->lastUpdated() < when;
        facts.canGoBack = !diff.isEmpty();
        facts.suspectIsFile = suspect != nullptr;
        facts.suspectEnabled = suspect && suspect->enabled();
        facts.suspectUpdateKnown = suspect && !suspect->updateVersion().isEmpty();
        // Asking costs nothing when the suspect comes from a site and nobody asked in the last day.
        const double now = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
        facts.suspectCanLook = suspect && !suspect->source().isEmpty() && !m_content->checking() &&
                               (m_content->checkedAt() <= 0 || now - m_content->checkedAt() > 24 * 3600 * 1000.0);

        // Dependencies: the first one the loader asked for decides.
        QVariantMap need;
        ContentItem* needed = nullptr;
        if (const QVariantList requirements = m_crash.value(QStringLiteral("requirements")).toList(); !requirements.isEmpty()) {
            need = requirements.first().toMap();
            needed = modItem(need.value(QStringLiteral("id")).toString());
        }
        facts.dependencyMissing = !need.isEmpty() && !needed;
        const QString minimum = need.value(QStringLiteral("minimum")).toString();
        const bool fits = needed && !needed->updateVersion().isEmpty() && (minimum.isEmpty() || !(Version(needed->updateVersion()) < Version(minimum)));
        facts.dependencyUpdateFits = fits;

        // Memory, from what the instance gets now.
        int memoryTo = 0;
        BaseInstance* inst = m_item ? m_item->instance() : nullptr;
        if (inst && (kind == QLatin1String("memory") || kind == QLatin1String("nativeMemory"))) {
            const int current = inst->settings()->get(QStringLiteral("MaxMemAlloc")).toInt();
            const int system = m_settings ? m_settings->systemMemoryMb() : 16384;
            const int recommended = InstanceSettings::recommendedFor(modsOn, system);
            memoryTo = kind == QLatin1String("memory") ? CrashLadder::raisedMemory(current, recommended, InstanceSettings::ceilingFor(system))
                                                        : CrashLadder::loweredMemory(current, recommended);
        }
        facts.memoryCanChange = memoryTo > 0;
        const int javaNeeded = javaWanted();
        const QVariantMap java = kind == QLatin1String("java") ? javaChoice(javaNeeded) : QVariantMap();
        facts.javaHere = !java.isEmpty();

        const QString suspectName = suspect ? suspect->name() : QString();
        const QString owner = ownerName();
        for (const QString& key : CrashLadder::order(facts)) {
            QVariantMap way{ { "key", key } };
            if (key == QLatin1String("resume")) {
                way.insert(QStringLiteral("label"), tr("Pick up the search at test %1").arg(m_hunt->pausedTest()));
                way.insert(QStringLiteral("icon"), QStringLiteral("search"));
                way.insert(QStringLiteral("detail"), ModHold::held(inst->instanceRoot())
                                                             ? tr("It stopped halfway. Some mods are still off; they are switched back on before you play.")
                                                             : tr("It stopped halfway. Your mods are all back on."));
            } else if (key == QLatin1String("memory")) {
                way.insert(QStringLiteral("label"), tr("Give it %1").arg(gigabytes(memoryTo)));
                way.insert(QStringLiteral("icon"), QStringLiteral("memory-stick"));
                way.insert(QStringLiteral("detail"), kind == QLatin1String("memory") ? tr("It has %1 now.").arg(gigabytes(inst->settings()->get(QStringLiteral("MaxMemAlloc")).toInt()))
                                                                                     : tr("Less for the game leaves Java some of its own."));
                way.insert(QStringLiteral("value"), memoryTo);
            } else if (key == QLatin1String("java")) {
                way.insert(QStringLiteral("label"), tr("Use Java %1").arg(java.value(QStringLiteral("major")).toInt()));
                way.insert(QStringLiteral("major"), java.value(QStringLiteral("major")).toInt());
                way.insert(QStringLiteral("icon"), QStringLiteral("coffee"));
                way.insert(QStringLiteral("detail"), tr("Already on this PC, in %1.").arg(java.value(QStringLiteral("folder")).toString()));
                way.insert(QStringLiteral("value"), java.value(QStringLiteral("path")));
            } else if (key == QLatin1String("getJava")) {
                way.insert(QStringLiteral("label"), javaNeeded > 0 ? tr("Get Java %1").arg(javaNeeded) : tr("Get a newer Java"));
                way.insert(QStringLiteral("icon"), QStringLiteral("download"));
                way.insert(QStringLiteral("detail"), javaNeeded > 0 ? tr("Downloads it into Portal's Java folder and sets this instance to use it.")
                                                                    : tr("Opens this instance's Java settings, where one can be downloaded."));
                way.insert(QStringLiteral("value"), javaNeeded);
            } else if (key == QLatin1String("getDependency")) {
                const QString name = need.value(QStringLiteral("name")).toString();
                way.insert(QStringLiteral("label"), tr("Get %1").arg(name));
                way.insert(QStringLiteral("icon"), QStringLiteral("download"));
                way.insert(QStringLiteral("detail"), tr("%1 needs it. Discover opens on it, for this instance.").arg(need.value(QStringLiteral("requesterName")).toString()));
                way.insert(QStringLiteral("value"), name.isEmpty() ? need.value(QStringLiteral("id")).toString() : name);
            } else if (key == QLatin1String("updateDependency")) {
                // A CurseForge file name says the mod, the game and the loader again; the row keeps what is new.
                way.insert(QStringLiteral("label"), tr("Update %1 to %2").arg(needed->name(), ::Updates::shownVersion(needed->updateVersion(), needed->name())));
                way.insert(QStringLiteral("icon"), QStringLiteral("arrow-up"));
                way.insert(QStringLiteral("detail"), minimum.isEmpty() ? QString() : tr("%1 needs %2 or later.").arg(need.value(QStringLiteral("requesterName")).toString(), minimum));
                way.insert(QStringLiteral("value"), needed->fileId());
            } else if (key == QLatin1String("undo")) {
                way.insert(QStringLiteral("label"), tr("Undo the %1 update").arg(culprit->name()));
                way.insert(QStringLiteral("icon"), QStringLiteral("undo-2"));
            } else if (key == QLatin1String("update")) {
                way.insert(QStringLiteral("label"), tr("Update %1 to %2").arg(suspectName, ::Updates::shownVersion(suspect->updateVersion(), suspectName)));
                way.insert(QStringLiteral("icon"), QStringLiteral("arrow-up"));
                way.insert(QStringLiteral("detail"), suspect->pinned() ? tr("It is held at %1; this takes the newer one anyway.").arg(suspect->version()) : QString());
                way.insert(QStringLiteral("value"), suspect->fileId());
            } else if (key == QLatin1String("look")) {
                way.insert(QStringLiteral("label"), tr("Look for a newer %1").arg(suspectName));
                way.insert(QStringLiteral("icon"), QStringLiteral("refresh-cw"));
                way.insert(QStringLiteral("detail"), tr("Asks Modrinth and CurseForge. It keeps the mod."));
            } else if (key == QLatin1String("goBack")) {
                way.insert(QStringLiteral("label"), tr("Go back to the last working set"));
                way.insert(QStringLiteral("icon"), QStringLiteral("history"));
            } else if (key == QLatin1String("fix")) {
                way.insert(QStringLiteral("label"), tr("Turn off %1").arg(suspectName));
                way.insert(QStringLiteral("icon"), QStringLiteral("power"));
                way.insert(QStringLiteral("detail"), m_crash.value(QStringLiteral("namedCause"), true).toBool()
                                                         ? tr("Its blocks and items are gone from worlds while it is off.")
                                                         : tr("The crash happened inside it, which is likely but not certain to be the cause. Its blocks and items "
                                                              "are gone from worlds while it is off."));
                way.insert(QStringLiteral("value"), suspect->fileId());
            } else if (key == QLatin1String("hunt")) {
                way.insert(QStringLiteral("label"), tr("Find the mod that breaks it"));
                way.insert(QStringLiteral("icon"), QStringLiteral("search"));
                way.insert(QStringLiteral("detail"), tr("Switches half the mods off while you test, about %1 times, and puts everything back after.")
                                                         .arg(static_cast<int>(std::ceil(std::log2(std::max(2, modsOn)))) + 1));
            } else if (key == QLatin1String("note")) {
                way.insert(QStringLiteral("label"), owner.isEmpty() ? tr("Copy a note for the owner") : tr("Copy a note for %1").arg(owner));
                way.insert(QStringLiteral("icon"), QStringLiteral("clipboard-copy"));
                way.insert(QStringLiteral("detail"), tr("What crashed and the pack version, to paste wherever you two talk. Portal cannot send it for you."));
            }
            actions.append(way);
        }
        // The dependency that is there but older than asked, with nothing newer known: said, so nobody hunts for it.
        if (!need.isEmpty() && needed && !fits) {
            const QString newest = needed->updateVersion().isEmpty() ? needed->version() : needed->updateVersion();
            m_crash[QStringLiteral("suspectNote")] = minimum.isEmpty()
                                                         ? QString()
                                                         : tr("The newest %1 Portal knows of is %2, and %3 needs %4 or later.")
                                                               .arg(needed->name(), newest, need.value(QStringLiteral("requesterName")).toString(), minimum);
        }
    }
    if (!m_crash.isEmpty() && m_crash.value(QStringLiteral("suspectNote")).toString() != noteBefore)
        emit crashChanged();
    if (good == m_lastGood && diff == m_lastGoodDiff && actions == m_crashActions)
        return;
    m_lastGood = good;
    m_lastGoodDiff = diff;
    m_crashActions = actions;
    emit wayOutChanged();
}

QVariantMap InstanceHealth::act(const QString& key)
{
    QVariantMap way;
    for (const QVariant& v : std::as_const(m_crashActions)) {
        if (v.toMap().value(QStringLiteral("key")).toString() == key)
            way = v.toMap();
    }
    BaseInstance* inst = m_item ? m_item->instance() : nullptr;
    if (way.isEmpty() || !inst)
        return {};
    if (key == QLatin1String("memory")) {
        SettingsObject* s = inst->settings();
        // The three numbers as they are, so undo puts back exactly this, the launcher's default included.
        const QString token = QStringLiteral("%1|memory|%2|%3|%4")
                                  .arg(inst->id())
                                  .arg(s->get(QStringLiteral("OverrideMemory")).toBool() ? 1 : 0)
                                  .arg(s->get(QStringLiteral("MaxMemAlloc")).toInt())
                                  .arg(s->get(QStringLiteral("MinMemAlloc")).toInt());
        const int to = way.value(QStringLiteral("value")).toInt();
        if (m_settings)
            m_settings->setMemoryMb(to);
        dismissCrash();
        return QVariantMap{ { "title", tr("The game now gets %1").arg(gigabytes(to)) }, { "detail", tr("Play to see whether that was it.") }, { "undo", true }, { "token", token } };
    }
    if (key == QLatin1String("java")) {
        SettingsObject* s = inst->settings();
        const QString token = QStringLiteral("%1|java|%2|%3|%4")
                                  .arg(inst->id())
                                  .arg(s->get(QStringLiteral("AutomaticJava")).toBool() ? 1 : 0)
                                  .arg(s->get(QStringLiteral("OverrideJavaLocation")).toBool() ? 1 : 0)
                                  .arg(s->get(QStringLiteral("JavaPath")).toString());
        if (m_settings)
            m_settings->setJavaPath(way.value(QStringLiteral("value")).toString());
        dismissCrash();
        return QVariantMap{ { "title", tr("Java %1 for this instance").arg(way.value(QStringLiteral("major")).toInt()) },
                            { "detail", tr("Play to see whether that was it.") },
                            { "undo", true },
                            { "token", token } };
    }
    if (key == QLatin1String("update") || key == QLatin1String("updateDependency")) {
        auto* item = m_content ? qobject_cast<ContentItem*>(m_content->byId(way.value(QStringLiteral("value")).toString())) : nullptr;
        if (!item)
            return {};
        const QString from = item->version();
        m_content->updateNow(item);
        dismissCrash();
        return QVariantMap{ { "title", tr("Updating %1 to %2").arg(item->name(), item->updateVersion()) },
                            { "detail", tr("If it still crashes, Undo puts %1 back.").arg(from) },
                            { "undo", true },
                            { "token", inst->id() + QStringLiteral("|rollback|") + item->name() } };
    }
    if (key == QLatin1String("look")) {
        if (m_content)
            m_content->check();
        return QVariantMap{ { "title", tr("Looking for newer versions") }, { "detail", tr("The crash row offers the update if there is one.") }, { "undo", false } };
    }
    if (key == QLatin1String("note")) {
        copyNote();
        return {};
    }
    return {};
}

void InstanceHealth::undoAct(const QString& token)
{
    // The message outlives the page it came from, so it says whose change it was.
    const QString id = token.section(QLatin1Char('|'), 0, 0);
    const QStringList parts = token.section(QLatin1Char('|'), 1).split(QLatin1Char('|'));
    BaseInstance* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst || parts.isEmpty())
        return;
    const bool shown = m_item && m_item->instance() == inst;
    SettingsObject* s = inst->settings();
    if (parts.first() == QLatin1String("memory") && parts.size() == 4) {
        s->set(QStringLiteral("OverrideMemory"), parts.at(1) == QLatin1String("1"));
        s->set(QStringLiteral("MaxMemAlloc"), parts.at(2).toInt());
        s->set(QStringLiteral("MinMemAlloc"), parts.at(3).toInt());
        if (m_settings && shown)
            m_settings->reread();
    } else if (parts.first() == QLatin1String("java") && parts.size() >= 4) {
        s->set(QStringLiteral("AutomaticJava"), parts.at(1) == QLatin1String("1"));
        s->set(QStringLiteral("OverrideJavaLocation"), parts.at(2) == QLatin1String("1"));
        s->set(QStringLiteral("JavaPath"), parts.mid(3).join(QLatin1Char('|')));
        if (m_settings && shown)
            m_settings->reread();
    } else if (parts.first() == QLatin1String("rollback") && parts.size() >= 2 && m_content) {
        if (!shown) {
            say(QStringLiteral("info"), tr("Open %1 to undo that").arg(inst->name()), tr("The change is in its history on the Content tab."));
            return;
        }
        m_content->rollback(m_content->find(parts.mid(1).join(QLatin1Char('|'))));
    }
}

void InstanceHealth::copyNote()
{
    if (!m_item || m_crash.isEmpty())
        return;
    // Plain sentences, to paste into whatever chat the two of them use.
    QStringList lines;
    const int version = m_sharing ? m_sharing->appliedVersion() : -1;
    lines.append(version >= 0 ? tr("%1 crashes for me on version %2 of the pack.").arg(m_item->name()).arg(version)
                              : tr("%1 crashes for me.").arg(m_item->name()));
    lines.append(m_crash.value(QStringLiteral("cause")).toString());
    const QVariant hunt = m_hunt->view();
    const QString found = hunt.toMap().value(QStringLiteral("culprit")).toString();
    if (!found.isEmpty())
        lines.append(tr("Portal found it runs without %1 %2.").arg(found, hunt.toMap().value(QStringLiteral("culpritVersion")).toString()));
    else if (!m_crash.value(QStringLiteral("suspect")).toString().isEmpty())
        lines.append(tr("The suspect is %1 %2.").arg(m_crash.value(QStringLiteral("suspect")).toString(), m_crash.value(QStringLiteral("suspectVersion")).toString()).trimmed());
    // Only a log of the run that crashed: not one from an earlier run, nor an old one picked from the list.
    LaunchTask* run = m_item->instance() ? m_item->instance()->getLaunchTask() : nullptr;
    QString link = LogUpload::linkOf(m_item->instanceId(), QString(), run).address;
    if (link.isEmpty())
        link = LogUpload::linkOf(m_item->instanceId(), QStringLiteral("logs/latest.log"), run).address;
    if (!link.isEmpty())
        lines.append(tr("The log: %1").arg(link));
    QGuiApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
    const QString owner = ownerName();
    say(QStringLiteral("success"), tr("The note is on your clipboard"),
        link.isEmpty() ? tr("Upload the log from the Logs tab first and the note carries its link.")
                       : (owner.isEmpty() ? tr("Paste it to the owner.") : tr("Paste it to %1.").arg(owner)));
}

bool InstanceHealth::startHunt()
{
    m_hunt->setCrash(m_crash);
    QString why;
    if (!m_hunt->start(&why)) {
        say(QStringLiteral("warning"), tr("The search did not start"), why);
        return false;
    }
    return true;
}

bool InstanceHealth::resumeHunt()
{
    QString why;
    if (!m_hunt->resume(&why)) {
        say(QStringLiteral("warning"), tr("The search did not pick up"), why);
        return false;
    }
    return true;
}

void InstanceHealth::playHunt()
{
    m_hunt->play();
}

void InstanceHealth::answerHunt(bool crashed)
{
    m_hunt->answer(crashed);
}

void InstanceHealth::takeBackHunt()
{
    m_hunt->takeBack();
}

QVariantMap InstanceHealth::finishHunt(const QString& offFile)
{
    const QVariantMap said = m_hunt->finish(offFile);
    if (!offFile.isEmpty() && said.value(QStringLiteral("undo")).toBool())
        dismissCrash();
    return said;
}

void InstanceHealth::stopHunt()
{
    m_hunt->stop();
}

void InstanceHealth::forgetHunt()
{
    m_hunt->forget();
}

void InstanceHealth::pauseHunt()
{
    m_hunt->pause();
}

#ifdef LAUNCHER_UI_DRIVER
QVariantMap InstanceHealth::lab(const QVariantMap& command)
{
    return m_hunt->lab(command);
}
#endif

void InstanceHealth::readMods()
{
    MinecraftInstance* instance = m_item ? m_item->instance() : nullptr;
    // While a search for a broken mod is on, mods are off on purpose.
    if (!instance || m_hunt->live() || ModHold::held(instance->instanceRoot())) {
        m_stops = {};
        return;
    }
    if (m_readingMods) {
        m_readModsAgain = true;
        return;
    }
    m_readingMods = true;
    (void)QtConcurrent::run([id = m_item->instanceId(), mods = instance->modsRoot(), game = instance->gameRoot(), facts = gameFactsOf(m_item), known = m_stops] {
        return std::make_pair(id, modTroubles(id, mods, game, facts, known));
    }).then(this, [this](const std::pair<QString, ModTroubles>& read) {
        m_readingMods = false;
        const bool again = std::exchange(m_readModsAgain, false);
        if (!m_item || m_item->instanceId() != read.first) {
            m_soon.start();
            return;
        }
        const bool same = read.second.mark == m_stops.mark && read.second.list.size() == m_stops.list.size();
        m_stops = read.second;
        // Only a new answer needs the rows again: they ask for it themselves.
        if (!same || again)
            m_soon.start();
    });
}

void InstanceHealth::mend(const QString& problemId)
{
    const QString key = problemId.mid(6);
    const auto trouble = std::find_if(m_stops.list.cbegin(), m_stops.list.cend(), [&key](const ModTrouble& one) { return one.key == key; });
    Task* task = trouble == m_stops.list.cend() || !m_item ? nullptr : mendMod(m_item->library(), m_item, key);
    if (!task)
        return;
    m_fixing = problemId;
    emit fixingChanged();
    const auto over = [this, problemId] {
        if (m_fixing != problemId)
            return;
        m_fixing.clear();
        emit fixingChanged();
        m_soon.start();
    };
    connect(task, &Task::succeeded, this, over);
    connect(task, &Task::aborted, this, over);
    connect(task, &Task::failed, this, [over, title = trouble->title](const QString& why) {
        say(QStringLiteral("warning"), title, why);
        over();
    });
    task->start();
}

void InstanceHealth::fix(const QString& problemId)
{
    if (problemId == QLatin1String("pack")) {
        if (m_item && App::current())
            App::current()->openLegacy(QStringLiteral("folder"), m_item->instanceId());
        return;
    }
    if (problemId == QLatin1String("javaBug")) {
        if (m_item)
            CrashJava::instance()->get(25, m_item, QString());
        m_soon.start();
        return;
    }
    if (!m_fixing.isEmpty() || !m_content)
        return;
    if (problemId == QLatin1String("crash")) {
        ContentItem* item = suspectItem();
        if (item && item->enabled()) {
            const QString name = item->name();
            m_content->setEnabled({ QVariant::fromValue(static_cast<QObject*>(item)) }, false);
            say(QStringLiteral("success"), tr("%1 is turned off").arg(name), tr("Turn it back on from the Content tab, or undo it from History."));
            dismissCrash();
        }
        return;
    }
    if (problemId.startsWith(QLatin1String("needs:")) || problemId.startsWith(QLatin1String("empty:"))) {
        QObject* item = m_content->byId(problemId.mid(6));
        if (!item)
            return;
        if (problemId.startsWith(QLatin1String("empty:"))) {
            m_content->remove({ QVariant::fromValue(item) });
        } else {
            QVariantList off;
            for (const QVariant& needed : m_content->related(item, QStringLiteral("needs"))) {
                if (!needed.toMap().value(QStringLiteral("enabled")).toBool())
                    off.append(QVariant::fromValue(m_content->byId(needed.toMap().value(QStringLiteral("fileId")).toString())));
            }
            m_content->setEnabled(off, true);
        }
        m_soon.start();
        return;
    }
    if (problemId.startsWith(QLatin1String("stops:"))) {
        mend(problemId);
        return;
    }
    if (!problemId.startsWith(QLatin1String("duplicate:")))
        return;
    const QString key = problemId.mid(10);
    QList<ContentItem*> copies;
    for (ContentItem* item : m_content->all()) {
        if (item->kind() == QLatin1String("mod") && item->enabled() && item->name().toLower() == key)
            copies.append(item);
    }
    if (copies.size() < 2)
        return;
    // The newest version stays; the others go to the recycle bin, and History can bring them back.
    ContentItem* keep = copies.first();
    for (ContentItem* copy : std::as_const(copies)) {
        if (Version(keep->version()) < Version(copy->version()))
            keep = copy;
    }
    QVariantList drop;
    for (ContentItem* copy : std::as_const(copies)) {
        if (copy != keep)
            drop.append(QVariant::fromValue(static_cast<QObject*>(copy)));
    }
    m_fixing = problemId;
    emit fixingChanged();
    m_content->remove(drop);
    m_fixing.clear();
    emit fixingChanged();
    m_soon.start();
}

}  // namespace Portal
