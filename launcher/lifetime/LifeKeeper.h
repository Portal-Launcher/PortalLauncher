// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QTimer>

#include <functional>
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
    // Somebody else has played here too: what the instances add up to is not one life.
    bool shared() const { return m_ledger.shared(); }
    qint64 unnamed() const { return m_ledger.unnamed(); }
    QList<Doubt> doubts() const;
    // Hours on worlds' clocks that may be counted already, in seconds.
    qint64 perhaps() const { return m_ledger.perhaps(player()); }
    QHash<QString, QString> originNames() const;
    // The pack each origin came from, as Origin::pack says it; without the packs of one's own.
    QHash<QString, QString> originPacks() const;
    const QList<Session>& sessions() const { return m_ledger.sessions(); }
    // Answers to the questions it may have: the hours nobody noted a player for, an instance that looks like a copy or
    // came with hours on it, and worlds that were played longer than Portal has seen.
    void nameUnnamed();
    void countDoubt(const QString& instance);
    void countPerhaps();
    // Follow the worlds in Minecraft's own folder too, where the game's own launcher plays. Only once asked to.
    bool ownFolder() const;
    bool ownFolderThere() const;
    void setOwnFolder(bool on);
    // Worlds are being read for the first time.
    bool reading() const { return m_firstRead && (m_readingWorlds || !m_worldsWaiting.isEmpty()); }

    // The player has said, once and on whichever PC, that others may see their page. Until then the account shows nobody
    // any part of it, and the card it is drawn from stays here.
    bool told() const;
    // What friends would see of the player, made now from what is known here; empty before they said who may.
    QJsonObject ownCard() const;
    // It is still to be asked.
    bool tellDue() const;
    // Whether what is played is kept with this account. Off, nobody else sees any of it either.
    bool sharing(const QString& account) const;

   signals:
    void changed();
    // A first of its kind was read in one of a player's worlds or servers: which it was, when, and where. For the record on
    // this PC alone (evenings/EveningKeeper): the ledger keeps the time, and the account is told no more than that.
    void firstRead(const QString& player, const QString& what, qint64 at, const QString& instance, const QString& kind, const QString& key, const QString& name);

   private:
    explicit LifeKeeper(QObject* parent);

    struct Playing {
        QString player;
        qint64 at = 0;
        Hands hands;
        // Time that passed on the clock between two looks and nowhere else: the PC slept, or its clock was set right.
        // When it was noticed, and how long, in ms.
        QList<QPair<qint64, qint64>> gaps;
    };
    // An instance nobody has looked at yet, and what its counter said when it appeared.
    struct Appeared {
        QString uuid;
        qint64 counter = 0;
        qint64 at = 0;
    };
    // A world as it was read. A server's counts are kept by instance, and what the instance is may be known only later.
    struct Read {
        WorldSeen world;
        QString server;
    };
    // An instance whose folder was read, for when all of them are.
    struct Folded {
        QList<Read> worlds;
        QHash<QString, QString> signatures;
    };

    void load();
    // Notes what this PC is called, beside the record and with the account: when the record is lost, its hours are still
    // this PC's to the account.
    void noteNames();
    // Every PC's share as the account has it, and as it was told last.
    QHash<QString, Share> fromAccount() const;
    void save();
    void dirty();
    // Sessions the ledger does not have yet. `missed`: those of earlier runs, that came in while nobody was listening.
    void takeSessions(bool missed = false);
    // `life` without the instances the player left out of their statistics.
    Life shown(const Life& life, const QString& who, bool told) const;
    void settle();
    // Counters, then worlds. An empty id is every instance.
    void lookAt(const QString& instance);
    void lookAtInstances();
    void readNextWorlds();
    void tookWorlds(const QString& id, const QHash<QString, QList<GameStats::Place>>& byPlayer, const QHash<QString, QString>& signatures);
    // Every folder that was waiting is read: now it can be said which world is whose.
    void settleWorlds();
    std::optional<Seen> seenNow(const QString& id) const;
    // The game is over, and what it left behind is taken.
    void gameOver(const QString& id, qint64 at);
    void tell(const Mark& mark);
    void watch();
    void gameChanged(bool up);
    void lookAtHands();
    QStringList players() const;
    void joinAccount();
    // What the account, or the last telling, says of this PC. When that is more than the record here has, the record was
    // put back from a backup, and goes on under a new name. `heard`: as the account has it.
    void heed(const QString& account, const QJsonObject& there, bool heard);
    // This PC's share as it was last told to the account, renewed every third day.
    QJsonObject toldShares();
    QJsonValue cardDue(const QString& account);

    Ledger m_ledger;
    QString m_path;
    QString m_named;  // as the names file says it
    bool m_begun = false;
    bool m_readable = true;
    bool m_shared = false;
    // When the account last took a summary for the page, from any PC, in ms; 0 while it has none.
    qint64 m_cardThere = 0;
    bool m_firstRead = false;
    // The history was read, with every instance there to say whether it counts. Nothing is told before that.
    bool m_settled = false;
    QTimer m_save;
    QTimer m_settle;
    QTimer m_afterGame;
    QSet<QString> m_toLook;
    QStringList m_worldsWaiting;
    QHash<QString, Folded> m_read;
    bool m_readingWorlds = false;
    // What each place of the game's files looked like when it was last read, so only what changed is read again.
    QHash<QString, QString> m_signatures;
    QHash<QString, Playing> m_playing;
    QHash<QString, Appeared> m_appeared;  // by instance, until it was looked at
    std::unique_ptr<HandsSource> m_hands;
    QTimer m_handsTimer;
    QElapsedTimer m_sinceLook;
    qint64 m_lookedAt = 0;
    // When this run last had the account's own copy of every PC's share, and asked for it.
    QElapsedTimer m_heard;
    QElapsedTimer m_askedFor;
    std::function<void()> m_hearAgain;
    QThreadPool m_pool;
    mutable std::optional<Life> m_life;
    mutable QString m_lifeOf;
    QString m_heeded;  // the account whose last telling was looked at in this run
};

}  // namespace Portal::Lifetime
