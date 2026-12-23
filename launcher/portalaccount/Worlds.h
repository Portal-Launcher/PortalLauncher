// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>

#include "GuestLists.h"
#include "InstanceMatch.h"
#include "PeerLink.h"
#include "Promises.h"
#include "People.h"
#include "Service.h"
#include "StayAwake.h"
#include "WorldDoor.h"
#include "WorldNights.h"
#include "WorldTalk.h"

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
    // Who may come in, for this account's worlds in general: "off" nobody and nobody hears of it, "ask" friends who ask,
    // and a yes counts until this world is left, "friends" any friend who was added, accepted or let in on this PC; the
    // others ask, once. Each account on this PC chooses for itself: what one person wants for their friends is not what
    // another wants. A world has a choice of its own on top, see chooseHere(); "off" takes all of those back.
    static QString audience();
    static void setAudience(const QString& audience);
    // Whether the person was told what a direct line between two PCs means. Each account hears it itself.
    static bool toldDirect();
    static void setToldDirect();

    static Worlds* get();

    // Whether a game that starts now should be able to let friends in.
    static bool wanted();
    // Whether this build can go into a friend's world at all. False in a build without the connection
    // library: then nothing should offer to join, and join() says why if it is asked anyway.
    static bool canJoin() { return PeerLink::supported(); }
    // The part of Portal that opens a world goes into the game as it starts. False once a game had to start without it,
    // because it was missing or not the one this Portal came with, until one starts with it again.
    bool canOpen() const { return m_canOpen; }
    void setCanOpen(bool can);
    void attach(const QString& instanceId, AgentWorld* world);
    void gameStopped(const QString& instanceId, bool crashed);
    // Before this instance starts: the way into a friend's world that is still in its server list goes, unless this start
    // is the way in.
    void gameStarting(BaseInstance* instance);

    // ---- the world here
    struct Guest {
        QString pass;
        QString id;
        QString name;
        bool here = false;  // connected; before that they are on their way
        QPointer<PeerLink> link;
        QStringList early;  // notes that came before the link was made
        QPointer<HostTalk> talk;
        // 0 to 99 while they fetch the mods of this world, else -1.
        int getting = -1;
        bool looking = false;  // has the list of mods in front of them and has not said go yet
        bool playing = false;  // their game goes through the link right now
        bool been = false;     // and has before
        QElapsedTimer since;   // of `playing`
        Line line;
    };
    struct Knock {
        QString id;
        QString who;
        // the name this PC's friends list has for them, not the one the message came with
        QString name;
        qint64 at = 0;
        // when the question is over, in ms since the epoch, on both PCs: the page counts down to this
        qint64 expires = 0;
        // Friends come in without asking, and this one asks because they were never added on this PC.
        bool first = false;
        bool operator==(const Knock& other) const = default;
    };
    // A world is being played and friends can come in, as the audience allows.
    bool hosting() const { return m_shown; }
    QString hostingInstance() const { return m_shown ? m_here : QString(); }
    // The world that is being played, and who may come into it.
    struct Here {
        bool playing = false;
        QString instance;
        WorldKey key;
        GuestLists::Choice choice;
        // The person chose that for this very world.
        bool own = false;
        // Why nobody could get into it whatever is chosen, in AgentWorld's words. Friends are not offered it then.
        QString cannot = {};
        // What it is called, once that is known.
        QString title = {};
    };
    Here here();
    // For this world and every time it is played: "off", "ask", "list" (`people`, who then come in without asking, and
    // nobody else can ask) or "friends". While Portal can't tell which world is open it is kept until it can, and until
    // then nobody comes in without a question.
    void chooseHere(const QString& who, const QSet<QString>& people = {});
    const QList<Guest>& guests() const { return m_guests; }
    const QList<Knock>& knocks() const { return m_knocks; }
    void answerKnock(const QString& knockId, bool yes);
    void sendAway(const QString& friendId);
    void invite(const QString& friendId);
    // Who was asked into this world and is not in it: kept until the world is left.
    struct Invited {
        QString id;  // the invite, once the service took it
        QString who;
        QString name;
        qint64 at = 0;
        enum class Is { Sent, Coming, Declined, Silent } is = Is::Sent;
    };
    const QList<Invited>& invited() const { return m_invited; }
    void takeInviteBack(const QString& friendId);
    // The game went down with friends in this very world, not longer than an hour ago, and the world is played again: who
    // they were. Nobody of them comes back in by that alone; openAgain() is the host's yes, and invites them.
    QStringList again() const;
    void openAgain();
    void notAgain();
    // A friend said "I'm in" when the player was up for `game`. Kept for that evening, also over a restart, and nothing more:
    // nobody is invited until askThemIn(), which is the host's own press with their names on it.
    void promise(const QString& friendId, const QString& name, qint64 until, const Game& game);
    void unpromise(const QString& friendId);
    void forgetPromises();
    // Who is in for the game being played now, and is not in the world, on the way or asked already.
    QList<Promises::One> promised();
    void askThemIn();
    // An ordinary world friends were in for a while, on a second evening: whether they keep it going together from now on
    // can be asked, tonight and never again. Nothing happens by itself.
    std::optional<WorldNights::Offer> keepGoing();
    void keepGoingDone();
    // The person at this PC added or accepted a friend, or took one off the list. Taken off counts at once, before the
    // service is told, and ends their visit. True when they came in without asking until then, for an Undo.
    void met(const QString& id);
    void metByName(const QString& name);
    bool parted(const QString& id);

    // ---- a friend's world
    struct Visit {
        // Matching: the way is open, and what the world runs is compared with what is here before the game starts.
        // Over: they were in, and the line ended from the other side.
        enum class Step { None, Asking, Waiting, Connecting, Matching, Starting, There, Over, Failed } step = Step::None;
        QString host;
        QString name;
        Game game;
        // Empty while nothing here is known to fit.
        QString instanceId;
        // The person picked it, or it fits beyond doubt.
        bool sure = false;
        QString pass;
        // Where the game connects; the link carries it on.
        QString address;
        // The instance was running already, so the person types the address in themselves.
        bool byHand = false;
        // In, and then out again to the title screen: the game is up and the way back still open.
        bool left = false;
        Line line;
        QString problem;
        // Waiting: when the question is over, in ms since the epoch, on both PCs.
        qint64 waitsUntil = 0;
        // Since when they are in, and once it is over how long that was, in ms.
        qint64 entered = 0;
        qint64 spent = 0;
        // Closed: the host closed the world, left it or sent them away. Which of these is not told. Crashed: the host's
        // game went down. Lost: the line broke.
        enum class Why { Closed, Crashed, Lost } why = Why::Closed;
        // Portal goes back in by itself, once, when the world can be joined again: until then, else 0.
        qint64 backUntil = 0;
        // The world is in the game's own server list under Multiplayer, so there is no address to paste.
        bool listed = false;
    };
    const Visit& visit() const { return m_visit; }
    // Asking, waiting, connecting, starting or in: anything but not started, over and failed.
    bool onTheWayTo(const QString& hostId) const
    {
        return m_visit.host == hostId && m_visit.step != Visit::Step::None && m_visit.step != Visit::Step::Over && m_visit.step != Visit::Step::Failed;
    }
    // Says it once (opensAgain) when that friend's world can be joined the next time. Forgotten with the evening.
    void tellWhenOpen();
    // The instances here that run the friend's version, best first is matchInstance()'s answer.
    static QList<Candidate> instances();
    // `sure`: goes in with that one also when the friend's launcher does not say what the world runs. Without it the
    // person is asked then (chooseInstance).
    void join(const QString& hostId, const QString& instanceId, bool sure);
    void acceptInvite(const Invite& invite, const QString& instanceId, bool sure);
    // The answer to compareMods and chooseInstance: the game goes in with this one.
    void goWith(const QString& hostId, const QString& instanceId);
    // How far fetching what is missing is, for the host to see.
    void getting(int percent);
    // Whether friends who were let in are told which mods the world runs.
    static bool tellsMods();
    void leave();
    // The game that startGame() asked for could not be started. `why` is a sentence for the person.
    void startFailed(const QString& instanceId, const QString& why);

   signals:
    void hostingChanged();
    void visitChanged();
    void knocked(const QString& knockId, const QString& name);
    void guestCame(const QString& name);
    void guestLeft(const QString& name);
    // The game has to be started and sent to this address.
    void startGame(const QString& instanceId, const QString& address);
    // What the friend's world runs. Whoever hears it answers with goWith() or leave().
    void compareMods(const PortalAccount::WorldMods& world);
    // The friend's launcher does not say what the world runs, and nothing here fits for sure. The same answers.
    void chooseInstance();
    // Something that went wrong and has no place of its own on the page.
    void trouble(const QString& title, const QString& detail);
    // A knock was answered, taken back or ran out.
    void knockOver(const QString& knockId);
    // What tellWhenOpen() was asked for.
    void opensAgain(const QString& who, const QString& name);
    // Somebody is in for the game the player is up for; `first`: nobody was before them.
    void promisedBy(const QString& name, bool first);

   private:
    explicit Worlds(QObject* parent);

    void heard(const QJsonObject& message);
    void accountChanged();
    void worldChanged(const QString& instanceId);
    // Whose world friends hear of: the one being played, else the one entered last.
    QString pickHere() const;
    // Nobody is let in any more: everybody goes, and the world closes what it opened for them.
    void closeWorld(const QString& instanceId);
    void worldFailed(const QString& instanceId, const QString& reason);
    void show();
    void letIn(const QString& pass, const QString& who);
    // `lost`: the line to them broke, nobody sent them away. Their launcher may come back by itself.
    void dropGuest(const QString& pass, bool tellThem, bool lost = false);
    Guest* guest(const QString& pass);
    void startVisit(const QString& hostId, const QString& instanceId, bool sure);
    void enter(const QString& pass);
    void visitFailed(const QString& problem);
    void visitEnded();
    void visitOver(Visit::Why why, bool settled);
    // What friends are doing changed: a world somebody waits for may be open again.
    void hostsChanged();
    void askAgain();
    void askToJoin(qint64 wait);
    // The world's entry in the game's server list. True when it is in there.
    bool listVisit(const BaseInstance* instance);
    void setStep(Visit::Step step);
    void match(PeerLink* link);
    void begin();
    // Gives everybody who is in the list of this world's mods. It is read once for a world.
    void tellMods();
    void friendsChanged();
    void quitting();
    // Makes a connection for a pass, with the servers the service names for it.
    void makeLink(PeerLink::Side side, const QString& pass, const std::function<void(PeerLink*)>& then);

    QHash<QString, QPointer<AgentWorld>> m_worlds;
    // The instances whose world is being played, the one entered last at the end.
    QStringList m_entered;
    QString m_here;  // the instance whose world is the one friends hear of
    bool m_shown = false;
    bool m_canOpen = true;
    // What the service was last told: the instance and who may come in. Nothing is said twice.
    QString m_told;
    // A world.open the service could not take yet is asked again, with a longer pause each time.
    QTimer m_retry;
    int m_retryPause = 0;
    // The account guests came in through and visits go out on. A new sign-in of the same one keeps them.
    QString m_account;
    // The meeting points the host's side uses for every friend after the first one in this world: one relay
    // credential a world, not one a friend (the friend's side has a relay of its own).
    std::optional<QList<MeetingPoint>> m_hostPoints;
    QList<Guest> m_guests;
    QList<Knock> m_knocks;
    QList<Invited> m_invited;
    void inviteIs(const QString& inviteId, Invited::Is is);
    void knockGone(const QString& id);
    // Takes the questions `over` says yes to off the page, answered or not.
    void dropKnocks(const std::function<bool(const Knock&)>& over);
    // Who comes in without a question. Read when it is first asked for, for the account that is signed in then.
    std::optional<WorldDoor> m_door;
    WorldDoor& door();
    // Who may come into which world, for the account that is signed in.
    std::optional<GuestLists> m_lists;
    GuestLists& lists();
    void keepLists();
    // How long each friend was in this world, in ms, and the evenings they were.
    QHash<QString, qint64> m_wereIn;
    void countIn(const Guest& guest);
    std::optional<WorldNights> m_nights;
    WorldNights& nights();
    void keepNights();
    // Who is in for tonight, for the account that is signed in.
    std::optional<Promises> m_promises;
    Promises& promises();
    void keepPromises();
    WorldKey keyHere() const;
    GuestLists::Choice choiceHere();
    // Chosen while it was not known which world is open.
    std::optional<GuestLists::Choice> m_blind;
    // The people of the shared world that is open here; nothing for any other world. Nobody at all while it isn't known
    // which world it is.
    std::optional<QSet<QString>> onlyHere() const;
    // It turned out which world is open, or who may be in it changed.
    void keepChanged();
    void keepDoor();
    // What was chosen for the whole PC, before each account chose for itself.
    void settleChoices();
    // How long each friend has been waited for in this world, whatever number of links that took.
    QHash<QString, std::shared_ptr<HostTalk::Stay>> m_stays;
    // Friends on whose way in somebody else was turned away, which is said once for each.
    QStringList m_warned;
    // The mods of the world here, read when it opens for the first friend. Counted, so a slow answer about the world
    // before is not taken for this one.
    int m_worldTurn = 0;
    bool m_readingMods = false;
    std::optional<WorldMods> m_mods;
    QString m_sharedPack;
    // The running games whose person was told that nobody hears of their world.
    QStringList m_toldSharing;

    // This PC doesn't fall asleep under a friend who is in the world, or while an evening is on its way to one.
    StayAwake* m_awake;
    void stayAwake();
    // How many friends are in, told to the others a moment after it changed.
    QTimer m_counting;
    int m_inside = 0;

    // Who was in the world when the game went down, in memory only: not a word of it outlives Portal or that hour.
    struct Fell {
        WorldKey key;
        QStringList people;
        qint64 until = 0;
    };
    std::optional<Fell> m_fell;

    Visit m_visit;
    // The port the game knew for this friend's world. The next line there takes it again.
    QString m_portHost;
    quint16 m_port = 0;
    // The host's world blinked while the question was out: it is asked again once the world is back.
    bool m_askAgain = false;
    // After a line that broke, whether the host still has a word on it. Then until when Portal would go back in.
    QTimer m_back;
    bool m_settled = false;
    qint64 backUntil() const;
    QString m_listedIn;
    struct Tell {
        QString host;
        QString name;
        bool open = false;
        qint64 until = 0;
    };
    std::optional<Tell> m_tell;
    QPointer<PeerLink> m_link;
    QPointer<GuestTalk> m_talk;
    Stuck m_stuck = Stuck::No;
    QStringList m_early;
    QTimer m_waiting;
    QTimer m_starting;
};

}  // namespace PortalAccount
