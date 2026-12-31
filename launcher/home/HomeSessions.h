// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTimeZone>

#include <functional>
#include <optional>

#include "KeptFile.h"

// What Home knows about play over time. The launcher only keeps a running total
// per instance, so every session is written down when it ends, and the week
// chart is built from those. Plain Qt, no launcher objects, so it can be tested.
namespace Portal::Home {

// One stretch of play: the instance, when the game came up (ms since epoch)
// and how many seconds it stayed up. What came after is known only for sessions
// written down since Portal noted it, and empty for the ones before.
struct Session {
    QString instanceId;
    qint64 start = 0;
    qint64 seconds = 0;
    // How the game ended: closed, crashed or killed (stopped from the launcher).
    QString ended;
    // The Minecraft version and the loader (fabric, forge, neoforge, quilt; empty
    // for none) the session was played on.
    QString mc;
    QString loader;

    bool operator==(const Session& other) const = default;
};

// Sessions older than this are dropped when the file is written.
constexpr int keptDays = 400;
// The PC's clock alone is not believed on that: this many sessions have to say it is that late as well. One evening
// with the clock years ahead would otherwise empty the file.
constexpr int sureOfTheDate = 20;

// The sessions file. Written whole, through a temporary file, after each session
// that ends: a few hundred kilobytes at most, once per session. An instance and a start
// name a session: the same one is never in it twice.
class SessionLog {
   public:
    explicit SessionLog(const QString& path);

    // Reads the file. A missing file is fine (nothing recorded yet). A file that
    // makes no sense is set aside as a .bad copy and the log starts empty; false
    // is returned then so the caller can say so. Also false for one that cannot be
    // read just now: see blocked().
    bool load();

    // Adds a session and writes the file. False when the write failed; the session
    // is still kept in memory, and goes out with the next write. Adding it again is fine.
    bool append(const Session& session, qint64 nowMs);

    bool contains(const Session& session) const;

    // The file is there but cannot be read. Nothing is written over it, and what it holds
    // is put under the sessions kept in memory once it can be: with the next append(), or here.
    bool blocked() const { return m_file.state() == KeptFile::State::Unreadable; }
    bool tryAgain();

    const QList<Session>& sessions() const { return m_sessions; }
    QString path() const { return m_file.path(); }
    QString setAsidePath() const { return m_file.keptAs(); }

    // The sessions that still count at `nowMs` (the end is within keptDays).
    static QList<Session> pruned(const QList<Session>& sessions, qint64 nowMs);

   private:
    // Puts what a file holds under the sessions here. False when it makes no sense.
    bool take(const QByteArray& data);
    bool save(qint64 nowMs);

    KeptFile m_file;
    QList<Session> m_sessions;
    // What the file holds and does not count now: it ends in the future, or lies over another of the same game. A PC's
    // clock that was wrong for an evening makes both. It stays in the file, and counts once it can.
    QList<Session> m_aside;
};

// A stretch of play without a break. A game that is up while the PC sleeps has several.
struct Stretch {
    Session session;
    // Seconds played in the stretches before this one, since the same game came up.
    qint64 before = 0;
    // Added to the instance's own total already.
    bool counted = false;

    bool operator==(const Stretch& other) const = default;
};

// The stretches of play that are not in the sessions file yet, as they are kept in a small file of their own while a
// game is up: when the launcher or the PC goes down, the next start finds them there.
QByteArray marksOf(const QList<Stretch>& stretches);
// Nothing for a file that is not one of these.
std::optional<QList<Stretch>> stretchesOf(const QByteArray& marks);

// The games that are up. Told of each start and end, and asked to look about once a minute in between.
class SessionTracker {
   public:
    // How often to look, and how much more than that says that nobody was playing in between.
    static constexpr int lookEveryMs = 60 * 1000;
    static constexpr qint64 longestGapMs = 3 * lookEveryMs;

    // Now, by the clock on the wall and by one that only goes forward. Which of the two goes on while the PC sleeps
    // depends on the system, so a jump in either is a gap.
    struct Moment {
        qint64 wall = 0;
        qint64 steady = 0;
    };

    void started(const QString& instanceId, const Moment& now, const QString& mc = {}, const QString& loader = {});
    // When the PC slept since the last look, or its clock was set, the stretch up to that look is over and is given
    // back, and a new one begins now.
    std::optional<Stretch> looked(const QString& instanceId, const Moment& now);
    // Nothing when no start was seen, or for less than a second.
    std::optional<Stretch> ended(const QString& instanceId, const Moment& now);

    bool tracking(const QString& instanceId) const { return m_open.contains(instanceId); }
    QStringList running() const { return m_open.keys(); }
    // The stretch under way as of the last look; it may have no seconds yet. Nothing for a game that is not up.
    std::optional<Stretch> at(const QString& instanceId) const;

   private:
    struct Open {
        Stretch stretch;
        qint64 playedMs = 0;
        Moment last;
    };
    // Counts the time since the last look. False when there is a gap in it: then nothing is counted.
    static bool count(Open& open, const Moment& now);
    static std::optional<Stretch> closed(const Open& open);

    QHash<QString, Open> m_open;
};

struct Played {
    QString instanceId;
    qint64 seconds = 0;

    bool operator==(const Played& other) const = default;
};

struct Day {
    qint64 day = 0;  // local midnight, ms since epoch
    qint64 seconds = 0;
    QString top;  // the instance played most, empty when nothing was
    QList<Played> played;  // longest first
};

struct Week {
    QList<Day> days;  // seven, oldest first, the last one is today
    qint64 total = 0;
    qint64 previous = 0;  // the seven days before those
    QString topId;
    qint64 topSeconds = 0;
};

// The last seven days in `zone`, and the seven before them for comparison. A day
// runs from one local midnight to the next, so a day that gains or loses an hour
// to daylight saving is 25 or 23 hours long, and a session that crosses midnight
// is split between the two days. `wanted` limits which instances can be the top
// one (an instance that was deleted has no card to show); it does not change any
// total.
Week summarize(const QList<Session>& sessions, qint64 nowMs, const QTimeZone& zone,
               const std::function<bool(const QString&)>& wanted = nullptr);

// The last time an instance was played, as the player remembers it: one evening, also when the game was started again
// in between or the PC slept for a moment.
struct Visit {
    qint64 start = 0;
    qint64 end = 0;
    qint64 seconds = 0;  // played, without what lay between

    bool operator==(const Visit& other) const = default;
};
// Two stretches no further apart than this are one visit.
constexpr qint64 sameVisitMs = 20 * 60 * 1000;

// Nothing when there is no session of it. The sessions may be in any order.
std::optional<Visit> lastVisit(const QList<Session>& sessions, const QString& instanceId);

}  // namespace Portal::Home
