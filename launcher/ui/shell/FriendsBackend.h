// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "notices/NoticeBook.h"
#include "portalsocial/PackState.h"
#include "portalsocial/SocialApi.h"
#include "portalsocial/SocialJson.h"

class ModrinthSignInTask;

namespace Portal {

class App;
class Library;
class PackInvite;
class PackJoin;
class Window;

// The Modrinth session, the friends list with who is online and what they play, the
// requests that wait for an answer, and the pack invites. Wraps the launcher's existing
// Modrinth client through SocialApi. Minecraft identities come from confirmed profile
// links and the running game's player list.
class FriendNotes;

class Friends : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY sessionChanged)
    Q_PROPERTY(bool signingIn READ signingIn NOTIFY packSessionChanged)
    Q_PROPERTY(QVariantMap me READ me NOTIFY sessionChanged)
    // Where the people come from: "portal" for the Portal account, "modrinth" without one.
    Q_PROPERTY(QString source READ source NOTIFY sessionChanged)
    // Shared packs are kept on Modrinth, whoever the friends are, and need its sign-in.
    Q_PROPERTY(bool packsSignedIn READ packsSignedIn NOTIFY packSessionChanged)
    Q_PROPERTY(QVariantMap packsMe READ packsMe NOTIFY packSessionChanged)
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)
    Q_PROPERTY(QVariantList recentPlayers READ recentPlayers NOTIFY changed)
    Q_PROPERTY(QVariantList online READ online NOTIFY changed)
    Q_PROPERTY(int onlineCount READ onlineCount NOTIFY changed)
    Q_PROPERTY(int playingCount READ playingCount NOTIFY changed)
    // Changes with who is in which pack, and with nothing else: every row of a search listens to it.
    Q_PROPERTY(int packsRevision READ packsRevision NOTIFY packPlayersChanged)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(QVariantList requests READ requests NOTIFY changed)
    Q_PROPERTY(QVariantList outgoing READ outgoing NOTIFY changed)
    Q_PROPERTY(QVariantList invites READ invites NOTIFY changed)
    Q_PROPERTY(bool adding READ adding NOTIFY addingChanged)
    // False while the presence socket is down: nobody can then be said to be offline.
    Q_PROPERTY(bool presenceKnown READ presenceKnown NOTIFY changed)
    // True until the first list has arrived after signing in.
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    // The service could not be asked who your friends are; it is tried again by itself.
    Q_PROPERTY(bool unreached READ unreached NOTIFY changed)
    // What the service can tell, so the page shows nothing it would have to make up:
    // { presenceSince, lastSeen, inviteSender, inviteDetails }
    Q_PROPERTY(QVariantMap capabilities READ capabilities NOTIFY sessionChanged)
    // What the player keeps about their friends for themselves: favourites, names, labels, whose world to hear about.
    Q_PROPERTY(QObject* notes READ notes CONSTANT)
    // The page says when it is on screen. Friends' Minecraft profiles are only looked at then.
    Q_PROPERTY(bool pageShown READ pageShown WRITE setPageShown NOTIFY pageShownChanged)

    // What you told your friends: { until, name, wanted: [{ id, name }] }. `until` is 0 while you said nothing; `wanted` said they
    // are in, and wait for an invite.
    Q_PROPERTY(QVariantMap myUp READ myUp NOTIFY myUpChanged)
    // Whom you told that you are in: their ID, and until when they are up for it.
    Q_PROPERTY(QVariantMap told READ told NOTIFY toldChanged)
    // Portal's service knows "up for a game" and what friends did lately. One from before does not, and neither is offered.
    Q_PROPERTY(bool social READ social NOTIFY sessionChanged)

   public:
    Friends(Library* library, App* app, QObject* parent = nullptr);
    ~Friends() override;

    // The one for a window; made the first time it is asked for.
    static Friends* forWindow(Window* window);
    // Everything of this area that QML names, under the given module. Once per process.
    static void registerTypes(const char* uri);

    QString myId() const { return m_api->userId(); }
    // What is known about a Modrinth user; empty until someone looked them up.
    PortalSocial::UserInfo user(const QString& id) const { return m_users.value(id); }
    // Looks up whoever of `ids` is not known yet, then calls back.
    void lookupPackUsers(const QStringList& ids, std::function<void()> then);

    QString source() const { return m_portal ? QStringLiteral("portal") : QStringLiteral("modrinth"); }
    bool packsSignedIn() const { return !m_forcedSignedOut && m_packApi->signedIn(); }
    QString packsId() const { return m_packApi->userId(); }
    QVariantMap packsMe() const;
    bool signedIn() const;
    bool signingIn() const { return m_signingIn; }
    QVariantMap me() const;
    QVariantList all() const { return m_all; }
    QVariantList recentPlayers() const;
    // Leaves somebody met in a game out of the players met, with a way back.
    Q_INVOKABLE void hidePlayer(const QString& uuid, const QString& name);
    // Taken off that list: not offered anywhere else either.
    Q_INVOKABLE bool hidesPlayer(const QString& uuid) const;
    Q_INVOKABLE void linkMinecraft(const QString& userId, const QString& username, const QString& observedUuid = QString());
    Q_INVOKABLE void unlinkMinecraft(const QString& userId);
    QVariantList online() const { return m_online; }
    int onlineCount() const { return static_cast<int>(m_online.size()); }
    int packsRevision() const { return m_packsRevision; }
    int playingCount() const { return m_playingCount; }
    int count() const { return static_cast<int>(m_all.size()); }
    QVariantList requests() const { return m_requests; }
    QVariantList outgoing() const { return m_outgoing; }
    QVariantList invites() const;
    bool adding() const { return m_adding; }
    bool presenceKnown() const;
    bool loading() const { return m_loading; }
    bool unreached() const;
    QVariantMap capabilities() const;
    bool pageShown() const { return m_pageShown; }
    QObject* notes() const;
    void setPageShown(bool shown);

    // The person's entry, or null.
    Q_INVOKABLE QVariant byId(const QString& userId) const;
    Q_INVOKABLE QObject* inviteById(const QString& inviteId) const;
    Q_INVOKABLE bool canJoin(const QVariant& person) const;
    // Friends who are in this pack right now, by the name Discover has for it, each with the `version` they play.
    Q_INVOKABLE QVariantList inPack(const QString& projectId) const { return m_packPlayers.value(projectId); }
    Q_INVOKABLE bool validName(const QString& username) const;
    // Unlinked people use their service picture or a letter. Never guess a Minecraft identity from a display name.
    Q_INVOKABLE QString skinFor(const QString& name) const;

    // Session
    Q_INVOKABLE void signIn();
    Q_INVOKABLE void cancelSignIn();
    Q_INVOKABLE void signOut();
    // Asks Modrinth again for the list and the invites.
    Q_INVOKABLE void refresh();
    // Asks for the connection to Portal again, and shows that it does.
    Q_INVOKABLE void reconnect();

    // People. `add` answers through addFinished with one of: sent, already, pending, incoming,
    // notFound, self, invalid, offline.
    // `playerId`, when given, is the Minecraft id of the player the name came with (a recent player): asked for by
    // id, so a name that changed since does not find somebody else.
    Q_INVOKABLE void add(const QString& username, const QString& playerId = QString());
    Q_INVOKABLE void accept(const QString& userId);
    // `quietly` when the player was told already, by the message that offered to take it back.
    Q_INVOKABLE void decline(const QString& userId, bool quietly = false);
    Q_INVOKABLE void cancelRequest(const QString& userId);
    // Takes them off the list at once and tells Modrinth a few seconds later, so the Undo on
    // the toast can still keep them as they were. Past that, Undo sends a new request.
    Q_INVOKABLE void remove(const QString& userId);
    // Removed and not yet told to Modrinth.
    Q_INVOKABLE bool removing(const QString& userId) const { return m_removals.contains(userId); }

    // Play together: start the pack a friend is in, on the same server when the pack shares one.
    // With only an invite the pack is installed first and the launch follows.
    Q_INVOKABLE void join(const QString& userId);

    // "Up for a game": your friends see it while you are here, for twelve hours or until it is taken back. For one of your
    // instances, or for anything when that is empty.
    QVariantMap myUp() const { return m_myUp; }
    Q_INVOKABLE void sayUp(bool on, const QString& instanceId = QString());
    // You changed your mind: nobody who said they are in is invited any more. Playing ends it as well, but keeps them.
    Q_INVOKABLE void takeUpBack();
    QVariantMap told() const { return m_told; }
    bool social() const;
    // You are in: they are told, and invite you.
    Q_INVOKABLE void sayIn(const QString& userId);

    // Pack invites
    Q_INVOKABLE void acceptInvite(QObject* invite);
    Q_INVOKABLE void declineInvite(QObject* invite, bool quietly = false);
    // Clears an installed invite from the inbox. The instance stays.
    Q_INVOKABLE void dismissInvite(QObject* invite);
    // An invite that came as a link: asks Modrinth what it is for and puts it with the other
    // invites, where it can be accepted or declined. Nothing is joined by opening a link.
    Q_INVOKABLE void openInvite(const QString& linkId);
    // The same, for an invite the person has already said yes to: found, it is fetched without asking again.
    Q_INVOKABLE void takeInvite(const QString& linkId);
    // The same for a link somebody pasted, in any of the shapes it comes in. False when the text
    // is not an invite at all; otherwise the answer comes through inviteLooked.
    Q_INVOKABLE bool openInviteText(const QString& text);
    // The invite id in pasted text, or nothing.
    Q_INVOKABLE QString inviteIdFrom(const QString& text) const;

    // A link the launcher was started with, or handed by a second launcher process. The page
    // that acts on it listens to linkReceived; one that arrives before the window is up waits
    // in takeLinks().
    void deliverLink(const QString& kind, const QString& id);
    Q_INVOKABLE QVariantList takeLinks();

    // Where the packs the account is in are kept, which is the sharing side's business.
    void setPackSource(std::function<QList<PortalSocial::PackRef>()> packs, std::function<QSet<QString>()> joined);
    // Called when the packs changed under it: who is joinable follows.
    void packsChanged();
    // The shared server of a pack, for a launch that follows an install.
    void setServerSource(std::function<QString(const QString& instanceId)> server) { m_serverOf = std::move(server); }
    // How to ask about files in a pack that nobody has checked: the pack's name and the files.
    void setTrustAsker(std::function<bool(const QString& pack, const ModrinthShared::PackQuestion& question)> ask) { m_trustAsker = std::move(ask); }

    // For tests and scripted runs: answers come from `api` and `presence` instead of Modrinth, and the
    // account is the one the api says it is. Neither is owned.
    void useStandIn(PortalSocial::SocialApi* api, PortalSocial::PresenceFeed* presence);
    PortalSocial::SocialApi* packApi() const { return m_packApi; }

#ifdef LAUNCHER_UI_DRIVER
    // Hooks for scripted runs; see ui-lab/GUIDE.md. The launcher itself never calls this.
    Q_INVOKABLE void lab(const QVariantMap& command);
#endif

   signals:
    void sessionChanged();
    void packSessionChanged();
    void changed();
    void addingChanged();
    void pageShownChanged();
    void myUpChanged();
    void toldChanged();
    // A friend is in for the game you asked for.
    void wantsIn(const QString& userId, const QString& name);
    // `detail` is the service's own sentence when it said why, for an outcome of "said" or "limited".
    void addFinished(const QString& username, const QString& outcome, const QString& detail);
    // A link by name came back: "linked", "notFound" or "offline".
    void linkFinished(const QString& userId, const QString& outcome);
    // A friend started a pack you can join, or an invite arrived.
    void startedPlaying(const QVariantMap& person);
    // Somebody the player wanted to hear about has a world open that the player can come into, and had not before.
    void packPlayersChanged();
    void worldOpened(const QVariantMap& person);
    void inviteReceived(QObject* invite);
    void linkReceived(const QString& kind, const QString& id);
    // A pasted invite was looked up: found, already, gone or offline (see FriendsLinks::inviteOutcome).
    void inviteLooked(const QString& linkId, const QString& outcome, const QString& packId, const QString& name);
    // An invite was accepted and its pack is in the library now, downloaded or not.
    void packInstalled(const QString& instanceId);

   public:
    // "Mia's world is open to you", with Join. Settled by itself once the world closes.
    static Notices::Notice worldNotice(const QString& userId, const QString& called, bool ask);

   private:
    struct Person {
        QString userId;
        QString name;
        QString avatar;
    };

    void connectLive();
    // Takes the people from Portal once its account is there, and from Modrinth otherwise.
    void chooseSource();
    void startPacks();
    void clearInvites();
    void watchGames();
    // `instance` is the instance's name as shown; `instanceId` finds it again after a rename.
    void recordPlayer(const QString& uuid, const QString& name, const QString& instance, const QString& instanceId = {});
    QJsonObject minecraftLinks() const;
    void saveMinecraftLink(const QString& userId, const QJsonObject& profile);
    void onSessionChanged();
    void startSession();
    void clearSession();
    // `quiet`: from the line or the clock, where most of the time nothing that is shown has changed.
    void rebuildPeople(bool quiet = false);
    // A friend somebody asked to be told about can be joined. False when that was said a while ago already.
    static bool tellWorldOpen(const QVariantMap& person);
    void answered(const QString& action, const QString& key);
    void applyFriendList(const QJsonDocument& doc);
    void fetchUsers(PortalSocial::SocialApi* api, const QStringList& ids, std::function<void()> then);
    void refreshInvites();
    void applyInvites(const QJsonDocument& doc);
    void reportFailure(const QString& what, const QString& detail);
    void handleUnauthorized();
    void sessionOver();
    void finishAdd(const QString& username, const QString& outcome, const QString& detail = QString());
    void toast(const QString& kind, const QString& title, const QString& detail = QString());
    bool entriesDiffer() const;
    PackInvite* inviteObject(const QString& inviteId) const;
    void launchInstance(const QString& instanceId, const QString& server);
    // Asks Modrinth about an invite link. A pasted one answers through inviteLooked; one that came
    // as a link to the launcher answers with a toast, since nothing on screen asked.
    void lookUpInvite(const QString& linkId, bool pasted);
    // Asks Mojang about the linked friends whose profiles are older than a few hours.
    void watchLinked();
    void seedPlayers();
    void sendRemoval(const QString& userId);
    void deliverRemoval(const QString& userId, bool first);
    void undoLeft(const QString& account, const QString& userId);
    void tellAgain();
    void askBack(const QString& userId);
    // Removals the service has not confirmed yet, in the notes of the Portal account they were made with: they
    // go out when that account is back, however Portal ended. { friend's id: since when they were friends }
    QJsonObject unconfirmed(const QString& account) const;
    void setUnconfirmed(const QString& account, const QString& userId, bool on, double since = 0);
    // Whose list this is.
    QString person() const;

    Library* m_library;
    App* m_app;
    // The people, and the shared packs. The same one unless there is a Portal account.
    PortalSocial::SocialApi* m_api;
    PortalSocial::SocialApi* m_packApi;
    PortalSocial::PresenceFeed* m_presence = nullptr;
    bool m_portal = false;
    bool m_live = true;
    // A stand-in is in use and says it is signed in whatever the real session is.
    bool m_standIn = false;
    bool m_forcedSignedOut = false;

    QSet<QObject*> m_watchedInstances;
    QSet<QObject*> m_watchedLogs;
    QHash<QString, int> m_linkRequests;
    QHash<QString, PortalSocial::UserInfo> m_users;
    // Asked of Modrinth and not in its answer: the account is gone.
    QSet<QString> m_gone;
    QList<PortalSocial::FriendEntry> m_entries;
    // Friends taken off the list and not yet told to Modrinth, with the timer that will.
    QHash<QString, QTimer*> m_removals;
    // Removals whose Undo can still be pressed, as "<account>:<friend>". They outlive a switch of accounts.
    QSet<QString> m_undoShown;
    // Undo was pressed while the service was being told.
    QSet<QString> m_keptAfterAll;
    // Taken off, and a list from before may still have them. { friend's id: since when they were friends }
    QHash<QString, double> m_parted;
    // Tells the service again of removals it could not take, more and more slowly.
    QTimer m_tellAgain;
    int m_tellAgainAfter = 0;
    // On their way to the service right now.
    QSet<QString> m_removing;
    // Whose list is on the page: see person().
    QString m_person;
    // Those of them who came into this PC's world without asking, which an Undo gives back.
    QSet<QString> m_knownBefore;
    // Links taken off a moment ago, for the Undo on their toast.
    QHash<QString, QJsonObject> m_unlinked;
    // The Minecraft name each linked friend was shown with, to notice a new one.
    QHash<QString, QString> m_shownNames;
    bool m_pageShown = false;
    QVariantMap m_myUp;
    void keepIn(const QString& id, const QString& name);
    QVariantMap m_told;
    QVariantList m_all;
    QVariantList m_online;
    QHash<QString, QVariantList> m_packPlayers;
    int m_packsRevision = 0;
    QVariantList m_requests;
    QVariantList m_outgoing;
    int m_playingCount = 0;
    bool m_presenceWasKnown = false;
    // What each friend was doing at the last rebuild, to notice who just started a pack.
    QHash<QString, QString> m_lastPresence;
    bool m_listLoaded = false;

    QList<PackInvite*> m_invites;
    bool m_invitesLoaded = false;

    int m_generation = 0;
    bool m_loading = false;
    bool m_adding = false;
    bool m_signingIn = false;
    bool m_manualRefresh = false;
    QPointer<ModrinthSignInTask> m_signInTask;
    QVariantList m_pendingLinks;
    // An invite link that arrived while signed out; opened once there is a session.
    QString m_waitingInvite;
    QStringList m_agreed;

    // What a sign out held, so Undo can give it back.
    struct Held {
        QString token;
        QString userId;
        QString username;
        bool isSession = false;
    };
    Held m_held;

    std::function<QList<PortalSocial::PackRef>()> m_packs;
    std::function<QSet<QString>()> m_joined;
    std::function<QString(const QString&)> m_serverOf;
    std::function<bool(const QString&, const ModrinthShared::PackQuestion&)> m_trustAsker;
    QTimer m_rebuildTimer;
    FriendNotes* m_notes = nullptr;
    // Whose world was open to the player the last time the list was put together.
    QSet<QString> m_openWorlds;
    // How long presence changes are gathered before the list is made again: in front, and out of sight.
    static constexpr int kRebuildSoon = 150;
    static constexpr int kRebuildAway = 5000;
    void presenceMoved();
    // "12 min" counts on while somebody is looking.
    QTimer m_minuteTimer;
    QTimer m_pollTimer;
};

}  // namespace Portal
