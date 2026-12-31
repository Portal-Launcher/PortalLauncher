// SPDX-License-Identifier: GPL-3.0-only
#include "SyncBackend.h"

#include <QDebug>
#include <QPointer>
#include <QtConcurrent>

#include <algorithm>

#include "InstanceItem.h"
#include "OptionsFollow.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "minecraft/sync/SyncDisplay.h"
#include "minecraft/sync/SyncRules.h"

namespace Portal {

namespace {

// The keys the pages use, in the order the engine lists its categories. A key is a plain
// word so that it can also be the name of the switch property.
struct Kind {
    Sync::Category category;
    const char* key;
    const char* icon;
    const char* words;
};

const Kind kKinds[] = {
    { Sync::Category::Controls, "controls", "gamepad-2", "keys keyboard mouse bindings hotkeys sprint sneak" },
    { Sync::Category::Video, "video", "monitor", "fov graphics render distance gui scale vsync fps brightness" },
    { Sync::Category::Audio, "audio", "volume-2", "sound volume music" },
    { Sync::Category::Accessibility, "accessibility", "accessibility", "subtitles narrator language effects" },
    { Sync::Category::Chat, "chat", "message-square", "chat messages multiplayer" },
    { Sync::Category::Skin, "skin", "shirt", "skin layers cape hand model parts" },
    { Sync::Category::ResourcePacks, "resourcePacks", "layers", "texture packs resource packs order" },
    { Sync::Category::ModSettings, "modSettings", "cpu", "optifine iris sodium shaders performance mod settings" },
    { Sync::Category::ServerList, "serverList", "server", "servers multiplayer ip address servers.dat" },
};
constexpr int kKindCount = int(sizeof(kKinds) / sizeof(kKinds[0]));

// A few of a long run of names, so that a note stays a note.
QStringList capped(QStringList names, int limit)
{
    names.removeDuplicates();
    if (names.size() <= limit)
        return names;
    const int more = int(names.size()) - limit;
    names = names.mid(0, limit);
    names.append(QObject::tr("%n more", "", more));
    return names;
}

}  // namespace

Sync::Category SettingsSyncBackend::categoryOfKey(const QString& key)
{
    for (const Kind& kind : kKinds) {
        if (key == QLatin1String(kind.key))
            return kind.category;
    }
    return Sync::categoryFromId(key);
}

QString SettingsSyncBackend::keyOfCategory(Sync::Category category)
{
    for (const Kind& kind : kKinds) {
        if (kind.category == category)
            return QString::fromLatin1(kind.key);
    }
    return QString();
}

SettingsSyncBackend::SettingsSyncBackend(Library* library, App* app, Sync::Service* service, QObject* parent)
    : QObject(parent), m_library(library), m_app(app), m_service(service)
{
    const QList<Sync::CategoryInfo> infos = Sync::categoryInfos();
    const Sync::Categories defaults = Sync::defaultCategories();
    for (const Kind& kind : kKinds) {
        const auto info = std::find_if(infos.cbegin(), infos.cend(), [&](const Sync::CategoryInfo& i) { return i.category == kind.category; });
        if (info == infos.cend())
            continue;
        QVariantMap map;
        map.insert(QStringLiteral("key"), QString::fromLatin1(kind.key));
        map.insert(QStringLiteral("id"), info->id);
        map.insert(QStringLiteral("icon"), QString::fromLatin1(kind.icon));
        map.insert(QStringLiteral("title"), info->name);
        map.insert(QStringLiteral("detail"), info->description);
        map.insert(QStringLiteral("words"), QString::fromLatin1(kind.words));
        map.insert(QStringLiteral("defaultOn"), defaults.testFlag(kind.category));
        m_categories.append(map);
    }

    m_checkTimer.setSingleShot(true);
    m_checkTimer.setInterval(250);
    connect(&m_checkTimer, &QTimer::timeout, this, &SettingsSyncBackend::check);
    connect(m_service, &Sync::Service::optionsChanged, this, [this] {
        emit optionsChanged();
        emit memberCountChanged();
        emit switchesChanged();
        emit sourceChanged();
        scheduleCheck();
    });
    connect(m_service, &Sync::Service::activity, this, [this] {
        refreshHistory();
        scheduleCheck();
    });
    // how many changes are ticked depends on the list and on what is unticked in it
    connect(this, &SettingsSyncBackend::pendingChanged, this, &SettingsSyncBackend::selectionChanged);
    connect(this, &SettingsSyncBackend::skippedChanged, this, &SettingsSyncBackend::selectionChanged);
    connect(&m_checkWatcher, &QFutureWatcher<Sync::Review>::finished, this, &SettingsSyncBackend::finishCheck);
    connect(&m_syncWatcher, &QFutureWatcher<Sync::SyncOutcome>::finished, this, &SettingsSyncBackend::finishSync);
    connect(&m_undoWatcher, &QFutureWatcher<Sync::UndoOutcome>::finished, this, &SettingsSyncBackend::finishUndo);
    if (m_library) {
        m_idsSeen = idsSignature();
        m_sourceSeen = source();
        connect(m_library, &Library::changed, this, [this] {
            if (QObject* now = source(); now != m_sourceSeen.data()) {
                m_sourceSeen = now;
                emit sourceChanged();
            }
            const QString now = idsSignature();
            if (now == m_idsSeen)
                return;
            m_idsSeen = now;
            emit memberCountChanged();
            scheduleCheck();
        });
    }

    refreshHistory();
    // what the page shows first should be true, so look once the library has had a moment to settle
    QTimer::singleShot(1200, this, [this] {
        if (enabled())
            check();
    });
}

SettingsSyncBackend::~SettingsSyncBackend()
{
    // a job still running would call back into an object that is gone
    m_checkWatcher.waitForFinished();
    m_syncWatcher.waitForFinished();
    m_undoWatcher.waitForFinished();
}

// ---- options ------------------------------------------------------------------

void SettingsSyncBackend::changeOptions(const std::function<void(Sync::Options&)>& edit)
{
    Sync::Options options = m_service->options();
    edit(options);
    m_service->setOptions(options);
}

bool SettingsSyncBackend::enabled() const
{
    return m_service->options().enabled;
}

void SettingsSyncBackend::setEnabled(bool on)
{
    if (on)
        changeOptions([](Sync::Options& o) { o.enabled = true; });
    else
        disable();
}

QStringList SettingsSyncBackend::categoryKeys() const
{
    QStringList keys;
    for (const Kind& kind : kKinds)
        keys.append(QString::fromLatin1(kind.key));
    return keys;
}

bool SettingsSyncBackend::switchOn(int index) const
{
    return index >= 0 && index < kKindCount && m_service->options().categories.testFlag(kKinds[index].category);
}

void SettingsSyncBackend::setSwitch(int index, bool on)
{
    if (index >= 0 && index < kKindCount)
        switchKind(kKinds[index].category, on);
}

void SettingsSyncBackend::switchKind(Sync::Category category, bool on)
{
    if (on)
        m_service->switchOn(category, factsFor(giverOf(category)));
    else
        changeOptions([&](Sync::Options& o) { o.categories.setFlag(category, false); });
}

// The instance a kind of setting starts from when it is switched on: the one everything comes from, or the one played last.
InstanceItem* SettingsSyncBackend::giverOf(Sync::Category category) const
{
    if (!m_library)
        return nullptr;
    const Sync::Options options = m_service->options();
    if (options.rule == QLatin1String("fixed") && !options.fixedSource.isEmpty())
        return m_library->itemFor(options.fixedSource);
    InstanceItem* best = nullptr;
    for (InstanceItem* item : m_library->instances()) {
        if (options.takesPart(item->instanceId()) && !options.optOuts.value(item->instanceId()).testFlag(category) && item->lastPlayed() > 0 &&
            (!best || item->lastPlayed() > best->lastPlayed()))
            best = item;
    }
    return best;
}

QVariantMap SettingsSyncBackend::category(const QString& key) const
{
    for (const QVariant& value : m_categories) {
        const QVariantMap map = value.toMap();
        if (map.value(QStringLiteral("key")).toString() == key)
            return map;
    }
    return QVariantMap();
}

bool SettingsSyncBackend::isOn(const QString& key) const
{
    const Sync::Category category = categoryOfKey(key);
    return category != Sync::Category::None && m_service->options().categories.testFlag(category);
}

void SettingsSyncBackend::setOn(const QString& key, bool on)
{
    const Sync::Category category = categoryOfKey(key);
    if (category != Sync::Category::None)
        switchKind(category, on);
}

QString SettingsSyncBackend::scope() const
{
    return m_service->options().scope;
}

QStringList SettingsSyncBackend::chosen() const
{
    return m_service->options().chosen;
}

void SettingsSyncBackend::setChosen(const QStringList& ids)
{
    changeOptions([&](Sync::Options& o) { o.chosen = ids; });
}

int SettingsSyncBackend::memberCount() const
{
    if (!m_library)
        return 0;
    // One that was deleted stays in the list for when that is undone, and is not counted.
    const Sync::Options options = m_service->options();
    int count = 0;
    for (InstanceItem* item : m_library->instances()) {
        if (options.takesPart(item->instanceId()))
            ++count;
    }
    return count;
}

bool SettingsSyncBackend::isMember(const QString& instanceId) const
{
    return m_service->options().takesPart(instanceId);
}

void SettingsSyncBackend::setMember(const QString& instanceId, bool on)
{
    changeOptions([&](Sync::Options& o) {
        o.chosen.removeAll(instanceId);
        if (on)
            o.chosen.append(instanceId);
    });
}

void SettingsSyncBackend::setScope(const QString& scope)
{
    changeOptions([&](Sync::Options& o) {
        // choosing instances starts with all of them ticked, as that is what "all" meant a moment ago
        if (scope == QLatin1String("chosen") && o.chosen.isEmpty() && m_library) {
            for (InstanceItem* item : m_library->instances())
                o.chosen.append(item->instanceId());
        }
        o.scope = scope;
    });
}

void SettingsSyncBackend::leaveOut(const QString& instanceId)
{
    QStringList everybody;
    if (m_library) {
        for (InstanceItem* item : m_library->instances())
            everybody.append(item->instanceId());
    }
    changeOptions([&](Sync::Options& o) { o.leaveOut(instanceId, everybody); });
}

bool SettingsSyncBackend::automatic() const
{
    return m_service->options().automatic;
}

void SettingsSyncBackend::setAutomatic(bool on)
{
    changeOptions([&](Sync::Options& o) { o.automatic = on; });
}

QString SettingsSyncBackend::rule() const
{
    return m_service->options().rule;
}

void SettingsSyncBackend::setRule(const QString& rule)
{
    changeOptions([&](Sync::Options& o) { o.rule = rule; });
}

QString SettingsSyncBackend::fixedSource() const
{
    return m_service->options().fixedSource;
}

void SettingsSyncBackend::setFixedSource(const QString& id)
{
    changeOptions([&](Sync::Options& o) { o.fixedSource = id; });
}

QString SettingsSyncBackend::firstSource() const
{
    return m_service->options().firstSource;
}

bool SettingsSyncBackend::fromOtherPc() const
{
    return m_service->options().firstSource == Sync::AccountSource;
}

// The instance the next copy comes from, under the current rule.
QObject* SettingsSyncBackend::source() const
{
    if (!m_library)
        return nullptr;
    const Sync::Options options = m_service->options();
    if (options.firstSource == Sync::AccountSource)
        return nullptr;
    if (!options.firstSource.isEmpty())
        return m_library->itemFor(options.firstSource);
    if (options.rule == QLatin1String("fixed") && !options.fixedSource.isEmpty())
        return m_library->itemFor(options.fixedSource);
    InstanceItem* best = nullptr;
    for (InstanceItem* item : m_library->instances()) {
        if (options.takesPart(item->instanceId()) && item->lastPlayed() > 0 && (!best || item->lastPlayed() > best->lastPlayed()))
            best = item;
    }
    return best;
}

QVariantMap SettingsSyncBackend::optOutsFor(const QString& instanceId) const
{
    QVariantMap out;
    const Sync::Categories sat = m_service->options().optOuts.value(instanceId);
    for (const Kind& kind : kKinds) {
        if (sat.testFlag(kind.category))
            out.insert(QString::fromLatin1(kind.key), true);
    }
    return out;
}

void SettingsSyncBackend::setOptOut(const QString& instanceId, const QString& key, bool out)
{
    const Sync::Category category = categoryOfKey(key);
    if (category == Sync::Category::None)
        return;
    changeOptions([&](Sync::Options& o) {
        Sync::Categories sat = o.optOuts.value(instanceId);
        sat.setFlag(category, out);
        if (sat.toInt() == 0)
            o.optOuts.remove(instanceId);
        else
            o.optOuts.insert(instanceId, sat);
    });
    emit optOutsChanged(instanceId);
}

// ---- turning on and off --------------------------------------------------------------

void SettingsSyncBackend::enable(const QString& sourceInstanceId)
{
    m_skipped.clear();
    m_ticked.clear();
    emit skippedChanged();
    changeOptions([&](Sync::Options& o) {
        o.enabled = true;
        o.firstSource = sourceInstanceId;
    });
    check();
}

bool SettingsSyncBackend::enableFromAccount()
{
    if (!OptionsFollow::get()->prepare())
        return false;
    if (!enabled())
        changeOptions([](Sync::Options& o) { o.rule = QStringLiteral("lastPlayed"); });
    enable(Sync::AccountSource);
    return true;
}

void SettingsSyncBackend::disable()
{
    changeOptions([](Sync::Options& o) { o.enabled = false; });
    m_pending.clear();
    m_pendingIds.clear();
    m_skipped.clear();
    m_ticked.clear();
    emit pendingChanged();
    emit skippedChanged();
}

// ---- looking ----------------------------------------------------------------------------

Sync::Facts SettingsSyncBackend::factsFor(InstanceItem* item) const
{
    Sync::Facts facts;
    BaseInstance* instance = item ? item->instance() : nullptr;
    if (!instance)
        return facts;
    facts.id = item->instanceId();
    facts.name = item->name();
    facts.gameDir = instance->gameRoot();
    // an instance whose version could not be read is passed without one rather than with a guess
    facts.minecraftVersion = item->versionKnown() ? item->mcVersion() : QString();
    facts.busy = instance->isRunning();
    return facts;
}

QList<Sync::Facts> SettingsSyncBackend::collectFacts() const
{
    QList<Sync::Facts> facts;
    if (!m_library)
        return facts;
    for (InstanceItem* item : m_library->instances()) {
        const Sync::Facts one = factsFor(item);
        if (!one.id.isEmpty())
            facts.append(one);
    }
    return facts;
}

QString SettingsSyncBackend::idsSignature() const
{
    QStringList ids;
    if (m_library) {
        for (InstanceItem* item : m_library->instances())
            ids.append(item->instanceId());
    }
    ids.sort();
    return ids.join(QLatin1Char('\n'));
}

void SettingsSyncBackend::scheduleCheck()
{
    if (enabled() && m_state != QLatin1String("syncing"))
        m_checkTimer.start();
}

void SettingsSyncBackend::setState(const QString& state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}

void SettingsSyncBackend::setProgress(double progress)
{
    if (qFuzzyCompare(m_progress + 1, progress + 1))
        return;
    m_progress = progress;
    emit progressChanged();
}

void SettingsSyncBackend::check()
{
    m_checkTimer.stop();
    if (!enabled() || m_state == QLatin1String("syncing"))
        return;
    if (m_state == QLatin1String("checking")) {
        m_recheck = true;
        return;
    }
    setState(QStringLiteral("checking"));
    const QList<Sync::Facts> facts = collectFacts();
    Sync::Service* service = m_service;
    m_checkWatcher.setFuture(QtConcurrent::run([service, facts] { return service->check(facts); }));
}

QVariantMap SettingsSyncBackend::groupMap(const Sync::ReviewGroup& group) const
{
    InstanceItem* item = m_library ? m_library->itemFor(group.instance.id) : nullptr;
    QVariantMap map;
    map.insert(QStringLiteral("instanceId"), group.instance.id);
    map.insert(QStringLiteral("name"), item ? item->name() : group.instance.name);
    map.insert(QStringLiteral("icon"), item ? QVariant::fromValue(item->icon()) : QVariant::fromValue(QUrl()));
    map.insert(QStringLiteral("mcVersion"), item ? item->mcVersion() : group.instance.minecraftVersion);
    map.insert(QStringLiteral("loader"), item ? item->loader() : QString());

    QVariantList changes;
    for (const Sync::Change& change : group.changes) {
        QVariantMap one;
        one.insert(QStringLiteral("changeId"), Sync::Service::changeId(group.instance.id, change));
        one.insert(QStringLiteral("category"), keyOfCategory(change.category));
        // the values as they stand in the file, for the log line written when the change is copied
        one.insert(QStringLiteral("file"), change.file);
        one.insert(QStringLiteral("rawFrom"), change.from);
        one.insert(QStringLiteral("rawTo"), change.to);
        if (change.key.isEmpty()) {
            // a whole file, the server list: the engine's own sentence says what is added
            const QString sentence = Sync::describe(change);
            const qsizetype colon = sentence.indexOf(QStringLiteral(": "));
            one.insert(QStringLiteral("key"), change.file);
            one.insert(QStringLiteral("label"), Sync::categoryInfo(change.category).name);
            one.insert(QStringLiteral("from"), tr("Current list"));
            one.insert(QStringLiteral("to"), colon >= 0 ? sentence.mid(colon + 2) : sentence);
        } else {
            one.insert(QStringLiteral("key"), change.key);
            // A key bind a mod added has no name of ours. Its own id reads better without the game's prefixes.
            QString label = Sync::friendlyKeyName(change.key);
            if (label == change.key && label.startsWith(QLatin1String("key_"))) {
                label = label.mid(4);
                if (label.startsWith(QLatin1String("key.")))
                    label = label.mid(4);
            }
            one.insert(QStringLiteral("label"), label);
            one.insert(QStringLiteral("from"), Sync::friendlyValue(change.key, change.from));
            one.insert(QStringLiteral("to"), Sync::friendlyValue(change.key, change.to));
        }
        changes.append(one);
    }
    map.insert(QStringLiteral("changes"), changes);

    // what the engine left alone: settings this instance does not have, and the other reasons in a sentence each
    QStringList unsupported;
    QStringList left;
    for (const Sync::Skip& skip : group.skipped) {
        if (skip.reason == Sync::SkipReason::KeyNotInTarget && !skip.key.isEmpty())
            unsupported.append(Sync::friendlyKeyName(skip.key));
        else
            left.append(Sync::describe(skip));
    }
    map.insert(QStringLiteral("unsupported"), capped(unsupported, 5));
    map.insert(QStringLiteral("left"), capped(left, 5));
    return map;
}

void SettingsSyncBackend::applyReview(const Sync::Review& review)
{
    QVariantList pending;
    QStringList ids;
    for (const Sync::ReviewGroup& group : review.groups) {
        pending.append(groupMap(group));
        for (const Sync::Change& change : group.changes)
            ids.append(Sync::Service::changeId(group.instance.id, change));
    }

    // what was declined before starts unticked, unless the person has just ticked it again
    const QSet<QString> present(ids.cbegin(), ids.cend());
    QVariantMap skipped;
    for (const QString& id : review.held) {
        if (present.contains(id) && !m_ticked.contains(id))
            skipped.insert(id, true);
    }
    for (auto it = m_skipped.constBegin(); it != m_skipped.constEnd(); ++it) {
        if (present.contains(it.key()) && it.value().toBool())
            skipped.insert(it.key(), true);
    }

    m_pending = pending;
    m_pendingIds = ids;
    m_problems = review.problems;
    for (const QString& problem : review.problems)
        qWarning().noquote() << "Settings sync:" << problem;
    emit pendingChanged();
    if (skipped != m_skipped) {
        m_skipped = skipped;
        emit skippedChanged();
    }
}

void SettingsSyncBackend::finishCheck()
{
    const Sync::Review review = m_checkWatcher.result();
    // an undo may have been asked for while this look was running; it is still at work
    if (m_state == QLatin1String("checking"))
        setState(QStringLiteral("idle"));
    if (!enabled())
        return;
    if (review.stopped) {
        // It made way for a game that is starting. What it saw is not all of it.
        m_recheck = false;
        scheduleCheck();
        return;
    }
    applyReview(review);
    if (m_recheck) {
        m_recheck = false;
        check();
        return;
    }
    if (m_state != QLatin1String("idle"))
        return;
    if (!review.first && !review.sourceFailed && !m_checkTimer.isActive()) {
        // A kind just switched on that differs nowhere, or only where somebody has said no before, needs no look.
        Sync::Categories done = review.seen;
        for (const Sync::ReviewGroup& group : review.groups) {
            for (const Sync::Change& change : group.changes) {
                if (!review.held.contains(Sync::Service::changeId(group.instance.id, change)))
                    done.setFlag(change.category, false);
            }
        }
        if (done.toInt() != 0)
            changeOptions([done](Sync::Options& o) { o.unseen = o.unseen & ~done; });
        refreshUnseen();
    }
    if (!review.first || !review.groups.isEmpty())
        return;
    if (!review.sourceFailed) {
        // Nothing differs, so there is nothing to look through: the first copy is only a matter of
        // making the starting instance's values the shared ones. An instance that could not be looked at
        // is not written to either: nobody has seen what would change in it.
        tellProblems(tr("Some instances could not be checked"), review.problems);
        startSync(true, review.unseen);
        return;
    }
    // The instance to start from cannot be used. Sync goes back to off, so another one can be picked.
    tellProblems(fromOtherPc() && !m_service->offerAlone() ? tr("Nothing was copied from your other PC") : tr("Sync was not turned on"), review.problems);
    changeOptions([this](Sync::Options& o) {
        // A PC where sync was on already goes on as it was.
        if (o.firstSource != Sync::AccountSource || m_service->offerAlone())
            o.enabled = false;
        o.firstSource.clear();
    });
    m_problems.clear();
    emit pendingChanged();
}

// Told after a look only: most kinds switched on differ nowhere, and are not worth a line that is gone again at once.
void SettingsSyncBackend::refreshUnseen()
{
    const Sync::Categories kinds = m_service->options().unseen;
    QStringList names;
    for (const QVariant& entry : std::as_const(m_categories)) {
        const QVariantMap map = entry.toMap();
        if (kinds.testFlag(categoryOfKey(map.value(QStringLiteral("key")).toString())))
            names.append(map.value(QStringLiteral("title")).toString());
    }
    if (names == m_unseen)
        return;
    m_unseen = names;
    emit unseenChanged();
}

int SettingsSyncBackend::selectedCount() const
{
    int n = 0;
    for (const QString& id : m_pendingIds) {
        if (!m_skipped.value(id).toBool())
            ++n;
    }
    return n;
}

void SettingsSyncBackend::setSkipped(const QStringList& changeIds, bool on)
{
    QVariantMap next = m_skipped;
    for (const QString& id : changeIds) {
        if (on) {
            next.insert(id, true);
            m_ticked.remove(id);
        } else {
            next.remove(id);
            m_ticked.insert(id);
        }
    }
    m_skipped = next;
    emit skippedChanged();
}

// ---- copying and undoing ----------------------------------------------------------

void SettingsSyncBackend::syncNow()
{
    if (m_state != QLatin1String("idle") || selectedCount() == 0)
        return;
    startSync(false);
}

void SettingsSyncBackend::startSync(bool quiet, const QStringList& leaveOut)
{
    if (m_state == QLatin1String("syncing"))
        return;
    m_quiet = quiet;
    m_fromOtherPc = fromOtherPc();
    m_quietPartly = !leaveOut.isEmpty();
    m_checkTimer.stop();
    setProgress(0);
    setState(QStringLiteral("syncing"));

    QList<Sync::Facts> facts = collectFacts();
    facts.removeIf([&leaveOut](const Sync::Facts& one) { return leaveOut.contains(one.id); });
    QSet<QString> skipped;
    for (auto it = m_skipped.constBegin(); it != m_skipped.constEnd(); ++it) {
        if (it.value().toBool())
            skipped.insert(it.key());
    }
    // What the person agreed to, as it was shown, so that a file can be checked against it afterwards.
    for (const QVariant& group : std::as_const(m_pending)) {
        const QVariantMap groupMap = group.toMap();
        for (const QVariant& value : groupMap.value(QStringLiteral("changes")).toList()) {
            const QVariantMap change = value.toMap();
            if (skipped.contains(change.value(QStringLiteral("changeId")).toString()))
                continue;
            qInfo().noquote() << "Settings sync review:" << groupMap.value(QStringLiteral("instanceId")).toString() << "|"
                              << change.value(QStringLiteral("file")).toString() << "|" << change.value(QStringLiteral("key")).toString() << "|"
                              << change.value(QStringLiteral("rawFrom")).toString() << "|" << change.value(QStringLiteral("rawTo")).toString();
        }
    }

    Sync::Service* service = m_service;
    QPointer<SettingsSyncBackend> self(this);
    m_syncWatcher.setFuture(QtConcurrent::run([service, facts, skipped, self] {
        return service->syncNow(facts, skipped, [self](double done) {
            if (self)
                QMetaObject::invokeMethod(self.data(), [self, done] { if (self) self->setProgress(done); }, Qt::QueuedConnection);
        });
    }));
}

void SettingsSyncBackend::finishSync()
{
    const Sync::SyncOutcome outcome = m_syncWatcher.result();
    setProgress(1);
    changeOptions([&outcome](Sync::Options& o) {
        if (outcome.firstDone)
            o.firstSource.clear();
        o.unseen = o.unseen & ~outcome.seen;
    });
    m_skipped.clear();
    m_ticked.clear();
    emit skippedChanged();
    refreshHistory();
    setState(QStringLiteral("idle"));

    if (!outcome.syncId.isEmpty() && !m_history.isEmpty() && !m_quiet)
        emit synced(outcome.changes, outcome.instances);
    if (m_quiet && outcome.firstDone && outcome.problems.isEmpty() && m_app)
        m_app->toast(QStringLiteral("success"), m_service->offerAlone() || !m_fromOtherPc ? tr("Sync is on") : tr("Both PCs have the same settings now"),
                     m_quietPartly ? tr("Nothing was copied.") : tr("Your instances already had the same settings, so nothing was copied."));
    m_quiet = false;
    if (!outcome.problems.isEmpty())
        tellProblems(tr("Some instances were left as they were"), outcome.problems);
    check();
}

void SettingsSyncBackend::undo(const QString& syncId)
{
    if (m_state == QLatin1String("syncing"))
        return;
    m_undoing = syncId;
    m_checkTimer.stop();
    setProgress(0);
    setState(QStringLiteral("syncing"));
    Sync::Service* service = m_service;
    m_undoWatcher.setFuture(QtConcurrent::run([service, syncId] { return service->undo(syncId); }));
}

void SettingsSyncBackend::finishUndo()
{
    const Sync::UndoOutcome outcome = m_undoWatcher.result();
    const QString syncId = m_undoing;
    m_undoing.clear();
    refreshHistory();
    setState(QStringLiteral("idle"));
    if (outcome.restored > 0)
        emit undone(syncId);
    if (!outcome.problems.isEmpty()) {
        tellProblems(outcome.conflict ? tr("Some files were left as they are") : tr("Not everything could be undone"), outcome.problems);
    }
    check();
}

void SettingsSyncBackend::tellProblems(const QString& title, const QStringList& problems, const QString& kind)
{
    for (const QString& problem : problems)
        qWarning().noquote() << "Settings sync:" << problem;
    if (!m_app || problems.isEmpty())
        return;
    QStringList shown = problems.mid(0, 2);
    if (problems.size() > 2)
        shown.append(tr("%n more", "", int(problems.size()) - 2));
    m_app->toast(kind, title, shown.join(QStringLiteral("\n")));
}

// ---- the history ----------------------------------------------------------------------

void SettingsSyncBackend::refreshHistory()
{
    QVariantList list;
    for (const Sync::Batch& batch : m_service->batches()) {
        QVariantMap map;
        map.insert(QStringLiteral("syncId"), batch.syncId);
        map.insert(QStringLiteral("at"), static_cast<double>(batch.at.toMSecsSinceEpoch()));
        map.insert(QStringLiteral("source"), batch.source.isEmpty() ? tr("an earlier session") : batch.source);
        map.insert(QStringLiteral("changes"), batch.changes);
        map.insert(QStringLiteral("instances"), batch.instances);
        map.insert(QStringLiteral("automatic"), batch.automatic);
        map.insert(QStringLiteral("first"), batch.first);
        map.insert(QStringLiteral("undone"), batch.undone);
        map.insert(QStringLiteral("canUndo"), batch.canUndo);
        list.append(map);
    }
    m_history = list;
    emit historyChanged();
}

double SettingsSyncBackend::lastSyncAt() const
{
    for (const QVariant& value : m_history) {
        const QVariantMap map = value.toMap();
        if (!map.value(QStringLiteral("undone")).toBool())
            return map.value(QStringLiteral("at")).toDouble();
    }
    return 0;
}

QString SettingsSyncBackend::lastSyncSource() const
{
    for (const QVariant& value : m_history) {
        const QVariantMap map = value.toMap();
        if (!map.value(QStringLiteral("undone")).toBool())
            return map.value(QStringLiteral("source")).toString();
    }
    return QString();
}

int SettingsSyncBackend::lastSyncChanges() const
{
    for (const QVariant& value : m_history) {
        const QVariantMap map = value.toMap();
        if (!map.value(QStringLiteral("undone")).toBool())
            return map.value(QStringLiteral("changes")).toInt();
    }
    return 0;
}

int SettingsSyncBackend::lastSyncInstances() const
{
    for (const QVariant& value : m_history) {
        const QVariantMap map = value.toMap();
        if (!map.value(QStringLiteral("undone")).toBool())
            return map.value(QStringLiteral("instances")).toInt();
    }
    return 0;
}

}  // namespace Portal
