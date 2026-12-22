// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QTimer>

#include <memory>
#include <optional>

#include "Hands.h"
#include "Ledger.h"
#include "home/HomeSessions.h"
#include "stats/GameStats.h"

class BaseInstance;

// Keeps the ledger: brings it what the play history, the instances' counters and the worlds say, writes it down
// (portal-lifetime.json, beside portal-sessions.json) and tells the account this PC's share of it. One for the launcher.
//
// It is not one more clock. Sessions come from the one recorder of time played (home/HomeRecorder), and everything here
// follows from its signal.
namespace Portal::Lifetime {

class LifeKeeper : public QObject {
    Q_OBJECT
   public:
    static LifeKeeper* get();
    // From the launcher's start on: brings the ledger up to date once the window has settled, and joins the account.
    void begin();

    // Whose life life() is: the Portal account's player, else the player who starts games here. Without dashes.
    QString player() const;
    // Every PC's share as one.
    const Life& life() const;
    qint64 unnamed() const { return m_ledger.unnamed(); }
    QList<Doubt> doubts() const { return m_ledger.doubts(); }
    QHash<QString, QString> originNames() const;
    const QList<Session>& sessions() const { return m_ledger.sessions(); }
    // Answers to the two questions it may have: the hours nobody noted a player for, and an instance that looks like a copy.
    void nameUnnamed();
    void countDoubt(const QString& instance);
    // Follow the worlds in Minecraft's own folder too, where the game's own launcher plays. Only once asked to.
    bool ownFolder() const;
    bool ownFolderThere() const;
    void setOwnFolder(bool on);
    // Worlds are being read for the first time.
    bool reading() const { return m_firstRead && !m_worldsWaiting.isEmpty(); }

    // The card a profile is drawn from may go to the account: the player has been told, once, who will see it.
    bool told() const;
    // There is something to show and the player has not been told yet.
    bool tellDue() const;
    void setTold();

   signals:
    void changed();

   private:
    explicit LifeKeeper(QObject* parent);

    struct Playing {
        QString player;
        qint64 at = 0;
        Hands hands;
    };

    void load();
    void save();
    void dirty();
    // Sessions the ledger does not have yet.
    void takeSessions();
    // Counters, then worlds. An empty id is every instance.
    void lookAt(const QString& instance);
    void lookAtInstances();
    void readNextWorlds();
    void tookWorlds(const QString& origin, bool alone, const QHash<QString, QList<GameStats::Place>>& byPlayer);
    void tell(const Mark& mark);
    void watch();
    void gameChanged(bool up);
    void lookAtHands();
    QStringList players() const;
    void joinAccount();
    bool sharing(const QString& account) const;
    // This PC's share as it was last told to the account, renewed every third day.
    QJsonObject toldShares();
    QJsonValue cardDue(const QString& account);

    Ledger m_ledger;
    QString m_path;
    bool m_begun = false;
    bool m_readable = true;
    bool m_shared = false;
    bool m_firstRead = false;
    QTimer m_save;
    QTimer m_settle;
    QSet<QString> m_toLook;
    QStringList m_worldsWaiting;
    bool m_readingWorlds = false;
    // What each place of the game's files looked like when it was last read, so only what changed is read again.
    QHash<QString, QString> m_signatures;
    QHash<QString, Playing> m_playing;
    std::unique_ptr<HandsSource> m_hands;
    QTimer m_handsTimer;
    QElapsedTimer m_sinceLook;
    QThreadPool m_pool;
    mutable std::optional<Life> m_life;
    mutable QString m_lifeOf;
};

}  // namespace Portal::Lifetime
