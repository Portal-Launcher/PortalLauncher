// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "portalaccount/AccountSync.h"
#include "portalaccount/InstanceMatch.h"
#include "portalaccount/SameMods.h"


namespace Portal {

class App;
class InstanceItem;
class Library;
class Window;

// The Portal account and playing together, for the pages: who is signed in, the world friends can
// come into, and the friend's world the person is going into. The work is done in portalaccount/;
// this says it in words and lists.
class Together : public QObject {
    Q_OBJECT
    // False in a build without the service: nothing of this shows anywhere.
    Q_PROPERTY(bool available READ available CONSTANT)
    // Whether this PC can open a direct line to a friend's world at all; Join on a world is hidden when not.
    Q_PROPERTY(bool canJoinWorlds READ canJoinWorlds CONSTANT)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY accountChanged)
    // "off", "noAccount", "connecting", "signedIn", "failed"
    Q_PROPERTY(QString state READ state NOTIFY accountChanged)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY accountChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY accountChanged)
    // Portal cannot sign in because the Minecraft sign-in ran out; the way on is to sign in to Minecraft.
    Q_PROPERTY(bool accountStale READ accountStale NOTIFY accountChanged)
    // Portal accounts need a newer launcher than this one; the way on is to update.
    Q_PROPERTY(bool outdated READ outdated NOTIFY accountChanged)
    // While signing in fails: "portal" or "minecraft" when that is down for everyone, not only here (see Service).
    Q_PROPERTY(QString downForAll READ downForAll NOTIFY accountChanged)
    // The Portal account has been switched on here before. Until it has, the launcher explains it instead of
    // calling it "switched off".
    Q_PROPERTY(bool introduced READ introduced NOTIFY accountChanged)
    // There is a Minecraft account here, the Portal account has never been on, and nobody has mentioned it yet.
    Q_PROPERTY(bool unmentioned READ unmentioned NOTIFY accountChanged)
    // Signed in to the Portal account and never told so: once, that it is the Minecraft account and how to switch it off.
    Q_PROPERTY(bool untold READ untold NOTIFY accountChanged)
    Q_PROPERTY(QString name READ name NOTIFY accountChanged)
    Q_PROPERTY(QString uuid READ uuid NOTIFY accountChanged)
    // You, as your friends' list has you at this moment: { state: "offline", "online", "away" or "playing", playing }
    Q_PROPERTY(QVariantMap shown READ shown NOTIFY shownChanged)
    Q_PROPERTY(bool online READ online NOTIFY accountChanged)
    // { requests: "everyone"|"nobody", presence, stats, help }, as the service keeps it.
    Q_PROPERTY(QVariantMap prefs READ prefs NOTIFY accountChanged)
    // "Help make Portal better": "yes", "no", or empty while nobody has answered. An answer nobody has been told of
    // yet, given before the sign-in or with no connection, counts here at once.
    Q_PROPERTY(QString helpAnswer READ helpAnswer NOTIFY accountChanged)
    // False while the account's own answer has not been read, and true while one waits to reach the service.
    Q_PROPERTY(bool helpKnown READ helpKnown NOTIFY accountChanged)
    Q_PROPERTY(bool helpWaiting READ helpWaiting NOTIFY accountChanged)
    // The names of the processor and the graphics cards, which belong to that yes: "yes", "no", or empty while nobody
    // has answered.
    Q_PROPERTY(QString namesAnswer READ namesAnswer NOTIFY accountChanged)
    // They said yes before the question spoke of those names, and have not been told that they can be sent now.
    Q_PROPERTY(bool namesUntold READ namesUntold NOTIFY accountChanged)
    // The question was never put to them: they had set Portal up before there was one. Said once.
    Q_PROPERTY(bool helpUntold READ helpUntold NOTIFY accountChanged)
    // Said yes to the words of launchers up to 2.3.2, which named less: told once what was added.
    Q_PROPERTY(bool helpGrown READ helpGrown NOTIFY accountChanged)
    // Goes up when usualStart() may have an answer it had not before.
    Q_PROPERTY(int startsKnown READ startsKnown NOTIFY startsKnownChanged)
    // What Portal's service holds about this account, asked of it by lookUpHeld() and never remembered:
    // [{ kind, what }], and "", "looking", "failed" or "known".
    Q_PROPERTY(QVariantList held READ held NOTIFY heldChanged)
    Q_PROPERTY(QString heldState READ heldState NOTIFY heldChanged)
    // "Download everything": under way, and the file it went to in this run.
    Q_PROPERTY(bool copying READ copying NOTIFY copyChanged)
    Q_PROPERTY(QString copyFile READ copyFile NOTIFY copyChanged)
    // Launcher settings that are about you, not this PC, are kept with the account.
    Q_PROPERTY(bool keepSettings READ keepSettings WRITE setKeepSettings NOTIFY accountChanged)
    // Your own instances kept with the account, to fetch on another PC:
    // [{ key, name, minecraft, loaderName, mods, left: [file names that are only on the PC it came from], at, device, instanceId }]
    // instanceId is set when this PC is where it was saved from.
    Q_PROPERTY(QVariantList packs READ packs NOTIFY packsChanged)
    // Of those, the ones from another PC that this one doesn't have, for the library and the setup:
    // { key, name, minecraft, loaderName, mods, left, device, picture, played, state: "", "waiting" or "making" }
    Q_PROPERTY(QVariantList otherPacks READ otherPacks NOTIFY otherPacksChanged)
    // The account had no room for another list.
    Q_PROPERTY(bool packsFull READ packsFull NOTIFY packsChanged)
    // The instance being saved, or the key of the pack being fetched; empty when neither.
    Q_PROPERTY(QString packBusy READ packBusy NOTIFY packsChanged)
    // { name, imported } of the Modrinth account that is kept with this one, or empty.
    Q_PROPERTY(QVariantMap modrinth READ modrinth NOTIFY accountChanged)
    // Modrinth friends who have not brought theirs over yet: { provider, remote, name }
    Q_PROPERTY(QVariantList waitingFor READ waitingFor NOTIFY peopleChanged)
    Q_PROPERTY(QVariantList blocked READ blocked NOTIFY peopleChanged)
    // "modrinth" or "minecraft" while friends are being brought over.
    Q_PROPERTY(QString bringing READ bringing NOTIFY bringingChanged)

    // "off", "ask" or "friends": for your worlds in general
    Q_PROPERTY(QString audience READ audience WRITE setAudience NOTIFY worldChanged)
    // The world being played: { here, instance, known, shared, who, own, people }. `who` is "off", "ask", "list" or
    // "friends", `own` whether that was chosen for this world, `known` whether Portal can tell which world it is, and
    // `people` everybody it could be: [{ id, name, uuid, chosen }].
    Q_PROPERTY(QVariantMap world READ world NOTIFY worldChanged)
    Q_PROPERTY(bool hosting READ hosting NOTIFY worldChanged)
    Q_PROPERTY(QString hostingInstance READ hostingInstance NOTIFY worldChanged)
    // Portal's part for opening a world to friends was left out of the last game: its file is missing or not the right one.
    Q_PROPERTY(bool worldsShut READ worldsShut NOTIFY worldChanged)
    // { id, name, uuid, here }
    Q_PROPERTY(QVariantList guests READ guests NOTIFY worldChanged)
    // Asked into this world and not in it: { id, name, uuid, is }, `is` "sent", "busy" (in a game of their own, so they
    // see it afterwards), "coming", "no" or "silent"
    Q_PROPERTY(QVariantList invited READ invited NOTIFY worldChanged)
    // The game went down with friends in this world, and it is played again: who can be asked back in, { id, name }.
    Q_PROPERTY(QVariantList again READ again NOTIFY worldChanged)
    // A world friends were in on a second evening, to be kept going together: { instance, folder, name, people: [{ id, name }] }.
    // Empty when there is nothing to ask, which is nearly always: once for a world, and never beside a game.
    Q_PROPERTY(QVariantMap keepGoing READ keepGoing NOTIFY worldChanged)
    // { id, who, name, uuid, at }
    Q_PROPERTY(QVariantList knocks READ knocks NOTIFY worldChanged)

    // { step, host, name, uuid, game, instanceId, address, byHand, problem }; step is "" when there is none. `listed`: the
    // world is in the game's own server list. Waiting: `waitsUntil`. Over: `spent` in ms, `why` "closed", "crashed" or
    // "lost", `goesBack` while Portal goes in again by itself, and `open` when the world can be joined now.
    Q_PROPERTY(QVariantMap visit READ visit NOTIFY visitChanged)
    // Invites to worlds, servers and packs: { id, from, name, uuid, kind, game, expires }
    Q_PROPERTY(QVariantList invites READ invites NOTIFY peopleChanged)

   public:
    static Together* of(Window* window);
    ~Together() override;
    // Starts what the account keeps for the launcher as a whole (the settings and packs that follow it, the tray
    // note for a knock with no window open). Called once at start; a window that comes later only joins it.
    static void startKeeping();
    // One more thing that follows the account to another PC, kept by whoever it belongs to. Given again
    // under the same name (another window), the newer one takes over.
    static void keep(const PortalAccount::AccountSync::Source& source);
    // What it reads has changed.
    static void kept(const QString& key);
    // What it reads is how this PC was found: see AccountSync::asFound().
    static void asFound(const QString& key);

    bool available() const;
    static bool canJoinWorlds();
    bool enabled() const;
    void setEnabled(bool enabled);
    bool keepSettings() const;
    QVariantList packs() const;
    QString packBusy() const { return m_packBusy; }
    QVariantList otherPacks() const { return m_others; }
    bool packsFull() const;
    void setKeepSettings(bool keep);
    QString state() const;
    bool signedIn() const;
    QString problem() const;
    bool accountStale() const;
    bool outdated() const;
    QString downForAll() const;
    bool introduced() const;
    bool unmentioned() const;
    bool untold() const;
    Q_INVOKABLE void mentioned();
    QString name() const;
    QString uuid() const;
    QVariantMap shown() const;
    bool online() const;
    QVariantMap prefs() const;
    QString helpAnswer() const;
    bool helpKnown() const;
    bool helpWaiting() const;
    QString namesAnswer() const;
    bool namesUntold() const;
    Q_INVOKABLE void namesTold();
    bool helpUntold() const;
    bool helpGrown() const;
    int startsKnown() const { return m_startsKnown; }
    Q_INVOKABLE void helpTold();
    QVariantList held() const { return m_held; }
    QString heldState() const { return m_heldState; }
    bool copying() const { return m_copying; }
    QString copyFile() const { return m_copyFile; }
    QVariantMap modrinth() const;
    QVariantList waitingFor() const;
    QVariantList blocked() const;
    QString bringing() const { return m_bringing; }

    QString audience() const;
    void setAudience(const QString& audience);
    QVariantMap world() const;
    // Who may come into this world, now and whenever it is played.
    Q_INVOKABLE void chooseWorld(const QString& who);
    // With "list": whether this friend is on it.
    Q_INVOKABLE void pickForWorld(const QString& userId, bool on);
    bool hosting() const;
    bool worldsShut() const;
    QString hostingInstance() const;
    QVariantList guests() const;
    QVariantList invited() const;
    Q_INVOKABLE void takeInviteBack(const QString& userId);
    QVariantList again() const;
    QVariantMap keepGoing() const;
    // It was answered, whichever way.
    Q_INVOKABLE void keepGoingDone();
    // The host's yes to all of them at once: they are invited.
    Q_INVOKABLE void openAgain();
    Q_INVOKABLE void notAgain();
    // Once, when the world the last visit was in can be joined again.
    Q_INVOKABLE void tellWhenOpen();
    QVariantList knocks() const;
    QVariantMap visit() const;
    QVariantList invites() const;

    Q_INVOKABLE void retry();
    Q_INVOKABLE void setPref(const QString& key, const QVariant& value);
    Q_INVOKABLE void answerHelp(bool on, bool named);
    Q_INVOKABLE void answerNames(bool on);
    Q_INVOKABLE void lookUpHeld();
    // A use of one of the launcher's features (PlayLedger). Nothing unless the player helps make Portal better.
    Q_INVOKABLE void used(const QString& name);
    // "Fix it" was used on the last crash of this instance.
    Q_INVOKABLE void fixTried(const QString& instanceId);
    // Seconds that packs with about as many mods take to start on PCs with about as much memory as this one, from
    // everybody who helps make Portal better. 0 while that is not known, or for somebody who does not help. The service
    // sends its whole table and the row is found here, so asking says nothing about this PC.
    Q_INVOKABLE double usualStart(int mods, const QString& loader);
    // Whether a search box in one part of the launcher going from `before` to `now` is a new search, and if so counts it.
    Q_INVOKABLE void searched(const QString& where, const QString& before, const QString& now);
    Q_INVOKABLE void signOutOthers();
    // Saves everything Portal keeps about this account in the Downloads folder, the file the website gives too.
    Q_INVOKABLE void downloadEverything();
    // Deletes the account and everything kept with it. `typed` is the name, typed by hand.
    Q_INVOKABLE void deleteAccount(const QString& typed);
    // Opens portallauncher.com signed in as this account.
    Q_INVOKABLE void openWebsite();
    // The website shows a code when it was opened by itself, on this PC or another device; typing it in
    // here signs that browser in. True when the text has the shape of a code.
    Q_INVOKABLE bool looksLikeWebCode(const QString& typed) const;
    Q_INVOKABLE void approveWebCode(const QString& typed);
    // Notes what an instance is made of with the account: game version, loader, and each mod, resource
    // pack and shader by where it downloads from. No files are stored.
    Q_INVOKABLE void savePack(const QString& instanceId);
    Q_INVOKABLE void forgetPack(const QString& key);
    // Fetches the note and hands it to the New instance window as a pack file (packFetched).
    Q_INVOKABLE void getPack(const QString& key);
    // Fetches it and makes the instance, with nothing more to answer. Several go one after another.
    Q_INVOKABLE void bringPack(const QString& key);
    // Whether this instance was made that way.
    Q_INVOKABLE bool broughtPack(const QString& instanceId) const;
    // Removes the play statistics kept with the account. The switch stays as it is.
    Q_INVOKABLE void forgetStats();

    // Tells Portal which Modrinth account is yours and brings the friends over once. Portal keeps no Modrinth
    // sign-in: it is sent for that one look at the friends list, used and thrown away.
    Q_INVOKABLE void connectModrinth();
    Q_INVOKABLE void disconnectModrinth();
    // Signed in to both Portal and Modrinth, and this Portal account has no Modrinth link: linked, and the
    // Modrinth friends brought over, once, without a button. Whichever sign-in came first.
    void linkModrinthByItself();
    Q_INVOKABLE void forgetWaiting(const QString& provider, const QString& remote);
    // Sends a request to everybody on Minecraft's own friends list.
    Q_INVOKABLE void bringMinecraftFriends();
    Q_INVOKABLE void block(const QString& userId, const QString& name);
    Q_INVOKABLE void unblock(const QString& userId);

    Q_INVOKABLE void letIn(const QString& knockId);
    // The person read what a direct line between two PCs means; what they had asked for goes on.
    Q_INVOKABLE void directUnderstood();
    Q_INVOKABLE void turnAway(const QString& knockId);
    Q_INVOKABLE void sendAway(const QString& userId);
    Q_INVOKABLE void inviteToWorld(const QString& userId, const QString& name);

    // Goes to a friend's world. When it is not clear which instance to use, chooseInstance comes instead.
    Q_INVOKABLE void join(const QString& userId);
    Q_INVOKABLE void joinWith(const QString& userId, const QString& instanceId);
    // After a way in failed: the same friend with the same instance, or a word on why not.
    Q_INVOKABLE void joinAgain();
    Q_INVOKABLE void acceptInvite(const QString& inviteId, const QString& instanceId = QString());
    Q_INVOKABLE void declineInvite(const QString& inviteId);
    // The instances that run the version of that game: { instanceId, name, icon, loader, fit, sure }, best first.
    Q_INVOKABLE QVariantList choices(const QVariantMap& game) const;
    Q_INVOKABLE void leave();
    Q_INVOKABLE void copyAddress();
    // The launcher's Minecraft account this Portal account goes by, for starting a game as nobody else. Empty when it is
    // not in the launcher any more.
    static QString minecraftAccount();
    // The page of the pack somebody plays, when it is one from Modrinth or CurseForge.
    Q_INVOKABLE bool openPack(const QVariantMap& game);

   signals:
    void startsKnownChanged();
    void accountChanged();
    void shownChanged();
    void heldChanged();
    void copyChanged();
    void peopleChanged();
    void worldChanged();
    void visitChanged();
    void bringingChanged();
    // `inviteId` is empty for a join from the friends list.
    void chooseInstance(const QString& userId, const QString& name, const QVariantMap& game, const QString& inviteId);
    // The service answered for the first time for this Minecraft account.
    void welcomed();
    // A pack invite was accepted; `link` is the share link to open.
    void packInviteAccepted(const QString& link);
    void accountDeleted();
    void webCodeAnswered(bool ok);
    // Asked for once, before the first join or the first friend let in.
    void tellDirect();
    void packsChanged();
    void otherPacksChanged();
    void packFetched(const QString& file, const QString& name);

   private:
    Together(Library* library, App* app, Window* window);

    bool mine() const;
    void toast(const QString& kind, const QString& title, const QString& detail = {});
    // Both reach somebody who has the game in front.
    void noticeKnock(const QString& knockId, const QString& who);
    void noticeJoin(const QString& title, const QString& detail);
    void answered(const QString& action, const QString& key);
    void startGame(const QString& instanceId, const QString& address);
    void compareMods(const PortalAccount::WorldMods& world);
    // Whose world is being compared with what is here.
    QString m_comparingFor;
    bool toldDirect(std::function<void()> then);
    std::function<void()> m_afterTold;
    void keepWithAccount();
    // `account`: who the save was started for.
    void fetchPack(const QString& key, const std::function<void(const QString& file, const QString& name)>& then);
    void nextWanted();
    void lookAtOthers();
    void setPackBusy(const QString& what);
    void setHeld(const QString& state, const QVariantList& held = {});
    QVariantList m_held;
    QString m_heldState;
    bool m_copying = false;
    QString m_copyFile;
    // Which look is the newest: an answer to an older one, or for another account, is let go.
    int m_heldTurn = 0;
    QJsonObject m_starts;  // GET /stats/starts, once asked
    bool m_startsAsked = false;
    int m_startsKnown = 0;
    QString m_packBusy;
    QVariantList m_others;
    QTimer m_otherSoon;
    QStringList m_wanted;
    QString m_making;
    // The library is making that one now, and not something else.
    bool m_madeByLibrary = false;
    // Saved packs taken off the account a moment ago, with the account they belong to: held back until Undo runs out.
    QHash<QString, QString> m_forgetting;
    void finishForget(const QString& key);
    static void askToWiden();
    // The instances that could join a game, with what the library already read about each: an instance not
    // opened in this run still has its version and loader.
    QList<PortalAccount::Candidate> candidates() const;
    static void widenNow(bool early);
    Q_INVOKABLE void settingTouched();
    void setBringing(const QString& what);
    void saidGoodbye();

    QPointer<Window> m_window;
    Library* m_library;
    // Deleting the account was asked for here, and no answer said yet that it was done or refused.
    bool m_deleting = false;
    // Connect Modrinth was asked for before there was a Modrinth session on this PC.
    bool m_connectAfterSignIn = false;
    // Portal accounts this window already tried to link by itself, so a failure is not repeated each time /me answers.
    QSet<QString> m_autoLinkTried;
    bool m_watchingPacks = false;
    App* m_app;
    // Whose world the visit is on the way to: their invite is not shown meanwhile.
    QString m_wayTo;
    QPointer<InstanceItem> m_started;
    QMetaObject::Connection m_startWatch;
    QString m_bringing;
};

}  // namespace Portal
