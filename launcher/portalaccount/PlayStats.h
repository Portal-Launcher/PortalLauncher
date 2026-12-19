// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <utility>

#include "People.h"

namespace PortalAccount {

class Account;
class Later;

// One play session, as the account's statistics take it.
QJsonObject playRecord(const QString& id, qint64 startMs, qint64 endMs, int minutesEastOfUtc, const Game& game, bool crashed);

// A name for a world that says nothing about it: the same world gives the same name on this
// PC every time, and nobody can read the folder or the instance out of it.
QString worldKey(const QString& accountId, const QString& instanceId, const QString& folder);

// The statistics files Minecraft wrote for this player in the worlds played since `sinceMs`:
// [{ folder, stats, fresh }], where fresh says the world was made in that time.
QJsonArray worldsPlayed(const QString& gameRoot, const QString& dashedUuid, qint64 sinceMs);

// Play statistics for the person's own look back at their year. Nothing is noted and nothing
// is sent unless they switched statistics on for their account. Sessions and what the game counted
// in its worlds wait on this PC and go with the next round of what can wait (see Later).
class PlayStats : public QObject {
    Q_OBJECT
   public:
    static PlayStats* get();
    // For the launcher there is the one get() gives. A test makes its own, on an account of its own.
    PlayStats(Account* account, Later* later);

    // How long a session can be, in milliseconds: a day. A PC that slept with the game open, or a clock that was
    // set, must not turn into a session the service refuses.
    static constexpr qint64 kLongest = 24LL * 60 * 60 * 1000;

    void started(const QString& instanceId, const Game& game, const QString& gameRoot);
    void stopped(const QString& instanceId, bool crashed);
    // Sessions that waited to be sent are dropped: the person removed their statistics.
    void forget();
    // The game of this instance is up: downloads and the loader's own start are over, the time played begins.
    void gameUp(const QString& instanceId);
    // A clock that only goes forward, in milliseconds. A test brings its own.
    void setClock(std::function<qint64()> clock) { m_clock = std::move(clock); }
    // A game that is up is written down every few minutes and when the launcher closes. If the launcher or the PC
    // goes down with the game, the next start finds it and keeps it as a session that ended at the last mark.
    void mark();

   public slots:
    // From the instance: the game itself is up (or down again).
    void gameChanged(bool up);

   private:
    // Whether this account has statistics switched on. Asked of the service when it has answered, and
    // remembered on this PC, so a session played with no connection is kept for later like any other.
    bool wanted(const QString& account) const;
    void noteChoice();
    void addSections();
    void recover(const QString& account);

    struct Running;
    void sendWorlds(const QJsonArray& worlds, const Running& run, const QString& account, int year, const QString& instanceId);

    struct Running {
        // The session's own id, the same in the marks and in the record that is sent.
        QString id;
        Game game;
        QString root;
        // When the game itself came up: by the clock on the wall, and by the one that only goes forward.
        qint64 start = 0;
        qint64 upAt = 0;
        bool up = false;
        // Whose session it is: the account that was signed in when it began.
        QString account;
    };

    Account* m_service;
    Later* m_later;
    std::function<qint64()> m_clock;
    QHash<QString, Running> m_running;
    QTimer m_marks;
    // The account's statistics are full: nothing more is sent until they are deleted.
    bool m_full = false;
};

}  // namespace PortalAccount
