// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include "People.h"

namespace PortalAccount {

class Service;

// One play session, as the account's statistics take it.
QJsonObject playRecord(const QString& id, qint64 startMs, qint64 endMs, int minutesEastOfUtc, const Game& game, bool crashed);

// A name for a world that says nothing about it: the same world gives the same name on this
// PC every time, and nobody can read the folder or the instance out of it.
QString worldKey(const QString& accountId, const QString& instanceId, const QString& folder);

// The statistics files Minecraft wrote for this player in the worlds played since `sinceMs`:
// [{ folder, stats, fresh }], where fresh says the world was made in that time.
QJsonArray worldsPlayed(const QString& gameRoot, const QString& dashedUuid, qint64 sinceMs);

// Play statistics for the person's own look back at their year. Nothing is noted and nothing
// is sent unless they switched statistics on for their account. Sessions that could not be
// sent wait on this PC and go with the next one.
class PlayStats : public QObject {
    Q_OBJECT
   public:
    static PlayStats* get();

    void started(const QString& instanceId, const Game& game, const QString& gameRoot);
    void stopped(const QString& instanceId, bool crashed);
    // Sessions that waited to be sent are dropped: the person removed their statistics.
    void forget();

   public slots:
    // From the instance: the game itself is up (or down again).
    void gameChanged(bool up);

   private:
    explicit PlayStats(Service* service);
    bool wanted() const;
    void send();

    struct Running;
    void sendWorlds(const QJsonArray& worlds, const Running& run, const QString& account, int year, const QString& instanceId);

    struct Running {
        Game game;
        QString root;
        qint64 start = 0;
        // Whose session it is: the account that was signed in when it began.
        QString account;
    };

    Service* m_service;
    QHash<QString, Running> m_running;
    bool m_sending = false;
    // The account's statistics are full: nothing more is sent until they are deleted.
    bool m_full = false;
};

}  // namespace PortalAccount
