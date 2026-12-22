// SPDX-License-Identifier: GPL-3.0-only
#include "Ledger.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUuid>

#include <algorithm>

namespace Portal::Lifetime {

namespace {

// Less than this on a counter is not worth a guess about where it came from.
constexpr qint64 kWorthAsking = 10 * 60;
// The history and an instance's counter measure the same session apart, and may differ by a second each time.
constexpr qint64 kApartAtMost = 5;
// Worlds that go to the account. The ones played longest first; nobody has more that matter.
constexpr int kWorldsShared = 300;

QJsonObject countsJson(const QHash<QString, double>& counts)
{
    QJsonObject out;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        if (it.value() > 0)
            out.insert(it.key(), it.value());
    }
    return out;
}

QHash<QString, double> countsOf(const QJsonValue& value)
{
    QHash<QString, double> out;
    const QJsonObject object = value.toObject();
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        const double n = it.value().toDouble();
        if (n > 0 && n < 1e15)
            out.insert(it.key(), n);
    }
    return out;
}

void most(QHash<QString, double>& into, const QHash<QString, double>& from)
{
    for (auto it = from.cbegin(); it != from.cend(); ++it)
        into[it.key()] = std::max(into.value(it.key()), it.value());
}

void sum(QHash<QString, double>& into, const QHash<QString, double>& from)
{
    for (auto it = from.cbegin(); it != from.cend(); ++it)
        into[it.key()] += it.value();
}

qint64 whole(const QJsonValue& value)
{
    const double n = value.toDouble();
    return n > 0 && n < 9e15 ? static_cast<qint64>(n) : 0;
}

qint64 earlier(qint64 a, qint64 b)
{
    return a <= 0 ? b : b <= 0 ? a : std::min(a, b);
}

// The time during which something was played, by month: two games at once are one.
QMap<int, qint64> byMonth(QList<QPair<qint64, qint64>> spans, const QTimeZone& zone)
{
    QMap<int, qint64> out;
    std::sort(spans.begin(), spans.end());
    qint64 reached = 0;
    for (const auto& [from, to] : spans) {
        qint64 at = std::max(from, reached);
        while (at < to) {
            const QDate day = QDateTime::fromMSecsSinceEpoch(at, zone).date();
            const QDate next = QDate(day.year(), day.month(), 1).addMonths(1);
            const qint64 end = std::min(to, next.startOfDay(zone).toMSecsSinceEpoch());
            if (end <= at)
                break;
            out[day.year() * 12 + day.month() - 1] += end - at;
            at = end;
        }
        reached = std::max(reached, to);
    }
    for (qint64& ms : out)
        ms /= 1000;
    return out;
}

}  // namespace

bool saidOnce(qint64 undated, qint64 base, const QList<Session>& sessions, const QString& origin)
{
    QList<const Session*> own;
    for (const Session& session : sessions) {
        if (session.origin == origin)
            own.append(&session);
    }
    std::sort(own.begin(), own.end(), [](const Session* a, const Session* b) { return a->start < b->start; });
    qint64 at = base, off = 0;
    for (qsizetype i = 0;; ++i) {
        if (std::abs(at - undated) <= off)
            return true;
        if (i == own.size())
            return false;
        at += own.at(i)->seconds;
        off = std::min(off + 1, kApartAtMost);
    }
}

bool copyName(const QString& name, const QString& original)
{
    if (original.size() < 3 || name.size() <= original.size())
        return false;
    static const QRegularExpression after(QStringLiteral(R"(^\s*[-_(\[]?\s*(copy|copie|kopie|copia|backup|old|new|\d{1,3}|v\d{1,3})\b[\s\d)\]]*$)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression before(QStringLiteral(R"(^(copy|copie|kopie|copia|backup)( of| de| von)?[\s:_-]*$)"), QRegularExpression::CaseInsensitiveOption);
    if (name.startsWith(original, Qt::CaseInsensitive))
        return after.match(name.mid(original.size())).hasMatch();
    return name.endsWith(original, Qt::CaseInsensitive) && before.match(name.left(name.size() - original.size())).hasMatch();
}

// ---- a PC's share

QJsonObject Share::toJson() const
{
    QJsonObject monthsOut, originsOut, worldsOut, firstsOut;
    for (auto it = firsts.cbegin(); it != firsts.cend(); ++it)
        firstsOut.insert(it.key(), it.value());
    for (auto it = months.cbegin(); it != months.cend(); ++it)
        monthsOut.insert(QString::number(it.key()), it.value());
    for (auto it = origins.cbegin(); it != origins.cend(); ++it)
        originsOut.insert(it.key(), QJsonArray{ it->undated, it->counter, it->dated, it->mine, it->owned ? 1 : 0, it->pack });
    for (auto it = worlds.cbegin(); it != worlds.cend(); ++it)
        worldsOut.insert(it.key(), QJsonArray{ it->brought, it->pack, countsJson(it->counts) });
    return { { QStringLiteral("rev"), rev },         { QStringLiteral("months"), monthsOut }, { QStringLiteral("origins"), originsOut },
             { QStringLiteral("worlds"), worldsOut }, { QStringLiteral("since"), since },       { QStringLiteral("on"), on },
             { QStringLiteral("off"), off },         { QStringLiteral("firsts"), firstsOut } };
}

Share Share::fromJson(const QJsonObject& object)
{
    Share out;
    out.rev = object.value(QLatin1String("rev")).toInt();
    const QJsonObject monthsIn = object.value(QLatin1String("months")).toObject();
    for (auto it = monthsIn.constBegin(); it != monthsIn.constEnd(); ++it) {
        const int month = it.key().toInt();
        // A month has no more seconds than it has.
        if (month > 2009 * 12 && month < 2200 * 12)
            out.months.insert(month, std::min<qint64>(whole(it.value()), 31 * 86400));
    }
    const QJsonObject originsIn = object.value(QLatin1String("origins")).toObject();
    for (auto it = originsIn.constBegin(); it != originsIn.constEnd(); ++it) {
        const QJsonArray a = it.value().toArray();
        out.origins.insert(it.key(), { whole(a.at(0)), whole(a.at(1)), whole(a.at(2)), whole(a.at(3)), a.at(4).toInt() == 1, a.at(5).toString() });
    }
    const QJsonObject worldsIn = object.value(QLatin1String("worlds")).toObject();
    for (auto it = worldsIn.constBegin(); it != worldsIn.constEnd(); ++it) {
        const QJsonArray a = it.value().toArray();
        out.worlds.insert(it.key(), { whole(a.at(0)), a.at(1).toString(), countsOf(a.at(2)) });
    }
    const QJsonObject firstsIn = object.value(QLatin1String("firsts")).toObject();
    for (auto it = firstsIn.constBegin(); it != firstsIn.constEnd(); ++it) {
        if (whole(it.value()) > 0)
            out.firsts.insert(it.key(), whole(it.value()));
    }
    out.since = whole(object.value(QLatin1String("since")));
    out.on = whole(object.value(QLatin1String("on")));
    out.off = whole(object.value(QLatin1String("off")));
    return out;
}

Share Share::merged(const Share& a, const Share& b)
{
    if (a.rev != b.rev)
        return a.rev > b.rev ? a : b;
    Share out = a;
    for (auto it = b.months.cbegin(); it != b.months.cend(); ++it)
        out.months[it.key()] = std::max(out.months.value(it.key()), it.value());
    for (auto it = b.origins.cbegin(); it != b.origins.cend(); ++it) {
        const auto have = out.origins.find(it.key());
        if (have == out.origins.end()) {
            out.origins.insert(it.key(), *it);
            continue;
        }
        have->undated = std::max(have->undated, it->undated);
        have->counter = std::max(have->counter, it->counter);
        have->dated = std::max(have->dated, it->dated);
        have->mine = std::max(have->mine, it->mine);
        have->owned |= it->owned;
        if (have->pack.isEmpty())
            have->pack = it->pack;
    }
    for (auto it = b.worlds.cbegin(); it != b.worlds.cend(); ++it) {
        World& have = out.worlds[it.key()];
        have.brought = std::max(have.brought, it->brought);
        if (have.pack.isEmpty())
            have.pack = it->pack;
        most(have.counts, it->counts);
    }
    for (auto it = b.firsts.cbegin(); it != b.firsts.cend(); ++it)
        out.firsts[it.key()] = earlier(out.firsts.value(it.key()), it.value());
    out.since = earlier(out.since, b.since);
    out.on = std::max(out.on, b.on);
    out.off = std::max(out.off, b.off);
    return out;
}

Life lifeOf(const QList<Share>& shares)
{
    Life out;
    struct Sum {
        qint64 undated = -1, counter = 0, dated = 0, mine = 0;
        bool owned = false;
        QString pack;
    };
    QHash<QString, Sum> origins;
    struct Carried {
        qint64 brought = -1;
        QString pack;
        QHash<QString, double> counts;
    };
    QHash<QString, Carried> worlds;
    for (const Share& share : shares) {
        // Two PCs at the same moment are two people's worth of chairs, and rare; one PC is a union already.
        qint64 played = 0;
        for (auto it = share.months.cbegin(); it != share.months.cend(); ++it) {
            played += it.value();
            out.years[it.key() / 12] += it.value();
        }
        out.dated += played;
        out.pcs += played > 0 || !share.origins.isEmpty();
        out.since = earlier(out.since, share.since);
        for (auto it = share.firsts.cbegin(); it != share.firsts.cend(); ++it)
            out.firsts[it.key()] = earlier(out.firsts.value(it.key()), it.value());
        out.on += share.on;
        out.off += share.off;
        for (auto it = share.origins.cbegin(); it != share.origins.cend(); ++it) {
            Sum& have = origins[it.key()];
            have.undated = have.undated < 0 ? it->undated : std::min(have.undated, it->undated);
            have.counter = std::max(have.counter, it->counter);
            have.dated += it->dated;
            have.mine += it->mine;
            have.owned |= it->owned;
            if (have.pack.isEmpty())
                have.pack = it->pack;
        }
        for (auto it = share.worlds.cbegin(); it != share.worlds.cend(); ++it) {
            Carried& have = worlds[it.key()];
            // Where it was played, it brought nothing: the least anybody says.
            have.brought = have.brought < 0 ? it->brought : std::min(have.brought, it->brought);
            if (have.pack.isEmpty())
                have.pack = it->pack;
            most(have.counts, it->counts);
        }
    }
    for (const Sum& one : std::as_const(origins)) {
        // What the counter has beyond every session anybody wrote down.
        const qint64 before = one.owned ? std::max(one.undated, one.counter - one.dated) : 0;
        out.undated += before;
        if (!one.pack.isEmpty() && one.mine + before > 0)
            out.packs[one.pack] += one.mine + before;
    }
    for (const Carried& one : std::as_const(worlds)) {
        out.worlds += std::max<qint64>(0, one.brought);
        sum(out.counts, one.counts);
        if (!one.pack.isEmpty()) {
            sum(out.packCounts[one.pack], one.counts);
            if (one.brought > 0)
                out.packs[one.pack] += one.brought;
        }
    }
    out.total = out.dated + out.undated + out.worlds;
    return out;
}

// ---- the ledger

QString ownerTag(const QString& player)
{
    if (player.isEmpty() || player == QLatin1String("-"))
        return player;
    return QString::fromLatin1(QCryptographicHash::hash("portal life " + player.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
}

void Ledger::onMachine(const QString& machine)
{
    if (!m_pc.isEmpty() && m_machine == machine)
        return;
    if (!m_pc.isEmpty()) {
        qsizetype named = 0;
        for (const auto& one : std::as_const(m_before))
            named += one.second;
        m_before.append({ m_pc, m_sessions.size() - named });
    }
    m_pc = QUuid::createUuid().toString(QUuid::Id128).left(12);
    m_machine = machine;
}

void Ledger::setPlayers(const QStringList& players)
{
    m_players = players;
    if (players.size() != 1)
        return;
    // Nobody else has ever played here, as far as anything says.
    for (Origin& origin : m_origins) {
        if (origin.owner.isEmpty())
            origin.owner = players.first();
    }
    for (Session& session : m_sessions) {
        if (session.player.isEmpty())
            session.player = players.first();
    }
}

QString Ledger::playerOr(const QString& player) const
{
    return player.isEmpty() && m_players.size() == 1 ? m_players.first() : player;
}

qint64 Ledger::datedOf(const QString& origin) const
{
    qint64 out = 0;
    for (const Session& session : m_sessions) {
        if (session.origin == origin)
            out += session.seconds;
    }
    return out;
}

QList<Mark> Ledger::look(const QList<Seen>& instances, qint64 now)
{
    QHash<QString, qint64> own;  // seconds in the history, by instance
    for (const Session& session : std::as_const(m_sessions))
        own[session.instance] += session.seconds;
    QHash<QString, QSet<QString>> worldsOf;  // by origin
    for (const auto& ofPlayer : std::as_const(m_worlds)) {
        for (auto it = ofPlayer.cbegin(); it != ofPlayer.cend(); ++it)
            worldsOf[it->origin].insert(it.key());
    }

    // The one with the most on its counter first: a copy has less than what it was made from, or grew from it.
    QList<const Seen*> unknown;
    for (const Seen& seen : instances) {
        const QString place = m_places.value(seen.instance);
        if (place.isEmpty() || (!seen.origin.isEmpty() && seen.origin != place) || !m_origins.contains(place))
            unknown.append(&seen);
        else
            worldsOf[place] |= seen.worlds;
    }
    std::stable_sort(unknown.begin(), unknown.end(), [](const Seen* a, const Seen* b) { return a->counter > b->counter; });

    const QString owner = playerOr({});
    const auto whose = [this](const QString& tag, const QString& otherwise) {
        if (tag.isEmpty())
            return otherwise;
        for (const QString& player : std::as_const(m_players)) {
            if (ownerTag(player) == tag)
                return player;
        }
        return QStringLiteral("-");
    };
    for (const Seen* seen : std::as_const(unknown)) {
        const qint64 undated = std::max<qint64>(0, seen->counter - own.value(seen->instance));
        QString id = seen->origin;
        if (id == kUnknownOrigin) {
            id = QUuid::createUuid().toString(QUuid::Id128);
            if (undated >= kWorthAsking)
                m_doubts.append({ seen->instance, seen->name, {}, undated });
            m_origins.insert(id, { undated >= kWorthAsking ? 0 : undated, 0, owner, seen->name, seen->pack, now, false });
        } else if (!id.isEmpty()) {
            // It says itself what it is, here or on another PC.
            const auto have = m_origins.find(id);
            const qint64 said = std::max<qint64>(0, seen->undated);
            if (have == m_origins.end())
                m_origins.insert(id, { said, 0, whose(seen->owner, owner), seen->name, seen->pack, now, true });
            else
                have->undated = std::min(have->undated, said);
        } else if (id = seen->uuid; m_origins.contains(id)) {
            // A copy made by hand, or a backup put back.
            m_origins[id].undated = std::min(m_origins.value(id).undated, undated);
        } else {
            if (id.isEmpty())
                id = QUuid::createUuid().toString(QUuid::Id128);
            QString proven, likely;
            // The one with less on its counter can still be the original: its copy was played on for longer.
            QList<Session> played;
            for (Session session : std::as_const(m_sessions)) {
                if (session.instance != seen->instance)
                    continue;
                session.origin = id;
                played.append(session);
            }
            if (undated >= kWorthAsking) {
                for (auto it = m_origins.cbegin(); it != m_origins.cend(); ++it) {
                    const bool world = worldsOf.value(it.key()).intersects(seen->worlds);
                    const bool named = copyName(seen->name, it->name) || copyName(it->name, seen->name);
                    const bool sameName = seen->name.compare(it->name, Qt::CaseInsensitive) == 0;
                    const bool samePack = !seen->pack.isEmpty() && seen->pack == it->pack;
                    if (!world && !named && !sameName && !samePack)
                        continue;
                    if (saidOnce(undated, it->undated, m_sessions, it.key()) || saidOnce(it->undated, undated, played, id))
                        proven = it.key();
                    else if (world || named || (sameName && samePack))
                        likely = it.key();
                }
            }
            if (!proven.isEmpty()) {
                id = proven;
                m_origins[id].undated = std::min(m_origins.value(id).undated, undated);
            } else {
                // The larger one counts; this one waits for somebody to say that it is not a copy.
                if (!likely.isEmpty())
                    m_doubts.append({ seen->instance, seen->name, likely, undated });
                m_origins.insert(id, { likely.isEmpty() ? undated : 0, 0, owner, seen->name, seen->pack, now, false });
            }
        }
        m_places.insert(seen->instance, id);
        worldsOf[id] |= seen->worlds;
        for (Session& session : m_sessions) {
            if (session.origin.isEmpty() && session.instance == seen->instance)
                session.origin = id;
        }
    }

    QHash<QString, qint64> dated;
    for (const Session& session : std::as_const(m_sessions))
        dated[session.origin] += session.seconds;
    for (const Seen& seen : instances) {
        Origin& origin = m_origins[m_places.value(seen.instance)];
        qint64 counter = seen.counter;
        for (const Doubt& doubt : std::as_const(m_doubts)) {
            if (doubt.instance == seen.instance)
                counter -= doubt.seconds;
        }
        origin.counter = std::max(origin.counter, counter);
        if (!seen.name.isEmpty())
            origin.name = seen.name;
        if (!seen.pack.isEmpty())
            origin.pack = seen.pack;
    }
    QList<Mark> marks;
    for (const Seen& seen : instances) {
        const QString id = m_places.value(seen.instance);
        Origin& origin = m_origins[id];
        // What the counter has that no session of any copy explains was there before the history. Not for one that came
        // from another PC: its sessions are there.
        if (!origin.foreign)
            origin.undated = std::max(origin.undated, origin.counter - dated.value(id));
        // Whose it is stays as it was said: a pack from somebody else is not renamed by being here.
        const bool named = !origin.foreign && seen.owner != ownerTag(origin.owner);
        if (seen.origin != id || seen.undated != origin.undated || named)
            marks.append({ seen.instance, id, origin.undated, ownerTag(origin.owner) });
    }
    return marks;
}

bool Ledger::add(Session session)
{
    session.player = playerOr(session.player);
    if (session.start <= 0 || session.seconds <= 0)
        return false;
    session.on = std::clamp<qint64>(session.on, 0, session.seconds);
    session.off = std::clamp<qint64>(session.off, 0, session.seconds - session.on);
    const QString key = keyOf(session.instance, session.start);
    if (m_known.contains(key)) {
        // The history writes a long one again as it grows, and who played may be known only now.
        for (auto it = m_sessions.rbegin(); it != m_sessions.rend(); ++it) {
            if (it->start != session.start || it->instance != session.instance)
                continue;
            if (it->seconds >= session.seconds && (session.on + session.off <= it->on + it->off) && (session.player.isEmpty() || !it->player.isEmpty()))
                return false;
            it->seconds = std::max(it->seconds, session.seconds);
            if (session.on + session.off > it->on + it->off) {
                it->on = session.on;
                it->off = session.off;
            }
            if (it->player.isEmpty())
                it->player = session.player;
            return true;
        }
        return false;
    }
    if (session.origin.isEmpty())
        session.origin = m_places.value(session.instance);
    m_known.insert(key);
    m_sessions.append(session);
    return true;
}

void Ledger::look(const QString& origin, const QList<WorldSeen>& seen, qint64 now, bool alone)
{
    QHash<QString, QList<const WorldSeen*>> fresh;
    for (const WorldSeen& world : seen) {
        if (world.lineage.isEmpty() || world.player.isEmpty())
            continue;
        QHash<QString, World>& worlds = m_worlds[world.player];
        const auto have = worlds.find(world.lineage);
        if (have == worlds.end()) {
            fresh[world.player].append(&world);
            continue;
        }
        // Somewhere Portal does not play, the clock is all there is, and it goes on.
        if (alone && have->origin == origin && world.clock > have->clock)
            have->brought += world.clock - have->clock;
        have->clock = std::max(have->clock, world.clock);
        most(have->counts, world.counts);
    }
    for (auto it = fresh.begin(); it != fresh.end(); ++it) {
        const QString player = it.key();
        QList<const WorldSeen*>& worlds = it.value();
        std::sort(worlds.begin(), worlds.end(), [](const WorldSeen* a, const WorldSeen* b) { return a->clock > b->clock; });
        // The time already counted here covers what these worlds say, as far as it goes.
        const Origin at = m_origins.value(origin);
        qint64 room = 0;
        if (!alone) {
            room = at.owner == player || at.owner.isEmpty() ? std::max(at.undated, at.counter - datedOf(origin)) : 0;
            for (const Session& session : std::as_const(m_sessions)) {
                if (session.origin == origin && (session.player == player || session.player.isEmpty()))
                    room += session.seconds;
            }
            for (const Doubt& doubt : std::as_const(m_doubts)) {
                if (m_places.value(doubt.instance) == origin)
                    room += doubt.seconds;
            }
        }
        qint64& explained = m_explained[player + QLatin1Char('|') + origin];
        room = std::max<qint64>(0, room - explained);
        for (const WorldSeen* world : std::as_const(worlds)) {
            const qint64 covered = std::min(room, world->clock);
            room -= covered;
            explained += covered;
            qint64 brought = world->clock - covered;
            // Begun here, after Portal knew this instance: every hour of it is in the history, and a clock that says
            // more was made to run faster.
            if (!alone && world->first > 0 && at.seen > 0 && world->first >= at.seen)
                brought = 0;
            // Nobody plays longer than there was time to.
            if (world->first > 0 && world->last > world->first)
                brought = std::min(brought, std::max<qint64>((world->last - world->first) / 1000, 0) + 3600);
            m_worlds[player].insert(world->lineage, { brought >= 60 ? brought : 0, world->clock, origin, world->counts, now });
        }
    }
}

void Ledger::dated(const QString& player, qint64 at, const QString& first)
{
    // Before there was a Minecraft somebody's clock was wrong.
    if (at < 1242518400000)
        return;
    QHash<QString, qint64>& own = m_firsts[player];
    own[QString()] = earlier(own.value(QString()), at);
    if (!first.isEmpty())
        own[first] = earlier(own.value(first), at);
}

qint64 Ledger::unnamed() const
{
    qint64 out = 0;
    for (auto it = m_origins.cbegin(); it != m_origins.cend(); ++it) {
        if (it->owner.isEmpty())
            out += it->undated;
    }
    for (const Session& session : m_sessions) {
        if (session.player.isEmpty())
            out += session.seconds;
    }
    return out;
}

void Ledger::nameUnnamed(const QString& player)
{
    for (Origin& origin : m_origins) {
        if (origin.owner.isEmpty())
            origin.owner = player;
    }
    for (Session& session : m_sessions) {
        if (session.player.isEmpty())
            session.player = player;
    }
}

std::optional<Mark> Ledger::countDoubt(const QString& instance)
{
    for (qsizetype i = 0; i < m_doubts.size(); ++i) {
        if (m_doubts.at(i).instance != instance)
            continue;
        const Doubt doubt = m_doubts.takeAt(i);
        const QString id = m_places.value(instance);
        Origin& origin = m_origins[id];
        origin.undated += doubt.seconds;
        origin.counter += doubt.seconds;
        return Mark{ instance, id, origin.undated, ownerTag(origin.owner) };
    }
    return {};
}

void Ledger::forget(const QString& player, qint64 at)
{
    if (at <= m_forgotten.value(player))
        return;
    m_forgotten[player] = at;
    m_revs[player] += 1;
}

QHash<QString, Share> Ledger::shares(const QString& player, const QTimeZone& zone, bool told) const
{
    QHash<QString, Share> out;
    const qint64 after = told ? m_forgotten.value(player) : 0;
    const auto make = [&](qsizetype from, qsizetype to, bool here) {
        Share share;
        share.rev = m_revs.value(player);
        const QHash<QString, qint64> firsts = m_firsts.value(player);
        for (auto it = firsts.cbegin(); it != firsts.cend(); ++it) {
            if (it.value() < after)
                continue;
            if (it.key().isEmpty())
                share.since = it.value();
            else
                share.firsts.insert(it.key(), it.value());
        }
        QList<QPair<qint64, qint64>> spans;
        QHash<QString, QPair<qint64, qint64>> by;  // origin: everybody's, the player's
        for (qsizetype i = from; i < to; ++i) {
            const Session& session = m_sessions.at(i);
            by[session.origin].first += session.seconds;
            if (session.player != player || session.start < after)
                continue;
            by[session.origin].second += session.seconds;
            spans.append({ session.start, session.start + session.seconds * 1000 });
            share.on += session.on;
            share.off += session.off;
            share.since = earlier(share.since, session.start);
        }
        share.months = byMonth(spans, zone);
        for (auto it = m_origins.cbegin(); it != m_origins.cend(); ++it) {
            const auto [all, mine] = by.value(it.key());
            const bool owned = it->owner == player && it->seen >= after;
            if (mine > 0 || (owned && (here || all > 0) && (it->undated > 0 || it->counter > 0)))
                share.origins.insert(it.key().left(16), { it->undated, it->counter, all, mine, owned, it->pack });
        }
        if (here) {
            QList<QPair<qint64, QString>> order;
            const QHash<QString, World> worlds = m_worlds.value(player);
            for (auto it = worlds.cbegin(); it != worlds.cend(); ++it) {
                if (it->seen >= after)
                    order.append({ -it->clock, it.key() });
            }
            std::sort(order.begin(), order.end());
            for (qsizetype i = 0; i < order.size() && i < kWorldsShared; ++i) {
                const World world = worlds.value(order.at(i).second);
                share.worlds.insert(order.at(i).second, { world.brought, m_origins.value(world.origin).pack, world.counts });
            }
        }
        return share;
    };
    qsizetype at = 0;
    for (const auto& [pc, count] : m_before) {
        out.insert(pc, make(at, std::min(at + count, m_sessions.size()), false));
        at += count;
    }
    out.insert(m_pc, make(std::min(at, m_sessions.size()), m_sessions.size(), true));
    return out;
}

// ---- on disk

QByteArray Ledger::toBytes() const
{
    QJsonObject origins, places, worlds, explained, firsts, forgotten, revs;
    for (auto it = m_origins.cbegin(); it != m_origins.cend(); ++it)
        origins.insert(it.key(), QJsonArray{ it->undated, it->counter, it->owner, it->name, it->pack, it->seen, it->foreign ? 1 : 0 });
    for (auto it = m_places.cbegin(); it != m_places.cend(); ++it)
        places.insert(it.key(), it.value());
    for (auto who = m_worlds.cbegin(); who != m_worlds.cend(); ++who) {
        QJsonObject own;
        for (auto it = who->cbegin(); it != who->cend(); ++it)
            own.insert(it.key(), QJsonArray{ it->brought, it->clock, it->origin, countsJson(it->counts), it->seen });
        worlds.insert(who.key(), own);
    }
    for (auto it = m_explained.cbegin(); it != m_explained.cend(); ++it)
        explained.insert(it.key(), it.value());
    for (auto who = m_firsts.cbegin(); who != m_firsts.cend(); ++who) {
        QJsonObject own;
        for (auto it = who->cbegin(); it != who->cend(); ++it)
            own.insert(it.key().isEmpty() ? QStringLiteral("any") : it.key(), it.value());
        firsts.insert(who.key(), own);
    }
    for (auto it = m_forgotten.cbegin(); it != m_forgotten.cend(); ++it)
        forgotten.insert(it.key(), it.value());
    for (auto it = m_revs.cbegin(); it != m_revs.cend(); ++it)
        revs.insert(it.key(), it.value());
    // Instances and players are said by number: a session is thirty letters, not a hundred.
    QStringList names;
    QHash<QString, int> numbers;
    const auto number = [&names, &numbers](const QString& name) {
        const auto have = numbers.constFind(name);
        if (have != numbers.cend())
            return *have;
        names.append(name);
        return *numbers.insert(name, static_cast<int>(names.size() - 1));
    };
    QJsonArray sessions, doubts, before;
    for (const Session& one : m_sessions)
        sessions.append(QJsonArray{ one.start, one.seconds, number(one.instance), number(one.origin), number(one.player), one.on, one.off });
    for (const Doubt& one : m_doubts)
        doubts.append(QJsonArray{ one.instance, one.name, one.origin, one.seconds });
    for (const auto& [pc, count] : m_before)
        before.append(QJsonArray{ pc, count });
    return QJsonDocument(QJsonObject{ { QStringLiteral("format"), 1 },
                                      { QStringLiteral("pc"), m_pc },
                                      { QStringLiteral("machine"), m_machine },
                                      { QStringLiteral("before"), before },
                                      { QStringLiteral("players"), QJsonArray::fromStringList(m_players) },
                                      { QStringLiteral("origins"), origins },
                                      { QStringLiteral("places"), places },
                                      { QStringLiteral("worlds"), worlds },
                                      { QStringLiteral("explained"), explained },
                                      { QStringLiteral("firsts"), firsts },
                                      { QStringLiteral("forgotten"), forgotten },
                                      { QStringLiteral("revs"), revs },
                                      { QStringLiteral("doubts"), doubts },
                                      { QStringLiteral("names"), QJsonArray::fromStringList(names) },
                                      { QStringLiteral("sessions"), sessions } })
        .toJson(QJsonDocument::Compact);
}

bool Ledger::read(const QByteArray& data)
{
    const QJsonObject object = QJsonDocument::fromJson(data).object();
    if (object.value(QLatin1String("format")).toInt() != 1 || !object.value(QLatin1String("sessions")).isArray())
        return false;
    Ledger out;
    const auto strings = [](const QJsonValue& value) {
        QStringList list;
        for (const QJsonValue& one : value.toArray())
            list.append(one.toString());
        return list;
    };
    const auto numbers = [&object](const char* key, auto& into) {
        const QJsonObject from = object.value(QLatin1String(key)).toObject();
        for (auto it = from.constBegin(); it != from.constEnd(); ++it)
            into.insert(it.key(), static_cast<typename std::decay_t<decltype(into)>::mapped_type>(whole(it.value())));
    };
    out.m_pc = object.value(QLatin1String("pc")).toString();
    out.m_machine = object.value(QLatin1String("machine")).toString();
    for (const QJsonValue& one : object.value(QLatin1String("before")).toArray())
        out.m_before.append({ one.toArray().at(0).toString(), static_cast<qsizetype>(whole(one.toArray().at(1))) });
    out.m_players = strings(object.value(QLatin1String("players")));
    const QJsonObject origins = object.value(QLatin1String("origins")).toObject();
    for (auto it = origins.constBegin(); it != origins.constEnd(); ++it) {
        const QJsonArray a = it.value().toArray();
        out.m_origins.insert(it.key(), { whole(a.at(0)), whole(a.at(1)), a.at(2).toString(), a.at(3).toString(), a.at(4).toString(), whole(a.at(5)), a.at(6).toInt() == 1 });
    }
    const QJsonObject places = object.value(QLatin1String("places")).toObject();
    for (auto it = places.constBegin(); it != places.constEnd(); ++it)
        out.m_places.insert(it.key(), it.value().toString());
    const QJsonObject worlds = object.value(QLatin1String("worlds")).toObject();
    for (auto who = worlds.constBegin(); who != worlds.constEnd(); ++who) {
        const QJsonObject own = who.value().toObject();
        QHash<QString, World>& into = out.m_worlds[who.key()];
        for (auto it = own.constBegin(); it != own.constEnd(); ++it) {
            const QJsonArray a = it.value().toArray();
            into.insert(it.key(), { whole(a.at(0)), whole(a.at(1)), a.at(2).toString(), countsOf(a.at(3)), whole(a.at(4)) });
        }
    }
    numbers("explained", out.m_explained);
    const QJsonObject firsts = object.value(QLatin1String("firsts")).toObject();
    for (auto who = firsts.constBegin(); who != firsts.constEnd(); ++who) {
        const QJsonObject own = who.value().toObject();
        for (auto it = own.constBegin(); it != own.constEnd(); ++it)
            out.m_firsts[who.key()].insert(it.key() == QLatin1String("any") ? QString() : it.key(), whole(it.value()));
    }
    numbers("forgotten", out.m_forgotten);
    numbers("revs", out.m_revs);
    for (const QJsonValue& one : object.value(QLatin1String("doubts")).toArray()) {
        const QJsonArray a = one.toArray();
        out.m_doubts.append({ a.at(0).toString(), a.at(1).toString(), a.at(2).toString(), whole(a.at(3)) });
    }
    const QStringList names = strings(object.value(QLatin1String("names")));
    for (const QJsonValue& one : object.value(QLatin1String("sessions")).toArray()) {
        const QJsonArray a = one.toArray();
        const Session session{ names.value(a.at(2).toInt()), names.value(a.at(3).toInt()), whole(a.at(0)), whole(a.at(1)), names.value(a.at(4).toInt()), whole(a.at(5)), whole(a.at(6)) };
        out.m_known.insert(keyOf(session.instance, session.start));
        out.m_sessions.append(session);
    }
    *this = std::move(out);
    return true;
}

}  // namespace Portal::Lifetime
