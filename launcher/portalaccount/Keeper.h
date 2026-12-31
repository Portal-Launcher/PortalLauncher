// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QLockFile>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "Account.h"
#include "PeerLink.h"
#include "SharedWorld.h"
#include "Shelf.h"
#include "worldkeep/KeptWorld.h"
#include "worldkeep/WorldSave.h"

namespace PortalAccount {

class GoogleDrive;
class KeepLink;

// What the Keeper needs of the launcher around it. The real one is KeeperHost.cpp; a test brings its own, so that two
// PCs, a service and a power cut fit into one program.
class KeeperHost : public QObject {
    Q_OBJECT
   public:
    using QObject::QObject;
    using Callback = Account::Callback;
    struct Instance {
        QString id;
        QString root;
        QString game;  // the game's folder, which holds "saves"
        bool running = false;
    };
    // Who is signed in, empty for nobody, and the name of this PC to the service.
    virtual QString account() const = 0;
    virtual QString device() const = 0;
    virtual bool online() const = 0;
    // Whether the service has shared worlds at all. One that doesn't say so is asked nothing about them.
    virtual bool offered() const { return true; }
    virtual void ask(QObject* ctx, const QJsonObject& message, const Callback& then) = 0;
    // A folder for this account's notes about shared worlds.
    virtual QString notes() const = 0;
    virtual QList<Instance> instances() const = 0;
    virtual Game gameOf(const QString& instanceId) const = 0;
    // Runs on a worker.
    virtual std::function<WorldNeeds()> needsOf(const QString& instanceId) const = 0;
    // Any game at all is running on this PC.
    virtual bool playing() const = 0;
    // This player's own Google Drive, nothing when this build has none to offer. It is the account's before
    // accountChanged() is said.
    virtual GoogleDrive* drive() const { return nullptr; }
    // Whether a game, and not Portal itself, is seen to have a world open. Runs on a worker.
    virtual std::function<bool(const QString& world)> opened() const;

   signals:
    // Signed in as somebody else or not at all; the line came or went.
    void accountChanged();
    void lineChanged();
    void heard(const QJsonObject& message);
};

// Worlds that friends keep going together, on this PC: which are here, whose turn it is, and getting them from PC to PC.
//
// It never trusts a plan it made earlier. Whenever something happened it looks at what is really on the drive and at
// what the service says, and takes the one next step that is safe. So a power cut, a lost answer or a line that broke
// are nothing special: it looks again. The rules it keeps:
//
// - A world goes to the game only when the service said it is this PC's turn, or its owner chose to play unseen.
// - An evening is told to the service only when it is complete on the drive, and nothing of it is removed here before
//   the service has it.
// - What the others went on without becomes a world of the player's own. Nothing is ever thrown away for them.
class Keeper : public QObject {
    Q_OBJECT

   public:
    explicit Keeper(KeeperHost* host, QObject* parent = nullptr);
    ~Keeper() override;
    // The launcher's own.
    static Keeper* get();
    // Portal is closing. What is being written is finished, nothing new begins.
    void stop();

    struct Shown {
        SharedWorld world;
        WorldHere here;
        WorldCard card;
        QString instanceId;
        // 0 to 1 while something is saved, checked or fetched; -1 when it can't be said.
        double progress = -1;
        qint64 secondsLeft = -1;
        // To these it is on its way from here right now, how far the slowest is, and how long that takes.
        QStringList givingTo;
        double givingProgress = -1;
        qint64 givingLeft = -1;
        // The folder among Minecraft's worlds while it is there, and the picture the game made of it.
        QString folder;
        // Every name that folder had since the world is kept.
        QStringList folders;
        QString picture;
        // A sentence about what went wrong last, until it works.
        QString problem;
        // With a question: what is not right about that evening.
        QStringList damage;
        // The newest evening on its way to this player's Google Drive, or what keeps it from there.
        Shelf::Status shelf;
        // It lies there, or in a friend's, and the others can have it without this PC.
        bool shelved = false;
        // The newest save lies in this player's own Google Drive, put there by this PC.
        bool inDrive = false;
        // Nobody can put it anywhere yet, because its owner has not connected a Google Drive.
        bool shelfless = false;
        // This player appears offline, so no friend's PC was asked for the newest evening.
        bool unasked = false;
        // It is only about to be shared. Until it is, that can be called off at any time.
        bool sharing = false;
        // There can be more of it here than is seen: its instance or its copy can't be found or read right now, or a sharing
        // that was called off isn't cleared away yet.
        bool unsure = false;
        bool operator==(const Shown& other) const = default;
    };
    QList<Shown> worlds() const;
    std::optional<Shown> world(const QString& id) const;
    // Where a world can go on this PC, by ID.
    QStringList instances() const;
    // How the service calls this PC, to tell it from another one of the same player.
    QString device() const { return m_host->device(); }
    // Nothing when this build has none to offer.
    GoogleDrive* drive() const { return m_shelf ? m_drive : nullptr; }
    // The service knows shared worlds at all.
    bool available() const { return m_available; }
    // Shared worlds that live in this instance, for whoever wants to delete or change it.
    QList<Shown> in(const QString& instanceId) const;
    // A world that is here, and what Portal wrote down about it can't be read right now. The others leave it out, and it isn't
    // gone for that.
    bool unread(const QString& id) const { return m_unread.contains(id); }
    // Of those in this instance, every name the folder of each had among Minecraft's worlds, the last one last.
    QList<QStringList> unreadIn(const QString& instanceId) const;
    // Something is on its way to a friend, or an evening is being kept: Portal should not close yet.
    bool working() const;
    // Every evening that was played here is kept, and told to the others as far as that can be done now.
    bool settled() const;
    // The friends who are fetching it from here right now get it another time.
    void stopGiving(const QString& world);

    // ---- for the door of an open world
    struct Open {
        // False while nobody new may come in: it isn't known which world the game has open, or, with `world` set, the
        // service hasn't confirmed that this shared one is still this PC's.
        bool known = true;
        QString world;  // empty: one that isn't shared, or not known yet
        // Of one that isn't shared, once it was seen which it is: its folder, when that was made, and its name in the game.
        QString folder;
        qint64 born = 0;
        QString name;
    };
    Open openIn(const QString& instanceId) const;
    bool lets(const QString& world, const QString& account) const;

    // ---- what the player does. `then` hears an empty sentence when it worked.
    using Told = std::function<void(const QString& problem)>;
    // Shares a world of an instance here, and says under which ID. `people` are asked once it is through, and whether they
    // may carry it on; `then` doesn't wait for that.
    QString share(const QString& instanceId, const QString& folder, const QString& name, const Told& then, const QMap<QString, bool>& people = {});
    // Not after all, while it isn't through yet: the world stays what and where it is.
    void unshare(const QString& world);
    void let(const QString& world, const QString& who, bool carries, const Told& then);
    void unlet(const QString& world, const QString& who, const Told& then);
    void agree(const QString& world, bool yes, bool carries, const Told& then);
    void rename(const QString& world, const QString& name, const Told& then);
    void end(const QString& world, const Told& then);
    // In which instance it is played here. Moves what is here of it when that is possible.
    void setPlace(const QString& world, const QString& instanceId, const Told& then);
    // `other`: the owner plays with another game or other mods than it had, and knows it.
    void play(const QString& world, bool other = false);
    // The owner, without the service to say whether somebody else has it.
    void playUnseen(const QString& world);
    void goOnWithout(const QString& world, const Told& then);
    // The owner puts back what somebody went on without. What was played since is kept beside it in the same way.
    void bringBack(const QString& world, int batch, const Told& then);
    // How much of shared worlds this PC has in the player's Google Drive.
    struct Shelved {
        int worlds = 0;
        qint64 bytes = 0;
    };
    Shelved shelved() const;
    // What this PC put there goes too, with `files`: first every world is compared with what lies whole on this PC, and
    // when one of them doesn't, nothing is deleted and onlyInDrive() says which. The same when another Google account is
    // connected by the time that is known. `then` hears whether all of it is gone; if not, it stays connected.
    void leaveDrive(bool files, const std::function<void(bool)>& then);
    // From the last time it was compared: their newest save isn't whole on this PC.
    struct OnlyThere {
        QString id;
        QString name;
        qint64 bytes = 0;
        bool ended = false;
        bool operator==(const OnlyThere& other) const = default;
    };
    QList<OnlyThere> onlyInDrive() const { return m_onlyThere; }
    void forgetOnlyInDrive();
    // Fetches the newest save of one that goes on, also when the one on this PC has lost something.
    void getWhole(const QString& world);

    // ---- what is left of a world that ended
    // It lies in this player's Google Drive for thirty more days, also when that is disconnected by now.
    struct Rest {
        QString id;
        QString name;
        QJsonObject game;
        QString instanceId;      // where it was played, while that is there
        qint64 until = 0;        // the day it goes; one that has passed when nobody could delete it
        qint64 bytes = 0;
        QString address;         // of the Google account
        bool connected = false;  // that one is connected, so it can be deleted now
        bool getting = false;    // on its way back to this PC
        bool wanted = false;     // the player asked for it and doesn't have it yet, so it isn't deleted on its day
        // The newest one doesn't come, or is only `here`, and there is one from before in the Drive: when that was played last.
        // -1 when nobody wrote that down, 0 when there is none to offer.
        qint64 before = 0;
        bool offered = false;    // getBefore() gets that one. Otherwise it is on its way already, or the newest may still come.
        // They have a world of their own from an older save, while the newest still lies there. The same.
        qint64 have = 0;
        bool empty = false;      // nothing of it is left in Google Drive, it only still stands in the list
        bool here = false;       // a complete save lies on this PC in Portal's own folder, and nowhere else
        qint64 olderAt = 0;      // what they have back is an older save, last played then. The newer ones are gone.
        double progress = -1;
        qint64 secondsLeft = -1;
        QString problem;
        bool operator==(const Rest& other) const = default;
    };
    QList<Rest> resting() const;
    // Puts it into that instance as a world of the player's own, beside whatever is there. It goes on after a restart.
    // `then` hears whether it began; news("back") comes when it is there, or news("older") when the newest was gone from
    // Google Drive and it is one from before.
    void getBack(const QString& world, const QString& instanceId, const Told& then);
    // The save before the one that doesn't come, as a world of their own. It is asked for the newest as before, and nothing
    // in Google Drive goes. news("before") comes when it is there.
    void getBefore(const QString& world);
    // When the save that news("older") or news("before") was about was played last.
    qint64 olderFrom(const QString& world) const { return m_olderFrom.value(world); }
    // What lies in Google Drive stays there another day when its own is over. Also takes one off the list of which nothing is
    // left, and removes one that is only `here`.
    void stopBack(const QString& world);
    // Deletes what lies in the connected Google Drive of it.
    void dropRest(const QString& world);

    // The worlds whose newest evening is on its way from this PC to the player's Google Drive right now, by name. Empty
    // when nothing moves: without a connection, or with a Drive that is full, waiting for it helps nobody.
    QStringList uploading() const;
    // Minecraft stopped in the middle: this evening counts, or it goes back to before it.
    void useEvening(const QString& world);
    void leaveEvening(const QString& world);
    // The owner makes an earlier state the newest.
    void goBack(const QString& world, const QByteArray& mark);
    // The states that are here, newest first.
    struct Past {
        int number = 0;
        QByteArray mark;
        QString byName;
        qint64 at = 0;
    };
    void past(const QString& world, QObject* ctx, const std::function<void(const QList<Past>&)>& then);
    // It is no longer shared: what is here becomes a world of the player's own, or goes.
    void keepAsOwn(const QString& world);
    void forget(const QString& world);
    void again(const QString& world);
    // The folder of an evening is gone. The world goes on from what was put away before it.
    void letGo(const QString& world);

    // ---- what the game does
    void worldEntered(const QString& instanceId);
    void worldLeft(const QString& instanceId);
    void gameStopped(const QString& instanceId, bool crashed);
    // start() could not be followed.
    void startFailed(const QString& world, const QString& why);
    // This player is in a friend's world, or was until now.
    void visiting(const QString& hostId);

   signals:
    void changed();
    // Which world is open in an instance is known now, or is another. Empty: look at all of them.
    void openChanged(const QString& instanceId);
    // A world has been open for a while and it can't be seen which: nobody comes in until it can. Portal goes on looking.
    void cannotTell(const QString& instanceId);
    // The world lies in this instance and can be opened. `running`: that game is up, so the player opens it there.
    void start(const QString& world, const QString& instanceId, const QString& folder, bool running);
    // What the world runs isn't what is in this instance. `owner` may go on all the same.
    void differs(const QString& world, const PortalAccount::WorldNeeds& needs, bool rulesOnly);
    // Something for the player to know. `kind`: "own" (an evening became a world of their own, `detail` is its name),
    // "kept" (one that ended is a world of their own now, `detail` is its name), "back" (one that had ended is on this PC again, `detail` is its name), "older" (the same, from an older save), "before" (an older save of it is, and the newest is still tried), "arrived", "handOn" (`detail` is who had to go), "gone", "ended", "taken" (somebody was faster), "problem", "shared"
    // and "notShared" (`detail` is why), when Portal was closed since somebody asked for it, "notLet" (`detail` is why one of
    // those who were chosen isn't in it).
    void news(const QString& kind, const QString& world, const QString& detail);
    // Nothing is known of this world here any more. What there is to say about it comes after this.
    void dropped(const QString& world);

   private:
    void tellApart(const QString& instanceId, int pause);
    // Which of the ordinary worlds is open. Nobody waits for it: until it is seen, friends can only ask.
    void findFolder(const QString& instanceId, const QString& worlds, bool shows, int pause);
    struct Plain {
        QString folder;
        qint64 born = 0;
        QString name;
    };
    // What a worker found on the drive.
    struct Drive {
        bool found = false;       // the instance, and in it this very copy
        bool readable = true;
        QString instanceId;
        WorldKeep::KeptWorld::Where where = WorldKeep::KeptWorld::Where::Home;
        std::optional<WorldKeep::KeptWorld::Taken> taken;
        QString folder;           // where the game has it
        QStringList folders;      // every name it had there
        QString picture;
        bool untouched = false;
        bool lost = false;        // the folder is nowhere any more
        bool unread = false;      // copies lie here, and not one can be read
        WorldKeep::KeptWorld::Source source = WorldKeep::KeptWorld::Source::There;  // while it is about to be shared
        QList<QByteArray> waiting;
        QList<QByteArray> marks;  // of what is complete here, newest first
        // The newest of those that count, and the one that is waiting to.
        std::shared_ptr<const WorldKeep::Kept> newest;
        std::shared_ptr<const WorldKeep::Kept> evening;
        QHash<QByteArray, int> numbers;
        int closed = 0;           // the highest number of those whose list can't be read right now
    };
    struct Giving {
        QPointer<KeepLink> link;
        QString who;
        qint64 done = 0;
        qint64 total = 0;
        qint64 pace = 0;
        // Since the first piece moved, and how much was there already.
        QElapsedTimer since;
        qint64 before = 0;
    };
    enum class Wish { None, Play, Unseen, Back };

    struct Room {
        QString id;
        // As the service said it last. Kept on this PC, for when there is no line.
        QJsonObject told;
        std::optional<SharedWorld> seen;
        bool fresh = false;  // said on this line
        QString instanceId;
        QString key;  // is also in the folder: a copied or renamed instance is told apart by it
        // A taking that was asked for: with its number the service can be told it was for nothing.
        QByteArray asking;
        // The folder among Minecraft's worlds it is made from, until the service has it.
        QString sharing;
        // It isn't shared after all. The service hears that first, as long as it may know of the world.
        bool calledOff = false;
        bool toldService = true;
        QString why;  // for the player, when it wasn't them who called it off
        std::shared_ptr<std::atomic_bool> halt = std::make_shared<std::atomic_bool>(false);
        bool leaving = false;  // what is here of it goes, and nothing else happens to it
        // Who is to be let in once it is shared, and whether they may carry it on. Until the service has answered for them.
        QMap<QString, bool> chosen;
        bool letting = false;
        qint64 letFrom = 0;
        // The evening somebody has to decide about, and what is wrong with it.
        QByteArray question;
        QStringList damage;
        bool over = false;

        std::optional<Drive> drive;
        // What was found is out of date. It stays until Portal has looked again, so a card doesn't jump in between.
        bool looking = false;
        bool busy = false;
        WorldHere::Doing doing = WorldHere::Doing::Nothing;
        double progress = -1;
        QElapsedTimer since;
        QString problem;
        Wish wish = Wish::None;
        qint64 wishedAt = 0;
        bool other = false;
        QByteArray back;
        // What the game does with it.
        bool starting = false;
        bool open = false;
        bool stopped = false;  // the game ended, and this is how
        bool crashed = false;
        bool clean = false;    // it was closed while Portal was watching
        // Said on this line already.
        bool saidHere = false;
        QByteArray saidHave;
        QByteArray saidWant;
        QByteArray tidied;
        QByteArray arrivedFrom;
        qint64 notBefore = 0;
        int failures = 0;
        qint64 wasWith = 0;
        QString wasWithName;
        QByteArray offered;
        QPointer<KeepLink> getting;
        QString gettingLink;
        QString gettingFrom;
        qint64 gettingPace = 0;
        QStringList triedLines;
        // Said while this PC was busy with it: who has the newest state, and on which line.
        QList<std::pair<QString, QString>> offers;
        QHash<QString, Giving> giving;
        qint64 givesFrom = 0;  // nobody gets it from here before this
        // ---- where else it lies
        bool keying = false;       // looking for the key, or saying which it is
        bool lookedForKey = false;
        bool saidWantKey = false;
        QHash<QString, qint64> keyTried;  // by line
        qint64 keyless = 0;        // the owner has it nowhere, since then
        QByteArray madeHere;       // this evening was played on this PC
        QByteArray sinceMark;      // complete here since then
        qint64 completeSince = 0;
        QByteArray wakeFor;
        bool placing = false;
        qint64 placeFrom = 0;
        bool fetching = false;
        qint64 wantedAt = 0;
        bool unasked = false;      // nobody's PC was asked, as this player appears offline
        qint64 fetchFrom = 0;
        int fetchFailures = 0;
        QByteArray lost;
        // Left the line and can come back. The player has a world of their own from each already.
        QList<QByteArray> aside;
        Told sharedTold;
    };
    using RoomPtr = std::shared_ptr<Room>;
    // A world on its way back out of Google Drive. That it is wanted stands in the Shelf's book.
    struct Back {
        QString id;
        QString instanceId;
        QString asked;     // this time, also after a restart
        QString name;
        QJsonObject game;
        int newest = 0;    // the number of the newest save there ever was
        QString home;      // in the instance, for this alone
        QByteArray mark;
        // Held while something is done, so that two launchers with the same instances don't get in each other's way.
        std::shared_ptr<QLockFile> lock;
        std::shared_ptr<std::atomic_bool> stop = std::make_shared<std::atomic_bool>(false);
        bool busy = false;
        bool fetching = false;
        bool over = false;  // it can't be got, and asking again changes nothing
        double progress = -1;
        QElapsedTimer since;
        QString problem;
        int failures = 0;
        qint64 notBefore = 0;
        int number = 0;     // of the save that is being fetched
        int only = 0;       // the player asked for this one, as the newest doesn't come. 0: the newest
        int have = 0;       // from that one they have a world already
        int bad = 0;        // so often it came to nothing, and not because of the line or the drive
        QSet<int> poor;     // those that came to nothing as well when the player asked for them
        bool shut = false;  // its link is closed, and the account isn't connected
        QString why;        // what was wrong with the newest, while an older one is fetched
        int spoilt = 0;     // so often what lies here could not be read
        QByteArray unwhole; // of a shared world: the save here that isn't complete
        bool nothing = false;
        bool here = false;  // a complete save lies in `home`, or in that of another instance, and not in Google Drive
        bool kept = false;  // nobody asked for it: it was left over, and is the only one there is
        qint64 bytes = 0;   // of that
    };
    using BackPtr = std::shared_ptr<Back>;
    using Callback = Account::Callback;

    void accountChanged();
    void enter(const QString& id, const QJsonObject& note);
    void readAgain();
    void lineChanged();
    void askList();
    void heard(const QJsonObject& message);
    void listed(const Reply& reply);
    void take(const QJsonObject& world);
    void gone(const QString& id, const QString& why);
    RoomPtr room(const QString& id) const;
    void settle(const RoomPtr& room);
    void settleSoon();
    void settleSharing(const RoomPtr& room);
    void beginShared(const RoomPtr& room, const QByteArray& mark);
    void callOff(const RoomPtr& room);
    void tellShared(const RoomPtr& room, const QString& problem);
    void letIn(const RoomPtr& room);
    void look(const RoomPtr& room);
    bool settleTaken(const RoomPtr& room);
    void settleFree(const RoomPtr& room);
    void putAway(const RoomPtr& room);
    void sendEvening(const RoomPtr& room);
    void ownEvening(const RoomPtr& room, const QString& why);
    void takeOut(const RoomPtr& room);
    void takeAfterAll(const RoomPtr& room);
    void openIt(const RoomPtr& room, const WorldKeep::KeptWorld::Taken& taken);
    void doGoBack(const RoomPtr& room, const WorldKeep::KeptWorld::Taken& taken);
    void giveBack(const RoomPtr& room, const QByteArray& random);
    void tidy(const RoomPtr& room);
    void sayHave(const RoomPtr& room);
    void want(const RoomPtr& room);
    void call(const RoomPtr& room, const QString& who, const QString& line);
    void answer(const RoomPtr& room, const QString& who, const QString& line, const QString& link, const QString& note);
    void signalTo(const RoomPtr& room, const QString& who, const QString& line, const QString& link, const QString& data);
    void got(const RoomPtr& room, const QByteArray& list);
    bool rightKey(const Room& room) const;
    void settleKey(const RoomPtr& room, bool complete);
    void sayKey(const RoomPtr& room, const QByteArray& instead);
    void settleShelf(const RoomPtr& room);
    void fetch(const RoomPtr& room);
    void missed(const RoomPtr& room, const QByteArray& mark, Shelf::Miss why, qint64 roomMissing);
    void settleIn(qint64 ms);
    void settleRest();
    void compare(const QList<Shelf::Held>& held, const std::function<void(const QList<OnlyThere>&)>& then);
    BackPtr back(const QString& world) const { return m_backs.value(world); }
    // What was wanted back when Portal closed.
    void adoptBacks();
    // Folders of those that nobody wants any more, after a power cut say.
    void sweepHomes();
    // What came was of no use. After a few times, or `atOnce`, the save before it is offered.
    void badBack(const BackPtr& back, bool atOnce = false);
    std::optional<Shelf::Lying::Save> beforeOf(const Back& back, const Shelf::Lying& there) const;
    void gotBefore(const BackPtr& back, const QString& folder, const QString& title, int number, const QByteArray& mark, qint64 at);
    void settleBack(const BackPtr& back);
    void putBack(const BackPtr& back, const QString& home, const QByteArray& list);
    void missedBack(const BackPtr& back, Shelf::Miss why, qint64 roomMissing);
    void laterBack(const BackPtr& back, const QString& problem, int seconds = 0);
    void failBack(const BackPtr& back, const QString& problem);
    // It is one of the player's own worlds now, in this folder.
    void isBack(const BackPtr& back, const QString& folder, const QString& title, int number, const QByteArray& mark, qint64 at);
    void dropBack(const BackPtr& back, qint64 atLeast = 0);
    // In every instance, as it isn't known after a restart where one was begun.
    QStringList backHomes(const QString& id) const;
    WorldKeep::Watch watch(const BackPtr& back);
    template <typename Work, typename Then>
    void workBack(const BackPtr& back, Work job, Then then);
    void hangUp(const RoomPtr& room);
    void setPaces();
    void later(const RoomPtr& room, const QString& problem, int seconds = 0);
    void write(const RoomPtr& room);
    void remove(const RoomPtr& room);
    void drop(const RoomPtr& room);
    QString noteOf(const QString& id) const;
    QString placeOf(const QString& id) const;
    // For the worker: the world as it is on the drive. Null when its instance isn't there.
    std::function<std::unique_ptr<WorldKeep::KeptWorld>()> opener(const RoomPtr& room) const;
    WorldKeep::Watch watch(const RoomPtr& room);
    WorldHere hereOf(const Room& room) const;
    Shown shown(const Room& room) const;
    void say(const QJsonObject& message, const Callback& then = {});
    // One after the other, off the window's thread. The room stays busy until `then` has run.
    template <typename Work, typename Then>
    void work(const RoomPtr& room, WorldHere::Doing doing, Work job, Then then);
    void touched();

    KeeperHost* m_host;
    GoogleDrive* m_drive = nullptr;
    Shelf* m_shelf = nullptr;
    bool m_leavingDrive = false;
    QList<OnlyThere> m_onlyThere;
    QHash<QString, BackPtr> m_backs;
    bool m_adopted = false;
    QHash<QString, qint64> m_olderFrom;
    // What is to be removed of those that were stopped. Portal may close before it was their turn.
    struct Dropped {
        QStringList homes;
        std::shared_ptr<std::atomic_bool> done = std::make_shared<std::atomic_bool>(false);
    };
    QHash<QString, Dropped> m_dropped;
    // What the service listed on this line was compared with what lies in the Drive.
    bool m_heardAll = false;
    bool m_restKnown = false;
    QThreadPool m_pool;
    std::shared_ptr<std::atomic_bool> m_stop;
    QString m_account;
    bool m_available = false;
    bool m_listed = false;
    // Every line has a number, so an answer from the one before is known as that.
    int m_line = 0;
    QHash<QString, RoomPtr> m_rooms;
    // Worlds that are here, and what Portal wrote down about them can't be read right now. With the names their folders had.
    QHash<QString, QStringList> m_unread;
    QList<MeetingPoint> m_points;
    // Instances with a world open that hasn't been told apart yet.
    QSet<QString> m_unknownOpen;
    QHash<QString, int> m_openRound;
    // The ordinary world that is open in an instance, once it was seen which it is.
    QHash<QString, Plain> m_plainOpen;
    // Every instance that has some world open right now.
    QSet<QString> m_entered;
    QTimer m_soon;
    QTimer m_again;
    bool m_touched = false;
};

}  // namespace PortalAccount
