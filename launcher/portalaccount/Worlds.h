// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "InstanceMatch.h"
#include "PeerLink.h"
#include "People.h"

class AgentWorld;
class BaseInstance;

namespace PortalAccount {

struct Reply;

// What an instance is, in the words friends' launchers compare.
Game gameOf(BaseInstance* instance);

// Letting friends into a singleplayer world, and going into theirs.
//
// A world is never open just because it could be. Friends see that there is one and may ask; the
// world itself is opened, on this PC only, at the moment the first friend is let in. What the person
// chose is checked here as well as by the service, so a mistake there lets nobody in either.
class Worlds : public QObject {
    Q_OBJECT

   public:
    // Who may come in: "off" nobody and nobody hears of it, "ask" friends who ask each time,
    // "friends" any friend.
    static QString audience();
    static void setAudience(const QString& audience);

    static Worlds* get();

    // Whether a game that starts now should be able to let friends in.
    static bool wanted();
    void attach(const QString& instanceId, AgentWorld* world);
    void gameStopped(const QString& instanceId);

    // ---- the world here
    struct Guest {
        QString pass;
        QString id;
        QString name;
        bool here = false;  // connected; before that they are on their way
        QPointer<PeerLink> link;
        QStringList early;  // notes that came before the link was made
    };
    struct Knock {
        QString id;
        QString who;
        QString name;
        qint64 at = 0;
        bool operator==(const Knock& other) const = default;
    };
    // A world is being played and friends can come in, as the audience allows.
    bool hosting() const { return m_shown; }
    QString hostingInstance() const { return m_shown ? m_here : QString(); }
    const QList<Guest>& guests() const { return m_guests; }
    const QList<Knock>& knocks() const { return m_knocks; }
    void answerKnock(const QString& knockId, bool yes);
    void sendAway(const QString& friendId);
    void invite(const QString& friendId);

    // ---- a friend's world
    struct Visit {
        enum class Step { None, Asking, Waiting, Connecting, Starting, There, Failed } step = Step::None;
        QString host;
        QString name;
        Game game;
        QString instanceId;
        QString pass;
        // Where the game connects; the link carries it on.
        QString address;
        // The instance was running already, so the person types the address in themselves.
        bool byHand = false;
        QString problem;
    };
    const Visit& visit() const { return m_visit; }
    // Asking, waiting, connecting, starting or in: anything but not started and failed.
    bool onTheWayTo(const QString& hostId) const { return m_visit.host == hostId && m_visit.step != Visit::Step::None && m_visit.step != Visit::Step::Failed; }
    // The instances here that run the friend's version, best first is matchInstance()'s answer.
    static QList<Candidate> instances();
    void join(const QString& hostId, const QString& instanceId);
    void acceptInvite(const Invite& invite, const QString& instanceId);
    void leave();
    // The game that startGame() asked for could not be started. `why` is a sentence for the person.
    void startFailed(const QString& instanceId, const QString& why);

   signals:
    void hostingChanged();
    void visitChanged();
    void knocked(const QString& who, const QString& name);
    void guestCame(const QString& name);
    void guestLeft(const QString& name);
    // The game has to be started and sent to this address.
    void startGame(const QString& instanceId, const QString& address);
    // Something that went wrong and has no place of its own on the page.
    void trouble(const QString& title, const QString& detail);

   private:
    explicit Worlds(QObject* parent);

    void heard(const QJsonObject& message);
    void worldChanged(const QString& instanceId);
    void show();
    void letIn(const QString& pass, const QString& who);
    void dropGuest(const QString& pass, bool tellThem);
    Guest* guest(const QString& pass);
    void startVisit(const QString& hostId, const QString& instanceId);
    void enter(const QString& pass);
    void visitFailed(const QString& problem);
    void visitEnded();
    void setStep(Visit::Step step);
    void friendsChanged();
    void quitting();
    // Makes a connection for a pass, with the servers the service names for it.
    void makeLink(PeerLink::Side side, const QString& pass, const std::function<void(PeerLink*)>& then);

    QHash<QString, QPointer<AgentWorld>> m_worlds;
    QString m_here;  // the instance whose world is the one friends hear of
    bool m_shown = false;
    QList<Guest> m_guests;
    QList<Knock> m_knocks;
    // Friends the person said yes to since this world was entered.
    QStringList m_welcome;
    // Friends on whose way in somebody else was turned away, which is said once for each.
    QStringList m_warned;
    // The running games whose person was told that nobody hears of their world.
    QStringList m_toldSharing;

    Visit m_visit;
    QPointer<PeerLink> m_link;
    QStringList m_early;
    QTimer m_waiting;
    QTimer m_starting;
};

}  // namespace PortalAccount
