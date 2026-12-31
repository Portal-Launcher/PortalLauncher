// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QDate>
#include <QHash>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QTimeZone>

#include <functional>
#include <optional>

#include "KeptFile.h"

// Which world or server a session was played in, for how long, and who was there. The play history (home/HomeSessions)
// says when and how long; this is kept beside it in a file of its own, portal-evenings.json, because an older Portal that
// writes the history again would drop what it does not know. A session is named by its instance and its start in both.
// Plain Qt, no launcher objects, so it can be tested.
namespace Portal::Evenings {

struct Place {
    enum class Kind { World, Server, Friend, Realms };
    Kind kind = Kind::World;
    // A world of the player's own: its folder, only when it is certain which one it was, and its name as it was then.
    QString folder;
    // A server: its public address, with the port when that is not the usual one. Empty for one nobody is told the name of.
    QString name;
    // A friend's world: whose, as a Minecraft ID without dashes.
    QString host;
    qint64 from = 0;     // when it was first entered, ms since 1970
    qint64 seconds = 0;

    bool same(const Place& other) const { return kind == other.kind && folder == other.folder && name == other.name && host == other.host; }
    bool operator==(const Place&) const = default;
};

struct Person {
    QString id;  // Minecraft ID without dashes
    QString name;
    qint64 seconds = 0;
    // The first and the last moment of them, ms since 1970: which pictures they were there for.
    qint64 from = 0;
    qint64 to = 0;
    bool operator==(const Person&) const = default;
};

// What is known about one session beyond the play history.
struct Evening {
    QString instance;
    qint64 start = 0;
    qint64 seconds = 0;
    // The instance's name then: it may be renamed or gone by now.
    QString pack;
    // Who played, as a Minecraft ID without dashes; empty when that was not noted.
    QString player;
    QList<Place> places;
    // The longest first, friends before others, at most kPeople. `others`: how many more there were.
    QList<Person> with;
    int others = 0;
    bool operator==(const Evening&) const = default;
};

constexpr qsizetype kPeople = 20;
constexpr qsizetype kPlaces = 20;

// Follows one game through its log. Everything is noted with the time it was heard, so that any stretch of the game can
// be asked for afterwards: a PC that sleeps makes several sessions out of one game.
class Track {
   public:
    // The helper in the game names everybody again each minute. Longer than this without a word, and they were away.
    static constexpr qint64 kAwayMs = 3 * 60 * 1000;

    // The accounts of this PC are never company.
    void setOwn(const QSet<QString>& ids, const QStringList& names);

    // Somebody came into the player's own world. The ID is empty when the game never asked Mojang who it was.
    struct Heard {
        QString id;
        QString name;
    };
    Heard line(const QString& line, qint64 at);
    // Whether a line can say anything here: for whoever reads whole logs and looks at the clock of each line.
    static bool telling(const QString& line);

    // Somebody is in the same game now.
    void sees(const QString& id, const QString& name, qint64 at);
    // Whose world it is that the game is in through Portal.
    void hostIs(const QString& id);
    // Who that name in the log was.
    void named(const QString& name, const QString& id);
    // Names from the log that nobody has put an ID to yet.
    QStringList nameless() const;
    // The game is over, or its log went on somewhere else.
    void over(qint64 at);
    // Whether the game is in a world of the player's own.
    bool inOwnWorld() const;
    // Whether anything was heard at all.
    bool isEmpty() const { return m_stays.isEmpty() && m_people.isEmpty(); }

    // Turns what the log says into what may be kept: a server that is private has no name.
    using Hidden = std::function<bool(const QString& host)>;
    // The stretch from `from` to `to`. `isFriend` puts friends first where there are too many for the record.
    Evening of(qint64 from, qint64 to, const Hidden& hidden, const std::function<bool(const QString&)>& isFriend) const;

   private:
    struct Stay {
        Place place;
        qint64 to = 0;  // 0 while it goes on
        bool failed = false;
    };
    struct Span {
        qint64 from = 0;
        qint64 to = 0;
        bool open = false;  // came by the log, which also says when they leave
    };
    struct Seen {
        QString name;
        QList<Span> spans;
    };
    void leave(qint64 at);
    void enter(const Place& place, qint64 at);

    QList<Stay> m_stays;
    // By ID, or by "?" and the name in lower case until there is one.
    QHash<QString, Seen> m_people;
    QSet<QString> m_own;
    QSet<QString> m_ownNames;
    // Name in lower case to ID, as the game got them from Mojang when they signed in.
    QHash<QString, QString> m_ids;
    qint64 m_realmsAt = -1;
};

// The server as it may be written down: its public name, with the port when that is not the usual one, or nothing.
QString addressOf(const QString& host, int port);

// A world folder as it is now, to tell which one a name in the log was.
struct WorldThere {
    QString folder;
    QString name;
    qint64 lastPlayed = 0;
    qint64 made = 0;  // when the folder was made; 0 when the drive does not say
};
// Puts the folder to every world in the record where exactly one can be meant: it has that name, was there then, and was
// saved since.
void settleWorlds(Evening& evening, const QList<WorldThere>& worlds);

// Reads what the logs in a game's folder say about the time since `from` into `track`. The dates come from the names of
// the packed logs, the times from their lines. Reads files: never on the window's thread.
void readLogs(Track& track, const QString& logs, qint64 from);

// The first time something was done, and where. Stays on this PC: the account is told the time alone.
struct First {
    qint64 at = 0;
    QString instance;
    QString pack;
    QString kind;   // world, server or realms
    QString key;    // the place's key within the instance (GameStats::Place::key)
    QString name;   // the world's name, or a server's public one
    bool operator==(const First&) const = default;
};

class Book {
   public:
    static constexpr int kFormat = 1;

    explicit Book(const QString& path);

    // A missing file is a new one. One that makes no sense is set aside; one from a later Portal is read as far as it can
    // be and never written.
    void load();
    bool later() const { return m_later; }

    const Evening* find(const QString& instance, qint64 start) const;
    const QList<Evening>& all() const { return m_all; }
    // Adds one, or replaces what was known about that session. False when that changes nothing.
    bool put(const Evening& evening);
    // Takes the name of every such server out again. True when there was one.
    bool hide(const std::function<bool(const QString& address)>& hidden);

    // Up to when the logs that were there before this record were read; 0 while they were not.
    qint64 looked() const { return m_looked; }
    void setLooked(qint64 at) { m_looked = at; }
    // The same for where the firsts were.
    bool firstsLooked() const { return m_firstsLooked; }
    void setFirstsLooked() { m_firstsLooked = true; }

    // Keeps the earliest. False when an earlier one, or this one, is there already.
    bool first(const QString& player, const QString& what, const First& first);
    std::optional<First> firstOf(const QString& player, const QString& what) const;

    QByteArray toBytes() const;
    // Whether it may be written now; what could not be read before is read first and put under what is here.
    bool ready();
    void written() { m_file.written(); }
    QString path() const { return m_file.path(); }

   private:
    bool take(const QByteArray& data);

    KeptFile m_file;
    bool m_later = false;
    QList<Evening> m_all;
    QHash<QString, qsizetype> m_where;
    qint64 m_looked = 0;
    bool m_firstsLooked = false;
    QHash<QString, QHash<QString, First>> m_firsts;
};

// ---- questions

// A session of the play history with what the record adds to it, if anything.
struct Played {
    QString instance;
    qint64 start = 0;
    qint64 seconds = 0;
    QString player;
    QString ended;
    const Evening* record = nullptr;
};

// What was played in one instance without a longer break.
struct Sitting {
    QString instance;
    QString pack;
    qint64 start = 0;
    qint64 end = 0;
    qint64 seconds = 0;
    int times = 1;  // how many sittings, where several are put together
    QList<Place> places;
    QList<Person> with;
    int others = 0;
    QList<qint64> crashes;  // when a session ended in one
};

// A pause under an hour is still the same evening.
constexpr qint64 kPauseMs = 60 * 60 * 1000;

// The sittings of `played` that fall into [from, to), oldest first, each cut to that stretch.
QList<Sitting> sittingsOf(QList<Played> played, qint64 from, qint64 to);
// The same put together by instance, the longest first: for a month or a year.
QList<Sitting> packsOf(const QList<Sitting>& sittings);

// The day an evening belongs to: a day begins at five in the morning.
QDate dayOf(qint64 at, const QTimeZone& zone);
// The moment the evening of `at` is over: five in the morning.
qint64 endOfEvening(qint64 at, const QTimeZone& zone);

// The local days in [from, to) that filled this hour of the week (day of the week from Monday, times 24, plus the
// hour), the newest first: midnight of the day and the seconds.
QList<QPair<qint64, qint64>> daysOfHour(const QList<Played>& played, int slot, const QTimeZone& zone);

// A time with somebody that is known from elsewhere: Portal has noted meetings for longer than it keeps this record.
struct Meeting {
    QString instance;  // empty when the name leads to none
    QString pack;
    qint64 from = 0;
    qint64 to = 0;
};
struct Together {
    int evenings = 0;
    qint64 first = 0;
    qint64 last = 0;
    qint64 seconds = 0;
    struct Pack {
        QString instance;
        QString pack;
        int evenings = 0;
        qint64 last = 0;
    };
    QList<Pack> packs;  // most evenings first
    struct World {
        QString instance;
        Place place;
        int evenings = 0;
        qint64 last = 0;
    };
    QList<World> worlds;  // where that is known, most evenings first
};
// Everybody there is something about, by ID, or only the one asked for.
QHash<QString, Together> togetherWith(const QList<Evening>& evenings, const QHash<QString, QList<Meeting>>& meetings, const QTimeZone& zone, const QString& only = {});

}  // namespace Portal::Evenings
