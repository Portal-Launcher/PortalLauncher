// SPDX-License-Identifier: GPL-3.0-only
#include "StatsBackend.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QSet>
#include <QTimeZone>
#include <QUrl>
#include <QtConcurrentRun>

#include <algorithm>
#include <climits>

#include "Application.h"
#include "InstanceGoodSets.h"
#include "InstanceItem.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "evenings/EveningKeeper.h"
#include "home/HomeRecorder.h"
#include "minecraft/Library.h"
#include "minecraft/LaunchProfile.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "minecraft/runtime/LaunchStore.h"
#include "portalaccount/StatsAgent.h"
#include "settings/SettingsObject.h"
#include "stats/HiddenStats.h"
#include "stats/PlayHistory.h"

namespace Portal {

namespace {

// Past this many places, the ones of the instances looked at longest ago are let go (read again when wanted).
constexpr int kPlacesKept = 1500;
// An instance read this recently is not read again when it is wanted.
constexpr qint64 kFreshMs = 15 * 1000;
// The lists a breakdown gives, and the most a whole list gives.
constexpr int kListed = 12;
constexpr int kWholeList = 5000;
constexpr int kAdvancementsListed = 400;

double num(qint64 value)
{
    return static_cast<double>(value);
}

QVariantMap mapOf(const QHash<QString, double>& counts)
{
    QVariantMap out;
    for (auto it = counts.constBegin(); it != counts.constEnd(); ++it)
        out.insert(it.key(), it.value());
    return out;
}

QVariantList ranked(const QHash<QString, qint64>& by)
{
    QList<QPair<qint64, QString>> order;
    for (auto it = by.constBegin(); it != by.constEnd(); ++it) {
        if (it.value() > 0)
            order.append({ it.value(), it.key() });
    }
    std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    QVariantList out;
    for (const auto& [seconds, key] : order)
        out.append(QVariantMap{ { "key", key }, { "seconds", num(seconds) } });
    return out;
}

// Each bucket as the charts draw it: its total, the part of each leader and the rest, and what was played longest.
QVariantList bucketsOf(const QList<PlayHistory::Bucket>& buckets, const QStringList& leaders)
{
    QVariantList out;
    for (const PlayHistory::Bucket& bucket : buckets) {
        QVariantList parts;
        qint64 rest = bucket.seconds;
        for (const QString& id : leaders) {
            const qint64 seconds = bucket.by.value(id);
            parts.append(num(seconds));
            rest -= seconds;
        }
        parts.append(num(std::max<qint64>(0, rest)));
        QList<QPair<qint64, QString>> order;
        for (auto it = bucket.by.constBegin(); it != bucket.by.constEnd(); ++it) {
            if (it.value() > 0)
                order.append({ it.value(), it.key() });
        }
        std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        QVariantList played;
        for (qsizetype i = 0; i < order.size() && i < 5; ++i)
            played.append(QVariantMap{ { "instanceId", order.at(i).second }, { "seconds", num(order.at(i).first) } });
        out.append(QVariantMap{ { "start", num(bucket.start) }, { "seconds", num(bucket.seconds) }, { "parts", parts }, { "played", played }, { "more", std::max<qsizetype>(0, order.size() - 5) } });
    }
    return out;
}

QVariantList countsOf(const QList<GameStats::Count>& counts, int atMost, const GameStats::Names* names, const QString& kind)
{
    QVariantList out;
    for (qsizetype i = 0; i < counts.size() && i < atMost; ++i) {
        const GameStats::Count& count = counts.at(i);
        out.append(QVariantMap{ { "id", count.id }, { "name", GameStats::nameOf(names, count.id, kind) }, { "space", GameStats::spaceOf(count.id) }, { "n", count.n } });
    }
    return out;
}

double distanceOf(const QHash<QString, double>& custom)
{
    double total = 0;
    for (const GameStats::Count& way : GameStats::distances(custom))
        total += way.n;
    return total;
}

int earned(const QList<GameStats::Advancement>& list, qint64 since = 0)
{
    int n = 0;
    for (const GameStats::Advancement& one : list) {
        if (!GameStats::rootAdvancement(one.id) && one.at >= since)
            n++;
    }
    return n;
}

}  // namespace

StatsBackend::StatsBackend(Library* library, QObject* parent, const QString& player) : QObject(parent), m_library(library), m_player(player)
{
    // One place at a time, so the disk is never asked for two instances at once and the open one goes first.
    m_pool.setMaxThreadCount(1);
    m_soon.setSingleShot(true);
    m_soon.setInterval(400);
    connect(&m_soon, &QTimer::timeout, this, &StatsBackend::bump);

    // A game that ended may have changed its worlds and the history: everything is looked at again when wanted,
    // which costs the sizes and times of the files when nothing changed.
    connect(recorder(), &Home::SessionRecorder::recorded, this, [this] {
        for (auto it = m_read.cbegin(); it != m_read.cend(); ++it)
            m_stale.insert(it.key());
        bump();
    });
    if (m_library) {
        connect(m_library, &Library::changed, this, &StatsBackend::bumpSoon);
        connect(m_library, &Library::loadedChanged, this, &StatsBackend::bumpSoon);
    }
    // Who played is noted beside the history, a moment later.
    if (!m_player.isEmpty())
        connect(Evenings::EveningKeeper::get(), &Evenings::EveningKeeper::changed, this, &StatsBackend::bumpSoon);
    connect(HiddenStats::get(), &HiddenStats::changed, this, &StatsBackend::bump);
    m_midnight.setSingleShot(true);
    connect(&m_midnight, &QTimer::timeout, this, [this] {
        bump();
        armMidnight();
    });
    armMidnight();
}

StatsBackend::~StatsBackend()
{
    m_pool.clear();
    m_pool.waitForDone();
}

StatsBackend* StatsBackend::of(Window* window)
{
    if (!window || !window->library())
        return nullptr;
    if (auto* there = window->findChild<StatsBackend*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new StatsBackend(window->library(), window);
}

QObject* StatsBackend::forPlayer(const QString& player)
{
    const QString id = QString(player).remove(QLatin1Char('-')).toLower();
    if (id.isEmpty() || id == m_player)
        return this;
    for (StatsBackend* one : findChildren<StatsBackend*>(QString(), Qt::FindDirectChildrenOnly)) {
        if (one->m_player == id)
            return one;
    }
    return new StatsBackend(m_library, this, id);
}

Home::SessionRecorder* StatsBackend::recorder() const
{
    // The same one Home's week reads: there is one for the whole run.
    return Home::SessionRecorder::ensure();
}

bool StatsBackend::historySetAside() const
{
    const Home::SessionLog& log = recorder()->log();
    return log.blocked() || !log.setAsidePath().isEmpty();
}

void StatsBackend::armMidnight()
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime next = now.date().addDays(1).startOfDay();
    m_midnight.start(static_cast<int>(std::clamp<qint64>(now.msecsTo(next) + 2000, 1000, 26LL * 3600 * 1000)));
}

void StatsBackend::bump()
{
    m_soon.stop();
    m_revision++;
    m_playMemo.clear();
    m_breakdownMemo.clear();
    emit revisionChanged();
}

void StatsBackend::bumpSoon()
{
    if (!m_soon.isActive())
        m_soon.start();
}

QStringList StatsBackend::ownPlayers() const
{
    if (!m_player.isEmpty())
        return { GameStats::dashedUuid(m_player) };
    // Every Minecraft account of this launcher is the player: a world played on two of them counts both.
    QStringList out;
    AccountList* accounts = APPLICATION->accounts();
    for (int i = 0; accounts && i < accounts->count(); ++i) {
        const MinecraftAccountPtr account = accounts->at(i);
        if (!account || !account->hasProfile())
            continue;
        const QString uuid = GameStats::dashedUuid(account->profileId());
        if (!uuid.isEmpty() && !out.contains(uuid))
            out.append(uuid);
    }
    return out;
}

// ---- what is left out

bool StatsBackend::hidden(const QString& instanceId) const
{
    return HiddenStats::get()->has(instanceId);
}

void StatsBackend::hide(const QString& instanceId, bool hidden)
{
    HiddenStats::get()->set(instanceId, hidden);
    // Its worlds were not read while it was hidden.
    if (!hidden && m_everything)
        want(instanceId);
}

int StatsBackend::hiddenCount() const
{
    int n = 0;
    const QSet<QString> ids = HiddenStats::get()->ids();
    for (const QString& id : ids)
        n += m_library && m_library->itemFor(id) ? 1 : 0;
    return n;
}

// ---- the play history

QList<Home::Session> StatsBackend::sessions() const
{
    QList<Home::Session> all = recorder()->log().sessions();
    if (m_player.isEmpty())
        return all;
    const QHash<QString, QString> who = Evenings::EveningKeeper::get()->players();
    all.removeIf([this, &who](const Home::Session& one) { return who.value(one.instanceId + QLatin1Char('@') + QString::number(one.start)) != m_player; });
    return all;
}

QVariantMap StatsBackend::play(const QString& instanceId) const
{
    const auto memo = m_playMemo.constFind(instanceId);
    if (memo != m_playMemo.constEnd())
        return memo.value();

    const Library* library = m_library;
    const QLocale locale;
    QList<Home::Session> counted = sessions();
    if (const QSet<QString> hidden = instanceId.isEmpty() ? HiddenStats::get()->ids() : QSet<QString>(); !hidden.isEmpty())
        counted.removeIf([&hidden](const Home::Session& one) { return hidden.contains(one.instanceId); });
    const PlayHistory::Report r = PlayHistory::report(counted, QDateTime::currentMSecsSinceEpoch(), QTimeZone::systemTimeZone(),
                                                      instanceId, locale.firstDayOfWeek());

    // Imported instance counters are not evidence of a Portal session.
    bool recording = true;
    // The counters add everybody up, so for one player there is only the history.
    if (library && !m_player.isEmpty()) {
        const QVariant setting = APPLICATION->settings()->get("RecordGameTime");
        recording = !setting.isValid() || setting.toBool();
    } else if (library) {
        if (instanceId.isEmpty()) {
            const QVariant setting = APPLICATION->settings()->get("RecordGameTime");
            recording = !setting.isValid() || setting.toBool();
        } else if (const InstanceItem* item = library->itemFor(instanceId)) {
            if (item->instance()) {
                const QVariant setting = item->instance()->settings()->get("RecordGameTime");
                recording = !setting.isValid() || setting.toBool();
            }
        }
    }

    const bool all = instanceId.isEmpty();
    const QStringList dayLeaders = all ? PlayHistory::leaders(r.days, 4) : QStringList();
    const QStringList weekLeaders = all ? PlayHistory::leaders(r.weeks, 4) : QStringList();
    const QStringList monthLeaders = all ? PlayHistory::leaders(r.months, 4) : QStringList();

    QVariantList calendar;
    calendar.reserve(r.calendar.size());
    for (qint64 seconds : r.calendar)
        calendar.append(num(seconds));
    QVariantList hours;
    hours.reserve(r.hours.size());
    for (qint64 seconds : r.hours)
        hours.append(num(seconds));

    QVariantList crashList;
    for (const PlayHistory::Report::Crash& crash : r.crashList)
        crashList.append(QVariantMap{ { "at", num(crash.at) }, { "fixed", crash.recovered } });

    QVariantList instances;
    for (const QVariant& value : ranked(r.byInstance)) {
        QVariantMap one = value.toMap();
        const QString id = one.value("key").toString();
        one.insert("instanceId", id);
        one.insert("sessions", r.sessionsBy.value(id));
        one.insert("last", num(r.lastBy.value(id)));
        instances.append(one);
    }

    QVariantMap out{
        { "instanceId", instanceId },
        { "total", num(r.seconds) },
        { "before", 0 },
        { "seconds", num(r.seconds) },
        { "recording", recording },
        { "sessions", r.sessions },
        { "longest", num(r.longest) },
        { "longestAt", num(r.longestAt) },
        { "first", num(r.first) },
        { "lastStart", num(r.lastStart) },
        { "lastSeconds", num(r.lastSeconds) },
        { "today", r.days.isEmpty() ? 0.0 : num(r.days.last().seconds) },
        { "days", bucketsOf(r.days, dayLeaders) },
        { "daysBefore", num(r.daysBefore) },
        { "weeks", bucketsOf(r.weeks, weekLeaders) },
        { "weeksBefore", num(r.weeksBefore) },
        { "months", bucketsOf(r.months, monthLeaders) },
        { "leaders", QVariantMap{ { "days", dayLeaders }, { "weeks", weekLeaders }, { "months", monthLeaders } } },
        { "calendarStart", num(r.calendarStart) },
        { "calendar", calendar },
        { "hours", hours },
        { "firstDay", static_cast<int>(locale.firstDayOfWeek()) },
        { "daysPlayed", r.daysPlayed },
        { "streak", r.streak },
        { "bestStreak", r.bestStreak },
        { "bestStreakEnd", num(r.bestStreakEnd) },
        { "crashes", r.crashes },
        { "recovered", r.recovered },
        { "crashList", crashList },
        { "closed", r.closed },
        { "killed", r.killed },
        { "instances", instances },
        { "versions", ranked(r.byVersion) },
        { "loaders", ranked(r.byLoader) },
        { "versionUnrecorded", num(r.versionUnrecorded) },
    };
    m_playMemo.insert(instanceId, out);
    return out;
}

QVariantList StatsBackend::recentDays(const QString& instanceId, int days) const
{
    days = std::clamp(days, 1, 120);
    if (m_recentRevision != m_revision || m_recentDays != days) {
        m_recent = PlayHistory::recentDays(sessions(), QDateTime::currentMSecsSinceEpoch(), QTimeZone::systemTimeZone(), days);
        m_recentRevision = m_revision;
        m_recentDays = days;
    }
    QVariantList out;
    const auto there = m_recent.constFind(instanceId);
    if (there == m_recent.constEnd())
        return out;
    out.reserve(there->size());
    for (qint64 seconds : there.value())
        out.append(num(seconds));
    return out;
}

// ---- worlds and servers

void StatsBackend::want(const QString& instanceId)
{
    if (!m_library || !m_library->itemFor(instanceId))
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto there = m_read.find(instanceId);
    if (there != m_read.end()) {
        there->usedAt = now;
        if (!m_stale.contains(instanceId) && now - there->readAt < kFreshMs)
            return;
    }
    if (m_busy && m_current == instanceId)
        return;
    // The one somebody is looking at goes first.
    m_queue.removeAll(instanceId);
    m_queue.prepend(instanceId);
    emit readingChanged();
    pump();
}

void StatsBackend::wantEverything()
{
    if (!m_library)
        return;
    m_everything = true;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QSet<QString> hidden = HiddenStats::get()->ids();
    for (const InstanceItem* item : m_library->instances()) {
        const QString id = item->instanceId();
        if (hidden.contains(id))
            continue;
        if (m_queue.contains(id) || (m_busy && m_current == id))
            continue;
        const auto there = m_read.constFind(id);
        if (there != m_read.constEnd() && !m_stale.contains(id) && now - there->readAt < kFreshMs)
            continue;
        m_queue.append(id);
    }
    emit readingChanged();
    pump();
}

void StatsBackend::pump()
{
    if (m_busy || !m_library)
        return;
    while (!m_queue.isEmpty()) {
        const QString id = m_queue.takeFirst();
        const InstanceItem* item = m_library->itemFor(id);
        MinecraftInstance* instance = item ? item->instance() : nullptr;
        if (!instance)
            continue;
        m_busy = true;
        m_current = id;
        QHash<QString, GameStats::Place> cached;
        const Read before = m_read.value(id);
        // One that could not be read is tried again: a virus scanner may have held its file for a moment.
        for (const GameStats::Place& place : before.places) {
            if (place.state == QLatin1String("ok") || place.state == QLatin1String("none"))
                cached.insert(place.key, place);
        }
        const QString gameRoot = instance->gameRoot();
        const QString instanceRoot = instance->instanceRoot();
        const QStringList players = ownPlayers();
        const QString launchDir = RuntimeLaunch::dataDir(QStringLiteral("launches"));
        // The Minecraft jar the instance plays, for the game's own names; found here, read on the worker.
        QString clientJar;
        if (const auto profile = instance->getPackProfile()->getProfile()) {
            if (const LibraryPtr main = profile->getMainJar()) {
                QStringList jars, native, native32, native64;
                main->getApplicableFiles(instance->runtimeContext(), jars, native, native32, native64, instance->getLocalLibraryPath());
                if (!jars.isEmpty())
                    clientJar = QFileInfo(jars.first()).absoluteFilePath();
            }
        }
        QPointer<StatsBackend> self(this);
        (void)QtConcurrent::run(&m_pool, [self, id, gameRoot, instanceRoot, players, cached, launchDir, clientJar] {
            Read read = readNow(id, gameRoot, instanceRoot, players, cached, launchDir);
            read.names = GameStats::gameNames(clientJar);
            QMetaObject::invokeMethod(
                qApp,
                [self, read] {
                    if (self)
                        self->finished(read);
                },
                Qt::QueuedConnection);
        });
        emit readingChanged();
        return;
    }
    emit readingChanged();
}

StatsBackend::Read StatsBackend::readNow(const QString& instanceId, const QString& gameRoot, const QString& instanceRoot,
                                         const QStringList& players, const QHash<QString, GameStats::Place>& cached, const QString& launchDir)
{
    Read read;
    read.instanceId = instanceId;
    read.places = GameStats::readGame(gameRoot, players, cached);

    // The launches Portal Runtime timed, oldest first.
    QList<qint64> took;
    for (const ::Runtime::LaunchRecord& record : ::Runtime::LaunchStore(launchDir).recent(instanceId)) {
        if (!record.complete || record.totalMillis <= 0)
            continue;
        read.launches.append(QVariantMap{ { "at", num(record.when.toMSecsSinceEpoch()) }, { "seconds", record.totalMillis / 1000.0 } });
        took.append(record.totalMillis);
    }
    if (!took.isEmpty()) {
        std::sort(took.begin(), took.end());
        const qsizetype mid = took.size() / 2;
        read.usualLaunch = (took.size() % 2 == 1 ? took.at(mid) : (took.at(mid - 1) + took.at(mid)) / 2) / 1000.0;
    }

    // What changed between the sets of mods that last closed the game cleanly, and the mods' own names.
    const QList<GoodSets::Set> sets = GoodSets::list(instanceRoot);
    for (qsizetype i = sets.size() - 1; i > 0; --i) {
        const GoodSets::Set& older = sets.at(i);
        const GoodSets::Set& newer = sets.at(i - 1);
        QHash<QString, QString> before;
        for (const GoodSets::Mod& mod : older.mods)
            before.insert(mod.key, mod.version);
        QSet<QString> seen;
        int added = 0;
        int removed = 0;
        int updated = 0;
        for (const GoodSets::Mod& mod : newer.mods) {
            seen.insert(mod.key);
            const auto was = before.constFind(mod.key);
            if (was == before.constEnd())
                added++;
            else if (was.value() != mod.version)
                updated++;
        }
        for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
            if (!seen.contains(it.key()))
                removed++;
        }
        if (added + removed + updated > 0)
            read.changes.prepend(QVariantMap{ { "at", newer.when }, { "added", added }, { "removed", removed }, { "updated", updated } });
    }
    if (!sets.isEmpty()) {
        for (const GoodSets::Mod& mod : sets.first().mods) {
            if (!mod.key.isEmpty() && !mod.name.isEmpty())
                read.modNames.insert(mod.key.toLower(), mod.name);
        }
    }
    return read;
}

void StatsBackend::finished(const Read& read)
{
    m_busy = false;
    m_current.clear();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Read kept = read;
    kept.readAt = now;
    kept.usedAt = std::max(now, m_read.value(read.instanceId).usedAt);
    m_read.insert(read.instanceId, kept);
    m_stale.remove(read.instanceId);
    trim();
    if (m_queue.isEmpty())
        bump();
    else
        bumpSoon();
    pump();
}

void StatsBackend::trim()
{
    qsizetype places = 0;
    for (auto it = m_read.cbegin(); it != m_read.cend(); ++it)
        places += it->places.size();
    while (places > kPlacesKept && m_read.size() > 1) {
        auto oldest = m_read.end();
        for (auto it = m_read.begin(); it != m_read.end(); ++it) {
            if (oldest == m_read.end() || it->usedAt < oldest->usedAt)
                oldest = it;
        }
        places -= oldest->places.size();
        m_read.erase(oldest);
    }
}

namespace {

// One world or server as the views show it.
QVariantMap placeMap(const Portal::GameStats::Place* place, qint64 weekAgo)
{
    return QVariantMap{
        { "key", place->key },
        { "kind", place->kind },
        { "folder", place->folder },
        { "name", place->name },
        { "icon", place->icon.isEmpty() ? QString() : QUrl::fromLocalFile(place->icon).toString() },
        { "mode", place->mode },
        { "hardcore", place->hardcore },
        { "lastPlayed", num(place->lastPlayed) },
        { "state", place->state },
        { "mined", place->totals.value("mined") },
        { "placed", place->totals.value("placed") },
        { "crafted", place->totals.value("crafted") },
        { "deaths", place->custom.value("minecraft:deaths") },
        { "killed", place->custom.value("minecraft:mob_kills") },
        { "distance", distanceOf(place->custom) },
        { "advancements", earned(place->advancements) },
        { "recent", earned(place->advancements, weekAgo) },
    };
}

}  // namespace

QVariantMap StatsBackend::game(const QString& instanceId) const
{
    const bool queued = m_queue.contains(instanceId) || (m_busy && m_current == instanceId);
    const auto there = m_read.constFind(instanceId);
    if (there == m_read.constEnd())
        return { { "state", queued ? QStringLiteral("reading") : QStringLiteral("unread") }, { "places", QVariantList() }, { "unreadable", 0 } };

    const qint64 weekAgo = QDateTime::currentMSecsSinceEpoch() - 7LL * 86400000;
    QList<const GameStats::Place*> order;
    for (const GameStats::Place& place : there->places)
        order.append(&place);
    std::stable_sort(order.begin(), order.end(), [](const GameStats::Place* a, const GameStats::Place* b) { return a->lastPlayed > b->lastPlayed; });
    QVariantList places;
    int unreadable = 0;
    int counted = 0;
    for (const GameStats::Place* place : std::as_const(order)) {
        if (place->state == QLatin1String("unreadable") || place->state == QLatin1String("tooBig"))
            unreadable++;
        if (place->state == QLatin1String("ok"))
            counted++;
        places.append(placeMap(place, weekAgo));
    }
    return { { "state", QStringLiteral("ready") }, { "refreshing", queued }, { "places", places }, { "unreadable", unreadable }, { "counted", counted },
             { "readAt", num(there->readAt) } };
}

QVariantList StatsBackend::places() const
{
    const qint64 weekAgo = QDateTime::currentMSecsSinceEpoch() - 7LL * 86400000;
    const QSet<QString> hidden = HiddenStats::get()->ids();
    QList<QPair<QString, const GameStats::Place*>> order;
    for (auto it = m_read.cbegin(); it != m_read.cend(); ++it) {
        // An instance that is gone from the library is not anybody's numbers any more.
        if (!m_library || !m_library->itemFor(it.key()) || hidden.contains(it.key()))
            continue;
        for (const GameStats::Place& place : it->places)
            order.append({ it.key(), &place });
    }
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.second->lastPlayed > b.second->lastPlayed; });
    QVariantList out;
    out.reserve(order.size());
    for (const auto& entry : std::as_const(order)) {
        QVariantMap one = placeMap(entry.second, weekAgo);
        one.insert("instanceId", entry.first);
        out.append(one);
    }
    return out;
}

QList<const GameStats::Place*> StatsBackend::scope(const QString& instanceId, const QString& placeKey) const
{
    const QSet<QString> hidden = instanceId.isEmpty() ? HiddenStats::get()->ids() : QSet<QString>();
    QList<const GameStats::Place*> out;
    for (auto it = m_read.cbegin(); it != m_read.cend(); ++it) {
        if (!instanceId.isEmpty() && it.key() != instanceId)
            continue;
        // An instance that is gone from the library is not anybody's numbers any more.
        if (instanceId.isEmpty() && (!m_library || !m_library->itemFor(it.key()) || hidden.contains(it.key())))
            continue;
        for (const GameStats::Place& place : it->places) {
            if (placeKey.isEmpty() || place.key == placeKey)
                out.append(&place);
        }
    }
    return out;
}

QVariantMap StatsBackend::breakdown(const QString& instanceId, const QString& placeKey) const
{
    const QString memoKey = instanceId + QLatin1Char('\n') + placeKey;
    const auto memo = m_breakdownMemo.constFind(memoKey);
    if (memo != m_breakdownMemo.constEnd())
        return memo.value();

    const QList<const GameStats::Place*> places = scope(instanceId, placeKey);
    const GameStats::Place all = GameStats::sum(places, kListed);

    QVariantMap top;
    const std::shared_ptr<const GameStats::Names> names = namesFor(instanceId);
    for (const QString& kind : GameStats::kinds())
        top.insert(kind, countsOf(all.top.value(kind), kListed, names.get(), kind));

    QVariantList ways;
    double distance = 0;
    for (const GameStats::Count& way : GameStats::distances(all.custom)) {
        ways.append(QVariantMap{ { "way", way.id }, { "cm", way.n } });
        distance += way.n;
    }

    QVariantList advancements;
    QVariantMap groups;
    int advancementCount = 0;
    // Each world keeps its own: the same advancement earned in two worlds is counted once here.
    QSet<QString> distinct;
    qint64 firstAt = 0;
    for (const GameStats::Advancement& one : all.advancements) {
        if (GameStats::rootAdvancement(one.id))
            continue;
        advancementCount++;
        const QString group = GameStats::advancementGroup(one.id);
        if (!distinct.contains(one.id)) {
            distinct.insert(one.id);
            groups.insert(group, groups.value(group).toInt() + 1);
        }
        if (firstAt == 0 || one.at < firstAt)
            firstAt = one.at;
        if (advancements.size() < kAdvancementsListed)
            advancements.append(QVariantMap{ { "id", one.id }, { "name", GameStats::nameOf(names.get(), one.id, QStringLiteral("advancement")) },
                                                 { "about", names ? GameStats::nameIn(*names, one.id, QStringLiteral("advancementAbout")) : QString() }, { "group", group }, { "at", num(one.at) } });
    }

    int worlds = 0;
    int servers = 0;
    int hardcore = 0;
    QVariantMap modes;
    for (const GameStats::Place* place : places) {
        if (place->state != QLatin1String("ok"))
            continue;
        if (place->kind == QLatin1String("world"))
            worlds++;
        else
            servers++;
        if (place->hardcore)
            hardcore++;
        if (!place->mode.isEmpty())
            modes.insert(place->mode, modes.value(place->mode).toInt() + 1);
    }

    QVariantMap out{
        { "state", places.isEmpty() ? QStringLiteral("none") : all.state },
        { "worlds", worlds },
        { "servers", servers },
        { "hardcore", hardcore },
        { "modes", modes },
        { "entries", all.entries },
        { "totals", mapOf(all.totals) },
        { "custom", mapOf(all.custom) },
        { "distance", distance },
        { "ways", ways },
        { "top", top },
        { "advancements", advancements },
        { "advancementCount", advancementCount },
        { "advancementDistinct", static_cast<int>(distinct.size()) },
        { "advancementGroups", groups },
        { "firstAdvancement", num(firstAt) },
        { "lastPlayed", num(all.lastPlayed) },
    };
    m_breakdownMemo.insert(memoKey, out);
    return out;
}

void StatsBackend::wantList(const QString& instanceId, const QString& placeKey, const QString& kind)
{
    const int serial = ++m_listSerial;
    m_list = { { "instanceId", instanceId }, { "place", placeKey }, { "kind", kind }, { "state", QStringLiteral("loading") }, { "items", QVariantList() } };
    emit listChanged();

    // Where each place of the scope is on disk: its game folder, and the world's folder or the server's key.
    struct Source {
        QString gameRoot;
        QString key;
        QString folder;
        bool world = true;
    };
    QList<Source> sources;
    for (const GameStats::Place* place : scope(instanceId, placeKey)) {
        if (place->state != QLatin1String("ok"))
            continue;
        QString owner;
        for (auto it = m_read.cbegin(); it != m_read.cend() && owner.isEmpty(); ++it) {
            for (const GameStats::Place& mine : it->places) {
                if (&mine == place) {
                    owner = it.key();
                    break;
                }
            }
        }
        const InstanceItem* item = m_library ? m_library->itemFor(owner) : nullptr;
        if (!item || !item->instance())
            continue;
        sources.append({ item->instance()->gameRoot(), place->key, place->folder, place->kind == QLatin1String("world") });
    }
    const QStringList players = ownPlayers();
    const std::shared_ptr<const GameStats::Names> names = namesFor(instanceId);
    QPointer<StatsBackend> self(this);
    (void)QtConcurrent::run(&m_pool, [self, serial, sources, players, kind, instanceId, placeKey, names] {
        QHash<QString, double> counts;
        QHash<QString, QList<GameStats::Place>> servers;
        for (const Source& source : sources) {
            GameStats::Place place;
            if (source.world) {
                place = GameStats::readWorld(QDir(source.gameRoot).filePath(QStringLiteral("saves/") + source.folder), players, nullptr, INT_MAX);
            } else {
                if (!servers.contains(source.gameRoot))
                    servers.insert(source.gameRoot, GameStats::readServers(source.gameRoot, players, {}, INT_MAX));
                for (const GameStats::Place& one : servers.value(source.gameRoot)) {
                    if (one.key == source.key)
                        place = one;
                }
            }
            for (const GameStats::Count& count : place.top.value(kind))
                counts[count.id] += count.n;
        }
        QList<GameStats::Count> order;
        order.reserve(counts.size());
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it)
            order.append({ it.key(), it.value() });
        std::sort(order.begin(), order.end(), [](const GameStats::Count& a, const GameStats::Count& b) { return a.n != b.n ? a.n > b.n : a.id < b.id; });
        const QVariantList items = countsOf(order, kWholeList, names.get(), kind);
        const int total = static_cast<int>(order.size());
        QMetaObject::invokeMethod(
            qApp,
            [self, serial, items, total, kind, instanceId, placeKey] {
                if (!self || serial != self->m_listSerial)
                    return;
                self->m_list = { { "instanceId", instanceId }, { "place", placeKey }, { "kind", kind }, { "state", QStringLiteral("ready") },
                                 { "items", items }, { "total", total } };
                emit self->listChanged();
            },
            Qt::QueuedConnection);
    });
}

QVariantMap StatsBackend::life(const QString& instanceId) const
{
    const auto there = m_read.constFind(instanceId);
    if (there == m_read.constEnd())
        return {};
    return { { "launches", there->launches }, { "usualLaunch", there->usualLaunch }, { "changes", there->changes },
             { "modNames", there->modNames } };
}

QVariantList StatsBackend::earnedIn(const QString& instanceId, qint64 from, qint64 to) const
{
    const auto there = m_read.constFind(instanceId);
    if (there == m_read.constEnd())
        return {};
    QList<GameStats::Advancement> earned;
    for (const GameStats::Place& place : there->places) {
        for (const GameStats::Advancement& one : place.advancements) {
            if (one.at >= from && one.at < to && !GameStats::rootAdvancement(one.id))
                earned.append(one);
        }
    }
    std::stable_sort(earned.begin(), earned.end(), [](const GameStats::Advancement& a, const GameStats::Advancement& b) { return a.at < b.at; });
    const auto names = namesFor(instanceId);
    QVariantList out;
    QSet<QString> seen;
    for (const GameStats::Advancement& one : std::as_const(earned)) {
        if (seen.contains(one.id))
            continue;
        seen.insert(one.id);
        out.append(QVariantMap{ { "id", one.id }, { "name", GameStats::nameOf(names.get(), one.id, QStringLiteral("advancement")) }, { "at", num(one.at) } });
    }
    return out;
}

QString StatsBackend::nameOf(const QString& id) const
{
    return GameStats::nameOf(namesFor(QString()).get(), id, QString());
}

std::shared_ptr<const GameStats::Names> StatsBackend::namesFor(const QString& instanceId) const
{
    // One instance's own jar; for all of them, the first read that found any (the names change little between versions).
    const auto there = m_read.constFind(instanceId);
    if (there != m_read.constEnd() && there->names && !there->names->isEmpty())
        return there->names;
    for (auto it = m_read.cbegin(); it != m_read.cend(); ++it) {
        if (it->names && !it->names->isEmpty())
            return it->names;
    }
    return {};
}

bool StatsBackend::countsServers(const QString& loader, const QString& minecraft) const
{
    PortalAccount::Game game;
    game.loader = loader;
    game.minecraft = minecraft;
    return PortalAccount::StatsAgent::played(game);
}

bool StatsBackend::serversOff(const QString& instanceId) const
{
    const InstanceItem* item = m_library ? m_library->itemFor(instanceId) : nullptr;
    return item && item->instance() && item->instance()->settings()->get(PortalAccount::StatsAgent::kOffSetting).toBool();
}

QVariantMap StatsBackend::probe() const
{
    QVariantList read;
    for (auto it = m_read.cbegin(); it != m_read.cend(); ++it)
        read.append(QVariantMap{ { "instanceId", it.key() }, { "places", it->places.size() } });
    return { { "sessions", recorder()->log().sessions().size() }, { "setAside", historySetAside() }, { "read", read }, { "waiting", waiting() },
             { "reading", m_busy }, { "players", ownPlayers() }, { "revision", m_revision } };
}

}  // namespace Portal
