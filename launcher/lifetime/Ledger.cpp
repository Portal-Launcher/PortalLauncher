// SPDX-License-Identifier: GPL-3.0-only
#include "Ledger.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>
#include <limits>
#include <utility>

namespace Portal::Lifetime {

namespace {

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

// The time during which something was played, by month: two games at once are one. In UTC wherever the PC is: of two
// tellings of a month the larger one counts, and an evening must not be in June in one and in July in the other.
QMap<int, qint64> byMonth(QList<QPair<qint64, qint64>> spans)
{
    const QTimeZone zone(QTimeZone::UTC);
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

// Keep import metadata in the private ledger, out of profile totals and account updates.
Share Share::sessionsOnly() const
{
    Share out = *this;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    qint64 credited = 0;
    for (auto it = out.months.begin(); it != out.months.end(); ++it) {
        const QDate first(it.key() / 12, it.key() % 12 + 1, 1);
        const qint64 elapsed = first.startOfDay(QTimeZone::utc()).secsTo(now);
        const qint64 limit = std::clamp<qint64>(elapsed, 0, first.daysInMonth() * 86400LL);
        it.value() = std::clamp<qint64>(it.value(), 0, limit);
        credited += it.value();
    }
    out.on = std::clamp<qint64>(out.on, 0, credited);
    out.off = std::clamp<qint64>(out.off, 0, credited - out.on);
    for (Part& part : out.origins) {
        part.undated = 0;
        part.counter = part.dated;
        part.mine = std::clamp<qint64>(part.mine, 0, std::min(credited, part.dated));
        part.owned = false;
    }
    for (World& world : out.worlds)
        world.brought = 0;
    return out;
}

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
    return { { QStringLiteral("rev"), rev },         { QStringLiteral("from"), from },         { QStringLiteral("months"), monthsOut }, { QStringLiteral("origins"), originsOut },
             { QStringLiteral("worlds"), worldsOut }, { QStringLiteral("since"), since },       { QStringLiteral("last"), last },         { QStringLiteral("closed"), closed ? 1 : 0 }, { QStringLiteral("on"), on },
             { QStringLiteral("off"), off },         { QStringLiteral("firsts"), firstsOut } };
}

Share Share::fromJson(const QJsonObject& object)
{
    Share out;
    out.rev = object.value(QLatin1String("rev")).toInt();
    out.from = whole(object.value(QLatin1String("from")));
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
    out.last = whole(object.value(QLatin1String("last")));
    out.closed = object.value(QLatin1String("closed")).toInt() == 1;
    out.on = whole(object.value(QLatin1String("on")));
    out.off = whole(object.value(QLatin1String("off")));
    return out;
}

Share Share::merged(const Share& one, const Share& other)
{
    if (one.from != other.from)
        return one.from > other.from ? one : other;
    const Share& a = one.rev >= other.rev ? one : other;
    const Share& b = one.rev >= other.rev ? other : one;
    const bool level = a.rev == b.rev;
    // Which pack something is may change; the later of the two knows.
    const auto packOf = [&a, &b](const QString& mine, const QString& theirs) {
        if (mine.isEmpty() || theirs.isEmpty())
            return mine.isEmpty() ? theirs : mine;
        return a.last != b.last ? (a.last > b.last ? mine : theirs) : std::max(mine, theirs);
    };
    Share out = a;
    for (auto it = b.months.cbegin(); it != b.months.cend(); ++it)
        out.months[it.key()] = std::max(out.months.value(it.key()), it.value());
    for (auto it = b.origins.cbegin(); it != b.origins.cend(); ++it) {
        const auto have = out.origins.find(it.key());
        if (have == out.origins.end()) {
            out.origins.insert(it.key(), *it);
            continue;
        }
        if (level) {
            have->undated = std::max(have->undated, it->undated);
            have->counter = std::max(have->counter, it->counter);
            have->owned |= it->owned;
        }
        have->dated = std::max(have->dated, it->dated);
        have->mine = std::max(have->mine, it->mine);
        have->pack = packOf(have->pack, it->pack);
    }
    for (auto it = b.worlds.cbegin(); it != b.worlds.cend(); ++it) {
        const bool known = out.worlds.contains(it.key());
        World& have = out.worlds[it.key()];
        if (level || !known)
            have.brought = std::max(have.brought, it->brought);
        have.pack = packOf(have.pack, it->pack);
        most(have.counts, it->counts);
    }
    for (auto it = b.firsts.cbegin(); it != b.firsts.cend(); ++it)
        out.firsts[it.key()] = earlier(out.firsts.value(it.key()), it.value());
    out.since = earlier(out.since, b.since);
    out.last = std::max(out.last, b.last);
    out.closed |= b.closed;
    out.on = std::max(out.on, b.on);
    out.off = std::max(out.off, b.off);
    return out;
}

namespace {

struct OfOnePc {
    qint64 now = -1, before = -1;
};
// What every PC says of the same hours, by PC. The least of them counts; but each says it as it is now, and only what it
// knows no more is taken from an earlier name.
struct Said {
    QHash<QString, OfOnePc> by;
    void add(const QString& pc, qint64 n, bool closed)
    {
        OfOnePc& one = by[pc];
        qint64& have = closed ? one.before : one.now;
        have = have < 0 ? n : std::min(have, n);
    }
    qint64 least() const
    {
        qint64 out = -1;
        for (const OfOnePc& one : by) {
            const qint64 n = one.now >= 0 ? one.now : one.before;
            out = out < 0 ? n : std::min(out, n);
        }
        return std::max<qint64>(0, out);
    }
};

}  // namespace

Life lifeOf(const QHash<QString, Share>& shares)
{
    Life out;
    struct Sum {
        Said undated;
        qint64 counter = 0, dated = 0, mine = 0;
        bool owned = false;
        QString pack;
    };
    QHash<QString, Sum> origins;
    struct Carried {
        Said brought;
        QString pack;
        QHash<QString, double> counts;
    };
    QHash<QString, Carried> worlds;
    // Always in the same order, so that two PCs make the same of it.
    QStringList names = shares.keys();
    names.sort();
    QSet<QString> pcs;
    for (const QString& name : std::as_const(names)) {
        const Share share = shares.value(name);
        const QString pc = Ledger::pcOf(name);
        // Two PCs at the same moment are two people's worth of chairs, and rare; one PC is a union already.
        qint64 played = 0;
        for (auto it = share.months.cbegin(); it != share.months.cend(); ++it) {
            played += it.value();
            out.years[it.key() / 12] += it.value();
            out.months[it.key()] += it.value();
        }
        out.dated += played;
        if (played > 0 || !share.origins.isEmpty())
            pcs.insert(pc);
        out.since = earlier(out.since, share.since);
        for (auto it = share.firsts.cbegin(); it != share.firsts.cend(); ++it)
            out.firsts[it.key()] = earlier(out.firsts.value(it.key()), it.value());
        out.on += share.on;
        out.off += share.off;
        for (auto it = share.origins.cbegin(); it != share.origins.cend(); ++it) {
            Sum& have = origins[it.key()];
            have.undated.add(pc, it->undated, share.closed);
            have.counter = std::max(have.counter, it->counter);
            have.dated += it->dated;
            have.mine += it->mine;
            have.owned |= it->owned;
            if (have.pack.isEmpty())
                have.pack = it->pack;
        }
        for (auto it = share.worlds.cbegin(); it != share.worlds.cend(); ++it) {
            Carried& have = worlds[it.key()];
            // Where it was played, it brought nothing.
            have.brought.add(pc, it->brought, share.closed);
            if (have.pack.isEmpty())
                have.pack = it->pack;
            most(have.counts, it->counts);
        }
    }
    for (const Sum& one : std::as_const(origins)) {
        // What the counter has beyond every session anybody wrote down.
        const qint64 before = one.owned ? std::max(one.undated.least(), one.counter - one.dated) : 0;
        out.undated += before;
        if (!one.pack.isEmpty() && one.mine + before > 0)
            out.packs[one.pack] += one.mine + before;
    }
    for (const Carried& one : std::as_const(worlds)) {
        const qint64 brought = one.brought.least();
        out.worlds += brought;
        sum(out.counts, one.counts);
        if (!one.pack.isEmpty()) {
            sum(out.packCounts[one.pack], one.counts);
            if (brought > 0)
                out.packs[one.pack] += brought;
        }
    }
    out.pcs = static_cast<int>(pcs.size());
    out.total = out.dated + out.undated + out.worlds;
    return out;
}

namespace {

// Takes off `from` what `whole` has more than `rest`, and what is nothing then.
template <typename Map>
void takeOff(Map& from, const Map& whole, const Map& rest)
{
    for (auto it = whole.cbegin(); it != whole.cend(); ++it) {
        const auto less = it.value() - rest.value(it.key());
        const auto there = from.find(it.key());
        if (less <= 0 || there == from.end())
            continue;
        if (there.value() > less)
            there.value() -= less;
        else
            from.erase(there);
    }
}

qint64 less(qint64 from, qint64 whole, qint64 rest)
{
    return std::max<qint64>(0, from - std::max<qint64>(0, whole - rest));
}

}  // namespace

Life lifeWithout(Life all, const Life& whole, const Life& rest)
{
    all.dated = less(all.dated, whole.dated, rest.dated);
    all.undated = less(all.undated, whole.undated, rest.undated);
    all.worlds = less(all.worlds, whole.worlds, rest.worlds);
    all.on = less(all.on, whole.on, rest.on);
    all.off = less(all.off, whole.off, rest.off);
    all.total = all.dated + all.undated + all.worlds;
    takeOff(all.years, whole.years, rest.years);
    takeOff(all.months, whole.months, rest.months);
    takeOff(all.packs, whole.packs, rest.packs);
    takeOff(all.counts, whole.counts, rest.counts);
    for (auto it = all.packCounts.begin(); it != all.packCounts.end(); ++it)
        takeOff(it.value(), whole.packCounts.value(it.key()), rest.packCounts.value(it.key()));
    return all;
}

// ---- the ledger

QString ownerTag(const QString& player)
{
    if (player.isEmpty() || player == QLatin1String("-"))
        return player;
    return QString::fromLatin1(QCryptographicHash::hash("portal life " + player.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
}

void Ledger::closeName(qint64 until)
{
    m_before.append({ m_pc, m_before.isEmpty() ? until : std::max(until, m_before.last().second) });
}

QStringList Ledger::names() const
{
    QStringList out{ m_pc };
    for (const auto& [name, until] : m_before)
        out << name << QString::number(until);
    return out;
}

void Ledger::onMachine(const QString& machine, const QStringList& names)
{
    const QString name = names.value(0);
    const auto takeBefore = [this, &names] {
        m_before.clear();
        for (qsizetype i = 1; i + 1 < names.size(); i += 2)
            m_before.append({ names.at(i), names.at(i + 1).toLongLong() });
    };
    if (!m_pc.isEmpty() && m_machine == machine) {
        if (names.size() > this->names().size() && pcOf(name) == pcOf(m_pc)) {
            takeBefore();
            m_pc = name;
        }
        return;
    }
    if (m_pc.isEmpty()) {
        takeBefore();
    } else {
        qint64 last = 0;
        for (const Session& session : std::as_const(m_sessions))
            last = std::max(last, session.start);
        closeName(last);
    }
    // Back on a PC it was on before: what was played there then has that name already.
    const bool taken = name.isEmpty() || std::any_of(m_before.cbegin(), m_before.cend(), [&name](const auto& one) { return one.first == name; });
    m_pc = taken ? QUuid::createUuid().toString(QUuid::Id128).left(12) : name;
    m_machine = machine;
}

bool Ledger::catchUp(const QString& player, const Share& there)
{
    bool changed = there.from > m_forgotten.value(player);
    forget(player, there.from);
    if (there.from == m_forgotten.value(player) && !there.months.isEmpty()) {
        const QMap<int, qint64> here = shares(player, true).value(m_pc).months;
        for (auto it = there.months.cbegin(); it != there.months.cend(); ++it) {
            if (it.value() <= here.value(it.key()))
                continue;
            // What began after the last thing the account has is news to it. Of anybody else who plays here nobody knows
            // what their account has, so theirs all stays under the old name.
            qint64 until = there.last;
            for (const Session& session : std::as_const(m_sessions)) {
                if (session.player != player || there.last <= 0)
                    until = std::max(until, session.start);
            }
            closeName(until);
            m_pc = pcOf(m_pc) + QLatin1Char('-') + QUuid::createUuid().toString(QUuid::Id128).left(6);
            changed = true;
            break;
        }
    }
    if (there.rev <= m_revs.value(player))
        return changed;
    for (auto it = m_origins.begin(); it != m_origins.end(); ++it) {
        const auto known = there.origins.constFind(it.key().left(16));
        if (it->owner != player || known == there.origins.cend() || known->undated >= it->undated)
            continue;
        it->undated = known->undated;
        it->beyond = std::min(it->beyond, known->undated);
        it->counter = std::min(it->counter, known->undated + datedIn(it.key()));
    }
    QHash<QString, World>& worlds = m_worlds[player];
    for (auto it = worlds.begin(); it != worlds.end(); ++it) {
        if (const auto known = there.worlds.constFind(it.key()); known != there.worlds.cend())
            it->brought = std::min(it->brought, known->brought);
    }
    m_revs[player] = there.rev;
    return true;
}

qint64 Ledger::datedIn(const QString& origin) const
{
    qint64 out = 0;
    for (const Session& session : m_sessions)
        out += session.origin == origin ? session.seconds : 0;
    return out;
}

void Ledger::setPlayers(const QStringList& players)
{
    m_players = players;
    for (const QString& player : players) {
        if (!m_everyone.contains(player))
            m_everyone.append(player);
    }
    // Whoever is left is not whoever played: an account that was taken off this PC takes no hours along, and leaves none.
    const QString player = only();
    if (player.isEmpty())
        return;
    for (Origin& origin : m_origins) {
        if (origin.owner.isEmpty())
            origin.owner = player;
    }
    for (Session& session : m_sessions) {
        if (session.player.isEmpty())
            session.player = player;
    }
}

QString Ledger::only() const
{
    return m_everyone.size() == 1 && m_players == m_everyone ? m_everyone.first() : QString();
}

void Ledger::tookBack()
{
    for (const QString& player : std::as_const(m_everyone))
        m_revs[player] += 1;
}

bool Ledger::knows(const QString& instance, const QString& uuid, const QString& origin)
{
    const auto place = m_places.find(instance);
    if (place == m_places.end())
        return false;
    // One that says what it is stays that, whatever ID the launcher gave it since.
    if (origin == place->origin || uuid == place->uuid || place->uuid.isEmpty())
        return true;
    m_places.erase(place);
    m_doubts.removeIf([&instance](const Doubt& doubt) { return doubt.instance == instance; });
    return false;
}

QList<Mark> Ledger::look(const QList<Seen>& given, qint64 now)
{
    QList<Seen> instances = given;
    for (Seen& seen : instances) {
        if (seen.first < 0 || m_places.contains(seen.instance))
            continue;
        qint64 since = 0;
        for (const Session& session : std::as_const(m_sessions)) {
            if (session.instance == seen.instance && session.origin.isEmpty() && session.start >= seen.firstAt)
                since += session.seconds;
        }
        seen.counter = std::min(seen.counter, seen.first + since);
    }
    QHash<QString, QSet<QString>> worldsOf;  // by origin
    for (const auto& ofPlayer : std::as_const(m_worlds)) {
        for (auto it = ofPlayer.cbegin(); it != ofPlayer.cend(); ++it)
            worldsOf[it->origin].insert(it.key());
    }
    const auto datedByOrigin = [this] {
        QHash<QString, qint64> out;
        for (const Session& session : std::as_const(m_sessions))
            out[session.origin] += session.seconds;
        return out;
    };
    // Without what is only asked about.
    const auto counterOf = [this](const Seen& seen) {
        qint64 counter = seen.counter;
        for (const Doubt& doubt : std::as_const(m_doubts)) {
            if (doubt.instance == seen.instance)
                counter -= doubt.seconds;
        }
        return std::max<qint64>(0, counter);
    };

    // The one with the most on its counter first: a copy has less than what it was made from, or grew from it.
    QList<const Seen*> unknown;
    QHash<QString, qint64> dated = datedByOrigin();
    for (const Seen& seen : std::as_const(instances)) {
        const QString place = knows(seen.instance, seen.uuid, seen.origin) ? originOf(seen.instance) : QString();
        const auto origin = m_origins.find(place);
        if (place.isEmpty() || (!seen.origin.isEmpty() && seen.origin != place) || origin == m_origins.end()) {
            unknown.append(&seen);
            continue;
        }
        worldsOf[place] |= seen.worlds;
        origin->counter = std::max(origin->counter, std::min(counterOf(seen), origin->beyond + dated.value(place)));
    }
    std::stable_sort(unknown.begin(), unknown.end(), [](const Seen* a, const Seen* b) { return a->counter > b->counter; });

    const QString owner = only();
    const auto whose = [this](const QString& tag, const QString& otherwise) {
        if (tag.isEmpty())
            return otherwise;
        for (const QString& player : std::as_const(m_players)) {
            if (ownerTag(player) == tag)
                return player;
        }
        return QStringLiteral("-");
    };
    // Those whose counter says something that is not known yet.
    QSet<QString> telling;
    for (const Seen* seen : std::as_const(unknown)) {
        // Sessions that have an origin were another instance's in the same folder.
        QList<Session> played;
        qint64 own = 0;
        for (const Session& session : std::as_const(m_sessions)) {
            if (session.instance != seen->instance || !session.origin.isEmpty())
                continue;
            played.append(session);
            own += session.seconds;
        }
        m_doubts.removeIf([seen](const Doubt& doubt) { return doubt.instance == seen->instance; });
        const qint64 undated = std::max<qint64>(0, seen->counter - own);
        const auto lower = [this](Origin& origin, qint64 to) {
            if (to >= origin.undated)
                return;
            origin.undated = to;
            tookBack();
        };
        bool tells = true;
        QString id = seen->origin;
        if (id == kUnknownOrigin) {
            id = QUuid::createUuid().toString(QUuid::Id128);
            if (undated >= kWorthAsking)
                m_doubts.append({ seen->instance, seen->name, {}, undated });
            m_origins.insert(id, { undated >= kWorthAsking ? 0 : undated, 0, owner, seen->name, seen->pack, now, false, 0 });
        } else if (!id.isEmpty()) {
            // It says itself what it is, here or on another PC.
            const auto have = m_origins.find(id);
            const qint64 said = std::max<qint64>(0, seen->undated);
            if (have == m_origins.end()) {
                const QString who = whose(seen->owner, owner);
                // The same here: what is beyond that was played where this PC was not, by them or by a friend.
                const qint64 more = seen->counter - said - own;
                const bool ask = more >= kWorthAsking && who != QLatin1String("-");
                if (ask)
                    m_doubts.append({ seen->instance, seen->name, {}, more });
                // Its counter at once: a copy of it that comes next is measured against it.
                m_origins.insert(id, { said, seen->counter - (ask ? more : 0), who, seen->name, seen->pack, now, true, 0 });
            } else {
                lower(*have, said);
                // Hours beyond those that are known here were played somewhere else, by whoever had it.
                tells = false;
                qint64 more = seen->counter - std::max(have->counter, have->beyond + dated.value(id)) - own;
                // Two copies of it have the same ones: what is asked about one is not asked about the other.
                for (const Doubt& doubt : std::as_const(m_doubts))
                    more -= doubt.origin.isEmpty() && originOf(doubt.instance) == id ? doubt.seconds : 0;
                if (more >= kWorthAsking && have->owner != QLatin1String("-"))
                    m_doubts.append({ seen->instance, seen->name, {}, more });
            }
        } else if (id = seen->uuid; m_origins.contains(id)) {
            // A copy made by hand, or a backup put back.
            lower(m_origins[id], undated);
        } else {
            if (id.isEmpty())
                id = QUuid::createUuid().toString(QUuid::Id128);
            QString proven, likely;
            // The one with less on its counter can still be the original: its copy was played on for longer.
            for (Session& session : played)
                session.origin = id;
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
                lower(m_origins[id], undated);
            } else {
                // The larger one counts; this one waits for somebody to say that it is not a copy.
                if (!likely.isEmpty())
                    m_doubts.append({ seen->instance, seen->name, likely, undated });
                m_origins.insert(id, { likely.isEmpty() ? undated : 0, 0, owner, seen->name, seen->pack, now, false, 0 });
            }
        }
        m_places.insert(seen->instance, { id, seen->uuid });
        if (tells)
            telling.insert(seen->instance);
        worldsOf[id] |= seen->worlds;
        for (Session& session : m_sessions) {
            if (session.origin.isEmpty() && session.instance == seen->instance)
                session.origin = id;
        }
    }

    if (!unknown.isEmpty())
        dated = datedByOrigin();
    for (const Seen& seen : std::as_const(instances)) {
        Origin& origin = m_origins[originOf(seen.instance)];
        if (telling.contains(seen.instance))
            origin.counter = std::max(origin.counter, counterOf(seen));
        m_places[seen.instance].uuid = seen.uuid;
        if (!seen.name.isEmpty())
            origin.name = seen.name;
        if (!seen.pack.isEmpty())
            origin.pack = seen.pack;
    }
    for (const Seen& seen : std::as_const(instances)) {
        if (!telling.contains(seen.instance))
            continue;
        const QString id = originOf(seen.instance);
        Origin& origin = m_origins[id];
        origin.beyond = std::max(origin.beyond, origin.counter - dated.value(id));
        // What the counter has that no session of any copy explains was there before the history. Not for one that came
        // from another PC: its sessions are there.
        if (!origin.foreign)
            origin.undated = std::max(origin.undated, origin.beyond);
    }
    QList<Mark> marks;
    for (const Seen& seen : std::as_const(instances)) {
        const QString id = originOf(seen.instance);
        const Origin& origin = m_origins[id];
        // Whose it is stays as it was said: a pack from somebody else is not renamed by being here.
        const bool named = !origin.foreign && seen.owner != ownerTag(origin.owner);
        if (seen.origin != id || seen.undated != origin.undated || named)
            marks.append({ seen.instance, id, origin.undated, ownerTag(origin.owner) });
    }
    return marks;
}

bool Ledger::add(Session session)
{
    if (session.player.isEmpty())
        session.player = only();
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
        session.origin = originOf(session.instance);
    m_known.insert(key);
    m_sessions.append(session);
    return true;
}

bool Ledger::passOver(const QString& instance, const QString& uuid, qint64 start)
{
    Uncounted& one = m_uncounted[instance];
    const Uncounted before = one;
    one.uuid = uuid;
    one.until = std::max(one.until, start);
    return !(one == before);
}

bool Ledger::passedOver(const QString& instance, const QString& uuid, qint64 start) const
{
    const auto one = m_uncounted.constFind(instance);
    return one != m_uncounted.cend() && start <= one->until && (uuid.isEmpty() || uuid != one->uuid);
}

void Ledger::look(const QList<Folder>& folders, qint64 now)
{
    // One world that was not known, and every folder it lies in.
    struct Arrival {
        const WorldSeen* world = nullptr;  // the one furthest on
        QString origin;                    // where that is
        QStringList origins;
        bool alone = false;
        qint64 left = 0;
    };
    QHash<QString, QHash<QString, Arrival>> arrived;  // player -> lineage
    const auto account = [](const QString& player, const QString& origin) { return QString(player + QLatin1Char('|') + origin); };

    for (const Folder& folder : folders) {
        for (const WorldSeen& world : folder.worlds) {
            if (world.lineage.isEmpty() || world.player.isEmpty())
                continue;
            QHash<QString, World>& worlds = m_worlds[world.player];
            // Known from before anything in it was dated: it goes on under its first day. The old name stays, with
            // nothing to it, so that another PC that has only that one does not count it again.
            if (const auto old = worlds.find(world.bare); old != worlds.end() && world.bare != world.lineage && !worlds.contains(world.lineage) &&
                                                          !old->origin.isEmpty() && world.clock >= old->clock) {
                const World moved = std::exchange(*old, World{ 0, old->clock, {}, {}, old->seen, 0, {} });
                worlds.insert(world.lineage, moved);
                worlds[world.lineage].bare = world.bare;
                m_revs[world.player] += 1;
            }
            const auto have = worlds.find(world.lineage);
            if (have != worlds.end()) {
                // An old state of one that has a date by now.
                if (have->origin.isEmpty())
                    continue;
                if (world.clock > have->clock) {
                    // Somewhere Portal does not play, the clock is all there is, and it goes on. Anywhere else the
                    // history has those hours, and this world is where they went.
                    if (!folder.alone)
                        m_explained[account(world.player, folder.origin)] += world.clock - have->clock;
                    else if (have->origin == folder.origin)
                        have->brought += world.clock - have->clock;
                    have->clock = world.clock;
                }
                most(have->counts, world.counts);
                continue;
            }
            if (world.bare == world.lineage && std::any_of(worlds.cbegin(), worlds.cend(), [&world](const World& one) { return one.bare == world.lineage && one.clock >= world.clock; }))
                continue;
            Arrival& one = arrived[world.player][world.lineage];
            if (!one.world || world.clock > one.world->clock) {
                one.world = &world;
                one.origin = folder.origin;
            }
            one.alone |= folder.alone;
            if (!folder.alone && !one.origins.contains(folder.origin))
                one.origins.append(folder.origin);
        }
    }

    for (auto who = arrived.begin(); who != arrived.end(); ++who) {
        const QString player = who.key();
        // A world and an older state of it from before it had a date are one.
        for (auto it = who->begin(); it != who->end();) {
            Arrival* later = nullptr;
            for (auto other = who->begin(); other != who->end(); ++other) {
                if (other.key() != it.key() && other->world->bare == it.key() && other->world->clock >= it->world->clock && (!later || other->world->clock > later->world->clock))
                    later = &other.value();
            }
            if (!later) {
                ++it;
                continue;
            }
            for (const QString& origin : std::as_const(it->origins)) {
                if (!later->origins.contains(origin))
                    later->origins.append(origin);
            }
            it = who->erase(it);
        }
        QList<Arrival> order = who->values();
        std::sort(order.begin(), order.end(), [](const Arrival& a, const Arrival& b) {
            return a.world->clock != b.world->clock ? a.world->clock > b.world->clock : a.world->lineage < b.world->lineage;
        });

        // The time of this player that counts already, by origin; what nobody has a name for may be theirs.
        QHash<QString, qint64> dated, before, mine;
        for (const Session& session : std::as_const(m_sessions)) {
            dated[session.origin] += session.seconds;
            if (session.player == player || session.player.isEmpty())
                mine[session.origin] += session.seconds;
        }
        for (auto it = m_origins.cbegin(); it != m_origins.cend(); ++it) {
            if (it->owner == player || it->owner.isEmpty())
                before.insert(it.key(), std::max(it->undated, it->counter - dated.value(it.key())));
        }
        for (const Doubt& doubt : std::as_const(m_doubts))
            before[originOf(doubt.instance)] += doubt.seconds;
        const auto room = [&](const QString& origin) {
            return std::max<qint64>(0, before.value(origin) + mine.value(origin) - m_explained.value(account(player, origin)));
        };
        const auto asked = [&](const QString& origin) { return account(player, QLatin1Char('?') + origin); };

        // First what the instances a world lies in account for, for every world, and only then what is left.
        for (Arrival& one : order) {
            one.left = one.world->clock;
            for (const QString& origin : std::as_const(one.origins)) {
                const qint64 covered = std::min(room(origin), one.left);
                m_explained[account(player, origin)] += covered;
                one.left -= covered;
                // Begun here, after Portal knew this instance: every hour of it is in the history, and a clock that says
                // more was made to run faster.
                const qint64 seen = m_origins.value(origin).seen;
                if (one.world->first > 0 && seen > 0 && one.world->first >= seen)
                    one.left = 0;
            }
            // Nobody plays longer than there was time to.
            if (one.world->first > 0 && one.world->last > one.world->first)
                one.left = std::min(one.left, (one.world->last - one.world->first) / 1000 + 3600);
        }
        QStringList everywhere = before.keys() + mine.keys();
        everywhere.sort();
        everywhere.removeDuplicates();
        // Where else each may have been played, and for how long at most.
        QHash<const WorldSeen*, QList<QPair<QString, qint64>>> elsewhere;
        for (const Arrival& one : std::as_const(order)) {
            const WorldSeen& world = *one.world;
            if (one.left > 0) {
                // It may have been played in an instance it was moved out of, or in one that is gone. Only what could
                // have been: a world somebody last played years before a session was not played in it.
                const bool says = world.first > 0 && world.last > world.first;
                QHash<QString, qint64> then = mine;
                if (says) {
                    then.clear();
                    for (const Session& session : std::as_const(m_sessions)) {
                        if ((session.player == player || session.player.isEmpty()) && session.start + session.seconds * 1000 >= world.first && session.start <= world.last)
                            then[session.origin] += session.seconds;
                    }
                }
                for (const QString& origin : std::as_const(everywhere)) {
                    if (one.origins.contains(origin))
                        continue;
                    const qint64 seen = m_origins.value(origin).seen;
                    const qint64 longAgo = says && seen > 0 && world.first >= seen ? 0 : before.value(origin);
                    if (const qint64 atMost = longAgo + then.value(origin); atMost > 0)
                        elsewhere[&world].append({ origin, atMost });
                }
            }
        }
        // The one with the fewest places it can be from first: one that can be from anywhere takes what is left.
        std::stable_sort(order.begin(), order.end(), [&elsewhere](const Arrival& a, const Arrival& b) { return elsewhere.value(a.world).size() < elsewhere.value(b.world).size(); });
        for (const Arrival& one : std::as_const(order)) {
            const WorldSeen& world = *one.world;
            qint64 left = one.left, perhaps = 0;
            // Each hour is asked about once, and only as an hour of where it was played: two worlds that were moved out
            // of the same instance were played there one after the other.
            const QList<QPair<QString, qint64>> places = elsewhere.value(one.world);
            for (const auto& [origin, atMost] : places) {
                const qint64 free = room(origin) - m_explained.value(asked(origin));
                const qint64 there = std::clamp<qint64>(std::min(free, atMost), 0, left);
                if (there <= 0)
                    continue;
                m_explained[asked(origin)] += there;
                perhaps += there;
                left -= there;
            }
            m_worlds[player].insert(world.lineage, { left >= 60 ? left : 0, world.clock, one.origin, world.counts, now, perhaps >= 60 ? perhaps : 0, world.bare });
        }
    }
}

qint64 Ledger::perhaps(const QString& player) const
{
    qint64 out = 0;
    const QHash<QString, World> worlds = m_worlds.value(player);
    for (const World& world : worlds)
        out += world.perhaps;
    return out >= kWorthAsking ? out : 0;
}

void Ledger::countPerhaps(const QString& player)
{
    for (World& world : m_worlds[player])
        world.brought += std::exchange(world.perhaps, 0);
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

std::optional<Mark> Ledger::countDoubt(const QString& instance, qint64 seconds)
{
    for (qsizetype i = 0; i < m_doubts.size(); ++i) {
        if (m_doubts.at(i).instance != instance)
            continue;
        const qint64 counted = std::clamp<qint64>(seconds, 0, m_doubts.takeAt(i).seconds);
        const QString id = originOf(instance);
        Origin& origin = m_origins[id];
        origin.undated += counted;
        origin.counter += counted;
        origin.beyond += counted;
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

QHash<QString, Share> Ledger::shares(const QString& player, bool told, const QSet<QString>& hidden) const
{
    QHash<QString, Share> out;
    // A copy and what it was made from are one origin. Its worlds go only when nothing that is shown has it.
    QSet<QString> gone, shown;
    if (!hidden.isEmpty()) {
        for (auto it = m_places.cbegin(); it != m_places.cend(); ++it)
            (hidden.contains(it.key()) ? gone : shown).insert(it->origin);
        gone.subtract(shown);
    }
    const qint64 after = told ? m_forgotten.value(player) : 0;
    // The sessions that began after `from`, up to and with `to`.
    const auto make = [&](qint64 from, qint64 to, bool here) {
        Share share;
        share.rev = m_revs.value(player);
        share.from = after;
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
        const qint64 latest = QDateTime::currentMSecsSinceEpoch() + 60000;
        for (const Session& session : m_sessions) {
            if (hidden.contains(session.instance) || session.start <= from || session.start > to || session.seconds > (latest - session.start) / 1000)
                continue;
            by[session.origin].first += session.seconds;
            if (session.player != player || session.start < after)
                continue;
            by[session.origin].second += session.seconds;
            spans.append({ session.start, session.start + session.seconds * 1000 });
            share.on += session.on;
            share.off += session.off;
            share.since = earlier(share.since, session.start);
            share.last = std::max(share.last, session.start);
        }
        share.months = byMonth(spans);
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
                if (it->seen >= after && !gone.contains(it->origin))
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
    qint64 at = 0;
    for (qsizetype i = 0; i < m_before.size(); ++i) {
        const auto& [pc, until] = m_before.at(i);
        Share share = make(at, until, false);
        share.closed = pcOf(pc) == pcOf(m_pc);
        for (qsizetype later = i + 1; later < m_before.size(); ++later)
            share.closed |= pcOf(pc) == pcOf(m_before.at(later).first);
        out.insert(pc, share);
        at = std::max(at, until);
    }
    out.insert(m_pc, make(at, std::numeric_limits<qint64>::max(), true));
    return out;
}

// ---- on disk

QByteArray Ledger::toBytes() const
{
    QJsonObject origins, places, uncounted, worlds, explained, firsts, forgotten, revs;
    for (auto it = m_origins.cbegin(); it != m_origins.cend(); ++it)
        origins.insert(it.key(), QJsonArray{ it->undated, it->counter, it->owner, it->name, it->pack, it->seen, it->foreign ? 1 : 0, it->beyond });
    for (auto it = m_places.cbegin(); it != m_places.cend(); ++it)
        places.insert(it.key(), QJsonArray{ it->origin, it->uuid });
    for (auto it = m_uncounted.cbegin(); it != m_uncounted.cend(); ++it)
        uncounted.insert(it.key(), QJsonArray{ it->uuid, it->until });
    for (auto who = m_worlds.cbegin(); who != m_worlds.cend(); ++who) {
        QJsonObject own;
        for (auto it = who->cbegin(); it != who->cend(); ++it)
            own.insert(it.key(), QJsonArray{ it->brought, it->clock, it->origin, countsJson(it->counts), it->seen, it->perhaps, it->bare });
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
    for (const auto& [pc, until] : m_before)
        before.append(QJsonArray{ pc, until });
    return QJsonDocument(QJsonObject{ { QStringLiteral("format"), 2 },
                                      { QStringLiteral("pc"), m_pc },
                                      { QStringLiteral("machine"), m_machine },
                                      { QStringLiteral("before"), before },
                                      { QStringLiteral("players"), QJsonArray::fromStringList(m_players) },
                                      { QStringLiteral("everyone"), QJsonArray::fromStringList(m_everyone) },
                                      { QStringLiteral("origins"), origins },
                                      { QStringLiteral("places"), places },
                                      { QStringLiteral("uncounted"), uncounted },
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
    if (object.value(QLatin1String("format")).toInt() != 2 || !object.value(QLatin1String("sessions")).isArray())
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
    for (const QJsonValue& one : object.value(QLatin1String("before")).toArray()) {
        // Before the first test build that wrote a time here it was a count.
        if (whole(one.toArray().at(1)) < 1000000000000)
            continue;
        out.m_before.append({ one.toArray().at(0).toString(), whole(one.toArray().at(1)) });
    }
    out.m_players = strings(object.value(QLatin1String("players")));
    out.m_everyone = strings(object.value(QLatin1String("everyone")));
    const QJsonObject origins = object.value(QLatin1String("origins")).toObject();
    for (auto it = origins.constBegin(); it != origins.constEnd(); ++it) {
        const QJsonArray a = it.value().toArray();
        out.m_origins.insert(it.key(), { whole(a.at(0)), whole(a.at(1)), a.at(2).toString(), a.at(3).toString(), a.at(4).toString(), whole(a.at(5)), a.at(6).toInt() == 1, whole(a.at(7)) });
    }
    const QJsonObject places = object.value(QLatin1String("places")).toObject();
    for (auto it = places.constBegin(); it != places.constEnd(); ++it)
        out.m_places.insert(it.key(), { it.value().toArray().at(0).toString(), it.value().toArray().at(1).toString() });
    const QJsonObject uncounted = object.value(QLatin1String("uncounted")).toObject();
    for (auto it = uncounted.constBegin(); it != uncounted.constEnd(); ++it)
        out.m_uncounted.insert(it.key(), { it.value().toArray().at(0).toString(), whole(it.value().toArray().at(1)) });
    const QJsonObject worlds = object.value(QLatin1String("worlds")).toObject();
    for (auto who = worlds.constBegin(); who != worlds.constEnd(); ++who) {
        const QJsonObject own = who.value().toObject();
        QHash<QString, World>& into = out.m_worlds[who.key()];
        for (auto it = own.constBegin(); it != own.constEnd(); ++it) {
            const QJsonArray a = it.value().toArray();
            into.insert(it.key(), { whole(a.at(0)), whole(a.at(1)), a.at(2).toString(), countsOf(a.at(3)), whole(a.at(4)), whole(a.at(5)), a.at(6).toString() });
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
