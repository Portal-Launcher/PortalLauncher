// SPDX-License-Identifier: GPL-3.0-only
#include "EveningsBackend.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QMap>
#include <QSet>
#include <QTimeZone>
#include <QtConcurrentRun>

#include <algorithm>

#include "Application.h"
#include "ContentImageProvider.h"
#include "FriendsBackend.h"
#include "FriendsPlayers.h"
#include "InstanceItem.h"
#include "PackCrew.h"
#include "SharedWorlds.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "StatsBackend.h"
#include "evenings/EveningKeeper.h"
#include "lifetime/LifeKeeper.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "portalaccount/Service.h"
#include "portalsocial/PlayerLog.h"

namespace Portal {

using Evenings::EveningKeeper;
using Evenings::Place;
using Evenings::Sitting;

namespace {

constexpr qint64 kDayMs = 24 * 3600'000ll;
// A longer time is told by instance.
constexpr qint64 kBySitting = 8 * kDayMs;
// A folder of pictures read this recently is not read again.
constexpr qint64 kFreshMs = 20 * 1000;
// The game writes a picture a moment after the key, and Portal the end of a session a moment after the game.
constexpr qint64 kSlackMs = 60 * 1000;
constexpr int kPicturesShown = 6;
constexpr int kPicturesListed = 2000;
constexpr int kAdvancementsListed = 30;
// With more people than this on a server, they were passing by.
constexpr int kCrowd = 8;
// After an evening: long enough to be one, and often enough to know somebody.
constexpr qint64 kWorthTelling = 10 * 60;
constexpr int kKnownBy = 3;
// An offer somebody turned down comes back after this many days, or not before the next evening for a world to send.
constexpr int kAskAgainDays = 60;

double num(qint64 value)
{
    return static_cast<double>(value);
}

QString plain(const QString& id)
{
    return QString(id).remove(QLatin1Char('-')).toLower();
}

const PortalAccount::People* friends()
{
    return PortalAccount::Service::available() ? &PortalAccount::Service::get()->people() : nullptr;
}

bool isFriend(const QString& id)
{
    const auto* people = friends();
    return people && people->find(id);
}

bool among(const QList<PortalAccount::Request>& list, const QString& id)
{
    return std::any_of(list.cbegin(), list.cend(), [&id](const PortalAccount::Request& one) { return one.id == id; });
}

bool blocked(const QString& id)
{
    const auto* people = friends();
    return people && among(people->blocked(), id);
}

QString kindName(Place::Kind kind)
{
    switch (kind) {
        case Place::Kind::World:
            return QStringLiteral("world");
        case Place::Kind::Server:
            return QStringLiteral("server");
        case Place::Kind::Friend:
            return QStringLiteral("friend");
        case Place::Kind::Realms:
            break;
    }
    return QStringLiteral("realms");
}

QString offerKey(const QVariantMap& offer)
{
    const QString kind = offer.value(QStringLiteral("kind")).toString();
    return kind + QLatin1Char(':') + offer.value(kind == QLatin1String("add") ? QStringLiteral("id") : QStringLiteral("world")).toString();
}

QString today()
{
    return Evenings::dayOf(QDateTime::currentMSecsSinceEpoch(), QTimeZone::systemTimeZone()).toString(Qt::ISODate);
}

}  // namespace

EveningsBackend::EveningsBackend(Window* window) : QObject(window), m_window(window), m_library(window->library()), m_stats(StatsBackend::of(window))
{
    m_pool.setMaxThreadCount(1);
    m_soon.setSingleShot(true);
    m_soon.setInterval(150);
    connect(&m_soon, &QTimer::timeout, this, &EveningsBackend::bump);
    m_over.setSingleShot(true);
    connect(&m_over, &QTimer::timeout, this, &EveningsBackend::bump);
    connect(EveningKeeper::get(), &EveningKeeper::changed, this, [this] {
        // After a game there may be new pictures.
        for (Pictures& one : m_pictures)
            one.readAt = 0;
        bumpSoon();
    });
    if (m_stats)
        connect(m_stats, &StatsBackend::revisionChanged, this, &EveningsBackend::bumpSoon);
    if (m_library)
        connect(m_library, &Library::changed, this, &EveningsBackend::bumpSoon);
    // The record of players met is read a moment after the start.
    connect(PlayerWatch::instance(), &PlayerWatch::stateChanged, this, &EveningsBackend::bumpSoon);
    if (AccountList* accounts = APPLICATION->accounts()) {
        connect(accounts, &AccountList::listChanged, this, &EveningsBackend::bumpSoon);
        connect(accounts, &AccountList::defaultAccountChanged, this, &EveningsBackend::bumpSoon);
    }
    if (PortalAccount::Service::available()) {
        connect(PortalAccount::Service::get(), &PortalAccount::Service::peopleChanged, this, [this](bool list) {
            if (list)
                bumpSoon();
        });
    }
}

EveningsBackend::~EveningsBackend()
{
    m_pool.clear();
    m_pool.waitForDone();
}

EveningsBackend* EveningsBackend::of(Window* window)
{
    if (!window || !window->library())
        return nullptr;
    if (auto* there = window->findChild<EveningsBackend*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new EveningsBackend(window);
}

bool EveningsBackend::looking() const
{
    return EveningKeeper::get()->looking();
}

void EveningsBackend::bump()
{
    m_soon.stop();
    m_revision++;
    emit changed();
}

void EveningsBackend::bumpSoon()
{
    if (!m_soon.isActive())
        m_soon.start();
}

// ---- names

const QHash<QString, QString>& EveningsBackend::goneNames() const
{
    if (m_goneAt == m_revision)
        return m_gone;
    m_goneAt = m_revision;
    m_gone.clear();
    const QHash<QString, QString> origins = Lifetime::LifeKeeper::get()->originNames();
    for (const Lifetime::Session& session : Lifetime::LifeKeeper::get()->sessions()) {
        if (const QString name = origins.value(session.origin); !name.isEmpty())
            m_gone.insert(session.instance, name);
    }
    // What it was called on its last evening knows better than the record of all its copies.
    QHash<QString, qint64> when;
    for (const Evenings::Evening& one : EveningKeeper::get()->book().all()) {
        if (one.pack.isEmpty() || one.start < when.value(one.instance))
            continue;
        when.insert(one.instance, one.start);
        m_gone.insert(one.instance, one.pack);
    }
    return m_gone;
}

QString EveningsBackend::instanceName(const QString& id, const QString& then, bool* known) const
{
    const InstanceItem* item = m_library ? m_library->itemFor(id) : nullptr;
    *known = item != nullptr;
    if (item)
        return item->name();
    const QString name = id.isEmpty() ? then : goneNames().value(id, then);
    return name.isEmpty() ? tr("An instance you no longer have") : name;
}

QString EveningsBackend::instanceName(const QString& id) const
{
    bool known = false;
    return instanceName(id, {}, &known);
}

QVariantMap EveningsBackend::person(const QString& id) const
{
    everybody();
    const QVariantMap one = personMap(id, m_names.value(id));
    return blocked(id) || one.value(QStringLiteral("name")).toString().isEmpty() ? QVariantMap() : one;
}

QString EveningsBackend::gameRoot(const QString& instanceId) const
{
    const InstanceItem* item = m_library ? m_library->itemFor(instanceId) : nullptr;
    return item && item->instance() ? item->instance()->gameRoot() : QString();
}

QVariantMap EveningsBackend::personMap(const QString& id, const QString& then) const
{
    // The name they have now, as far as Portal knows it.
    QString name;
    if (const auto* people = friends())
        name = people->find(id) ? people->nameOf(id) : QString();
    if (name.isEmpty())
        name = PlayerWatch::instance()->nameOf(id);
    if (name.isEmpty())
        name = then;
    return { { "id", id }, { "name", name }, { "friend", isFriend(id) } };
}

QVariantList EveningsBackend::peopleOf(const QList<Evenings::Person>& people) const
{
    QVariantList out;
    for (const Evenings::Person& person : people) {
        if (blocked(person.id))
            continue;
        QVariantMap one = personMap(person.id, person.name);
        if (one.value(QStringLiteral("name")).toString().isEmpty())
            continue;
        one.insert(QStringLiteral("seconds"), num(person.seconds));
        out.append(one);
    }
    return out;
}

QVariantMap EveningsBackend::placeMap(const QString& instanceId, const Place& place) const
{
    QString key;
    QString name = place.name;
    bool there = false;
    switch (place.kind) {
        case Place::Kind::World:
            if (!place.folder.isEmpty()) {
                key = InstanceScreenshots::worldKey(place.folder);
                const QString root = gameRoot(instanceId);
                there = !root.isEmpty() && QFileInfo::exists(root + QStringLiteral("/saves/") + place.folder + QStringLiteral("/level.dat"));
            }
            break;
        case Place::Kind::Server:
            key = place.name.isEmpty() ? QString() : InstanceScreenshots::serverKey(place.name);
            name = place.name.isEmpty() ? tr("A server") : place.name;
            there = !place.name.isEmpty() && m_library && m_library->itemFor(instanceId);
            break;
        case Place::Kind::Friend: {
            const QString host = blocked(place.host) ? QString() : personMap(place.host, place.name).value(QStringLiteral("name")).toString();
            name = host.isEmpty() ? tr("A friend's world") : tr("%1's world").arg(host);
            break;
        }
        case Place::Kind::Realms:
            name = QStringLiteral("Realms");
            break;
    }
    return { { "kind", kindName(place.kind) }, { "key", key }, { "folder", place.folder }, { "name", name }, { "address", place.kind == Place::Kind::Server ? place.name : QString() }, { "seconds", num(place.seconds) }, { "there", there } };
}

// ---- pictures

const QList<InstanceScreenshots::Found>& EveningsBackend::pictures(const QString& instanceId) const
{
    Pictures& mine = m_pictures[instanceId];
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (mine.reading || (mine.readAt > 0 && now - mine.readAt < kFreshMs))
        return mine.all;
    const QString root = gameRoot(instanceId);
    if (root.isEmpty()) {
        mine.all.clear();
        return mine.all;
    }
    mine.reading = true;
    QPointer<EveningsBackend> self(const_cast<EveningsBackend*>(this));
    (void)QtConcurrent::run(&m_pool, [self, instanceId, root] {
        const QList<InstanceScreenshots::Found> found = InstanceScreenshots::found(root);
        QMetaObject::invokeMethod(
            qApp,
            [self, instanceId, found] {
                if (!self)
                    return;
                Pictures& theirs = self->m_pictures[instanceId];
                theirs.reading = false;
                theirs.readAt = QDateTime::currentMSecsSinceEpoch();
                const bool same = theirs.all.size() == found.size() &&
                                  std::equal(found.cbegin(), found.cend(), theirs.all.cbegin(), [](const auto& a, const auto& b) { return a.id == b.id && a.taken == b.taken; });
                theirs.all = found;
                if (!same)
                    self->bumpSoon();
            },
            Qt::QueuedConnection);
    });
    return mine.all;
}

// ---- what a stretch of time was

QVariantMap EveningsBackend::rowOf(const Sitting& row, const QList<Stretch>& times, bool wanting) const
{
    bool known = false;
    const QString name = instanceName(row.instance, row.pack, &known);
    QVariantList places;
    for (const Place& place : row.places)
        places.append(placeMap(row.instance, place));

    const auto within = [&times](qint64 at) {
        const auto after = std::upper_bound(times.cbegin(), times.cend(), at, [](qint64 when, const Stretch& one) { return when < one.first; });
        return after != times.cbegin() && at <= (after - 1)->second + kSlackMs;
    };
    QVariantList shown;
    QStringList shots;
    QVariantList advancements;
    QVariantMap mods;
    if (known) {
        for (const auto& one : pictures(row.instance)) {
            if (!within(one.taken) || shots.size() >= kPicturesListed)
                continue;
            shots.append(one.id);
            if (shown.size() < kPicturesShown)
                shown.append(QVariantMap{ { "shotId", one.id }, { "thumbnail", ContentImageProvider::shotUrl(one.path) }, { "taken", num(one.taken) } });
        }
        if (m_stats) {
            for (const QVariant& value : m_stats->earnedIn(row.instance, row.start, row.end + kSlackMs)) {
                if (advancements.size() < kAdvancementsListed && within(static_cast<qint64>(value.toMap().value(QStringLiteral("at")).toDouble())))
                    advancements.append(value);
            }
            int added = 0;
            int removed = 0;
            int updated = 0;
            for (const QVariant& value : m_stats->life(row.instance).value(QStringLiteral("changes")).toList()) {
                const QVariantMap change = value.toMap();
                if (!within(static_cast<qint64>(change.value(QStringLiteral("at")).toDouble())))
                    continue;
                added += change.value(QStringLiteral("added")).toInt();
                removed += change.value(QStringLiteral("removed")).toInt();
                updated += change.value(QStringLiteral("updated")).toInt();
            }
            if (added + removed + updated > 0)
                mods = { { "added", added }, { "removed", removed }, { "updated", updated } };
            // Asked for once this answer is out: it would tell the page to ask again in the middle of it.
            if (wanting) {
                QTimer::singleShot(0, m_stats.data(), [stats = m_stats, id = row.instance] {
                    if (stats)
                        stats->want(id);
                });
            }
        }
    }
    return { { "instanceId", row.instance }, { "name", name }, { "known", known }, { "start", num(row.start) }, { "end", num(row.end) }, { "seconds", num(row.seconds) }, { "times", row.times },
             { "places", places }, { "people", peopleOf(row.with) }, { "others", row.others }, { "pictures", shown }, { "shots", shots }, { "advancements", advancements }, { "mods", mods },
             { "crashes", static_cast<int>(row.crashes.size()) } };
}

QVariantMap EveningsBackend::between(double from, double to, const QString& instanceId, const QString& player) const
{
    QList<Evenings::Played> played = EveningKeeper::get()->played(plain(player));
    if (!instanceId.isEmpty())
        played.removeIf([&instanceId](const Evenings::Played& one) { return one.instance != instanceId; });
    const QList<Sitting> sittings = Evenings::sittingsOf(played, static_cast<qint64>(from), static_cast<qint64>(to));
    const bool byPack = to - from > kBySitting;
    const QList<Sitting> rows = byPack ? Evenings::packsOf(sittings) : sittings;
    // By instance, because two games can be up at once.
    QHash<QString, QList<Stretch>> times;
    qint64 seconds = 0;
    for (const Sitting& one : sittings) {
        seconds += one.seconds;
        if (byPack)
            times[one.instance].append({ one.start, one.end });
    }
    QVariantList out;
    for (const Sitting& row : rows)
        out.append(rowOf(row, byPack ? times.value(row.instance) : QList<Stretch>{ { row.start, row.end } }, rows.size() <= 8));
    return { { "byPack", byPack }, { "seconds", num(seconds) }, { "rows", out } };
}

QVariantList EveningsBackend::hourDays(int slot, const QString& instanceId, const QString& player) const
{
    QList<Evenings::Played> played = EveningKeeper::get()->played(plain(player));
    if (!instanceId.isEmpty())
        played.removeIf([&instanceId](const Evenings::Played& one) { return one.instance != instanceId; });
    const QTimeZone zone = QTimeZone::systemTimeZone();
    QVariantList out;
    for (const auto& [day, seconds] : Evenings::daysOfHour(played, slot, zone)) {
        const qint64 next = QDateTime::fromMSecsSinceEpoch(day, zone).date().addDays(1).startOfDay(zone).toMSecsSinceEpoch();
        out.append(QVariantMap{ { "from", num(day) }, { "to", num(next) }, { "seconds", num(seconds) } });
    }
    return out;
}

QVariantList EveningsBackend::gone(const QString& player) const
{
    // Until every instance has been read, all of them would seem gone.
    if (!m_library || !m_library->loaded())
        return {};
    struct Sum {
        qint64 seconds = 0;
        qint64 last = 0;
    };
    QHash<QString, QString> packs;
    const QHash<QString, QString> origins = Lifetime::LifeKeeper::get()->originPacks();
    for (const Lifetime::Session& session : Lifetime::LifeKeeper::get()->sessions()) {
        if (const QString pack = origins.value(session.origin); !pack.isEmpty())
            packs.insert(session.instance, pack);
    }
    QHash<QString, Sum> sums;
    for (const Evenings::Played& one : EveningKeeper::get()->played(plain(player))) {
        if (one.instance.isEmpty() || m_library->itemFor(one.instance))
            continue;
        Sum& sum = sums[one.instance];
        sum.seconds += one.seconds;
        sum.last = std::max(sum.last, one.start + one.seconds * 1000);
    }
    QList<QPair<qint64, QString>> order;
    for (auto it = sums.cbegin(); it != sums.cend(); ++it) {
        if (it->seconds >= 60)
            order.append({ -it->seconds, it.key() });
    }
    std::sort(order.begin(), order.end());
    QVariantList out;
    for (const auto& [seconds, id] : std::as_const(order)) {
        bool known = false;
        out.append(QVariantMap{ { "instanceId", id }, { "name", instanceName(id, {}, &known) }, { "seconds", num(-seconds) }, { "last", num(sums.value(id).last) }, { "pack", packs.value(id) } });
    }
    return out;
}

// ---- with whom

const QHash<QString, Evenings::Together>& EveningsBackend::everybody() const
{
    if (m_everybodyAt == m_revision)
        return m_everybody;
    m_everybodyAt = m_revision;
    m_everybody = EveningKeeper::get()->everybody();
    m_names.clear();
    for (const Evenings::Evening& one : EveningKeeper::get()->book().all()) {
        for (const Evenings::Person& person : one.with) {
            if (!person.name.isEmpty())
                m_names.insert(person.id, person.name);
        }
    }
    return m_everybody;
}

QVariantMap EveningsBackend::together(const QString& id) const
{
    const QString who = plain(id);
    const auto there = everybody().constFind(who);
    if (who.isEmpty() || there == everybody().constEnd() || blocked(who))
        return QVariantMap{ { QStringLiteral("evenings"), 0 } };
    QVariantList packs;
    QVariantMap shots;
    for (const auto& pack : there->packs) {
        bool known = false;
        const QString name = instanceName(pack.instance, pack.pack, &known);
        if (packs.size() < 3)
            packs.append(QVariantMap{ { "instanceId", pack.instance }, { "name", name }, { "known", known }, { "evenings", pack.evenings } });
    }
    // The pictures with them in it, in the instance that was played most of those still here.
    for (const QVariant& value : std::as_const(packs)) {
        const QString instance = value.toMap().value(QStringLiteral("instanceId")).toString();
        if (!shots.isEmpty() || !value.toMap().value(QStringLiteral("known")).toBool())
            continue;
        QList<Stretch> spans;
        for (const Evenings::Evening& one : EveningKeeper::get()->book().all()) {
            for (const Evenings::Person& person : one.with) {
                if (one.instance == instance && person.id == who && person.from > 0)
                    spans.append({ person.from, person.to });
            }
        }
        int count = 0;
        if (!spans.isEmpty()) {
            for (const auto& shot : pictures(instance))
                count += std::any_of(spans.cbegin(), spans.cend(), [&shot](const Stretch& span) { return shot.taken >= span.first && shot.taken <= span.second + kSlackMs; }) ? 1 : 0;
        }
        if (count > 0)
            shots = { { "instanceId", instance }, { "count", count } };
    }
    QVariantList worlds;
    for (const auto& world : there->worlds) {
        if (worlds.size() >= 3)
            break;
        const QVariantMap place = placeMap(world.instance, world.place);
        worlds.append(QVariantMap{ { "instanceId", world.instance }, { "folder", world.place.folder }, { "name", place.value(QStringLiteral("name")) }, { "there", place.value(QStringLiteral("there")) }, { "evenings", world.evenings } });
    }
    return { { "evenings", there->evenings }, { "atLeast", EveningKeeper::get()->atLeast(who) }, { "first", num(there->first) }, { "last", num(there->last) }, { "seconds", num(there->seconds) },
             { "packs", packs }, { "worlds", worlds }, { "pictures", shots } };
}

QVariantList EveningsBackend::eveningsWith(const QString& id) const
{
    const QString who = plain(id);
    if (who.isEmpty() || blocked(who))
        return {};
    const QTimeZone zone = QTimeZone::systemTimeZone();
    struct One {
        qint64 from = 0;
        qint64 to = 0;
        qint64 seconds = 0;
        QString instance;
        QString pack;
        QString place;
    };
    QMap<QPair<QDate, QString>, One> days;
    const auto put = [&](const QString& instance, const QString& pack, qint64 from, qint64 to, qint64 seconds, const QString& place) {
        One& one = days[{ Evenings::dayOf(from, zone), instance.isEmpty() ? pack : instance }];
        one.from = one.from == 0 ? from : std::min(one.from, from);
        one.to = std::max(one.to, to);
        one.seconds += seconds;
        one.instance = instance;
        one.pack = pack.isEmpty() ? one.pack : pack;
        one.place = place.isEmpty() ? one.place : place;
    };
    for (const Evenings::Evening& evening : EveningKeeper::get()->book().all()) {
        for (const Evenings::Person& person : evening.with) {
            if (person.id == who)
                put(evening.instance, evening.pack, evening.start, evening.start + evening.seconds * 1000, person.seconds,
                    evening.places.size() == 1 ? placeMap(evening.instance, evening.places.first()).value(QStringLiteral("name")).toString() : QString());
        }
    }
    QHash<QString, QString> byName;
    if (m_library) {
        for (const InstanceItem* item : m_library->instances())
            byName.insert(item->name(), byName.contains(item->name()) ? QString() : item->instanceId());
    }
    const PortalSocial::PlayerRecord* record = PlayerWatch::instance()->record(who);
    for (const PortalSocial::Meeting& met : record ? record->met : QList<PortalSocial::Meeting>()) {
        const QString instance = byName.value(met.instance);
        if (met.first > 0 && !days.contains({ Evenings::dayOf(met.first, zone), instance.isEmpty() ? met.instance : instance }))
            put(instance, met.instance, met.first, std::max(met.first, met.last), std::max<qint64>(0, met.last - met.first) / 1000, {});
    }
    QList<One> order = days.values();
    std::sort(order.begin(), order.end(), [](const One& a, const One& b) { return a.from > b.from; });
    QVariantList out;
    for (const One& one : std::as_const(order)) {
        bool known = false;
        const QString name = instanceName(one.instance, one.pack, &known);
        out.append(QVariantMap{ { "from", num(one.from) }, { "to", num(one.to) }, { "instanceId", one.instance }, { "name", name }, { "known", known }, { "place", one.place }, { "seconds", num(one.seconds) } });
    }
    return out;
}

QVariantList EveningsBackend::players() const
{
    QSet<QString> played;
    for (const QString& id : EveningKeeper::get()->players())
        played.insert(id);
    QVariantList out;
    AccountList* accounts = APPLICATION->accounts();
    const MinecraftAccountPtr current = accounts ? accounts->defaultAccount() : MinecraftAccountPtr();
    for (int i = 0; accounts && i < accounts->count(); ++i) {
        const MinecraftAccountPtr account = accounts->at(i);
        if (!account || !account->hasProfile() || !played.remove(plain(account->profileId())))
            continue;
        const QVariantMap one{ { "id", plain(account->profileId()) }, { "name", account->profileName() }, { "current", account == current } };
        account == current ? out.prepend(one) : out.append(one);
    }
    return out;
}

int EveningsBackend::unnamed() const
{
    return EveningKeeper::get()->unnamed();
}

QVariantList EveningsBackend::company(const QString& player) const
{
    QHash<QString, Evenings::Together> all = everybody();
    if (const QString who = plain(player); !who.isEmpty()) {
        QList<Evenings::Evening> theirs = EveningKeeper::get()->book().all();
        theirs.removeIf([&who](const Evenings::Evening& one) { return one.player != who; });
        all = Evenings::togetherWith(theirs, {}, QTimeZone::systemTimeZone());
    }
    QList<QPair<QString, const Evenings::Together*>> order;
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        if (it->evenings > 0 && !blocked(it.key()))
            order.append({ it.key(), &it.value() });
    }
    std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.second->evenings != b.second->evenings ? a.second->evenings > b.second->evenings : a.second->last > b.second->last; });
    QVariantList out;
    for (const auto& [id, together] : std::as_const(order)) {
        QVariantMap one = personMap(id, m_names.value(id));
        if (one.value(QStringLiteral("name")).toString().isEmpty())
            continue;
        const auto pack = together->packs.value(0);
        bool known = false;
        const QString name = together->packs.isEmpty() ? QString() : instanceName(pack.instance, pack.pack, &known);
        one.insert(QStringLiteral("evenings"), together->evenings);
        one.insert(QStringLiteral("atLeast"), EveningKeeper::get()->atLeast(id));
        one.insert(QStringLiteral("last"), num(together->last));
        one.insert(QStringLiteral("instanceId"), known ? pack.instance : QString());
        one.insert(QStringLiteral("pack"), name);
        out.append(one);
    }
    return out;
}

QVariantList EveningsBackend::companyIn(const QString& instanceId) const
{
    QHash<QString, QVariantList> spans;
    QHash<QString, QString> names;
    for (const Evenings::Evening& one : EveningKeeper::get()->book().all()) {
        if (one.instance != instanceId)
            continue;
        for (const Evenings::Person& person : one.with) {
            if (person.from <= 0 || blocked(person.id))
                continue;
            spans[person.id] << num(person.from) << num(person.to + kSlackMs);
            names.insert(person.id, person.name);
        }
    }
    QStringList order = spans.keys();
    std::sort(order.begin(), order.end(), [&spans](const QString& a, const QString& b) { return spans.value(a).size() != spans.value(b).size() ? spans.value(a).size() > spans.value(b).size() : a < b; });
    QVariantList out;
    for (const QString& id : std::as_const(order)) {
        QVariantMap one = personMap(id, names.value(id));
        if (one.value(QStringLiteral("name")).toString().isEmpty())
            continue;
        one.insert(QStringLiteral("spans"), spans.value(id));
        out.append(one);
    }
    return out;
}

QVariantList EveningsBackend::withAt(const QString& instanceId, double at) const
{
    const auto when = static_cast<qint64>(at);
    for (const Evenings::Evening& one : EveningKeeper::get()->book().all()) {
        if (one.instance != instanceId || when < one.start || when > one.start + one.seconds * 1000 + kSlackMs)
            continue;
        QList<Evenings::Person> there;
        for (const Evenings::Person& person : one.with) {
            if (person.from > 0 && when >= person.from && when <= person.to + kSlackMs)
                there.append(person);
        }
        Sitting sitting;
        sitting.places = one.places;
        sitting.with = there;
        sitting.others = one.others;
        int others = 0;
        return companyOf(sitting, &others);
    }
    return {};
}

QVariantMap EveningsBackend::lastIn(const QString& instanceId, const QString& folder) const
{
    const Evenings::Evening* last = nullptr;
    for (const Evenings::Evening& one : EveningKeeper::get()->book().all()) {
        if (one.instance == instanceId && (!last || one.start > last->start) &&
            std::ranges::any_of(one.places, [&folder](const Place& place) { return place.kind == Place::Kind::World && place.folder == folder; }))
            last = &one;
    }
    if (!last)
        return {};
    qint64 seconds = 0;
    qint64 from = 0;
    for (const Place& place : last->places) {
        if (place.kind != Place::Kind::World || place.folder != folder)
            continue;
        seconds += place.seconds;
        from = from == 0 ? place.from : std::min(from, place.from);
    }
    const qint64 end = last->start + last->seconds * 1000 + kSlackMs;
    Sitting sitting;
    sitting.others = last->others;
    for (const Evenings::Person& person : last->with) {
        if (person.to == 0 || person.to >= from)
            sitting.with.append(person);
    }
    int others = 0;
    const QVariantList people = companyOf(sitting, &others);
    QStringList done;
    if (m_stats) {
        for (const QVariant& value : m_stats->earnedIn(instanceId, from, end))
            done.append(value.toMap().value(QStringLiteral("name")).toString());
    }
    return { { "start", num(from) }, { "seconds", num(seconds) }, { "people", people }, { "others", others }, { "advancements", done } };
}

// ---- when the evening is over

QVariantList EveningsBackend::companyOf(const Sitting& sitting, int* others) const
{
    const bool publicly = std::any_of(sitting.places.cbegin(), sitting.places.cend(), [](const Place& place) { return place.kind == Place::Kind::Server; });
    QVariantList all = peopleOf(sitting.with);
    *others = sitting.others;
    if (publicly && all.size() + sitting.others > kCrowd) {
        all.removeIf([](const QVariant& one) { return !one.toMap().value(QStringLiteral("friend")).toBool(); });
        *others = 0;
    }
    return all;
}

QVariantMap EveningsBackend::offerFor(const QString& instanceId, const Sitting& sitting) const
{
    if (!m_window || !m_library)
        return {};
    const QVariantMap answers = m_library->pref(QStringLiteral("evening.offers")).toMap();
    // One question an evening: also when it was the one about the mods on this page.
    if (answers.value(QStringLiteral("day")).toString() == today())
        return {};
    const auto asked = static_cast<qint64>(m_library->pref(QStringLiteral("asked.") + instanceId, 0).toDouble());
    if (asked > 0 && asked >= sitting.start)
        return {};
    const QVariantMap said = answers.value(QStringLiteral("said")).toMap();
    const auto free = [&said](const QVariantMap& offer) { return !said.contains(offerKey(offer)); };

    SharedWorlds* shared = PortalAccount::Service::available() ? SharedWorlds::of(m_window) : nullptr;
    const bool sharing = shared && shared->available();
    if (sharing) {
        for (const QString& id : shared->inInstance(instanceId)) {
            const QVariantMap world = shared->world(id);
            // Only where trying again can help: something kept it here, and it is not on its way by now.
            if (world.value(QStringLiteral("onlyHere")).toBool() && world.value(QStringLiteral("givingTo")).toString().isEmpty() && world.value(QStringLiteral("progress")).toDouble() < 0 &&
                (!world.value(QStringLiteral("problem")).toString().isEmpty() || world.value(QStringLiteral("shelf")).toString() == QLatin1String("refused")))
                return { { "kind", QStringLiteral("send") }, { "world", id }, { "name", world.value(QStringLiteral("name")) } };
        }
    }

    const Friends* list = Friends::forWindow(m_window);
    const auto* people = friends();
    int others = 0;
    const QVariantList company = companyOf(sitting, &others);
    if (list && people && people->loaded() && list->signedIn() && list->source() == QLatin1String("portal")) {
        for (const QVariant& value : company) {
            const QVariantMap person = value.toMap();
            const QString id = person.value(QStringLiteral("id")).toString();
            if (person.value(QStringLiteral("friend")).toBool() || among(people->outgoing(), id) || among(people->incoming(), id) || list->hidesPlayer(PortalSocial::dashedUuid(id)))
                continue;
            const int evenings = everybody().value(id).evenings;
            const QVariantMap offer{ { "kind", QStringLiteral("add") }, { "id", id }, { "name", person.value(QStringLiteral("name")) }, { "evenings", evenings } };
            if (evenings >= kKnownBy && free(offer))
                return offer;
        }
    }

    // The question about the mods comes before this one; the page shows it by itself.
    if (sharing && sitting.places.size() == 1 && sitting.places.first().kind == Place::Kind::World && !sitting.places.first().folder.isEmpty()) {
        const Place& place = sitting.places.first();
        const bool out = shared->foldersIn(instanceId).contains(place.folder, Qt::CaseInsensitive);
        const PackCrew* crew = PackCrew::of(m_window);
        const bool testing = crew && crew->testOf(instanceId).contains(QStringLiteral("test"));
        if (!out && !testing && placeMap(instanceId, place).value(QStringLiteral("there")).toBool()) {
            for (const QVariant& value : company) {
                const QVariantMap person = value.toMap();
                if (!person.value(QStringLiteral("friend")).toBool())
                    continue;
                const auto together = everybody().value(person.value(QStringLiteral("id")).toString());
                const bool often = std::any_of(together.worlds.cbegin(), together.worlds.cend(), [&](const Evenings::Together::World& world) { return world.instance == instanceId && world.place.folder == place.folder && world.evenings >= kKnownBy; });
                const QVariantMap offer{ { "kind", QStringLiteral("keep") }, { "folder", place.folder }, { "world", instanceId + QLatin1Char('/') + place.folder }, { "id", person.value(QStringLiteral("id")) }, { "name", place.name } };
                if (often && free(offer))
                    return offer;
            }
        }
    }
    return {};
}

QVariantMap EveningsBackend::after(const QString& instanceId) const
{
    const QVariantMap nothing{ { "shown", false }, { "people", QVariantList() }, { "pictures", QStringList() }, { "offer", QVariantMap() } };
    if (!m_library || instanceId.isEmpty() || !m_library->itemFor(instanceId))
        return nothing;
    if (std::any_of(m_library->instances().cbegin(), m_library->instances().cend(), [](const InstanceItem* one) { return one->running() || one->launching(); }))
        return nothing;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    qint64 newest = 0;
    QList<Evenings::Played> played;
    for (const Evenings::Played& one : EveningKeeper::get()->played()) {
        if (one.start < now - 2 * kDayMs)
            continue;
        newest = std::max(newest, one.start);
        if (one.instance == instanceId)
            played.append(one);
    }
    const QList<Sitting> sittings = Evenings::sittingsOf(played, now - 2 * kDayMs, now);
    if (sittings.isEmpty())
        return nothing;
    const Sitting& last = sittings.last();
    const qint64 over = Evenings::endOfEvening(last.end, QTimeZone::systemTimeZone());
    if (last.seconds < kWorthTelling || newest > last.end || now >= over)
        return nothing;
    int others = 0;
    const QVariantList people = companyOf(last, &others);
    if (people.isEmpty())
        return nothing;
    if (!m_over.isActive())
        m_over.start(static_cast<int>(std::clamp<qint64>(over - now + 1000, 1000, kDayMs)));
    QStringList shots;
    for (const auto& shot : pictures(instanceId)) {
        if (shot.taken >= last.start && shot.taken <= last.end + kSlackMs)
            shots.append(shot.id);
    }
    return { { "shown", true }, { "seconds", num(last.seconds) }, { "people", people }, { "others", others }, { "pictures", shots }, { "offer", offerFor(instanceId, last) } };
}

void EveningsBackend::answered(const QVariantMap& offer)
{
    if (!m_library || offer.isEmpty())
        return;
    QVariantMap answers = m_library->pref(QStringLiteral("evening.offers")).toMap();
    QVariantMap said = answers.value(QStringLiteral("said")).toMap();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (auto it = said.begin(); it != said.end();)
        it = static_cast<qint64>(it.value().toDouble()) < now - kAskAgainDays * kDayMs ? said.erase(it) : std::next(it);
    if (offer.value(QStringLiteral("kind")).toString() != QLatin1String("send"))
        said.insert(offerKey(offer), num(now));
    m_library->setPref(QStringLiteral("evening.offers"), QVariantMap{ { "day", today() }, { "said", said } });
    bump();
}

// ---- firsts

QVariantMap EveningsBackend::firstAt(const QString& player, const QString& what, double at) const
{
    const auto known = EveningKeeper::get()->firstAt(plain(player), what, static_cast<qint64>(at));
    if (!known)
        return {};
    bool here = false;
    const QString pack = instanceName(known->instance, known->pack, &here);
    const QString folder = known->kind == QLatin1String("world") ? known->key.section(QLatin1Char('/'), 1) : QString();
    const QString root = gameRoot(known->instance);
    return { { "instanceId", known->instance }, { "pack", pack }, { "known", here }, { "kind", known->kind }, { "key", known->key }, { "folder", folder },
             { "name", known->kind == QLatin1String("server") && known->name.isEmpty() ? tr("a server") : known->kind == QLatin1String("realms") ? QStringLiteral("Realms") : known->name },
             { "there", !folder.isEmpty() && !root.isEmpty() && QFileInfo::exists(root + QStringLiteral("/saves/") + folder + QStringLiteral("/level.dat")) } };
}

}  // namespace Portal
