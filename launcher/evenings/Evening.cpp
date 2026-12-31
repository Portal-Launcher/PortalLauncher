// SPDX-License-Identifier: GPL-3.0-only
#include "Evening.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <utility>

#include "portalaccount/PlaySession.h"
#include "shots/ShotLog.h"

namespace Portal::Evenings {

namespace {

// A Realms address comes this soon after Realms itself wrote to the log.
constexpr qint64 kRealmsWithin = 15 * 1000;
// Less than this in a place was the wrong door.
constexpr qint64 kWorthNoting = 10;
constexpr qint64 kDay = 24 * 3600'000ll;
// The next log begins this soon after the last one ended when the game only started a new file, as it does at midnight.
constexpr qint64 kSameGame = 10 * 60 * 1000;

QString keyOf(const QString& instance, qint64 start)
{
    return instance + QLatin1Char('@') + QString::number(start);
}

QString plain(const QString& id)
{
    return QString(id).remove(QLatin1Char('-')).toLower();
}

const QList<QPair<Place::Kind, QString>>& kindNames()
{
    static const QList<QPair<Place::Kind, QString>> names{ { Place::Kind::World, QStringLiteral("world") },
                                                            { Place::Kind::Server, QStringLiteral("server") },
                                                            { Place::Kind::Friend, QStringLiteral("friend") },
                                                            { Place::Kind::Realms, QStringLiteral("realms") } };
    return names;
}

QString nameOf(Place::Kind kind)
{
    for (const auto& [one, name] : kindNames()) {
        if (one == kind)
            return name;
    }
    return {};
}

std::optional<Place::Kind> kindOf(const QString& name)
{
    for (const auto& [kind, one] : kindNames()) {
        if (one == name)
            return kind;
    }
    return {};
}

// Puts the same place, or the same person, together. The longest first.
void gather(QList<Place>& into, const Place& place)
{
    const auto there = std::find_if(into.begin(), into.end(), [&place](const Place& one) { return one.same(place); });
    if (there == into.end()) {
        into.append(place);
        return;
    }
    there->seconds += place.seconds;
    there->from = std::min(there->from, place.from);
}

void gather(QList<Person>& into, const Person& person)
{
    const auto there = std::find_if(into.begin(), into.end(), [&person](const Person& one) { return one.id == person.id; });
    if (there == into.end()) {
        into.append(person);
        return;
    }
    there->seconds += person.seconds;
    there->from = there->from == 0 ? person.from : std::min(there->from, person.from);
    there->to = std::max(there->to, person.to);
    if (!person.name.isEmpty())
        there->name = person.name;
}

template <typename T>
void longestFirst(QList<T>& list)
{
    std::stable_sort(list.begin(), list.end(), [](const T& a, const T& b) { return a.seconds > b.seconds; });
}

void setSeconds(QJsonObject& into, const char* key, qint64 value)
{
    into.insert(QLatin1String(key), static_cast<double>(value));
}

qint64 whole(const QJsonValue& value)
{
    return static_cast<qint64>(value.toDouble());
}

}  // namespace

// ---- one game

void Track::setOwn(const QSet<QString>& ids, const QStringList& names)
{
    m_own.clear();
    m_ownNames.clear();
    for (const QString& id : ids)
        m_own.insert(plain(id));
    for (const QString& name : names)
        m_ownNames.insert(name.toLower());
}

bool Track::telling(const QString& line)
{
    static const QList<QLatin1String> words{ QLatin1String("Starting integrated"), QLatin1String("Connecting to "), QLatin1String("Saving chunks for level"), QLatin1String("Stopping s"),
                                             QLatin1String("lient disconnected"), QLatin1String("Disconnecting from"), QLatin1String("Couldn't connect"), QLatin1String("joined the game"),
                                             QLatin1String("left the game"), QLatin1String("ealms"), QLatin1String("LWJGL"), QLatin1String("UUID of player"), QLatin1String("PORTAL_PLAYER") };
    return std::any_of(words.cbegin(), words.cend(), [&line](QLatin1String word) { return line.contains(word); });
}

void Track::leave(qint64 at)
{
    if (!m_stays.isEmpty() && m_stays.last().to == 0)
        m_stays.last().to = std::max(at, m_stays.last().place.from);
    for (Seen& one : m_people) {
        if (!one.spans.isEmpty() && one.spans.last().open) {
            one.spans.last().open = false;
            one.spans.last().to = std::max(at, one.spans.last().from);
        }
    }
}

void Track::enter(const Place& place, qint64 at)
{
    leave(at);
    Stay stay;
    stay.place = place;
    stay.place.from = at;
    m_stays.append(stay);
}

bool Track::inOwnWorld() const
{
    return !m_stays.isEmpty() && m_stays.last().to == 0 && m_stays.last().place.kind == Place::Kind::World;
}

Track::Heard Track::line(const QString& line, qint64 at)
{
    using Says = PortalAccount::LogLine::Says;
    const PortalAccount::LogLine said = PortalAccount::readLogLine(line);
    switch (said.says) {
        case Says::Window:
            leave(at);
            return {};
        case Says::OwnWorld:
            enter({ Place::Kind::World, {}, {}, {}, 0, 0 }, at);
            return {};
        case Says::Player:
            sees(said.what, line.section(QLatin1Char(' '), 2, 2), at);
            return {};
        case Says::Realms:
            m_realmsAt = at;
            if (!said.what.isEmpty())
                enter({ Place::Kind::Realms, {}, {}, {}, 0, 0 }, at);
            return {};
        case Says::Connecting: {
            QString literal = said.what;
            if (literal.startsWith(QLatin1Char('[')) && literal.endsWith(QLatin1Char(']')))
                literal = literal.mid(1, literal.size() - 2);
            // A friend's world comes in through this PC.
            if (literal == QLatin1String("127.0.0.1"))
                enter({ Place::Kind::Friend, {}, {}, {}, 0, 0 }, at);
            else if (!QHostAddress(literal).isNull() && m_realmsAt >= 0 && at - m_realmsAt <= kRealmsWithin)
                enter({ Place::Kind::Realms, {}, {}, {}, 0, 0 }, at);
            else
                enter({ Place::Kind::Server, {}, addressOf(said.what, said.port), {}, 0, 0 }, at);
            return {};
        }
        default:
            break;
    }

    const qsizetype cut = line.indexOf(QLatin1String("]: "));
    if (cut < 0)
        return {};
    const QStringView who = QStringView(line).left(cut);
    const QStringView text = QStringView(line).mid(cut + 3);
    if (inOwnWorld()) {
        // The game's own lines, by the thread that wrote them: what stands in the chat, anybody can write.
        if (who.contains(QLatin1String("User Authenticator"))) {
            static const QRegularExpression signedIn(QStringLiteral("^UUID of player ([A-Za-z0-9_]{1,16}) is ([0-9a-fA-F-]{36})$"));
            if (const auto match = signedIn.matchView(text); match.hasMatch())
                m_ids.insert(match.captured(1).toLower(), plain(match.captured(2)));
            return {};
        }
        if (!who.contains(QLatin1String("Server thread")))
            return {};
        static const QRegularExpression saving(QStringLiteral("^Saving chunks for level '(?:ServerLevel\\[(.*)\\]|(.*))'/"));
        if (const auto match = saving.matchView(text); match.hasMatch()) {
            const QString name = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
            if (!name.isEmpty())
                m_stays.last().place.name = name;
            return {};
        }
        if (text.startsWith(QLatin1String("Stopping server")) || text.startsWith(QLatin1String("Stopping singleplayer server"))) {
            leave(at);
            return {};
        }
        static const QRegularExpression came(QStringLiteral("^([A-Za-z0-9_]{1,16})(?: \\(formerly known as [A-Za-z0-9_]{1,16}\\))? (joined|left) the game$"));
        const auto match = came.matchView(text);
        if (!match.hasMatch())
            return {};
        const QString name = match.captured(1);
        if (m_ownNames.contains(name.toLower()))
            return {};
        QString id = m_ids.value(name.toLower());
        // Somebody the helper names as well goes by their ID already.
        for (auto it = m_people.cbegin(); id.isEmpty() && it != m_people.cend(); ++it) {
            if (!it.key().startsWith(QLatin1Char('?')) && it->name.compare(name, Qt::CaseInsensitive) == 0)
                id = it.key();
        }
        if (m_own.contains(id))
            return {};
        const QString key = id.isEmpty() ? QLatin1Char('?') + name.toLower() : id;
        Seen& seen = m_people[key];
        seen.name = name;
        if (match.capturedView(2) == QLatin1String("joined")) {
            if (seen.spans.isEmpty() || !seen.spans.last().open)
                seen.spans.append({ at, at, true });
            return { id, name };
        }
        if (!seen.spans.isEmpty() && seen.spans.last().open) {
            seen.spans.last().open = false;
            seen.spans.last().to = at;
        }
        return {};
    }
    // The world is still being saved after the game has left it, and that is when it says its name.
    if (!m_stays.isEmpty() && m_stays.last().place.kind == Place::Kind::World && who.contains(QLatin1String("Server thread"))) {
        static const QRegularExpression saving(QStringLiteral("^Saving chunks for level '(?:ServerLevel\\[(.*)\\]|(.*))'/"));
        if (const auto match = saving.matchView(text); match.hasMatch() && m_stays.last().place.name.isEmpty())
            m_stays.last().place.name = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
        return {};
    }
    if (text.startsWith(QLatin1String("Couldn't connect to server"))) {
        if (!m_stays.isEmpty() && m_stays.last().to == 0)
            m_stays.last().failed = true;
        leave(at);
    } else if (text.startsWith(QLatin1String("Client disconnected with reason")) || text.startsWith(QLatin1String("Disconnecting from server"))) {
        leave(at);
    }
    return {};
}

void Track::sees(const QString& id, const QString& name, qint64 at)
{
    const QString who = plain(id);
    if (who.isEmpty() || m_own.contains(who))
        return;
    if (!name.isEmpty())
        named(name, who);
    Seen& seen = m_people[who];
    if (!name.isEmpty())
        seen.name = name;
    if (seen.spans.isEmpty() || (!seen.spans.last().open && at - seen.spans.last().to > kAwayMs))
        seen.spans.append({ at, at, false });
    else
        seen.spans.last().to = std::max(seen.spans.last().to, at);
}

void Track::hostIs(const QString& id)
{
    if (!m_stays.isEmpty() && m_stays.last().to == 0 && m_stays.last().place.kind == Place::Kind::Friend)
        m_stays.last().place.host = plain(id);
}

void Track::named(const QString& name, const QString& id)
{
    const auto there = m_people.constFind(QLatin1Char('?') + name.toLower());
    if (there == m_people.constEnd())
        return;
    const Seen was = *there;
    m_people.remove(QLatin1Char('?') + name.toLower());
    const QString who = plain(id);
    if (who.isEmpty() || m_own.contains(who))
        return;
    Seen& seen = m_people[who];
    seen.name = was.name;
    seen.spans = was.spans + seen.spans;
    std::stable_sort(seen.spans.begin(), seen.spans.end(), [](const Span& a, const Span& b) { return a.from < b.from; });
}

QStringList Track::nameless() const
{
    QStringList out;
    for (auto it = m_people.cbegin(); it != m_people.cend(); ++it) {
        if (it.key().startsWith(QLatin1Char('?')))
            out.append(it->name);
    }
    return out;
}

void Track::over(qint64 at)
{
    leave(at);
}

Evening Track::of(qint64 from, qint64 to, const Hidden& hidden, const std::function<bool(const QString&)>& isFriend) const
{
    Evening out;
    out.start = from;
    out.seconds = (to - from) / 1000;
    // In a world of one's own or a friend's, everybody there was company. On a server most are strangers.
    QList<QPair<qint64, qint64>> close;
    for (const Stay& stay : m_stays) {
        const qint64 lo = std::max(from, stay.place.from);
        const qint64 hi = std::min(to, stay.to == 0 ? to : stay.to);
        if (hi <= lo || stay.failed)
            continue;
        if (stay.place.kind != Place::Kind::Server)
            close.append({ lo, hi });
        Place place = stay.place;
        place.from = lo;
        place.seconds = (hi - lo) / 1000;
        if (place.kind == Place::Kind::Server && !place.name.isEmpty() && hidden && hidden(place.name))
            place.name.clear();
        gather(out.places, place);
    }
    out.places.removeIf([](const Place& one) { return one.seconds < kWorthNoting; });
    longestFirst(out.places);
    if (out.places.size() > kPlaces)
        out.places.resize(kPlaces);

    struct Ranked {
        Person person;
        bool first = false;
    };
    QList<Ranked> people;
    for (auto it = m_people.cbegin(); it != m_people.cend(); ++it) {
        if (it.key().startsWith(QLatin1Char('?')))
            continue;
        qint64 ms = 0;
        bool company = false;
        qint64 counted = from;
        qint64 came = 0;
        for (const Span& span : it->spans) {
            // They are named once a minute, so the last time they were counts for the minute after it.
            const qint64 lo = std::max(counted, span.from);
            const qint64 hi = std::min(to, span.open ? to : span.to + 60 * 1000);
            if (hi <= lo)
                continue;
            ms += hi - lo;
            counted = hi;
            came = came == 0 ? lo : came;
            company |= std::any_of(close.cbegin(), close.cend(), [&](const auto& stay) { return lo < stay.second && hi > stay.first; });
        }
        if (ms > 0)
            people.append({ { it.key(), it->name, std::max<qint64>(1, ms / 1000), came, counted }, company || (isFriend && isFriend(it.key())) });
    }
    std::sort(people.begin(), people.end(), [](const Ranked& a, const Ranked& b) {
        if (a.first != b.first)
            return a.first;
        return a.person.seconds != b.person.seconds ? a.person.seconds > b.person.seconds : a.person.id < b.person.id;
    });
    for (const Ranked& one : std::as_const(people)) {
        if (out.with.size() < kPeople)
            out.with.append(one.person);
        else
            out.others++;
    }
    return out;
}

QString addressOf(const QString& host, int port)
{
    const QString name = PortalAccount::publicName(host);
    if (name.isEmpty() || port <= 0 || port == 25565)
        return name;
    return QStringLiteral("%1:%2").arg(name).arg(port);
}

void settleWorlds(Evening& evening, const QList<WorldThere>& worlds)
{
    for (Place& place : evening.places) {
        if (place.kind != Place::Kind::World || place.name.isEmpty() || !place.folder.isEmpty())
            continue;
        const WorldThere* found = nullptr;
        int fits = 0;
        for (const WorldThere& world : worlds) {
            // The game writes the time into the world when it saves it, which is after the player went in.
            if (world.name == place.name && world.lastPlayed >= place.from - 60 * 1000 && world.made <= place.from + place.seconds * 1000) {
                found = &world;
                fits++;
            }
        }
        if (fits == 1)
            place.folder = found->folder;
    }
}

// ---- the logs that are there already

void readLogs(Track& track, const QString& logs, qint64 from)
{
    struct Log {
        QString path;
        QDate day;     // when it began; for the one that is not packed yet, when it ended
        int number = 0;
        bool latest = false;
    };
    QList<Log> files;
    static const QRegularExpression packed(QStringLiteral("^(\\d{4}-\\d{2}-\\d{2})-(\\d+)\\.log\\.gz$"));
    const QDate first = QDateTime::fromMSecsSinceEpoch(from).date().addDays(-1);
    for (const QFileInfo& file : QDir(logs).entryInfoList(QDir::Files)) {
        if (const auto match = packed.match(file.fileName()); match.hasMatch()) {
            const QDate day = QDate::fromString(match.captured(1), Qt::ISODate);
            if (day.isValid() && day >= first)
                files.append({ file.absoluteFilePath(), day, match.captured(2).toInt(), false });
        } else if (file.fileName() == QLatin1String("latest.log") && file.lastModified().toMSecsSinceEpoch() >= from) {
            files.append({ file.absoluteFilePath(), file.lastModified().date(), 0, true });
        }
    }
    std::sort(files.begin(), files.end(), [](const Log& a, const Log& b) {
        if (a.latest != b.latest)
            return b.latest;
        return a.day != b.day ? a.day < b.day : a.number < b.number;
    });

    qint64 ended = 0;
    for (const Log& log : std::as_const(files)) {
        // The lines that say something, with the time since the midnight before the first line.
        QList<QPair<qint64, QString>> lines;
        qint64 day = 0;
        qint64 clock = -1;
        qint64 began = -1;
        Shots::eachLine(log.path, [&](const QString& line) {
            const qint64 time = Shots::timeOf(line);
            if (time >= 0) {
                // Past midnight the clock starts again. An hour back is only the end of summer time.
                if (clock >= 0 && time < clock - kDay / 2)
                    day++;
                clock = time;
                if (began < 0)
                    began = time;
            }
            if (clock >= 0 && Track::telling(line))
                lines.append({ day * kDay + clock, line });
        });
        if (began < 0)
            continue;
        const QDate start = log.latest ? log.day.addDays(-day) : log.day;
        const auto at = [&start](qint64 since) {
            return QDateTime(start.addDays(since / kDay), QTime::fromMSecsSinceStartOfDay(static_cast<int>(since % kDay))).toMSecsSinceEpoch();
        };
        if (ended > 0 && at(began) > ended + kSameGame)
            track.over(ended);
        for (const auto& [since, line] : std::as_const(lines))
            track.line(line, at(since));
        ended = at(day * kDay + clock);
    }
    if (ended > 0)
        track.over(ended);
}

// ---- the file

Book::Book(const QString& path) : m_file(path) {}

void Book::load()
{
    if (const auto data = m_file.read(); data && !take(*data))
        m_file.damaged();
}

bool Book::ready()
{
    return !m_later && m_file.ready([this](const QByteArray& data) { return take(data); }) && !m_later;
}

const Evening* Book::find(const QString& instance, qint64 start) const
{
    const auto there = m_where.constFind(keyOf(instance, start));
    return there == m_where.constEnd() ? nullptr : &m_all.at(*there);
}

bool Book::put(const Evening& evening)
{
    const QString key = keyOf(evening.instance, evening.start);
    const auto there = m_where.constFind(key);
    if (there == m_where.constEnd()) {
        m_where.insert(key, m_all.size());
        m_all.append(evening);
        return true;
    }
    if (m_all.at(*there) == evening)
        return false;
    m_all[*there] = evening;
    return true;
}

bool Book::hide(const std::function<bool(const QString&)>& hidden)
{
    bool any = false;
    for (Evening& evening : m_all) {
        for (Place& place : evening.places) {
            if (place.kind == Place::Kind::Server && !place.name.isEmpty() && hidden(place.name)) {
                place.name.clear();
                any = true;
            }
        }
    }
    for (auto& firsts : m_firsts) {
        for (First& one : firsts) {
            if (one.kind == QLatin1String("server") && !one.name.isEmpty() && hidden(one.name)) {
                one.name.clear();
                any = true;
            }
        }
    }
    return any;
}

bool Book::first(const QString& player, const QString& what, const First& first)
{
    if (player.isEmpty() || what.isEmpty() || first.at <= 0)
        return false;
    QHash<QString, First>& known = m_firsts[player];
    const auto there = known.constFind(what);
    if (there != known.constEnd() && there->at <= first.at)
        return false;
    known.insert(what, first);
    return true;
}

std::optional<First> Book::firstOf(const QString& player, const QString& what) const
{
    const auto there = m_firsts.constFind(player);
    if (there == m_firsts.constEnd() || !there->contains(what))
        return {};
    return there->value(what);
}

QByteArray Book::toBytes() const
{
    const auto put = [](QJsonObject& into, const char* key, const QString& value) {
        if (!value.isEmpty())
            into.insert(QLatin1String(key), value);
    };
    QJsonArray evenings;
    for (const Evening& one : m_all) {
        QJsonObject o{ { QStringLiteral("instance"), one.instance } };
        setSeconds(o, "start", one.start);
        setSeconds(o, "seconds", one.seconds);
        put(o, "pack", one.pack);
        put(o, "player", one.player);
        QJsonArray places;
        for (const Place& place : one.places) {
            QJsonObject p{ { QStringLiteral("kind"), nameOf(place.kind) } };
            put(p, "folder", place.folder);
            put(p, "name", place.name);
            put(p, "host", place.host);
            setSeconds(p, "from", place.from);
            setSeconds(p, "seconds", place.seconds);
            places.append(p);
        }
        if (!places.isEmpty())
            o.insert(QStringLiteral("places"), places);
        QJsonArray with;
        for (const Person& person : one.with) {
            QJsonObject p{ { QStringLiteral("id"), person.id } };
            put(p, "name", person.name);
            setSeconds(p, "seconds", person.seconds);
            setSeconds(p, "from", person.from);
            setSeconds(p, "to", person.to);
            with.append(p);
        }
        if (!with.isEmpty())
            o.insert(QStringLiteral("with"), with);
        if (one.others > 0)
            o.insert(QStringLiteral("others"), one.others);
        evenings.append(o);
    }
    QJsonObject firsts;
    for (auto player = m_firsts.cbegin(); player != m_firsts.cend(); ++player) {
        QJsonObject theirs;
        for (auto it = player->cbegin(); it != player->cend(); ++it) {
            QJsonObject o{ { QStringLiteral("kind"), it->kind } };
            setSeconds(o, "at", it->at);
            put(o, "instance", it->instance);
            put(o, "pack", it->pack);
            put(o, "key", it->key);
            put(o, "name", it->name);
            theirs.insert(it.key(), o);
        }
        firsts.insert(player.key(), theirs);
    }
    QJsonObject root{ { QStringLiteral("formatVersion"), kFormat }, { QStringLiteral("evenings"), evenings } };
    setSeconds(root, "looked", m_looked);
    if (m_firstsLooked)
        root.insert(QStringLiteral("firstsLooked"), true);
    if (!firsts.isEmpty())
        root.insert(QStringLiteral("firsts"), firsts);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

bool Book::take(const QByteArray& data)
{
    const QJsonDocument document = QJsonDocument::fromJson(data);
    const QJsonObject root = document.object();
    const int format = root.value(QStringLiteral("formatVersion")).toInt();
    if (format < 1 || !root.value(QStringLiteral("evenings")).isArray())
        return false;
    m_later = format > kFormat;
    for (const QJsonValue& value : root.value(QStringLiteral("evenings")).toArray()) {
        const QJsonObject o = value.toObject();
        Evening one;
        one.instance = o.value(QStringLiteral("instance")).toString();
        one.start = whole(o.value(QStringLiteral("start")));
        // What this run has noted already is newer than the file.
        if (one.instance.isEmpty() || one.start <= 0 || find(one.instance, one.start))
            continue;
        one.seconds = whole(o.value(QStringLiteral("seconds")));
        one.pack = o.value(QStringLiteral("pack")).toString();
        one.player = o.value(QStringLiteral("player")).toString();
        for (const QJsonValue& entry : o.value(QStringLiteral("places")).toArray()) {
            const QJsonObject p = entry.toObject();
            const auto kind = kindOf(p.value(QStringLiteral("kind")).toString());
            if (kind)
                one.places.append({ *kind, p.value(QStringLiteral("folder")).toString(), p.value(QStringLiteral("name")).toString(), p.value(QStringLiteral("host")).toString(),
                                    whole(p.value(QStringLiteral("from"))), whole(p.value(QStringLiteral("seconds"))) });
        }
        for (const QJsonValue& entry : o.value(QStringLiteral("with")).toArray()) {
            const QJsonObject p = entry.toObject();
            const QString id = plain(p.value(QStringLiteral("id")).toString());
            if (!id.isEmpty())
                one.with.append({ id, p.value(QStringLiteral("name")).toString(), whole(p.value(QStringLiteral("seconds"))), whole(p.value(QStringLiteral("from"))),
                                  whole(p.value(QStringLiteral("to"))) });
        }
        one.others = o.value(QStringLiteral("others")).toInt();
        put(one);
    }
    m_looked = std::max(m_looked, whole(root.value(QStringLiteral("looked"))));
    m_firstsLooked |= root.value(QStringLiteral("firstsLooked")).toBool();
    const QJsonObject firsts = root.value(QStringLiteral("firsts")).toObject();
    for (auto player = firsts.constBegin(); player != firsts.constEnd(); ++player) {
        const QJsonObject theirs = player.value().toObject();
        for (auto it = theirs.constBegin(); it != theirs.constEnd(); ++it) {
            const QJsonObject o = it.value().toObject();
            first(player.key(), it.key(),
                  { whole(o.value(QStringLiteral("at"))), o.value(QStringLiteral("instance")).toString(), o.value(QStringLiteral("pack")).toString(), o.value(QStringLiteral("kind")).toString(),
                    o.value(QStringLiteral("key")).toString(), o.value(QStringLiteral("name")).toString() });
        }
    }
    return true;
}

// ---- questions

QList<Sitting> sittingsOf(QList<Played> played, qint64 from, qint64 to)
{
    std::sort(played.begin(), played.end(), [](const Played& a, const Played& b) { return a.start != b.start ? a.start < b.start : a.instance < b.instance; });
    QList<Sitting> out;
    // The sitting each instance had last. Two games can be up at the same time.
    QHash<QString, qsizetype> last;
    for (const Played& one : std::as_const(played)) {
        const qint64 end = one.start + one.seconds * 1000;
        const qint64 lo = std::max(from, one.start);
        const qint64 hi = std::min(to, end);
        if (hi <= lo || one.seconds <= 0)
            continue;
        const auto before = last.constFind(one.instance);
        if (before == last.constEnd() || lo - out.at(*before).end >= kPauseMs) {
            Sitting next;
            next.instance = one.instance;
            next.start = lo;
            next.end = hi;
            last.insert(one.instance, out.size());
            out.append(next);
        }
        Sitting& now = out[last.value(one.instance)];
        now.end = std::max(now.end, hi);
        now.seconds += (hi - lo) / 1000;
        if (one.ended == QLatin1String("crashed") && end <= to)
            now.crashes.append(end);
        if (!one.record)
            continue;
        now.pack = one.record->pack;
        now.others = std::max(now.others, one.record->others);
        // A session over midnight is on both days, and each has its part of it.
        const bool cut = lo > one.start || hi < end;
        for (Place place : one.record->places) {
            if (cut) {
                const qint64 in = std::max(lo, place.from);
                const qint64 off = std::min(hi, place.from + place.seconds * 1000);
                if (off <= in)
                    continue;
                place.from = in;
                place.seconds = (off - in) / 1000;
            }
            gather(now.places, place);
        }
        for (Person person : one.record->with) {
            if (cut && person.from > 0) {
                const qint64 in = std::max(lo, person.from);
                const qint64 off = std::min(hi, person.to);
                if (off <= in)
                    continue;
                person.seconds = std::min(person.seconds, (off - in) / 1000);
                person.from = in;
                person.to = off;
            }
            gather(now.with, person);
        }
    }
    for (Sitting& one : out) {
        longestFirst(one.places);
        longestFirst(one.with);
    }
    return out;
}

QList<Sitting> packsOf(const QList<Sitting>& sittings)
{
    QList<Sitting> out;
    QHash<QString, qsizetype> where;
    for (const Sitting& one : sittings) {
        const auto there = where.constFind(one.instance);
        if (there == where.constEnd()) {
            where.insert(one.instance, out.size());
            out.append(one);
            continue;
        }
        Sitting& all = out[*there];
        all.start = std::min(all.start, one.start);
        all.end = std::max(all.end, one.end);
        all.seconds += one.seconds;
        all.times += one.times;
        all.others = std::max(all.others, one.others);
        all.crashes += one.crashes;
        if (!one.pack.isEmpty())
            all.pack = one.pack;
        for (const Place& place : one.places)
            gather(all.places, place);
        for (const Person& person : one.with)
            gather(all.with, person);
    }
    for (Sitting& one : out) {
        longestFirst(one.places);
        longestFirst(one.with);
    }
    longestFirst(out);
    return out;
}

QDate dayOf(qint64 at, const QTimeZone& zone)
{
    // By the clock on the wall, so that the night the clocks change is no other.
    const QDateTime when = QDateTime::fromMSecsSinceEpoch(at, zone);
    return when.time().hour() < 5 ? when.date().addDays(-1) : when.date();
}

qint64 endOfEvening(qint64 at, const QTimeZone& zone)
{
    return QDateTime(dayOf(at, zone).addDays(1), QTime(5, 0), zone).toMSecsSinceEpoch();
}

QList<QPair<qint64, qint64>> daysOfHour(const QList<Played>& played, int slot, const QTimeZone& zone)
{
    QMap<qint64, qint64> days;
    for (const Played& one : played) {
        qint64 at = one.start;
        const qint64 end = one.start + one.seconds * 1000;
        while (at < end) {
            const QDateTime when = QDateTime::fromMSecsSinceEpoch(at, zone);
            // To the next full hour: in every time zone that is a number of whole minutes away.
            const qint64 next = std::min(end, at + 3600'000 - (when.time().msecsSinceStartOfDay() % 3600'000));
            if ((when.date().dayOfWeek() - 1) * 24 + when.time().hour() == slot)
                days[when.date().startOfDay(zone).toMSecsSinceEpoch()] += next - at;
            at = next;
        }
    }
    QList<QPair<qint64, qint64>> out;
    for (auto it = days.cend(); it != days.cbegin();) {
        --it;
        if (it.value() >= 1000)
            out.append({ it.key(), it.value() / 1000 });
    }
    return out;
}

namespace {

// What adds up to a Together, for one person.
class Sum {
   public:
    void met(const QString& instance, const QString& name, qint64 from, qint64 to, const QDate& day)
    {
        m_days.insert(day);
        m_out.first = m_out.first == 0 ? from : std::min(m_out.first, from);
        m_out.last = std::max(m_out.last, to);
        if (instance.isEmpty() && name.isEmpty())
            return;
        auto& [pack, days] = m_packs[instance.isEmpty() ? QLatin1Char('?') + name : instance];
        days.insert(day);
        pack.instance = instance;
        // The name it had last.
        if (pack.pack.isEmpty() || (!name.isEmpty() && to >= pack.last))
            pack.pack = name;
        pack.last = std::max(pack.last, to);
    }
    void evening(const Evening& one, const Person& person, const QDate& day)
    {
        const qint64 end = one.start + one.seconds * 1000;
        met(one.instance, one.pack, one.start, end, day);
        m_recorded.insert({ day, one.instance });
        m_out.seconds += person.seconds;
        // Of a session with several places nobody knows which it was, and a server is not a world of the two of them.
        if (one.places.size() != 1 || one.places.first().kind != Place::Kind::World)
            return;
        const Place& place = one.places.first();
        auto& [world, days] = m_worlds[one.instance + QLatin1Char('/') + (place.folder.isEmpty() ? QLatin1Char('?') + place.name : place.folder)];
        world.instance = one.instance;
        world.place = place;
        world.last = std::max(world.last, end);
        days.insert(day);
    }
    // Knows only that there was one: it counts where the record has nothing.
    void meeting(const Meeting& one, const QDate& day)
    {
        met(one.instance, one.pack, one.from, std::max(one.from, one.to), day);
        if (!m_recorded.contains({ day, one.instance }))
            m_out.seconds += std::max<qint64>(0, one.to - one.from) / 1000;
    }
    Together take()
    {
        m_out.evenings = static_cast<int>(m_days.size());
        for (auto& [pack, days] : m_packs) {
            pack.evenings = static_cast<int>(days.size());
            m_out.packs.append(pack);
        }
        for (auto& [world, days] : m_worlds) {
            world.evenings = static_cast<int>(days.size());
            m_out.worlds.append(world);
        }
        const auto more = [](const auto& a, const auto& b) { return a.evenings != b.evenings ? a.evenings > b.evenings : a.last > b.last; };
        std::sort(m_out.packs.begin(), m_out.packs.end(), more);
        std::sort(m_out.worlds.begin(), m_out.worlds.end(), more);
        return m_out;
    }

   private:
    Together m_out;
    QSet<QDate> m_days;
    QHash<QString, std::pair<Together::Pack, QSet<QDate>>> m_packs;
    QHash<QString, std::pair<Together::World, QSet<QDate>>> m_worlds;
    QSet<std::pair<QDate, QString>> m_recorded;
};

}  // namespace

QHash<QString, Together> togetherWith(const QList<Evening>& evenings, const QHash<QString, QList<Meeting>>& meetings, const QTimeZone& zone, const QString& only)
{
    QHash<QString, Sum> sums;
    for (const Evening& one : evenings) {
        if (one.with.isEmpty())
            continue;
        const QDate day = dayOf(one.start, zone);
        for (const Person& person : one.with) {
            if (only.isEmpty() || person.id == only)
                sums[person.id].evening(one, person, day);
        }
    }
    for (auto it = meetings.cbegin(); it != meetings.cend(); ++it) {
        if (!only.isEmpty() && it.key() != only)
            continue;
        for (const Meeting& one : it.value()) {
            if (one.from > 0)
                sums[it.key()].meeting(one, dayOf(one.from, zone));
        }
    }
    QHash<QString, Together> out;
    for (auto it = sums.begin(); it != sums.end(); ++it)
        out.insert(it.key(), it.value().take());
    return out;
}

}  // namespace Portal::Evenings
