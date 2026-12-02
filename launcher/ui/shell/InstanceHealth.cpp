// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceHealth.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QtConcurrentRun>

#include <algorithm>

#include "BaseInstance.h"
#include "FileSystem.h"
#include "InstanceContent.h"
#include "InstanceItem.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellNotice.h"
#include "ShellStore.h"
#include "Version.h"
#include "logs/CrashAnalyzer.h"
#include "minecraft/MinecraftInstance.h"

namespace Portal {

namespace {

QString tailOf(const QString& path, qint64 bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    if (file.size() > bytes)
        file.seek(file.size() - bytes);
    return QString::fromUtf8(file.readAll());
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

struct Raw {
    bool found = false;
    QString identity;
    double when = 0;
    QString log;
    QString report;
};

// Runs on a worker thread.
Raw readLastRun(const QString& gameRoot, double launchedAt)
{
    Raw raw;
    if (launchedAt <= 0)
        return raw;
    // A little before the launch time: the launcher stamps it when the game starts.
    const double since = launchedAt - 60000;

    const QDir reports(QDir(gameRoot).filePath(QStringLiteral("crash-reports")));
    const QFileInfoList list = reports.entryInfoList({ QStringLiteral("crash-*.txt") }, QDir::Files, QDir::Time);
    QFileInfo report;
    if (!list.isEmpty() && static_cast<double>(list.first().lastModified().toMSecsSinceEpoch()) >= since)
        report = list.first();

    const QFileInfo log(QDir(gameRoot).filePath(QStringLiteral("logs/latest.log")));
    const bool logIsFromTheRun = log.exists() && static_cast<double>(log.lastModified().toMSecsSinceEpoch()) >= since;

    if (report.exists()) {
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

}  // namespace

InstanceHealth::InstanceHealth(QObject* parent) : QObject(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(120);
    connect(&m_soon, &QTimer::timeout, this, &InstanceHealth::rebuild);
}

QObject* InstanceHealth::instance() const
{
    return m_item;
}

QObject* InstanceHealth::content() const
{
    return m_content;
}

void InstanceHealth::setContent(QObject* content)
{
    auto* c = qobject_cast<InstanceContent*>(content);
    if (c == m_content)
        return;
    if (m_content)
        disconnect(m_content, nullptr, this, nullptr);
    m_content = c;
    if (m_content) {
        connect(m_content, &InstanceContent::changed, &m_soon, qOverload<>(&QTimer::start));
        connect(m_content, &InstanceContent::loadingChanged, &m_soon, qOverload<>(&QTimer::start));
        // Names are read from the files a little after the list appears, and a switch can end a duplicate.
        connect(m_content, &InstanceContent::settled, &m_soon, qOverload<>(&QTimer::start));
        connect(m_content, &InstanceContent::enabledCountChanged, &m_soon, qOverload<>(&QTimer::start));
        // A set saved at a clean exit, or a pin, changes what going back would do.
        connect(m_content, &InstanceContent::snapshotsChanged, &m_soon, qOverload<>(&QTimer::start));
        connect(m_content, &InstanceContent::historyChanged, &m_soon, qOverload<>(&QTimer::start));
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
    m_item = item;
    m_problems.clear();
    m_crash.clear();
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
        QString cause = f.title.trimmed();
        if (!cause.endsWith(QLatin1Char('.')))
            cause += QLatin1Char('.');
        out.insert(QStringLiteral("cause"), cause + QLatin1Char(' ') + f.explanation.trimmed());
        out.insert(QStringLiteral("trigger"), f.suggestion.trimmed());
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
        out.insert(QStringLiteral("trigger"), tr("The crash report in the logs folder has the details."));
        out.insert(QStringLiteral("suspect"), QString());
    }
    return out;
}

void InstanceHealth::readCrash()
{
    if (!m_item || !m_item->instance())
        return;
    const int generation = ++m_generation;
    const QString root = m_item->instance()->gameRoot();
    const double launched = m_item->lastPlayed();
    QPointer<InstanceHealth> self(this);
    (void)QtConcurrent::run([self, root, launched, generation] {
        const Raw raw = readLastRun(root, launched);
        // The mod ids and file names to look for a suspect among come from the page's rows later; the
        // analyzer's own ids are enough to keep here.
        const QVariantMap said = raw.found || !raw.log.isEmpty() ? explain(raw.log, raw.report, {}) : QVariantMap();
        QMetaObject::invokeMethod(
            qApp,
            [self, raw, said, generation] {
                if (!self || generation != self->m_generation)
                    return;
                QVariantMap crash;
                // A run with no report and nothing the analyzer recognises was not a crash.
                if (!said.isEmpty()) {
                    crash = said;
                    crash.insert(QStringLiteral("when"), raw.when);
                    crash.insert(QStringLiteral("afterSeconds"), -1);
                    crash.insert(QStringLiteral("suspectVersion"), QString());
                    crash.insert(QStringLiteral("fixLabel"), QString());
                    crash.insert(QStringLiteral("culprit"), QString());
                    crash.insert(QStringLiteral("identity"), raw.identity + QLatin1Char('|') + QString::number(static_cast<qint64>(raw.when)));
                    // Dismissed once, stays dismissed until the next crash.
                    if (self->m_item && self->m_item->library() &&
                        self->m_item->library()->store()->value(self->dismissKey()).toString() == crash.value(QStringLiteral("identity")).toString())
                        crash.clear();
                }
                if (crash != self->m_crash) {
                    self->m_crash = crash;
                    emit self->crashChanged();
                    self->rebuild();
                }
            },
            Qt::QueuedConnection);
    });
}

// The mod the last crash points at, found by the id the log gave, among the files now there.
ContentItem* InstanceHealth::suspectItem() const
{
    const QString wanted = flat(m_crash.value(QStringLiteral("suspectId")).toString());
    if (wanted.isEmpty() || !m_content)
        return nullptr;
    for (ContentItem* item : m_content->all()) {
        if (item->kind() == QLatin1String("mod") &&
            (flat(item->modId()) == wanted || flat(item->name()) == wanted || (wanted.size() >= 4 && flat(item->fileName()).contains(wanted))))
            return item;
    }
    return nullptr;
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
        if (ContentItem* item = suspectItem()) {
            m_crash[QStringLiteral("suspect")] = item->name();
            m_crash[QStringLiteral("suspectVersion")] = item->version();
            // Turning the suspect off is the one fix the launcher can make for a crash, and History can undo it.
            m_crash[QStringLiteral("fixLabel")] = item->enabled() ? tr("Turn off %1").arg(item->name()) : QString();
            // An update the launcher made before the crash is the first thing to take back.
            if (item->lastUpdated() > 0 && item->lastUpdated() < m_crash.value(QStringLiteral("when")).toDouble())
                m_crash[QStringLiteral("culprit")] = item->name();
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

    if (!m_crash.isEmpty()) {
        problems.append(QVariantMap{ { "problemId", "crash" },
                                     { "kind", "crash" },
                                     { "severity", "error" },
                                     { "title", tr("Crashed the last time you played") },
                                     { "detail", m_crash.value(QStringLiteral("cause")) },
                                     { "fixLabel", m_crash.value(QStringLiteral("fixLabel")) } });
    }

    if (m_content && !m_content->loading()) {
        // Two enabled copies of the same mod: the game refuses to start with both.
        QHash<QString, QList<ContentItem*>> byName;
        QList<ContentItem*> wrong;
        for (ContentItem* item : m_content->all()) {
            if (item->kind() != QLatin1String("mod") || !item->enabled())
                continue;
            if (!item->name().isEmpty())
                byName[item->name().toLower()].append(item);
            // What the content list itself found wrong with one file: a mod it needs is off, or the file is empty.
            if (item->trouble() == QLatin1String("needsOff")) {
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
    QStringList order;
    // Taking back the one update the crash began after changes the least.
    if (canUndoUpdate)
        order.append(QStringLiteral("undo"));
    // Then the whole set that last worked, which keeps every mod.
    if (canGoBack)
        order.append(QStringLiteral("goBack"));
    // Playing without the suspect comes last: a world may miss what it added.
    if (canTurnOff)
        order.append(QStringLiteral("fix"));
    return order;
}

void InstanceHealth::findWaysOut()
{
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
        const bool canUndo = culprit && !member && !culprit->previousVersion().isEmpty() && culprit->lastUpdated() > 0 && culprit->lastUpdated() < when;
        const QString fixLabel = m_crash.value(QStringLiteral("fixLabel")).toString();
        for (const QString& key : crashFixOrder(canUndo, !diff.isEmpty(), !fixLabel.isEmpty())) {
            if (key == QLatin1String("undo"))
                actions.append(QVariantMap{ { "key", key }, { "label", tr("Undo the %1 update").arg(culprit->name()) }, { "icon", "undo-2" } });
            else if (key == QLatin1String("goBack"))
                actions.append(QVariantMap{ { "key", key }, { "label", tr("Go back to the last working set") }, { "icon", "history" } });
            else
                actions.append(QVariantMap{ { "key", key }, { "label", fixLabel }, { "icon", "wrench" } });
        }
    }
    if (good == m_lastGood && diff == m_lastGoodDiff && actions == m_crashActions)
        return;
    m_lastGood = good;
    m_lastGoodDiff = diff;
    m_crashActions = actions;
    emit wayOutChanged();
}

void InstanceHealth::fix(const QString& problemId)
{
    if (problemId == QLatin1String("pack")) {
        if (m_item && App::current())
            App::current()->openLegacy(QStringLiteral("folder"), m_item->instanceId());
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
