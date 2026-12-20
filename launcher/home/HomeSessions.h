// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QTimeZone>

#include <functional>
#include <optional>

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

// The sessions file. Written whole, through a temporary file, after each session
// that ends: a few hundred kilobytes at most, once per session.
class SessionLog {
   public:
    explicit SessionLog(const QString& path);

    // Reads the file. A missing file is fine (nothing recorded yet). A file that
    // cannot be read is set aside as a .bad copy and the log starts empty; false
    // is returned then so the caller can say so.
    bool load();

    // Adds a session and writes the file. False when the write failed; the session
    // is still kept in memory.
    bool append(const Session& session, qint64 nowMs);

    const QList<Session>& sessions() const { return m_sessions; }
    QString path() const { return m_path; }
    QString setAsidePath() const { return m_setAside; }

    // The sessions that still count at `nowMs` (the end is within keptDays).
    static QList<Session> pruned(const QList<Session>& sessions, qint64 nowMs);

   private:
    bool save();

    QString m_path;
    QList<Session> m_sessions;
    QString m_setAside;
    bool m_blocked = false;
};

// Starts and ends of the game as the launcher reports them. Keeps the start of
// each running instance until its end comes, and turns the pair into a Session.
class SessionTracker {
   public:
    void started(const QString& instanceId, qint64 nowMs);
    // Nothing when no start was seen, or when the length makes no sense (under a
    // second, negative because the clock moved, or longer than a month).
    std::optional<Session> ended(const QString& instanceId, qint64 nowMs);
    bool tracking(const QString& instanceId) const { return m_started.contains(instanceId); }

   private:
    QHash<QString, qint64> m_started;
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

}  // namespace Portal::Home
