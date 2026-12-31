// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>

#include <optional>

// Everything ever played on this PC, whoever played it and whether or not the instance is still there. Where it cannot
// be sure it counts less, never more. Plain Qt, no files and no launcher, so that all of it can be tested.
//
// Three kinds of time go in, and none of them is ever counted under another:
//   dated     sessions of the play history, each with its instance, its player and its hours;
//   undated   what an instance had on its counter before there was a history, once for all of its copies;
//   worlds    what a world had on its own clock when it came from somewhere else, once for the world.
namespace Portal::Lifetime {

struct Session {
    // The instance as it is called here, and the origin it had then: the instance may be gone, or be another by now.
    QString instance;
    QString origin;
    qint64 start = 0;  // ms since 1970
    qint64 seconds = 0;
    // Minecraft ID without dashes; empty when Portal did not note it.
    QString player;
    // Hands on and off, in seconds; both 0 when it was not measured. Never more than `seconds` together.
    qint64 on = 0;
    qint64 off = 0;
    bool operator==(const Session&) const = default;
};

// One instance and all of its copies.
struct Origin {
    // On the counter before there was a history, the least any copy says.
    qint64 undated = 0;
    // The most any copy's counter ever said.
    qint64 counter = 0;
    // Whose the undated time is; empty when nobody has said, "-" for somebody who does not play here.
    QString owner;
    QString name;
    // "modrinth:<project>", "curseforge:<project>", or empty for a pack of one's own.
    QString pack;
    // When it was first seen, ms since 1970: a world begun after that was played here.
    qint64 seen = 0;
    // It came with its undated time already told, from another PC: what its counter holds beyond that was played there.
    bool foreign = false;
    // What the counter had beyond every session when an instance was first seen. From then on the history has each hour,
    // so the counter is believed as far as this and the sessions go: it follows the PC's clock, and a clock that is
    // set right can jump by years.
    qint64 beyond = 0;
    bool operator==(const Origin&) const = default;
};

// Less than this on a counter is not worth a guess, or a question, about where it came from.
constexpr qint64 kWorthAsking = 10 * 60;

// Not counted: it looks like a copy of something that is, but nothing proves it.
struct Doubt {
    QString instance;
    QString name;
    QString origin;    // what it looks like a copy of
    qint64 seconds = 0;
    bool operator==(const Doubt&) const = default;
};

// What a world holds of one player, whichever folder it lies in.
struct World {
    // What it brought along that was not played here.
    qint64 brought = 0;
    // Its clock when last seen, in seconds.
    qint64 clock = 0;
    // Where it was seen first.
    QString origin;
    // Trait counts (see Traits.h), the most ever seen.
    QHash<QString, double> counts;
    // When it was first seen, ms since 1970.
    qint64 seen = 0;
    // Of its clock, what may be time that counts already in an instance it is not in. Asked, and not counted.
    qint64 perhaps = 0;
    // What it was known by before anything in it was dated (see WorldSeen).
    QString bare;
    bool operator==(const World&) const = default;
};

// An instance as it is right now.
struct Seen {
    QString instance;
    // The launcher's own ID for it; copies made by hand and backups carry the same one.
    QString uuid;
    // What the instance says itself: the origin it was given, and the undated time that goes with it. Empty for one that
    // was never seen, -1 for no undated time said.
    QString origin;
    qint64 undated = -1;
    // Whose that undated time is, as ownerTag() writes it.
    QString owner;
    // Its counter, now.
    qint64 counter = 0;
    QString name;
    QString pack;
    // The worlds in it, by lineage: two instances with the same one are related.
    QSet<QString> worlds;
    // Its counter when it appeared, and when that was, ms since 1970; -1 when nobody looked. What was played in it before
    // it could be looked at is in the history: the counter also has the PC's sleep and a clock that was set right.
    qint64 first = -1;
    qint64 firstAt = 0;
};

struct WorldSeen {
    QString lineage;
    QString player;
    qint64 clock = 0;
    // The first and the last thing dated in it, ms since 1970; 0 when nothing is.
    qint64 first = 0;
    qint64 last = 0;
    QHash<QString, double> counts;
    // The lineage by its seed alone: a world from before 1.12 has no other, and goes on as the same world once it is
    // played in a version that dates things.
    QString bare;
};

// The worlds of one instance's folder.
struct Folder {
    QString origin;
    QList<WorldSeen> worlds;
    // One Portal does not play in, where only the worlds' clocks count.
    bool alone = false;
};

// What is told to the instance: written into its own settings, so that it goes along with every copy.
struct Mark {
    QString instance;
    QString origin;
    qint64 undated = 0;
    QString owner;
};

// Written for an instance that came out of a file with play time on it and nothing about whose: most such files are
// somebody else's pack, so it is asked and not counted.
inline const QString kUnknownOrigin = QStringLiteral("?");
// Whose something is, for a file that other people may get: enough to know yourself again, and not a name.
QString ownerTag(const QString& player);

// What one PC knows of one player, as it lies in the account. Every PC writes only its own.
struct Share {
    // Goes up when something that was guessed is taken back: then the guesses of the higher one count. What was played
    // only grows, whichever is higher.
    int rev = 0;
    // Everything from before this moment was to be forgotten, ms since 1970: a state from before that says nothing.
    qint64 from = 0;
    // Seconds during which something was played, by month (year * 12 + month - 1).
    QMap<int, qint64> months;
    struct Part {
        qint64 undated = 0;
        qint64 counter = 0;
        qint64 dated = 0;     // by everybody on that PC
        qint64 mine = 0;      // of it, by this player
        bool owned = false;   // the undated time is this player's
        QString pack;
        bool operator==(const Part&) const = default;
    };
    QHash<QString, Part> origins;
    struct World {
        qint64 brought = 0;
        QString pack;
        QHash<QString, double> counts;
        bool operator==(const World&) const = default;
    };
    QHash<QString, World> worlds;
    // The first of each kind (see Traits.h), ms since 1970.
    QHash<QString, qint64> firsts;
    qint64 since = 0;
    // When the last session it has began, ms since 1970: what was played after that it knows nothing of.
    qint64 last = 0;
    // This PC goes by a later name now, which has these worlds and undated hours too, and as they are today.
    bool closed = false;
    qint64 on = 0;
    qint64 off = 0;
    Share sessionsOnly() const;
    bool operator==(const Share&) const = default;

    QJsonObject toJson() const;
    static Share fromJson(const QJsonObject& object);
    // Two states of the same PC's share. It does not matter which is which: two PCs that put the same two together get
    // the same, or they would correct each other for ever.
    static Share merged(const Share& a, const Share& b);
};

// A life: every PC's share as one.
struct Life {
    qint64 total = 0;
    qint64 dated = 0;
    qint64 undated = 0;   // from counters, before there was a history
    qint64 worlds = 0;    // from worlds' own clocks
    qint64 since = 0;     // ms since 1970; 0 when nothing says
    QMap<int, qint64> years;
    QMap<int, qint64> months;  // year * 12 + month, from 0
    QHash<QString, qint64> packs;
    qint64 on = 0;
    qint64 off = 0;
    int pcs = 0;
    // Trait counts over every world, once for each, and the same by pack. Among them how long they took (see traitsOf).
    QHash<QString, double> counts;
    QHash<QString, QHash<QString, double>> packCounts;
    QHash<QString, qint64> firsts;
};
// By name: the names of one PC are one PC.
Life lifeOf(const QHash<QString, Share>& shares);
// `all` without what `whole` has more than `rest`. The account's copy of a PC only grows, so what is left out is taken
// off the sum: `whole` and `rest` are this PC's own, with it and without.
Life lifeWithout(Life all, const Life& whole, const Life& rest);

class Ledger {
   public:
    // False for something that is not a ledger; nothing is changed then.
    bool read(const QByteArray& data);
    QByteArray toBytes() const;
    bool operator==(const Ledger&) const = default;

    // The name this PC writes under. A ledger that finds itself on another machine takes a new one, and what was played
    // before stays under the old: a copied data folder is not a second life.
    QString pc() const { return m_pc; }
    // `names`: what names() said of this PC, when its record was lost: it goes on under them, and is not a second PC to
    // the account. Those of a record that was put back from before its last name are longer than its own, and count.
    void onMachine(const QString& machine, const QStringList& names = {});
    // The name it writes under now, then each one from before with the moment up to which the sessions are that one's.
    QStringList names() const;
    // A PC goes by a new name when its record was put back from a backup; that is still the same PC.
    static QString pcOf(const QString& name) { return name.section(QLatin1Char('-'), 0, 0); }

    // More than one person has played here, ever.
    bool shared() const { return m_everyone.size() > 1; }
    // Everybody who plays on this PC. With one player, time nobody noted is theirs, unless somebody else ever played here.
    void setPlayers(const QStringList& players);

    // An instance is there, or there again. Another one in the folder of one that was deleted has none of its hours.
    // False when it is not known yet and has to be looked at.
    bool knows(const QString& instance, const QString& uuid, const QString& origin);
    // The instances as they are. Gives back what each has to be told.
    QList<Mark> look(const QList<Seen>& instances, qint64 now);
    // A session from the history. The same one twice is once. False when nothing changed.
    bool add(Session session);
    bool has(const QString& instance, qint64 start) const { return m_known.contains(keyOf(instance, start)); }
    // An instance whose time is not to be counted has this session. Remembered, because once the instance is deleted nobody
    // can be asked any more, and the history has the session for another year. False when that was known.
    bool passOver(const QString& instance, const QString& uuid, qint64 start);
    // Whether a session is of such an instance. `uuid`: of the instance that is in its place now, empty for none. The same
    // one says itself whether it counts.
    bool passedOver(const QString& instance, const QString& uuid, qint64 start) const;
    // Worlds, those of every folder that was read together: a world that lies in two of them is one, whichever comes first.
    void look(const QList<Folder>& folders, qint64 now);
    // Something dated in a player's worlds: a first of its kind, or (without one) only a day they played.
    void dated(const QString& player, qint64 at, const QString& first = {});

    // The time nobody has a name for, in seconds, while more than one plays here.
    qint64 unnamed() const;
    void nameUnnamed(const QString& player);
    QList<Doubt> doubts() const { return m_doubts; }
    // "Count it too": it is an origin of its own from now on. Gives back what the instance has to be told.
    // `seconds`: how much of it, when another PC has said where the rest was played.
    std::optional<Mark> countDoubt(const QString& instance, qint64 seconds);
    // Hours on the clocks of this player's worlds that may be counted already, in seconds, and "count them too".
    qint64 perhaps(const QString& player) const;
    void countPerhaps(const QString& player);
    // What this player played before `at` is no longer told to anybody. This PC still has it, for them.
    void forget(const QString& player, qint64 at);
    qint64 forgotten(const QString& player) const { return m_forgotten.value(player); }
    // The account has a later state of this PC's share than this ledger, which was put back from a backup. What was taken
    // back since is taken back here too, and what is played from now on goes under a new name: a month is told as one
    // number, and the account's larger one would swallow it. False when the account is not ahead.
    bool catchUp(const QString& player, const Share& there);
    // Seconds the history has of an origin, by everybody.
    qint64 datedIn(const QString& origin) const;

    QString originOf(const QString& instance) const { return m_places.value(instance).origin; }
    const QHash<QString, Origin>& origins() const { return m_origins; }
    const QList<Session>& sessions() const { return m_sessions; }
    // This PC's share for `player`, and the share of each PC this ledger was on before. `told`: as it goes to the
    // account, without what was to be forgotten. `hidden`: instances that are left out.
    QHash<QString, Share> shares(const QString& player, bool told, const QSet<QString>& hidden = {}) const;

   private:
    static QString keyOf(const QString& instance, qint64 start) { return instance + QLatin1Char('@') + QString::number(start); }
    // The one person who ever played here; empty when there were more.
    QString only() const;
    void closeName(qint64 until);
    // Something that was told is less now: what the account has of it is replaced, and does not only grow.
    void tookBack();

    struct Place {
        QString origin;
        QString uuid;
        bool operator==(const Place&) const = default;
    };

    // An instance that is not counted, and when the last session it was passed over with began.
    struct Uncounted {
        QString uuid;
        qint64 until = 0;
        bool operator==(const Uncounted&) const = default;
    };

    QString m_pc;
    QString m_machine;
    // The names before this one, in order, each with when the last session that is its own began. By time and not by
    // place in the list: a history that is read again gives every name what it had.
    QList<QPair<QString, qint64>> m_before;
    QStringList m_players;
    // Everybody who ever did.
    QStringList m_everyone;
    QHash<QString, Origin> m_origins;
    QHash<QString, Place> m_places;  // by instance
    QHash<QString, Uncounted> m_uncounted;  // by instance
    QList<Session> m_sessions;
    QSet<QString> m_known;
    QHash<QString, QHash<QString, World>> m_worlds;  // player -> lineage
    // How much of an origin's own time its worlds have accounted for already, by "player|origin"; "player|?origin" for
    // what worlds that lie somewhere else were asked about instead.
    QHash<QString, qint64> m_explained;
    QList<Doubt> m_doubts;
    // Player -> kind -> when; an empty kind is the first day of all.
    QHash<QString, QHash<QString, qint64>> m_firsts;
    QHash<QString, qint64> m_forgotten;
    QHash<QString, int> m_revs;
};

// Whether the counter of `origin` once stood at `undated` seconds, between two of its sessions: then a copy that starts
// from there was made from it. `base` is its own undated time.
bool saidOnce(qint64 undated, qint64 base, const QList<Session>& sessions, const QString& origin);
// Whether a name is one that Portal, or a person, gives a copy of `original`.
bool copyName(const QString& name, const QString& original);

}  // namespace Portal::Lifetime
