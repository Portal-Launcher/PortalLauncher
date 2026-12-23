// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsBackend.h"

#include <QDir>
#include <QDateTime>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUuid>
#include "Application.h"
#include "InstanceItem.h"
#include "launch/LaunchTask.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTimer>

#include <QJSEngine>
#include <QQmlEngine>

#include <algorithm>
#include <memory>

#include "FriendNotes.h"
#include "FriendsBusts.h"
#include "FriendsJoin.h"
#include "FriendsLinks.h"
#include "FriendsManifest.h"
#include "FriendsPackInvite.h"
#include "FriendsPlayers.h"
#include "FriendsProfile.h"
#include "FriendsSharing.h"
#include "FriendsView.h"
#include "NoticesBackend.h"
#include "ShellNull.h"
#include "ShellAccounts.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "discover/DiscoverMatch.h"
#include "evenings/EveningKeeper.h"
#include "modplatform/modrinth/shared/ModrinthFriends.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "modplatform/modrinth/shared/ModrinthSignInTask.h"
#include "notices/OnceAWhile.h"
#include "portalaccount/PeopleApi.h"
#include "portalaccount/PlaySession.h"
#include "portalaccount/Service.h"
#include "portalaccount/Worlds.h"
#include "PrivateServers.h"
#include "TogetherBackend.h"
#include "portalsocial/SocialLink.h"
#include "portalaccount/PlayLedger.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#include "portalsocial/SocialApiRecorded.h"
#endif

namespace Portal {

namespace {

using PortalSocial::PresenceFeed;
using PortalSocial::SocialApi;
using Response = ModrinthShared::Response;

// A scripted run must not open a browser, so signing in there only shows the waiting state.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

// The Undo of a player who was taken out of the ones met.
const QString kShowPlayer = QStringLiteral("friends.showPlayer:");
const QString kWorldNotice = QStringLiteral("world.");
const QString kModrinthNotice = QStringLiteral("modrinth.session");
constexpr qint64 kWorldRingsMs = 30 * 60 * 1000;

QVariant none()
{
    return jsNull();
}

// The window owns these; the engine only borrows them.
QObject* lend(QObject* object)
{
    if (object)
        QJSEngine::setObjectOwnership(object, QJSEngine::CppOwnership);
    return object;
}

bool sameName(const QString& a, const QString& b)
{
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

int byNameThen(const QVariantMap& a, const QVariantMap& b)
{
    return a.value(QStringLiteral("name")).toString().compare(b.value(QStringLiteral("name")).toString(), Qt::CaseInsensitive);
}

// Friends come from Portal once it is signed in, and from the first moment on a PC where it has been
// before: somebody who also has a Modrinth session must not see that list for a second at every start.
bool portalIsSource()
{
    if (!PortalAccount::Service::available())
        return false;
    const auto* service = PortalAccount::Service::get();
    return service->signedIn() || service->expected();
}

}  // namespace

Friends::Friends(Library* library, App* app, QObject* parent) : QObject(parent), m_library(library), m_app(app), m_api(PortalSocial::liveApi()), m_packApi(m_api)
{
    m_portal = portalIsSource();
    if (m_portal)
        m_api = PortalAccount::peopleApi();
    m_person = person();
    m_presence = m_portal ? PortalAccount::peoplePresence(this) : PortalSocial::livePresence(this);
    connect(m_presence, &PresenceFeed::changed, this, &Friends::presenceMoved);

    connect(PortalAccount::Service::get(), &PortalAccount::Service::heard, this, [this](const QJsonObject& message) {
        const QString kind = message.value(QStringLiteral("t")).toString();
        // What you said before Portal was closed, or on another PC, and who is in.
        if (kind == QLatin1String("hello") && message.contains(QStringLiteral("up"))) {
            const QJsonObject up = message.value(QStringLiteral("up")).toObject();
            QVariantMap mine;
            if (!up.isEmpty())
                mine = { { QStringLiteral("until"), up.value(QStringLiteral("until")).toDouble() },
                         { QStringLiteral("name"), up.value(QStringLiteral("game")).toObject().value(QStringLiteral("name")).toString() },
                         { QStringLiteral("game"), up.value(QStringLiteral("game")).toObject().toVariantMap() },
                         { QStringLiteral("wanted"), up.value(QStringLiteral("wanted")).toArray().toVariantList() } };
            const bool same = mine.isEmpty() && m_myUp.isEmpty();
            m_myUp = mine;
            // Who was in before Portal was closed is in still.
            for (const QVariant& one : mine.value(QStringLiteral("wanted")).toList())
                keepIn(one.toMap().value(QStringLiteral("id")).toString(), one.toMap().value(QStringLiteral("name")).toString());
            if (!same)
                emit myUpChanged();
            return;
        }
        if (kind != QLatin1String("up.in"))
            return;
        const QString id = message.value(QStringLiteral("id")).toString();
        const QString name = message.value(QStringLiteral("name")).toString();
        QVariantList wanted = m_myUp.value(QStringLiteral("wanted")).toList();
        wanted.removeIf([&id](const QVariant& one) { return one.toMap().value(QStringLiteral("id")).toString() == id; });
        wanted.append(QVariantMap{ { QStringLiteral("id"), id }, { QStringLiteral("name"), name } });
        m_myUp.insert(QStringLiteral("wanted"), wanted);
        keepIn(id, name);
        emit myUpChanged();
        emit wantsIn(id, name);
        emit PortalAccount::Worlds::get()->promisedBy(name, wanted.size() == 1);
    });
    // Presence arrives in bursts, one message per friend; one pass over the list is enough.
    m_rebuildTimer.setSingleShot(true);
    m_rebuildTimer.setInterval(kRebuildSoon);
    connect(&m_rebuildTimer, &QTimer::timeout, this, [this] { rebuildPeople(true); });
    // Back in front: what was gathered meanwhile is shown now, not when its slow turn comes.
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive && m_rebuildTimer.isActive())
            m_rebuildTimer.start(kRebuildSoon);
    });

    if (m_library && m_library->store()) {
        m_notes = FriendNotes::on(m_library->store());
        // Later, because putting the list together can be what changed whose notes they are.
        connect(m_notes, &FriendNotes::changed, this, [this] { rebuildPeople(); }, Qt::QueuedConnection);
    }

    m_minuteTimer.setInterval(60 * 1000);
    connect(&m_minuteTimer, &QTimer::timeout, this, [this] {
        if (m_portal && m_playingCount > 0 && QGuiApplication::applicationState() == Qt::ApplicationActive)
            m_rebuildTimer.start(kRebuildSoon);
    });
    m_minuteTimer.start();

    // Invites and requests also reach the socket, but a quiet poll catches whatever it missed.
    m_pollTimer.setInterval(5 * 60 * 1000);
    connect(&m_pollTimer, &QTimer::timeout, this, [this] {
        if (signedIn() && !m_portal)
            refresh();  // Portal's own line says when something changed
        // Only while somebody is looking: a launcher left open behind a game asks nobody anything.
        if (packsSignedIn() && QGuiApplication::applicationState() == Qt::ApplicationActive)
            refreshInvites();
    });

    // Answers given in the bell, on Home or in a message.
    connect(NoticeCentre::get(), &NoticeCentre::acted, this, &Friends::answered);
    connect(this, &Friends::packSessionChanged, this, [this] {
        if (packsSignedIn())
            NoticeCentre::settle(kModrinthNotice);
    });

    m_tellAgain.setSingleShot(true);
    connect(&m_tellAgain, &QTimer::timeout, this, &Friends::tellAgain);

    if (m_app) {
        connect(m_app, &App::toastActionTriggered, this, [this](const QString& pressed) {
            if (m_notes && pressed.startsWith(kShowPlayer)) {
                m_notes->notThisPlayer(pressed.mid(kShowPlayer.size()), false);
                return;
            }
            // What is undone is undone for the account it was done with. "friends.undoRemove:<account>:<friend>"
            const bool named = pressed.startsWith(QLatin1String("friends.")) && pressed.count(QLatin1Char(':')) == 2;
            const QString account = named ? pressed.section(QLatin1Char(':'), 1, 1) : QString();
            const QString key = !named ? pressed : pressed.section(QLatin1Char(':'), 0, 0) + QLatin1Char(':') + pressed.section(QLatin1Char(':'), 2);
            if (named && account != m_api->userId()) {
                const QString userId = pressed.section(QLatin1Char(':'), 2);
                if (pressed.startsWith(QLatin1String("friends.undoRemove:")) && unconfirmed(account).contains(userId)) {
                    m_undoShown.remove(account + QLatin1Char(':') + userId);
                    setUnconfirmed(account, userId, false);
                    toast(QStringLiteral("success"), tr("Your friend stays on your list"));
                } else {
                    toast(QStringLiteral("info"), tr("That was with your other account"), tr("Switch back to it to change it."));
                }
                return;
            }
            static const QString resend = QStringLiteral("friends.resend:");
            static const QString keep = QStringLiteral("friends.undoRemove:");
            static const QString relink = QStringLiteral("friends.undoUnlink:");
            if (key == QLatin1String("friends.undoSignOut")) {
                if (!m_held.token.isEmpty() && !packsSignedIn())
                    ModrinthShared::storeSession(m_held.token, m_held.userId, m_held.username, m_held.isSession);
                m_held = {};
            } else if (key.startsWith(resend)) {
                const QString userId = key.mid(resend.size());
                m_api->addFriend(this, userId, [this](const Response&) { refresh(); });
            } else if (key.startsWith(relink)) {
                const QString userId = key.mid(relink.size());
                const QJsonObject before = m_unlinked.take(userId);
                // Only if nothing was linked since and they are still a friend.
                if (!before.isEmpty() && signedIn() && !byId(userId).isNull() && minecraftLinks().value(userId).toObject().isEmpty()) {
                    ++m_linkRequests[userId];
                    saveMinecraftLink(userId, before);
                }
            } else if (key.startsWith(keep)) {
                const QString userId = key.mid(keep.size());
                const QString name = m_users.value(userId).username;
                // Undone by the person here, so what they had said of this friend before holds again.
                if (m_knownBefore.remove(userId) && m_portal)
                    PortalAccount::Worlds::get()->met(userId);
                QTimer* waiting = m_removals.take(userId);
                m_undoShown.remove(account + QLatin1Char(':') + userId);
                if (m_removing.contains(userId)) {
                    // The service is being told right now. How that ends decides what there is to undo.
                    m_keptAfterAll.insert(userId);
                } else if (waiting || unconfirmed(account).contains(userId)) {
                    // The service was never told; the next list has them back as they were.
                    if (waiting)
                        waiting->deleteLater();
                    setUnconfirmed(account, userId, false);
                    toast(QStringLiteral("success"), tr("%1 stays on your list").arg(name.isEmpty() ? tr("Your friend") : name));
                    refresh();
                } else if (signedIn()) {
                    askBack(userId);
                }
            }
        });
        connect(m_app, &App::toastLeft, this, [this](const QString& key) {
            if (key.startsWith(QLatin1String("friends.undoRemove:")))
                undoLeft(key.section(QLatin1Char(':'), 1, 1), key.section(QLatin1Char(':'), 2));
        });
    }

    // A friend's Minecraft name moved on: the list says the new one.
    connect(PlayerWatch::instance(), &PlayerWatch::changed, this, [this](const QString& uuid) {
        const QString plain = PortalSocial::plainUuid(uuid);
        if (uuid.isEmpty() || (m_shownNames.contains(plain) && m_shownNames.value(plain) != PlayerWatch::instance()->nameOf(plain)))
            m_rebuildTimer.start(kRebuildSoon);
    });

    if (m_library) {
        connect(m_library, &Library::changed, this, &Friends::watchGames);
        watchGames();
        // Without the helper in the game too: who came into this world, or whose world it was, is known from its log and
        // from the visit itself.
        connect(Evenings::EveningKeeper::get(), &Evenings::EveningKeeper::met, this, [this](const QString& id, const QString& name, const QString& instanceId) {
            if (const InstanceItem* item = m_library ? m_library->itemFor(instanceId) : nullptr)
                recordPlayer(PortalSocial::dashedUuid(id), name, item->name(), instanceId);
        });
        // The first look at what is on disk waits for every instance, for their usercache files.
        if (m_library->loaded())
            seedPlayers();
        else
            connect(m_library, &Library::loadedChanged, this, [this] {
                if (m_library->loaded())
                    seedPlayers();
            });
    }
    connectLive();
    if (signedIn())
        startSession();
    if (packsSignedIn())
        startPacks();
}

Friends::~Friends()
{
    if (m_signInTask)
        m_signInTask->abort();
    // A removal still waiting for its Undo to run out goes now: the person asked for it. One that does not get out
    // any more is in the account's notes and goes at the next start.
    for (auto it = m_removals.cbegin(); it != m_removals.cend(); ++it)
        m_api->removeFriend(QCoreApplication::instance(), it.key(), [](const Response&) {});
}

Friends* Friends::forWindow(Window* window)
{
    if (!window)
        return nullptr;
    if (auto* existing = window->findChild<Friends*>(QString(), Qt::FindDirectChildrenOnly))
        return existing;
    return new Friends(window->library(), window->app(), window);
}

void Friends::registerTypes(const char* uri)
{
    // Looked up in whichever window is current when an engine asks, like the rest of the backend.
    qmlRegisterSingletonType<Friends>(uri, 1, 0, "Friends", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Friends::forWindow(Window::active())); });
    qmlRegisterSingletonType<Sharing>(uri, 1, 0, "Sharing", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Sharing::forWindow(Window::active())); });
    qmlRegisterType<FriendsView>(uri, 1, 0, "FriendsView");
    // One for the whole run: the skins it keeps are the same in every window.
    qmlRegisterSingletonType<Busts>(uri, 1, 0, "Busts", [](QQmlEngine*, QJSEngine*) -> QObject* { return lend(Busts::instance()); });
    qmlRegisterType<PlayerProfile>(uri, 1, 0, "PlayerProfile");
    qmlRegisterUncreatableType<PackInvite>(uri, 1, 0, "PackInvite", QStringLiteral("Invites come from Friends"));
    qmlRegisterUncreatableType<SharedPack>(uri, 1, 0, "SharedPack", QStringLiteral("Packs come from Sharing"));
    qmlRegisterUncreatableType<ShareJob>(uri, 1, 0, "ShareJob", QStringLiteral("The job comes from Sharing"));
    qmlRegisterUncreatableType<ShareManifest>(uri, 1, 0, "ShareManifest", QStringLiteral("Manifests come from Sharing"));
    qmlRegisterUncreatableType<ShareRows>(uri, 1, 0, "ShareRows", QStringLiteral("Rows come from Sharing"));
}

void Friends::lookupPackUsers(const QStringList& ids, std::function<void()> then)
{
    QStringList missing;
    for (const QString& id : ids) {
        if (!id.isEmpty() && !m_users.contains(id) && !missing.contains(id))
            missing.append(id);
    }
    fetchUsers(m_packApi, missing, std::move(then));
}

void Friends::chooseSource()
{
    if (!m_live)
        return;
    const bool portal = portalIsSource();
    const QString who = portal ? PortalAccount::Service::get()->id() : QString();
    if (portal == m_portal && who == m_person) {
        // The same person, and only now signed in
        if (signedIn() && !m_loading && !m_listLoaded) {
            startSession();
            emit sessionChanged();
        }
        return;
    }
    // Another source, or another account of the same one: nothing of the one before is this one's.
    clearSession();
    m_portal = portal;
    m_person = who;
    m_api = portal ? PortalAccount::peopleApi() : m_packApi;
    m_presence->disconnect(this);
    m_presence->deleteLater();
    m_presence = portal ? PortalAccount::peoplePresence(this) : PortalSocial::livePresence(this);
    connect(m_presence, &PresenceFeed::changed, this, &Friends::presenceMoved);
    if (signedIn())
        startSession();
    emit sessionChanged();
}

void Friends::connectLive()
{
    if (PortalAccount::Service::available()) {
        auto* service = PortalAccount::Service::get();
        connect(service, &PortalAccount::Service::stateChanged, this, &Friends::chooseSource);
        connect(service, &PortalAccount::Service::peopleChanged, this, [this](bool list) {
            chooseSource();
            if (m_live && m_portal && list)
                refresh();
        });
        connect(service, &PortalAccount::Service::socialChanged, this, &Friends::sessionChanged);
        connect(service, &PortalAccount::Service::lineFailed, this, [this] {
            if (unreached())
                emit changed();
        });
        connect(service, &PortalAccount::Service::meChanged, this, [this] {
            if (m_live && m_portal)
                emit sessionChanged();
        });
    }
    // Whatever the session does elsewhere (the older dialogs, a token expiring) reaches this page too.
    connect(ModrinthShared::SessionNotifier::get(), &ModrinthShared::SessionNotifier::sessionChanged, this, &Friends::onSessionChanged);
    // The older friends service owns the socket; when what it knows about the list changed, so does this.
    connect(ModrinthFriends::get(), &ModrinthFriends::changed, this, [this] {
        if (m_live && !m_portal && signedIn() && entriesDiffer())
            refresh();
    });
    connect(ModrinthFriends::get(), &ModrinthFriends::inviteNotification, this, [this] {
        if (m_live && packsSignedIn())
            refreshInvites();
    });
}

void Friends::useStandIn(SocialApi* api, PresenceFeed* presence)
{
    disconnect(ModrinthShared::SessionNotifier::get(), nullptr, this, nullptr);
    disconnect(ModrinthFriends::get(), nullptr, this, nullptr);
    if (PortalAccount::Service::available())
        disconnect(PortalAccount::Service::get(), nullptr, this, nullptr);
    if (m_presence)
        disconnect(m_presence, nullptr, this, nullptr);
    m_live = false;
    m_standIn = true;
    m_forcedSignedOut = false;
    m_portal = false;
    m_api = api;
    m_packApi = api;
    m_presence = presence;
    connect(m_presence, &PresenceFeed::changed, this, &Friends::presenceMoved);
    clearSession();
    clearInvites();
    if (signedIn()) {
        startSession();
        startPacks();
    }
    emit sessionChanged();
    emit packSessionChanged();
}

QObject* Friends::notes() const
{
    return m_notes;
}

QString Friends::person() const
{
    return m_live && m_portal ? PortalAccount::Service::get()->id() : QString();
}

void Friends::reconnect()
{
    if (!m_live || !m_portal)
        return refresh();
    m_loading = true;
    PortalAccount::Service::get()->retry();
    // The service says how it went, but not that it has begun.
    emit changed();
}

bool Friends::unreached() const
{
    return m_live && m_portal && signedIn() && !m_listLoaded && PortalAccount::Service::get()->unreached();
}

QJsonObject Friends::unconfirmed(const QString& account) const
{
    if (!m_live || !PortalAccount::Service::available() || account.isEmpty())
        return {};
    return PortalAccount::Service::get()->box().note(account, QStringLiteral("removedFriends")).toObject();
}

void Friends::setUnconfirmed(const QString& account, const QString& userId, bool on, double since)
{
    // Only Portal's own list is kept this way. One written down can be taken back whatever the page shows now.
    if (!m_live || !PortalAccount::Service::available() || account.isEmpty() || (on && !m_portal))
        return;
    QJsonObject all = unconfirmed(account);
    if (on)
        all.insert(userId, since);
    else if (all.contains(userId))
        all.remove(userId);
    else
        return;
    PortalAccount::Service::get()->box().setNote(account, QStringLiteral("removedFriends"), all.isEmpty() ? QJsonValue() : QJsonValue(all));
}

bool Friends::signedIn() const
{
    return !m_forcedSignedOut && m_api->signedIn();
}

QVariantMap Friends::me() const
{
    const QString id = m_api->userId();
    return QVariantMap{ { QStringLiteral("userId"), id },
                        { QStringLiteral("name"), m_api->username() },
                        { QStringLiteral("avatar"), m_users.value(id).avatar },
                        { QStringLiteral("minecraftUuid"), m_portal ? PortalSocial::dashedUuid(id) : QString() } };
}

QVariantMap Friends::packsMe() const
{
    const QString id = m_packApi->userId();
    return QVariantMap{ { QStringLiteral("userId"), id },
                        { QStringLiteral("name"), m_packApi->username() },
                        { QStringLiteral("avatar"), m_users.value(id).avatar } };
}

bool Friends::presenceKnown() const
{
    return m_presence && m_presence->connected();
}

QVariantMap Friends::capabilities() const
{
    // Modrinth's presence says who is online and the name of the pack they play, and nothing more.
    return QVariantMap{ { QStringLiteral("presenceSince"), m_portal },
                        { QStringLiteral("lastSeen"), false },
                        // An invite notification names the pack, not the person who sent it.
                        { QStringLiteral("inviteSender"), false },
                        { QStringLiteral("inviteDetails"), false } };
}

void Friends::setPageShown(bool shown)
{
    if (shown == m_pageShown)
        return;
    m_pageShown = shown;
    emit pageShownChanged();
    if (shown)
        watchLinked();
}

void Friends::watchLinked()
{
    if (!m_pageShown || !signedIn())
        return;
    QStringList uuids;
    if (m_portal) {
        // Friends are Minecraft players already; there is nothing to link.
        for (const auto& entry : std::as_const(m_entries)) {
            if (entry.accepted)
                uuids.append(PortalSocial::dashedUuid(entry.userId));
        }
    }
    const QJsonObject links = minecraftLinks();
    for (auto it = links.begin(); it != links.end(); ++it) {
        // Only people still on the list; a link outlives a removal in the store.
        if (!byId(it.key()).isNull())
            uuids.append(it.value().toObject().value(QStringLiteral("uuid")).toString());
    }
    // A few hours is fresh enough for a list; an open profile asks sooner (PlayerProfile).
    PlayerWatch::instance()->want(uuids, 6LL * 3600 * 1000);
}

void Friends::seedPlayers()
{
    PlayerWatch::Seeds seeds;
    for (const QVariant& value : m_library->store()->value(QStringLiteral("recentMinecraftPlayers")).toArray().toVariantList())
        seeds.recent.append(value.toMap());
    const QJsonObject accounts = m_library->store()->value(QStringLiteral("minecraftFriends")).toObject();
    for (auto account = accounts.begin(); account != accounts.end(); ++account) {
        const QJsonObject links = account.value().toObject();
        for (auto link = links.begin(); link != links.end(); ++link)
            seeds.links.append(link.value().toObject().toVariantMap());
    }
    for (auto* item : m_library->instances()) {
        if (auto* instance = item->instance())
            seeds.gameRoots.append(instance->gameRoot());
    }
    PlayerWatch::instance()->seed(seeds);
}

QVariantList Friends::invites() const
{
    QVariantList out;
    for (PackInvite* invite : m_invites)
        out.append(QVariant::fromValue(static_cast<QObject*>(invite)));
    return out;
}

QVariant Friends::byId(const QString& userId) const
{
    for (const QVariant& value : m_all) {
        const QVariantMap person = value.toMap();
        if (person.value(QStringLiteral("userId")).toString() == userId)
            return person;
    }
    return none();
}

QObject* Friends::inviteById(const QString& inviteId) const
{
    return inviteObject(inviteId);
}

PackInvite* Friends::inviteObject(const QString& inviteId) const
{
    for (PackInvite* invite : m_invites) {
        if (invite->inviteId == inviteId)
            return invite;
    }
    return nullptr;
}

bool Friends::canJoin(const QVariant& person) const
{
    const QVariantMap map = person.toMap();
    if (!map.value(QStringLiteral("world")).toString().isEmpty() && PortalAccount::Worlds::canJoin())
        return true;
    return map.value(QStringLiteral("presence")).toString() == QLatin1String("playing") &&
           (!map.value(QStringLiteral("instanceId")).toString().isEmpty() || !map.value(QStringLiteral("inviteId")).toString().isEmpty());
}

bool Friends::validName(const QString& username) const
{
    if (m_portal) {
        // A Minecraft name.
        static const QRegularExpression minecraft(QStringLiteral("^[A-Za-z0-9_]{3,16}$"));
        return minecraft.match(username).hasMatch();
    }
    return PortalSocial::validUsername(username);
}

QString Friends::skinFor(const QString&) const
{
    return {};
}

QJsonObject Friends::minecraftLinks() const
{
    // With a Portal account the friends are Minecraft players themselves.
    if (!m_library || !signedIn() || m_portal) return {};
    return m_library->store()->value(QStringLiteral("minecraftFriends")).toObject().value(myId()).toObject();
}

void Friends::saveMinecraftLink(const QString& userId, const QJsonObject& profile)
{
    if (!m_library || !signedIn()) return;
    auto accounts = m_library->store()->value(QStringLiteral("minecraftFriends")).toObject();
    auto links = accounts.value(myId()).toObject();
    if (profile.isEmpty()) links.remove(userId);
    else links.insert(userId, profile);
    accounts.insert(myId(), links);
    m_library->store()->setValue(QStringLiteral("minecraftFriends"), accounts);
    if (!profile.isEmpty()) {
        // The name they were linked by is one Portal has seen, if not when; their skin is wanted at once.
        const QString uuid = profile.value(QStringLiteral("uuid")).toString();
        PlayerWatch::instance()->sawLink(uuid, profile.value(QStringLiteral("name")).toString());
        PlayerWatch::instance()->want({ uuid }, 15 * 60 * 1000, true);
    }
    rebuildPeople();
}

void Friends::unlinkMinecraft(const QString& userId)
{
    const QJsonObject before = minecraftLinks().value(userId).toObject();
    ++m_linkRequests[userId];
    saveMinecraftLink(userId, {});
    if (before.isEmpty() || !m_app)
        return;
    // Kept for the Undo: a link made by hand is a nuisance to make again.
    m_unlinked.insert(userId, before);
    const QString name = before.value(QStringLiteral("name")).toString();
    m_app->toastAction(QStringLiteral("info"), tr("Unlinked %1").arg(name.isEmpty() ? tr("their Minecraft account") : name),
                       tr("What Portal saw of them stays on this PC."), tr("Undo"), QStringLiteral("friends.undoUnlink:") + m_api->userId() + QLatin1Char(':') + userId);
}

void Friends::linkMinecraft(const QString& userId, const QString& typed, const QString& observedUuid)
{
    const QString name = typed.trimmed();
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_]{1,16}$"));
    if (!signedIn() || !valid.match(name).hasMatch() || byId(userId).toMap().isEmpty()) {
        toast(QStringLiteral("warning"), tr("Enter a Minecraft Java username"));
        emit linkFinished(userId, QStringLiteral("invalid"));
        return;
    }
    if (!observedUuid.isEmpty()) {
        for (const auto& value : recentPlayers()) {
            const auto player = value.toMap();
            if (player.value(QStringLiteral("uuid")).toString() == observedUuid && player.value(QStringLiteral("name")).toString() == name) {
                ++m_linkRequests[userId];
                saveMinecraftLink(userId, QJsonObject{ { "uuid", observedUuid }, { "name", name } });
                toast(QStringLiteral("success"), tr("Minecraft profile linked"), name);
                emit linkFinished(userId, QStringLiteral("linked"));
                return;
            }
        }
        return;
    }
    const int requestId = ++m_linkRequests[userId];
    const QString accountId = myId();
    // Through the same source as every other question to Mojang, so a scripted run never asks the real one.
    PlayerWatch::instance()->lookupName(name, this, [this, userId, accountId, requestId](const QString& plain, const QString& proper, int status) {
        if (!signedIn() || accountId != myId() || requestId != m_linkRequests.value(userId) || byId(userId).toMap().isEmpty())
            return;
        if (plain.isEmpty()) {
            const bool nobody = status == 404 || status == 204 || status == 200;
            if (nobody)
                toast(QStringLiteral("warning"), tr("No Minecraft player has that name"), tr("Check the spelling. Names are 3 to 16 letters, digits and underscores."));
            else
                toast(QStringLiteral("warning"), tr("Minecraft could not be reached"), tr("Check your connection, then try again."));
            emit linkFinished(userId, nobody ? QStringLiteral("notFound") : QStringLiteral("offline"));
            return;
        }
        saveMinecraftLink(userId, QJsonObject{ { "uuid", PortalSocial::dashedUuid(plain) }, { "name", proper } });
        toast(QStringLiteral("success"), tr("Minecraft profile linked"), proper);
        emit linkFinished(userId, QStringLiteral("linked"));
    });
}

QVariantList Friends::recentPlayers() const
{
    if (!m_library) return {};
    QVariantList result = m_library->store()->value(QStringLiteral("recentMinecraftPlayers")).toArray().toVariantList();
    if (m_notes)
        result.removeIf([this](const QVariant& one) { return m_notes->isNotOffered(one.toMap().value(QStringLiteral("uuid")).toString()); });
    const auto links = minecraftLinks();
    for (auto& value : result) {
        auto person = value.toMap();
        const QString uuid = person.value(QStringLiteral("uuid")).toString();
        // Their figure is drawn from their skin (FriendAvatar, bust); no picture comes from anywhere else.
        person.insert(QStringLiteral("avatar"), QString());
        QString friendName;
        QString friendId;
        for (auto it = links.begin(); it != links.end(); ++it) {
            if (it.value().toObject().value("uuid").toString() == uuid) {
                friendName = m_users.value(it.key()).username;
                friendId = it.key();
                break;
            }
        }
        person.insert(QStringLiteral("friendName"), friendName);
        person.insert(QStringLiteral("friendId"), friendId);
        value = person;
    }
    return result;
}

bool Friends::hidesPlayer(const QString& uuid) const
{
    return m_notes && m_notes->isNotOffered(uuid);
}

void Friends::hidePlayer(const QString& uuid, const QString& name)
{
    if (!m_notes || uuid.isEmpty())
        return;
    m_notes->notThisPlayer(uuid, true);
    if (m_app)
        m_app->toastAction(QStringLiteral("info"), tr("%1 is not shown here any more").arg(name), tr("Also when you meet them again."), tr("Undo"), kShowPlayer + uuid);
}

void Friends::recordPlayer(const QString& uuid, const QString& name, const QString& instance, const QString& instanceId)
{
    if (!m_library) return;
    const QUuid id(uuid);
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_]{1,16}$"));
    if (id.isNull() || !valid.match(name).hasMatch()) return;
    const QString key = id.toString(QUuid::WithoutBraces);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto recent = m_library->store()->value(QStringLiteral("recentMinecraftPlayers")).toArray().toVariantList();
    // On how many different days they were in a game with the player, counted from the first time this was kept.
    int days = 1;
    for (qsizetype i = 0; i < recent.size(); ++i) {
        const auto old = recent.at(i).toMap();
        if (old.value(QStringLiteral("uuid")).toString() != key) continue;
        if (old.value(QStringLiteral("name")).toString() == name && old.value(QStringLiteral("instance")).toString() == instance &&
            now - old.value(QStringLiteral("lastSeen")).toLongLong() < 60000) return;
        // A game that goes on past midnight is still the same evening: a day begins at five in the morning.
        const auto evening = [](qint64 at) { return QDateTime::fromMSecsSinceEpoch(at).addSecs(-5 * 3600).date(); };
        days = std::max(1, old.value(QStringLiteral("days")).toInt()) + (evening(old.value(QStringLiteral("lastSeen")).toLongLong()) == evening(now) ? 0 : 1);
        recent.removeAt(i);
        break;
    }
    QVariantMap entry{ { "uuid", key }, { "name", name }, { "instance", instance }, { "lastSeen", now }, { "days", days } };
    if (!instanceId.isEmpty())
        entry.insert(QStringLiteral("instanceId"), instanceId);
    recent.prepend(entry);
    while (recent.size() > 100) recent.removeLast();
    m_library->store()->setValue(QStringLiteral("recentMinecraftPlayers"), QJsonArray::fromVariantList(recent));
    auto accounts = m_library->store()->value(QStringLiteral("minecraftFriends")).toObject();
    bool updated = false;
    for (auto account = accounts.begin(); account != accounts.end(); ++account) {
        auto links = account.value().toObject();
        for (auto link = links.begin(); link != links.end(); ++link) {
            auto profile = link.value().toObject();
            if (profile.value("uuid").toString() == key) {
                profile.insert("name", name);
                profile.insert("lastPlayed", now);
                link.value() = profile;
                updated = true;
            }
        }
        account.value() = links;
    }
    if (updated) m_library->store()->setValue(QStringLiteral("minecraftFriends"), accounts);
    PlayerWatch::instance()->sawInGame(key, name, instance);
    m_rebuildTimer.start(kRebuildSoon);
}

void Friends::watchGames()
{
    for (auto* item : m_library->instances()) {
        auto* instance = item->instance();
        if (m_watchedInstances.contains(instance)) continue;
        m_watchedInstances.insert(instance);
        connect(instance, &QObject::destroyed, this, [this, instance] { m_watchedInstances.remove(instance); });
        const auto watch = [this, instance](LaunchTask* task) {
            if (!task) return;
            auto* log = task->getLogModel().get();
            if (m_watchedLogs.contains(log)) return;
            m_watchedLogs.insert(log);
            connect(log, &QObject::destroyed, this, [this, log] { m_watchedLogs.remove(log); });
            const QString instanceName = instance->name();
            const QString instanceId = instance->id();
            const auto read = [this, log, instanceName, instanceId](int first, int last) {
                static const QRegularExpression marker(QStringLiteral("^PORTAL_PLAYER ([0-9a-fA-F-]{36}) ([A-Za-z0-9_]{1,16})$"));
                for (int row = first; row <= last; ++row) {
                    const auto match = marker.match(log->data(log->index(row, 0), Qt::DisplayRole).toString());
                    if (match.hasMatch()) recordPlayer(match.captured(1), match.captured(2), instanceName, instanceId);
                }
            };
            connect(log, &QAbstractItemModel::rowsInserted, this, [read](const QModelIndex&, int first, int last) { read(first, last); });
            read(0, log->rowCount() - 1);
        };
        connect(instance, &BaseInstance::launchTaskChanged, this, watch);
        if (instance->isRunning())
            watch(instance->getLaunchTask());
    }
}

void Friends::toast(const QString& kind, const QString& title, const QString& detail)
{
    if (m_app)
        m_app->toast(kind, title, detail);
}

void Friends::setPackSource(std::function<QList<PortalSocial::PackRef>()> packs, std::function<QSet<QString>()> joined)
{
    m_packs = std::move(packs);
    m_joined = std::move(joined);
}

void Friends::packsChanged()
{
    if (signedIn())
        m_rebuildTimer.start(kRebuildSoon);
}

// ---------------------------------------------------------------------------
// Session

// Modrinth's session, which is about packs, and about people too when there is no Portal account.
void Friends::onSessionChanged()
{
    if (!m_live)
        return;
    if (!m_portal) {
        if (signedIn())
            startSession();
        else
            clearSession();
    }
    if (packsSignedIn())
        startPacks();
    else
        clearInvites();
    emit packSessionChanged();
    emit sessionChanged();
}

void Friends::startPacks()
{
    m_invitesLoaded = false;
    m_pollTimer.start();
    refreshInvites();
    if (!m_waitingInvite.isEmpty()) {
        const QString linkId = m_waitingInvite;
        m_waitingInvite.clear();
        openInvite(linkId);
    }
}

void Friends::clearInvites()
{
    m_invitesLoaded = false;
    // Pages may still be showing an invite; they let go of it when they hear the list changed.
    const QList<PackInvite*> gone = m_invites;
    m_invites.clear();
    emit changed();
    for (PackInvite* invite : gone)
        invite->deleteLater();
}

void Friends::startSession()
{
    m_listLoaded = false;
    m_loading = true;
    m_presence->start();
    m_pollTimer.start();
    emit changed();
    refresh();
}

void Friends::clearSession()
{
    for (auto request = m_linkRequests.begin(); request != m_linkRequests.end(); ++request)
        ++request.value();
    ++m_generation;
    if (!packsSignedIn())
        m_pollTimer.stop();
    m_rebuildTimer.stop();
    m_myUp.clear();
    m_told.clear();
    emit myUpChanged();
    emit toldChanged();
    m_entries.clear();
    m_users.clear();
    m_gone.clear();
    m_shownNames.clear();
    m_unlinked.clear();
    for (QTimer* waiting : std::as_const(m_removals))
        waiting->deleteLater();
    m_removals.clear();
    m_removing.clear();
    m_keptAfterAll.clear();
    m_parted.clear();
    m_tellAgain.stop();
    m_tellAgainAfter = 0;
    m_knownBefore.clear();
    m_all.clear();
    m_online.clear();
    m_requests.clear();
    m_outgoing.clear();
    m_playingCount = 0;
    m_lastPresence.clear();
    m_listLoaded = false;
    m_loading = false;
    m_adding = false;
    emit changed();
}

void Friends::signIn()
{
    if (packsSignedIn() || m_signingIn)
        return;
    m_signingIn = true;
    emit packSessionChanged();
    if (scripted())
        return;

    // The same browser flow the launcher already has: it opens Modrinth's sign-in page and
    // waits for the page to hand a session back to a port on this PC.
    auto* task = new ModrinthSignInTask();
    m_signInTask = task;
    connect(task, &Task::failed, this, [this](const QString& reason) { toast(QStringLiteral("error"), tr("Could not sign in to Modrinth"), reason); });
    connect(task, &Task::succeeded, this, [this] { Accounts::sayModrinthName(m_app); });
    connect(task, &Task::finished, this, [this, task] {
        m_signingIn = false;
        m_signInTask = nullptr;
        task->deleteLater();
        emit packSessionChanged();
    });
    task->start();
}

void Friends::cancelSignIn()
{
    if (!m_signingIn)
        return;
    if (m_signInTask) {
        // The task reports its own end, which clears the waiting state.
        m_signInTask->abort();
        return;
    }
    m_signingIn = false;
    emit packSessionChanged();
}

void Friends::signOut()
{
    if (!packsSignedIn())
        return;
    // Removals still inside their Undo go while there is a session to send them with.
    if (!m_portal) {
        for (const QString& userId : m_removals.keys())
            sendRemoval(userId);
    }
    if (!m_live) {
        m_forcedSignedOut = true;
        clearSession();
        clearInvites();
        emit sessionChanged();
        emit packSessionChanged();
        return;
    }
    // Held for a few seconds so Undo can give it back; nothing else keeps the token.
    m_held = { ModrinthShared::token(), ModrinthShared::userId(), ModrinthShared::username(), ModrinthShared::tokenIsSession() };
    ModrinthShared::clearSession();  // everything that listens to the session follows
    if (m_app)
        m_app->toastAction(QStringLiteral("info"), tr("Signed out of Modrinth"), tr("Shared packs stop updating until you sign in again."), tr("Undo"),
                           QStringLiteral("friends.undoSignOut"));
}

void Friends::handleUnauthorized()
{
    m_loading = false;
    if (!m_live) {
        reportFailure(tr("Modrinth refused the session"), QString());
        return;
    }
    // A browser sign-in can usually be renewed; that comes before calling it over.
    if (ModrinthShared::tokenIsSession()) {
        ModrinthShared::sessionRefused(this, [this](ModrinthShared::Session session) {
            if (session == ModrinthShared::Session::Usable)
                m_portal ? refreshInvites() : refresh();
            else if (session == ModrinthShared::Session::Over)
                sessionOver();
            else
                reportFailure(tr("Could not reach Modrinth"), tr("Portal tries again by itself."));
        });
        return;
    }
    // A token somebody typed in is theirs to fix.
    Notices::Notice n;
    n.key = kModrinthNotice;
    n.stamp = QStringLiteral("token");
    n.act = Notices::Act::Fix;
    n.weight = Notices::Weight::Now;
    n.icon = QStringLiteral("log-in");
    n.title = tr("Modrinth rejected your token");
    n.detail = tr("Shared packs get no updates until it is right again.");
    n.button = tr("Settings");
    n.page = QStringLiteral("settings");
    n.args = { { "section", "portal" } };
    NoticeCentre::tell(n);
    emit changed();
}

void Friends::sessionOver()
{
    // Everybody who was refused hears it; only the first finds a session to end.
    if (ModrinthShared::tokenIsSession()) {
        const QString detail = m_portal ? tr("Sign in again to keep shared packs up to date.") : tr("Sign in again to see your friends.");
        ModrinthShared::clearSession();
        // After that, because losing the session settles what was said about the one before.
        Notices::Notice n;
        n.key = kModrinthNotice;
        n.stamp = QString::number(QDateTime::currentMSecsSinceEpoch());
        n.act = Notices::Act::Fix;
        n.weight = Notices::Weight::Now;
        n.icon = QStringLiteral("log-in");
        n.title = tr("Your Modrinth session ended");
        n.detail = detail;
        n.button = tr("Sign in");
        n.action = QStringLiteral("friends.signIn");
        NoticeCentre::tell(n);
    }
}

void Friends::reportFailure(const QString& what, const QString& detail)
{
    // Said once, while the page is being used, not on every quiet poll.
    if (m_manualRefresh || !m_listLoaded)
        toast(QStringLiteral("error"), what, detail);
    m_manualRefresh = false;
}

// ---------------------------------------------------------------------------
// The list

void Friends::refresh()
{
    if (!signedIn())
        return;
    // The list comes with the line, or with an answer; both say so. Until then it is on its way, not empty.
    if (m_live && m_portal && !PortalAccount::Service::get()->people().loaded())
        return;
    const int generation = ++m_generation;
    m_api->friendList(this, [this, generation](const Response& res) {
        if (generation != m_generation)
            return;
        if (res.status == 401) {
            handleUnauthorized();
            return;
        }
        if (!res.ok || !res.json.isArray()) {
            m_loading = false;
            reportFailure(tr("Could not load your friends"), tr("Showing the last list. Check your connection."));
            emit changed();
            return;
        }
        applyFriendList(res.json);
    });
}

bool Friends::entriesDiffer() const
{
    // The older service's view of who is on the list: if it differs from ours, something happened on Modrinth.
    const auto theirs = ModrinthFriends::get()->friends();
    if (theirs.size() != m_entries.size())
        return m_listLoaded;
    for (const auto& other : theirs) {
        const auto mine = std::find_if(m_entries.begin(), m_entries.end(), [&](const PortalSocial::FriendEntry& e) { return e.userId == other.userId; });
        if (mine == m_entries.end() || mine->accepted != other.accepted || mine->incoming != other.incoming)
            return m_listLoaded;
    }
    return false;
}

void Friends::applyFriendList(const QJsonDocument& doc)
{
    m_entries = PortalSocial::parseFriendList(doc, m_api->userId());
    // Someone removed a moment ago is still on the service's list until the Undo runs out, or until it could be told.
    const QJsonObject waiting = m_portal ? unconfirmed(m_person) : QJsonObject();
    for (auto it = waiting.begin(); it != waiting.end(); ++it) {
        const QString userId = it.key();
        if (m_removals.contains(userId) || m_removing.contains(userId) || m_undoShown.contains(m_person + QLatin1Char(':') + userId))
            continue;
        const auto still = std::find_if(m_entries.cbegin(), m_entries.cend(), [&](const PortalSocial::FriendEntry& e) { return e.accepted && e.userId == userId; });
        if (still != m_entries.cend() && !PortalSocial::friendsAnew(it.value().toDouble(), still->sentAt))
            deliverRemoval(userId, false);
        else
            // Gone already, or friends again since, on another PC: that friendship is not the one that was ended.
            setUnconfirmed(m_person, userId, false);
    }
    // The service was told, and this list may be from just before.
    m_parted.removeIf([&](const std::pair<const QString&, double&>& one) {
        return std::none_of(m_entries.cbegin(), m_entries.cend(), [&](const PortalSocial::FriendEntry& e) { return e.accepted && e.userId == one.first && !PortalSocial::friendsAnew(one.second, e.sentAt); });
    });
    const QJsonObject left = m_portal ? unconfirmed(m_person) : QJsonObject();
    m_entries.removeIf([&](const PortalSocial::FriendEntry& e) { return e.accepted && (m_removals.contains(e.userId) || left.contains(e.userId) || m_parted.contains(e.userId)); });

    QStringList missing;
    for (const auto& entry : std::as_const(m_entries)) {
        // Portal's names are at hand, and a player can have a new one.
        if (m_portal || !m_users.contains(entry.userId))
            missing.append(entry.userId);
    }
    if (!m_users.contains(m_api->userId()))
        missing.append(m_api->userId());
    const int generation = m_generation;
    fetchUsers(m_api, missing, [this, generation] {
        if (generation != m_generation)
            return;
        m_loading = false;
        m_manualRefresh = false;
        rebuildPeople();
        // Said once more for the first list: until now a page could show that the service was not reached.
        if (!std::exchange(m_listLoaded, true))
            emit changed();
        // The refresh that was going to happen anyway is when friends' Minecraft profiles are looked at again.
        watchLinked();
    });
}

void Friends::fetchUsers(SocialApi* api, const QStringList& ids, std::function<void()> then)
{
    if (ids.isEmpty()) {
        then();
        return;
    }
    // Bulk lookups are cut into pieces so the address stays short with a long list.
    constexpr int piece = 100;
    auto remaining = std::make_shared<int>(static_cast<int>((ids.size() + piece - 1) / piece));
    for (qsizetype from = 0; from < ids.size(); from += piece) {
        const QStringList asked = ids.mid(from, piece);
        api->users(this, asked, [this, remaining, then, asked](const Response& res) {
            if (res.ok && res.json.isArray()) {
                const auto found = PortalSocial::parseUsers(res.json);
                for (auto it = found.constBegin(); it != found.constEnd(); ++it)
                    m_users.insert(it.key(), it.value());
                // Modrinth answered and left them out: the account was deleted. A failed answer says nothing.
                for (const QString& id : asked) {
                    if (found.contains(id))
                        m_gone.remove(id);
                    else
                        m_gone.insert(id);
                }
            }
            if (--*remaining == 0)
                then();
        });
    }
}

// A friend came, went or changed what they play. With the launcher in front the list follows at once; behind
// another window or beside a running game the changes are gathered, and the list is made once for all of them.
void Friends::presenceMoved()
{
    const bool looking = QGuiApplication::applicationState() == Qt::ApplicationActive;
    if (!looking && m_rebuildTimer.isActive())
        return;
    m_rebuildTimer.start(looking ? kRebuildSoon : kRebuildAway);
}

// Somebody who is in outlives being up for it: playing ends that, and it is then that they can be asked into the world.
void Friends::keepIn(const QString& id, const QString& name)
{
    const qint64 evening = QDateTime::currentMSecsSinceEpoch() + PortalAccount::Promises::kEvening;
    const double until = m_myUp.value(QStringLiteral("until")).toDouble();
    PortalAccount::Worlds::get()->promise(id, name, until > 0 ? static_cast<qint64>(until) : evening,
                                          PortalAccount::Game::read(QJsonObject::fromVariantMap(m_myUp.value(QStringLiteral("game")).toMap())));
}

void Friends::sayUp(bool on, const QString& instanceId)
{
    QJsonObject message{ { QStringLiteral("t"), QStringLiteral("up.set") }, { QStringLiteral("on"), on } };
    QString name;
    QVariantMap asked;
    if (const InstanceItem* item = on && m_library ? m_library->itemFor(instanceId) : nullptr) {
        PortalAccount::Game game;
        // As friends see it while it is played: a private server in the name stays here.
        name = PrivateServers::nameWithout(item->name());
        if (name.isEmpty())
            name = QStringLiteral("Minecraft");
        game.name = name;
        game.minecraft = item->mcVersion();
        game.loader = item->loader().toLower();
        if (game.loader == QLatin1String("vanilla"))
            game.loader.clear();
        if (!item->packProject().isEmpty())
            game.pack = item->packType() + QLatin1Char(':') + item->packProject();
        message.insert(QStringLiteral("game"), game.json());
        asked = game.json().toVariantMap();
    }
    PortalAccount::Service::get()->ask(this, message, [this, name, asked, on](const PortalAccount::Reply& reply) {
        if (!reply.ok) {
            // A game that starts ends it by itself. Without a line friends do not see it either, and it is ended again
            // when there is one: nothing the player has to hear about.
            if (!on && m_library && !m_library->running().isEmpty())
                return;
            toast(QStringLiteral("error"), tr("Your friends were not told"), reply.message);
            return;
        }
        const double until = reply.body.value(QStringLiteral("until")).toDouble();
        m_myUp = until > 0 ? QVariantMap{ { QStringLiteral("until"), until }, { QStringLiteral("name"), name }, { QStringLiteral("game"), asked }, { QStringLiteral("wanted"), QVariantList() } } : QVariantMap();
        emit myUpChanged();
    });
}

void Friends::takeUpBack()
{
    PortalAccount::Worlds::get()->forgetPromises();
    sayUp(false);
}

bool Friends::social() const
{
    return m_portal && PortalAccount::Service::available() && PortalAccount::Service::get()->social();
}

void Friends::sayIn(const QString& userId)
{
    const QVariant until = byId(userId).toMap().value(QStringLiteral("upUntil"));
    const QString name = byId(userId).toMap().value(QStringLiteral("name")).toString();
    PortalAccount::Service::get()->ask(this, { { QStringLiteral("t"), QStringLiteral("up.in") }, { QStringLiteral("to"), userId } }, [this, name, userId, until](const PortalAccount::Reply& reply) {
        if (reply.ok) {
            m_told.insert(userId, until);
            emit toldChanged();
            toast(QStringLiteral("success"), tr("%1 knows you are in").arg(name), tr("Their invite shows up here."));
        } else
            toast(QStringLiteral("error"), tr("%1 was not told").arg(name), reply.message);
    });
}

namespace {

QString worldLine(const QString& name, int inside)
{
    if (name.isEmpty())
        return inside > 0 ? Friends::tr("%n friend(s) in their world", nullptr, inside) : QString();
    return inside > 0 ? Friends::tr("In %1 with %n friend(s)", nullptr, inside).arg(name) : Friends::tr("In %1").arg(name);
}

// "play.example.net" or "play.example.net:25570", or nothing when it is not the name of a public server.
QString followable(const QString& said)
{
    const QString name = PortalAccount::publicName(said);
    if (name.isEmpty())
        return {};
    const QString port = said.section(QLatin1Char(':'), 1);
    if (port.isEmpty())
        return name;
    bool ok = false;
    const int number = port.toInt(&ok);
    return ok && number > 0 && number <= 65535 ? name + QLatin1Char(':') + QString::number(number) : QString();
}

}  // namespace

void Friends::rebuildPeople(bool quiet)
{
    // Whatever was waiting to ask for this is answered by it.
    m_rebuildTimer.stop();
    if (m_notes)
        m_notes->setAccount(signedIn() ? myId() : QString());
    const QHash<QString, QString> statuses = m_presence ? m_presence->statuses() : QHash<QString, QString>();
    const QList<PortalSocial::PackRef> packs = m_packs ? m_packs() : QList<PortalSocial::PackRef>();
    QList<PortalSocial::InviteRef> invites;
    for (PackInvite* invite : std::as_const(m_invites)) {
        if (invite->state == QLatin1String("pending") || invite->state == QLatin1String("failed"))
            invites.append({ invite->inviteId, invite->packId, invite->pack });
    }

    QList<QVariantMap> all;
    QList<QVariantMap> requests;
    QList<QVariantMap> outgoing;
    QList<QVariantMap> started;
    QList<QVariantMap> opened;
    QSet<QString> openWorlds;
    QHash<QString, QString> presenceNow;
    QList<PortalAccount::Candidate> here;
    // The instance on this PC that is the same thing, beyond doubt.
    const auto same = [&](const PortalAccount::Game& game) {
        if (here.isEmpty() && m_library) {
            for (const InstanceItem* item : m_library->instances()) {
                PortalAccount::Game has;
                has.name = item->name();
                has.minecraft = item->mcVersion();
                has.loader = item->loader().toLower();
                if (has.loader == QLatin1String("vanilla"))
                    has.loader.clear();
                if (!item->packProject().isEmpty())
                    has.pack = item->packType() + QLatin1Char(':') + item->packProject();
                here.append({ item->instanceId(), has, 0, false });
            }
        }
        const PortalAccount::Match match = PortalAccount::matchInstance(game, here);
        return match.sure ? match.id : QString();
    };
    // for its picture: plain Minecraft has none of its own
    const auto lookAlike = [&](const PortalAccount::Game& game) { return game.loader.isEmpty() ? QString() : same(game); };
    int playing = 0;
    const QJsonObject links = minecraftLinks();
    m_shownNames.clear();
    for (const auto& entry : std::as_const(m_entries)) {
        const PortalSocial::UserInfo info = m_users.value(entry.userId);
        // A name that could not be looked up is shown as what it is, an id, until the next refresh finds it.
        const QString name = info.username.isEmpty() ? entry.userId : info.username;
        if (!entry.accepted) {
            (entry.incoming ? requests : outgoing)
                .append(QVariantMap{ { QStringLiteral("userId"), entry.userId },
                                     { QStringLiteral("name"), name },
                                     { QStringLiteral("avatar"), info.avatar },
                                     { QStringLiteral("sentAt"), entry.sentAt } });
            continue;
        }
        const bool isOnline = statuses.contains(entry.userId);
        const QString doing = statuses.value(entry.userId);
        const QString presence = !isOnline ? QStringLiteral("offline") : doing.isEmpty() ? QStringLiteral("online") : QStringLiteral("playing");
        const QVariantMap more = m_presence ? m_presence->details(entry.userId) : QVariantMap();
        const auto game = PortalAccount::Game::read(QJsonObject::fromVariantMap(more.value(QStringLiteral("game")).toMap()));
        auto match = PortalSocial::matchPlaying(entry.userId, doing, packs, invites, m_portal ? game.mark : QString());
        // The server they let their friends see. It is read as what it is, a word from somebody else's PC: only a public
        // name counts, and Join says where it leads before it is pressed.
        if (const QString server = m_portal ? followable(game.server) : QString(); !server.isEmpty()) {
            if (match.instanceId.isEmpty() && match.inviteId.isEmpty())
                match.instanceId = same(game);
            match.server = server;
        }
        QVariantMap person{ { QStringLiteral("userId"), entry.userId },
                            { QStringLiteral("name"), name },
                            { QStringLiteral("avatar"), info.avatar },
                            { QStringLiteral("confirmed"), entry.confirmed },
                            { QStringLiteral("presence"), presence },
                            { QStringLiteral("playing"), doing },
                            { QStringLiteral("instanceId"), match.instanceId },
                            { QStringLiteral("inviteId"), match.inviteId },
                            { QStringLiteral("packId"), match.packId },
                            { QStringLiteral("server"), match.server },
                            // Modrinth's socket does not say how long, or when they were last seen.
                            { QStringLiteral("since"), 0 },
                            { QStringLiteral("lastSeen"), 0 } };
        if (!more.isEmpty()) {
            // Minutes. The two clocks can differ a little, and nobody has played for less than none.
            const double began = more.value(QStringLiteral("since")).toDouble();
            if (presence == QLatin1String("playing") && began > 0)
                person.insert(QStringLiteral("since"), std::max(0, static_cast<int>((static_cast<double>(QDateTime::currentMSecsSinceEpoch()) - began) / 60000)));
            if (game.valid()) {
                const QString loader = PortalAccount::loaderTitle(game.loader);
                person.insert(QStringLiteral("detail"), loader.isEmpty() ? game.minecraft : game.minecraft + QStringLiteral(" \u00B7 ") + loader);
                person.insert(QStringLiteral("artId"), lookAlike(game));
                person.insert(QStringLiteral("publicPack"), Discovery::packKey(game.pack).isEmpty() ? QString() : game.pack);
            }
            // What the world is called and how many are in it, as far as this friend lets it be known. Never who.
            if (const QString room = worldLine(more.value(QStringLiteral("worldName")).toString(), more.value(QStringLiteral("worldInside")).toInt()); !room.isEmpty())
                person.insert(QStringLiteral("detail"), room);
            person.insert(QStringLiteral("idle"), more.value(QStringLiteral("idle")));
            person.insert(QStringLiteral("world"), more.value(QStringLiteral("world")));
            person.insert(QStringLiteral("game"), more.value(QStringLiteral("game")));
            person.insert(QStringLiteral("upUntil"), more.value(QStringLiteral("upUntil")));
            person.insert(QStringLiteral("upGame"), more.value(QStringLiteral("upGame")));
            person.insert(QStringLiteral("upWant"), more.value(QStringLiteral("upWant")));
        }
        const auto minecraft = links.value(entry.userId).toObject();
        const QString uuid = m_portal ? PortalSocial::dashedUuid(entry.userId) : minecraft.value("uuid").toString();
        // The name Mojang last gave, which may be newer than the one they were linked by.
        QString minecraftName = PlayerWatch::instance()->nameOf(uuid);
        if (minecraftName.isEmpty())
            minecraftName = m_portal ? name : minecraft.value("name").toString();
        if (!uuid.isEmpty())
            m_shownNames.insert(PortalSocial::plainUuid(uuid), minecraftName);
        person.insert(QStringLiteral("minecraftName"), minecraftName);
        person.insert(QStringLiteral("minecraftUuid"), uuid);
        // When the request that made them friends was sent, as Modrinth keeps it; 0 when it does not say.
        person.insert(QStringLiteral("friendSince"), entry.sentAt);
        person.insert(QStringLiteral("gone"), m_gone.contains(entry.userId));
        const QVariantMap notes = m_notes ? m_notes->of(entry.userId) : QVariantMap();
        for (const char* field : { "favorite", "nick", "labels", "bell" })
            person.insert(QString::fromLatin1(field), notes.value(QString::fromLatin1(field)));
        if (!person.value(QStringLiteral("world")).toString().isEmpty()) {
            openWorlds.insert(entry.userId);
            // A world the player is in already, or on the way to, is no news.
            if (m_listLoaded && !m_openWorlds.contains(entry.userId) && notes.value(QStringLiteral("bell")).toBool() &&
                !(m_portal && PortalAccount::Worlds::get()->onTheWayTo(entry.userId)))
                opened.append(person);
        }
        if (presence == QLatin1String("playing"))
            playing++;
        presenceNow.insert(entry.userId, presence);
        if (m_listLoaded && presence == QLatin1String("playing") && m_lastPresence.value(entry.userId) != QLatin1String("playing") && canJoin(person))
            started.append(person);
        all.append(person);
    }

    std::sort(all.begin(), all.end(), [](const QVariantMap& a, const QVariantMap& b) { return byNameThen(a, b) < 0; });
    // Newest first, so the one that just arrived is at the top.
    const auto newest = [](const QVariantMap& a, const QVariantMap& b) {
        const double ta = a.value(QStringLiteral("sentAt")).toDouble();
        const double tb = b.value(QStringLiteral("sentAt")).toDouble();
        return ta != tb ? ta > tb : byNameThen(a, b) < 0;
    };
    std::sort(requests.begin(), requests.end(), newest);
    std::sort(outgoing.begin(), outgoing.end(), newest);

    const auto toList = [](const QList<QVariantMap>& maps) {
        QVariantList out;
        out.reserve(maps.size());
        for (const QVariantMap& map : maps)
            out.append(map);
        return out;
    };
    const QVariantList allNow = toList(all);
    QList<QVariantMap> online;
    for (const QVariantMap& person : all) {
        if (person.value(QStringLiteral("presence")).toString() != QLatin1String("offline"))
            online.append(person);
    }
    // In a pack first, then by name.
    std::stable_sort(online.begin(), online.end(), [](const QVariantMap& a, const QVariantMap& b) {
        const bool pa = a.value(QStringLiteral("presence")).toString() == QLatin1String("playing");
        const bool pb = b.value(QStringLiteral("presence")).toString() == QLatin1String("playing");
        return pa != pb ? pa : false;
    });
    const QVariantList onlineNow = toList(online);
    const QVariantList requestsNow = toList(requests);
    const QVariantList outgoingNow = toList(outgoing);
    // Every list on screen is made again when this says so. A message of the line that changes
    // nothing anybody sees (most of them, with many friends) does not have to cost that.
    const bool same = quiet && presenceKnown() == m_presenceWasKnown && playing == m_playingCount && allNow == m_all && onlineNow == m_online &&
                      requestsNow == m_requests && outgoingNow == m_outgoing;
    m_presenceWasKnown = presenceKnown();
    m_lastPresence = presenceNow;
    // With the line down nobody's world is known to be open. Coming back is no news about the ones that were.
    if (presenceKnown()) {
        for (const QString& userId : std::as_const(m_openWorlds)) {
            if (!openWorlds.contains(userId))
                NoticeCentre::settle(kWorldNotice + userId);
        }
        m_openWorlds = openWorlds;
    }
    // One that keeps opening and closing is said once in a while. In between it is only in the list.
    opened.removeIf([](const QVariantMap& person) { return !tellWorldOpen(person); });
    if (same)
        return;
    m_all = allNow;
    m_online = onlineNow;
    m_requests = requestsNow;
    m_outgoing = outgoingNow;
    m_playingCount = playing;
    QHash<QString, QVariantList> packPlayers;
    for (const QVariantMap& person : std::as_const(online)) {
        const QString pack = person.value(QStringLiteral("publicPack")).toString();
        const QString key = person.value(QStringLiteral("presence")).toString() == QLatin1String("playing") ? Discovery::packKey(pack) : QString();
        if (key.isEmpty())
            continue;
        const QString nick = person.value(QStringLiteral("nick")).toString();
        packPlayers[key].append(QVariantMap{ { QStringLiteral("userId"), person.value(QStringLiteral("userId")) },
                                             { QStringLiteral("name"), nick.isEmpty() ? person.value(QStringLiteral("name")) : QVariant(nick) },
                                             { QStringLiteral("version"), pack.section(QLatin1Char(':'), 2) },
                                             { QStringLiteral("world"), person.value(QStringLiteral("world")) },
                                             { QStringLiteral("canJoin"), canJoin(person) } });
    }
    if (packPlayers != m_packPlayers) {
        m_packPlayers = packPlayers;
        m_packsRevision++;
        emit packPlayersChanged();
    }
    emit changed();
    for (const QVariantMap& person : std::as_const(started))
        emit startedPlaying(person);
    for (const QVariantMap& person : std::as_const(opened))
        emit worldOpened(person);
}

bool Friends::tellWorldOpen(const QVariantMap& person)
{
    const QString userId = person.value(QStringLiteral("userId")).toString();
    const QString nick = person.value(QStringLiteral("nick")).toString();
    const QString called = nick.isEmpty() ? person.value(QStringLiteral("name")).toString() : nick;
    const bool ask = person.value(QStringLiteral("world")).toString() == QLatin1String("ask");
    static Notices::OnceAWhile rings(kWorldRingsMs);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 since = rings.since(userId, now);
    Notices::Notice n = worldNotice(userId, called, ask);
    n.stamp = QString::number(since);
    n.detail = person.value(QStringLiteral("playing")).toString();
    n.image = person.value(QStringLiteral("avatar")).toString();
    // The card beside the page says it while Portal is in front (SocialToasts).
    n.ownCard = true;
    NoticeCentre::tell(n);
    return since == now;
}

Notices::Notice Friends::worldNotice(const QString& userId, const QString& called, bool ask)
{
    Notices::Notice n;
    n.key = kWorldNotice + userId;
    n.act = Notices::Act::Answer;
    n.weight = Notices::Weight::Now;
    n.title = ask ? tr("You can ask to join %1").arg(called) : tr("%1's world is open to you").arg(called);
    n.person = called;
    n.icon = QStringLiteral("door-open");
    n.button = ask ? tr("Ask to join") : tr("Join");
    n.action = QStringLiteral("friends.join");
    n.other = tr("Not now");
    n.otherAction = QStringLiteral("notices.away");
    n.passing = true;
    return n;
}

void Friends::answered(const QString& action, const QString& key)
{
    // With two windows open only one of them answers.
    if (!action.startsWith(QLatin1String("friends.")) || (Window::active() && Window::active() != parent()))
        return;
    const QString about = key.section(QLatin1Char('.'), 1);
    if (action == QLatin1String("friends.accept")) {
        accept(about);
    } else if (action == QLatin1String("friends.decline")) {
        decline(about, true);
    } else if (action == QLatin1String("friends.acceptInvite")) {
        acceptInvite(inviteObject(about));
    } else if (action == QLatin1String("friends.signIn")) {
        signIn();
    } else if (action == QLatin1String("friends.declineInvite")) {
        declineInvite(inviteObject(about), true);
    } else if (action == QLatin1String("friends.join")) {
        NoticeCentre::settle(key);
        if (Together* together = Together::of(qobject_cast<Window*>(parent())))
            together->join(about);
    }
}

// ---------------------------------------------------------------------------
// People

void Friends::finishAdd(const QString& username, const QString& outcome, const QString& detail)
{
    emit addFinished(username, outcome, detail);
}

void Friends::add(const QString& typed, const QString& playerId)
{
    if (m_adding)
        return;
    const QString name = typed.trimmed();
    // These need no trip to Modrinth. They answer on the next turn, so a caller that connects after asking still hears.
    const auto answer = [this, name](const QString& outcome) { QTimer::singleShot(0, this, [this, name, outcome] { finishAdd(name, outcome); }); };
    if (!validName(name)) {
        answer(QStringLiteral("invalid"));
        return;
    }
    if (sameName(name, m_api->username())) {
        answer(QStringLiteral("self"));
        return;
    }
    const auto known = [&](const QVariantList& list) {
        return std::any_of(list.begin(), list.end(), [&](const QVariant& v) { return sameName(v.toMap().value(QStringLiteral("name")).toString(), name); });
    };
    // One the service still wants a yes for is asked again: that is the yes.
    if (FriendsLinks::alreadyFriends(m_all, name)) {
        answer(QStringLiteral("already"));
        return;
    }
    // Taken off, and the service does not know yet: they are simply kept.
    for (const QString& userId : m_removals.keys() + unconfirmed(m_person).keys()) {
        if (m_removing.contains(userId) || !sameName(m_users.value(userId).username, name))
            continue;
        if (QTimer* waiting = m_removals.take(userId))
            waiting->deleteLater();
        setUnconfirmed(m_person, userId, false);
        refresh();
        answer(QStringLiteral("already"));
        return;
    }
    if (known(m_outgoing)) {
        answer(QStringLiteral("pending"));
        return;
    }
    if (known(m_requests)) {
        answer(QStringLiteral("incoming"));
        return;
    }

    m_adding = true;
    emit addingChanged();
    // Modrinth takes a username here as well as an id, and answers 404 for nobody. Portal takes a Minecraft id too.
    QString asked = name;
    if (m_portal && !playerId.isEmpty())
        asked = QString(playerId).remove(QLatin1Char('-'));
    m_api->addFriend(this, asked, [this, name](const Response& res) {
        m_adding = false;
        emit addingChanged();
        QString outcome = FriendsLinks::requestOutcome(res.ok, res.status);
        QString detail;
        if (m_portal) {
            // The two were friends already (each had asked the other, or it was taken back in): said so.
            if (res.ok && res.json.object().value(QStringLiteral("status")).toString() == QLatin1String("friends"))
                outcome = QStringLiteral("already");
            // Blocked, a full list, Minecraft's services down: the service says which, in words. Only a reply that
            // never came is "could not reach".
            else if (!res.ok && res.status != 0 && res.status != 404)
                outcome = res.status == 429 ? QStringLiteral("limited") : QStringLiteral("said");
            if (!res.ok)
                detail = res.error;
        }
        if (res.status == 401 && !m_portal)
            handleUnauthorized();
        if (res.ok)
            refresh();
        // A friend asked or added counts for the play statistics; one who already was does not.
        if (res.ok && outcome != QLatin1String("already"))
            PortalAccount::PlayLedger::count(QStringLiteral("friends.add"));
        emit addFinished(name, outcome, detail);
    });
}

void Friends::accept(const QString& userId)
{
    const auto at = std::find_if(m_entries.begin(), m_entries.end(), [&](const PortalSocial::FriendEntry& e) { return e.userId == userId && e.incoming; });
    if (at == m_entries.end())
        return;
    const QString name = m_users.value(userId).username;
    // At once; Modrinth confirms a moment later, and the list is read again either way.
    at->accepted = true;
    at->incoming = false;
    ++m_generation;
    rebuildPeople();
    m_api->addFriend(this, userId, [this, name](const Response& res) {
        if (!res.ok)
            toast(QStringLiteral("error"), tr("Could not accept %1").arg(name.isEmpty() ? tr("the request") : name),
                  m_portal && res.status != 0 ? res.error : tr("Check your connection and try again."));
        else
            toast(QStringLiteral("success"), name.isEmpty() ? tr("You have a new friend") : tr("You and %1 are friends").arg(name),
                  tr("You see each other online from now on."));
        refresh();
    });
}

void Friends::decline(const QString& userId, bool quietly)
{
    const QString name = m_users.value(userId).username;
    const auto before = m_entries.size();
    m_entries.removeIf([&](const PortalSocial::FriendEntry& e) { return e.userId == userId && e.incoming; });
    if (m_entries.size() == before)
        return;
    ++m_generation;
    rebuildPeople();
    m_api->removeFriend(this, userId, [this, name, quietly](const Response& res) {
        if (!res.ok)
            toast(QStringLiteral("error"), tr("Could not decline the request"),
                  m_portal && res.status != 0 ? res.error : tr("It is back in your list. Try again."));
        else if (!quietly)
            toast(QStringLiteral("info"), name.isEmpty() ? tr("Declined the request") : tr("Declined %1").arg(name), tr("You can still add them later."));
        refresh();
    });
}

void Friends::cancelRequest(const QString& userId)
{
    const QString name = m_users.value(userId).username;
    const auto before = m_entries.size();
    m_entries.removeIf([&](const PortalSocial::FriendEntry& e) { return e.userId == userId && !e.accepted && !e.incoming; });
    if (m_entries.size() == before)
        return;
    ++m_generation;
    rebuildPeople();
    m_api->removeFriend(this, userId, [this, userId, name](const Response& res) {
        if (!res.ok) {
            toast(QStringLiteral("error"), tr("Could not cancel the request"), tr("It is back in your list. Try again."));
        } else if (m_app) {
            // Asking again is all it takes to take it back.
            m_app->toastAction(QStringLiteral("info"), tr("Cancelled your request to %1").arg(name.isEmpty() ? tr("them") : name), QString(), tr("Undo"),
                               QStringLiteral("friends.resend:") + m_api->userId() + QLatin1Char(':') + userId);
        }
        refresh();
    });
}

void Friends::remove(const QString& userId)
{
    const auto at = std::find_if(m_entries.cbegin(), m_entries.cend(), [&](const PortalSocial::FriendEntry& e) { return e.userId == userId && e.accepted; });
    if (at == m_entries.cend() || m_removals.contains(userId))
        return;
    const double since = at->sentAt;
    m_entries.erase(at);
    // The way into this PC's world is closed now, not when the Undo has run out and the service hears of it.
    if (m_portal && PortalAccount::Worlds::get()->parted(userId))
        m_knownBefore.insert(userId);
    ++m_generation;
    rebuildPeople();
    // There is no undo at the service: asking again sends a request they would have to accept. So it is told when the
    // message that offers Undo has left the screen, however long that one had to wait for its turn. The timer is for
    // when nothing shows messages at all.
    auto* waiting = new QTimer(this);
    waiting->setSingleShot(true);
    waiting->setInterval(m_app ? 90 * 1000 : 9000);
    connect(waiting, &QTimer::timeout, this, [this, userId] { sendRemoval(userId); });
    m_removals.insert(userId, waiting);
    setUnconfirmed(m_person, userId, true, since);
    waiting->start();
    if (!m_app)
        return;
    const QString name = m_users.value(userId).username;
    const QString whose = m_api->userId() + QLatin1Char(':') + userId;
    m_undoShown.insert(whose);
    m_app->toastAction(QStringLiteral("info"), tr("Removed %1 from your friends").arg(name.isEmpty() ? tr("them") : name),
                       tr("You stop seeing each other online."), tr("Undo"), QStringLiteral("friends.undoRemove:") + whose);
}

// The message is gone and Undo was not pressed. With another account in use by now, that account's next list sends it.
void Friends::undoLeft(const QString& account, const QString& userId)
{
    if (!m_undoShown.remove(account + QLatin1Char(':') + userId) || account != m_api->userId())
        return;
    if (m_removals.contains(userId))
        sendRemoval(userId);
    else if (!m_removing.contains(userId) && unconfirmed(account).contains(userId))
        deliverRemoval(userId, true);
}

void Friends::sendRemoval(const QString& userId)
{
    QTimer* waiting = m_removals.take(userId);
    if (!waiting)
        return;
    waiting->deleteLater();
    deliverRemoval(userId, true);
}

void Friends::deliverRemoval(const QString& userId, bool first)
{
    const QString account = m_person;
    m_removing.insert(userId);
    m_api->removeFriend(this, userId, [this, userId, account, first](const Response& res) {
        const bool here = account == m_person;
        if (here)
            m_removing.remove(userId);
        const bool kept = here && m_keptAfterAll.remove(userId);
        const bool done = res.ok || res.status == 404;
        // Not now is not never: it stays in the notes and goes out again by itself.
        const bool later = !done && !kept && !account.isEmpty() && (res.status == 0 || res.status == 401 || res.status == 429 || res.status >= 500);
        const double since = unconfirmed(account).value(userId).toDouble();
        if (!later)
            setUnconfirmed(account, userId, false);
        if (!here)
            return;
        if (later) {
            const bool old = m_portal && PortalAccount::Service::get()->outdated();
            if (first)
                toast(QStringLiteral("info"), old ? tr("This Portal is too old to talk to friends") : tr("Portal could not be reached just now"),
                      old ? tr("They are off your list here, and the rest follows once Portal is updated.")
                          : tr("They are off your list here, and Portal is told as soon as it answers."));
            // Only an update helps, and it starts Portal anew.
            if (old)
                return;
            m_tellAgainAfter = std::clamp(m_tellAgainAfter * 2, 30, 30 * 60);
            m_tellAgain.start(m_tellAgainAfter * 1000);
            return;
        }
        m_tellAgainAfter = 0;
        if (kept) {
            if (done) {
                askBack(userId);
            } else {
                const QString name = m_users.value(userId).username;
                toast(QStringLiteral("success"), tr("%1 stays on your list").arg(name.isEmpty() ? tr("Your friend") : name));
            }
        } else if (done) {
            m_knownBefore.remove(userId);
            m_parted.insert(userId, since);
        } else {
            toast(QStringLiteral("error"), tr("Could not remove the friend"), tr("They are back in your list. Try again."));
        }
        refresh();
    });
}

void Friends::tellAgain()
{
    if (!m_portal || !signedIn())
        return;
    const QStringList waiting = unconfirmed(m_person).keys();
    for (const QString& userId : waiting) {
        if (!m_removals.contains(userId) && !m_removing.contains(userId) && !m_undoShown.contains(m_person + QLatin1Char(':') + userId))
            deliverRemoval(userId, false);
    }
}

// Too late to keep it quiet: asking again is the only way back, and they have to say yes.
void Friends::askBack(const QString& userId)
{
    const QString name = m_users.value(userId).username;
    m_api->addFriend(this, userId, [this, name](const Response& res) {
        if (res.ok)
            toast(QStringLiteral("info"), tr("Sent %1 a new friend request").arg(name.isEmpty() ? tr("them") : name),
                  tr("They had already been taken off. They are back once they accept."));
        else
            toast(QStringLiteral("error"), tr("Could not ask %1 again").arg(name.isEmpty() ? tr("them") : name), tr("Add them by name to try again."));
        refresh();
    });
}

// ---------------------------------------------------------------------------
// Playing together

void Friends::launchInstance(const QString& instanceId, const QString& server)
{
    if (!m_library)
        return;
    QObject* instance = m_library->byId(instanceId);
    if (!instance)
        return;
    QVariantMap target;
    if (!server.isEmpty())
        target.insert(QStringLiteral("server"), server);
    m_library->launch(instance, target);
}

void Friends::join(const QString& userId)
{
    const QVariantMap person = byId(userId).toMap();
    if (!canJoin(person))
        return;
    if (!person.value(QStringLiteral("world")).toString().isEmpty()) {
        if (Together* together = Together::of(qobject_cast<Window*>(parent())))
            together->join(userId);
        return;
    }
    const QString instanceId = person.value(QStringLiteral("instanceId")).toString();
    const QString server = person.value(QStringLiteral("server")).toString();
    if (!instanceId.isEmpty()) {
        launchInstance(instanceId, server);
        return;
    }
    if (PackInvite* invite = inviteObject(person.value(QStringLiteral("inviteId")).toString())) {
        invite->joinAfter = true;
        invite->joinServer = server;
        acceptInvite(invite);
    }
}

// ---------------------------------------------------------------------------
// Invites

void Friends::refreshInvites()
{
    if (!packsSignedIn())
        return;
    m_packApi->notifications(this, [this](const Response& res) {
        if (res.status == 401) {
            handleUnauthorized();
            return;
        }
        // A blip keeps the invites that are already there instead of making them vanish.
        if (!res.ok || !res.json.isArray())
            return;
        applyInvites(res.json);
    });
}

void Friends::applyInvites(const QJsonDocument& doc)
{
    const QSet<QString> joined = m_joined ? m_joined() : QSet<QString>();
    const auto notes = PortalSocial::parseInviteNotifications(doc, joined);

    QList<PackInvite*> next;
    QList<PackInvite*> fresh;
    for (const auto& note : notes) {
        PackInvite* invite = inviteObject(note.instanceId);
        if (!invite) {
            invite = new PackInvite(this);
            QJSEngine::setObjectOwnership(invite, QJSEngine::CppOwnership);
            invite->inviteId = note.instanceId;
            invite->packId = note.instanceId;
            invite->pack = note.name;
            invite->sentAt = note.sentAt;
            fresh.append(invite);
        } else if (invite->pack != note.name) {
            invite->pack = note.name;
            emit invite->changed();
        }
        next.append(invite);
    }
    // One that is being installed, or is installed and not dismissed yet, stays in the inbox.
    QList<PackInvite*> gone;
    for (PackInvite* old : std::as_const(m_invites)) {
        if (next.contains(old))
            continue;
        // One that came as a link is not in the notifications and stays until it is answered.
        if (old->state == QLatin1String("pending") && old->linkId.isEmpty())
            gone.append(old);
        else
            next.append(old);
    }
    // The same invites as last time: nothing on screen has to be made again.
    const bool same = m_invitesLoaded && fresh.isEmpty() && gone.isEmpty() && next == m_invites;
    m_invites = next;
    if (!same)
        emit changed();
    for (PackInvite* invite : std::as_const(gone))
        invite->deleteLater();
    if (!same)
        rebuildPeople();
    if (m_invitesLoaded) {
        for (PackInvite* invite : std::as_const(fresh))
            emit inviteReceived(invite);
    }
    m_invitesLoaded = true;
}

void Friends::acceptInvite(QObject* object)
{
    auto* invite = qobject_cast<PackInvite*>(object);
    if (!invite || (invite->state != QLatin1String("pending") && invite->state != QLatin1String("failed")))
        return;
    invite->state = QStringLiteral("installing");
    invite->progress = 0;
    invite->error.clear();
    invite->stage = tr("Getting the pack");
    emit invite->changed();

    auto* join = new PackJoin(m_packApi, invite->packId, invite->pack, invite->linkId, this);
    join->setTrust(m_trustAsker);
    connect(join, &PackJoin::progress, invite, [invite](const QString& stage, double fraction) {
        invite->stage = stage;
        invite->progress = std::max(invite->progress, fraction);
        emit invite->changed();
    });
    // A sign-out lets go of every invite, this one too, while the install carries on.
    const QPointer<PackInvite> guard(invite);
    const qint64 asked = QDateTime::currentMSecsSinceEpoch();
    connect(join, &PackJoin::finished, this, [this, guard, join, asked](bool ok, const QString& error, const QString& instanceId) {
        join->deleteLater();
        if (!guard) {
            if (!instanceId.isEmpty())
                emit packInstalled(instanceId);
            rebuildPeople();
            return;
        }
        guard->instanceId = instanceId;
        if (ok) {
            guard->state = QStringLiteral("installed");
            guard->progress = 1;
            guard->stage.clear();
        } else {
            guard->state = QStringLiteral("failed");
            guard->error = error;
        }
        emit guard->changed();
        if (!instanceId.isEmpty())
            emit packInstalled(instanceId);
        rebuildPeople();
        if (!guard)
            return;
        if (ok && guard->joinAfter) {
            guard->joinAfter = false;
            const QString server = !guard->joinServer.isEmpty() ? guard->joinServer : (m_serverOf ? m_serverOf(instanceId) : QString());
            launchInstance(instanceId, server);
        } else if (ok && QDateTime::currentMSecsSinceEpoch() - asked >= NoticeCentre::LONG_WORK_MS) {
            // The card it was accepted on has Play. Somebody who went on to something else hears it from the bell. One that
            // did not arrive is a notice either way, for as long as the invite says so (NoticeSources).
            const InstanceItem* made = m_library ? m_library->itemFor(instanceId) : nullptr;
            NoticeCentre::tell(NoticeCentre::ready(instanceId, guard->pack, made ? made->icon().toString() : QString()));
        }
    });
    join->start();
}

void Friends::declineInvite(QObject* object, bool quietly)
{
    auto* invite = qobject_cast<PackInvite*>(object);
    if (!invite || !m_invites.contains(invite) || invite->busy())
        return;
    // Gone at once; if Modrinth refuses, it comes back.
    m_invites.removeAll(invite);
    emit changed();
    rebuildPeople();
    // A link that was only looked at leaves nothing on Modrinth to decline.
    if (!invite->linkId.isEmpty()) {
        if (!quietly)
            toast(QStringLiteral("info"), tr("Put the invite to %1 away").arg(invite->pack), tr("The link still works if you open it again."));
        invite->deleteLater();
        return;
    }
    m_packApi->declinePendingInvite(this, invite->packId, [this, invite, quietly](const Response& res) {
        if (res.ok) {
            if (!quietly)
                toast(QStringLiteral("info"), tr("Declined the invite to %1").arg(invite->pack), QString());
            invite->deleteLater();
            return;
        }
        toast(QStringLiteral("error"), tr("Could not decline the invite"), tr("It is back in your list. Try again."));
        m_invites.append(invite);
        emit changed();
        rebuildPeople();
    });
}

void Friends::dismissInvite(QObject* object)
{
    auto* invite = qobject_cast<PackInvite*>(object);
    if (!invite || !m_invites.contains(invite))
        return;
    m_invites.removeAll(invite);
    emit changed();
    rebuildPeople();
    invite->deleteLater();
}

void Friends::openInvite(const QString& linkId)
{
    if (linkId.isEmpty())
        return;
    if (!packsSignedIn()) {
        m_waitingInvite = linkId;
        toast(QStringLiteral("info"), tr("Sign in with Modrinth to open this invite"), tr("It opens as soon as you are signed in."));
        return;
    }
    lookUpInvite(linkId, false);
}

void Friends::takeInvite(const QString& linkId)
{
    if (linkId.isEmpty())
        return;
    if (!m_agreed.contains(linkId))
        m_agreed.append(linkId);
    openInvite(linkId);
}

QString Friends::inviteIdFrom(const QString& text) const
{
    return FriendsLinks::inviteIdFromText(text);
}

bool Friends::openInviteText(const QString& text)
{
    const QString linkId = FriendsLinks::inviteIdFromText(text);
    if (linkId.isEmpty())
        return false;
    if (!packsSignedIn()) {
        openInvite(linkId);
        return true;
    }
    lookUpInvite(linkId, true);
    return true;
}

void Friends::lookUpInvite(const QString& linkId, bool pasted)
{
    m_packApi->inviteInfo(this, linkId, [this, linkId, pasted](const Response& res) {
        const QJsonObject info = res.json.object();
        const QString packId = info.value(QStringLiteral("instance_id")).toString();
        QString name = info.value(QStringLiteral("instance_name")).toString().trimmed();
        if (name.isEmpty())
            name = tr("Shared pack");
        const QString outcome = FriendsLinks::inviteOutcome(res.ok, res.status, packId, m_joined && m_joined().contains(packId));
        // A found one is said once its invite is on the page, so whatever listens can point at it.
        if (pasted && outcome != QLatin1String("found"))
            emit inviteLooked(linkId, outcome, packId, name);
        const bool agreed = m_agreed.removeAll(linkId) > 0;
        if (outcome == QLatin1String("gone")) {
            if (!pasted)
                toast(QStringLiteral("warning"), tr("That invite does not work any more"), tr("It ran out or was used up. Ask your friend for a new link."));
            return;
        }
        if (outcome == QLatin1String("offline")) {
            if (!pasted)
                toast(QStringLiteral("error"), tr("Could not open the invite"), tr("Modrinth did not answer. Check your connection and open the link again."));
            return;
        }
        // Already in the library: the link has nothing left to do.
        if (outcome == QLatin1String("already")) {
            if (!pasted)
                toast(QStringLiteral("info"), tr("You already have this pack"), tr("It is in your shared packs."));
            return;
        }
        PackInvite* invite = nullptr;
        for (PackInvite* old : std::as_const(m_invites)) {
            if (old->packId == packId)
                invite = old;
        }
        const bool fresh = invite == nullptr;
        if (fresh) {
            invite = new PackInvite(this);
            QJSEngine::setObjectOwnership(invite, QJSEngine::CppOwnership);
            invite->inviteId = packId;
            invite->packId = packId;
            invite->sentAt = 0;
            m_invites.prepend(invite);
        }
        invite->pack = name;
        invite->linkId = linkId;
        emit invite->changed();
        emit changed();
        rebuildPeople();
        // Said yes to already, where the invite was shown: asking a second time would only be in the way.
        if (agreed)
            acceptInvite(invite);
        else if (fresh && !pasted)
            emit inviteReceived(invite);
        if (pasted)
            emit inviteLooked(linkId, outcome, packId, name);
    });
}

// ---------------------------------------------------------------------------
// Links

void Friends::deliverLink(const QString& kind, const QString& id)
{
    m_pendingLinks.append(QVariantMap{ { QStringLiteral("kind"), kind }, { QStringLiteral("id"), id } });
    emit linkReceived(kind, id);
}

QVariantList Friends::takeLinks()
{
    const QVariantList out = m_pendingLinks;
    m_pendingLinks.clear();
    return out;
}

// ---------------------------------------------------------------------------
// Scripted runs

#ifdef LAUNCHER_UI_DRIVER
void Friends::lab(const QVariantMap& c)
{
    using namespace PortalSocial;
    const QString what = c.value(QStringLiteral("what")).toString();
    const auto recorded = [this]() { return dynamic_cast<RecordedApi*>(m_api); };

    if (what == QLatin1String("replay")) {
        // Replies that were written down stand in for Modrinth: a folder of datasets, and which one.
        auto* api = new RecordedApi(this);
        api->setAvatarFolder(c.value(QStringLiteral("avatars")).toString());
        if (c.contains(QStringLiteral("delay")))
            api->setDelay(c.value(QStringLiteral("delay")).toInt());
        const QString dataset = c.value(QStringLiteral("dataset"), QStringLiteral("real")).toString();
        QString error;
        if (dataset == QLatin1String("many"))
            api->loadMany(c.value(QStringLiteral("count"), 200).toInt());
        else if (!api->load(QDir(c.value(QStringLiteral("dir")).toString()).filePath(dataset), &error))
            qWarning() << "Recorded replies:" << error;
        auto* presence = new RecordedPresence(api, this);
        // The first stand-in is also the one the sharing side asks.
        if (m_standIn) {
            if (auto* old = dynamic_cast<RecordedApi*>(m_api))
                old->deleteLater();
            if (m_presence && m_presence != presence)
                m_presence->deleteLater();
        }
        useStandIn(api, presence);
    } else if (what == QLatin1String("minecraftPlayer")) {
        recordPlayer(c.value(QStringLiteral("uuid")).toString(), c.value(QStringLiteral("name")).toString(), c.value(QStringLiteral("instance")).toString(),
                     c.value(QStringLiteral("instanceId")).toString());
    } else if (what == QLatin1String("minecraftLink")) {
        linkMinecraft(c.value(QStringLiteral("userId")).toString(), c.value(QStringLiteral("name")).toString(), c.value(QStringLiteral("uuid")).toString());
    } else if (what == QLatin1String("minecraftUnlink")) {
        unlinkMinecraft(c.value(QStringLiteral("userId")).toString());
    } else if (what == QLatin1String("signedIn")) {
        m_forcedSignedOut = !c.value(QStringLiteral("value")).toBool();
        if (m_forcedSignedOut)
            clearSession();
        else
            startSession();
        emit sessionChanged();
    } else if (what == QLatin1String("signingIn")) {
        m_signingIn = c.value(QStringLiteral("value")).toBool();
        emit sessionChanged();
    } else if (what == QLatin1String("tick")) {
        if (auto* feed = qobject_cast<RecordedPresence*>(m_presence))
            feed->tick();
    } else if (what == QLatin1String("socket")) {
        // A message of the presence socket's own wording.
        if (auto* feed = qobject_cast<RecordedPresence*>(m_presence))
            feed->send(c.value(QStringLiteral("message")).toString());
    } else if (what == QLatin1String("failing")) {
        if (auto* api = recorded())
            api->setFailing(c.value(QStringLiteral("value")).toBool());
    } else if (what == QLatin1String("invite")) {
        if (auto* api = recorded()) {
            api->addInvite(c.value(QStringLiteral("pack"), QStringLiteral("p-new")).toString(), c.value(QStringLiteral("name"), QStringLiteral("Cobblemon with the crew")).toString());
            refreshInvites();
        }
    } else if (what == QLatin1String("installing")) {
        // The state of a pack that is being installed, without installing one.
        for (PackInvite* invite : std::as_const(m_invites)) {
            if (c.contains(QStringLiteral("index")) && m_invites.indexOf(invite) != c.value(QStringLiteral("index")).toInt())
                continue;
            invite->state = c.value(QStringLiteral("state"), QStringLiteral("installing")).toString();
            invite->progress = c.value(QStringLiteral("progress"), 0.4).toDouble();
            invite->stage = c.value(QStringLiteral("stage"), tr("Downloading files")).toString();
            invite->error = c.value(QStringLiteral("error")).toString();
            emit invite->changed();
            break;
        }
        rebuildPeople();
    } else if (what == QLatin1String("refresh")) {
        m_manualRefresh = true;
        refresh();
        refreshInvites();
    } else if (what == QLatin1String("link")) {
        deliverLink(c.value(QStringLiteral("kind")).toString(), c.value(QStringLiteral("id")).toString());
    } else if (what == QLatin1String("mojang")) {
        // Mojang's answers from a folder: offline or asking Portal to slow down when told so.
        auto* source = new RecordedMojang(c.value(QStringLiteral("dir")).toString());
        source->setOffline(c.value(QStringLiteral("offline")).toBool());
        source->setLimited(c.value(QStringLiteral("limited")).toBool());
        PlayerWatch::instance()->setSource(source);
        if (c.value(QStringLiteral("watch"), true).toBool())
            watchLinked();
    } else if (what == QLatin1String("removeNow")) {
        // The removal is sent at once instead of after the Undo runs out.
        sendRemoval(c.value(QStringLiteral("userId")).toString());
    }
}
#endif

}  // namespace Portal
