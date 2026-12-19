// SPDX-License-Identifier: GPL-3.0-only
#include "Worlds.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QLoggingCategory>

#include <algorithm>
#include <functional>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "Service.h"
#include "minecraft/AgentWorld.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "settings/SettingsObject.h"

Q_LOGGING_CATEGORY(worldsLog, "portal.worlds")

namespace PortalAccount {

namespace {

// How long a knock stays, on both PCs: who asked gives up then, and the question leaves the page of who
// was asked. The service keeps it for 120 s, so this one, the shorter, is the one that counts.
constexpr qint64 kKnockLife = 60 * 1000;
// How long the game may take to get to the friend's world once the way there is open. A big pack takes
// its time to start, and somebody who types the address in themselves takes longer still.
constexpr int kStartTime = 4 * 60 * 1000;
constexpr int kByHandTime = 10 * 60 * 1000;

QJsonObject message(const char* kind, std::initializer_list<std::pair<QString, QJsonValue>> rest = {})
{
    QJsonObject out{ { QStringLiteral("t"), QString::fromLatin1(kind) } };
    for (const auto& [key, value] : rest)
        out.insert(key, value);
    return out;
}

}  // namespace

Game gameOf(BaseInstance* instance)
{
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    if (!minecraft)
        return {};
    Game game;
    game.name = instance->name();
    switch (RuntimeLaunch::loaderOf(minecraft, &game.loaderVersion, &game.minecraft)) {
        case Runtime::Loader::Fabric:
            game.loader = QStringLiteral("fabric");
            break;
        case Runtime::Loader::Quilt:
            game.loader = QStringLiteral("quilt");
            break;
        case Runtime::Loader::Forge:
            game.loader = QStringLiteral("forge");
            break;
        case Runtime::Loader::NeoForge:
            game.loader = QStringLiteral("neoforge");
            break;
        default:
            break;
    }
    if (instance->isManagedPack() && !instance->getManagedPackID().isEmpty()) {
        const QString type = instance->getManagedPackType();
        if (type == QLatin1String("modrinth") || type == QLatin1String("flame"))
            game.pack = QStringLiteral("%1:%2:%3").arg(type, instance->getManagedPackID(), instance->getManagedPackVersionID());
    }
    return game;
}

QString Worlds::audience()
{
    const QString chosen = APPLICATION->settings()->get("WorldHosting").toString();
    return chosen == QLatin1String("off") || chosen == QLatin1String("friends") ? chosen : QStringLiteral("ask");
}

void Worlds::setAudience(const QString& audience)
{
    APPLICATION->settings()->set("WorldHosting", audience);
    get()->show();
    emit get()->hostingChanged();
}

Worlds* Worlds::get()
{
    static Worlds* instance = new Worlds(qApp);
    return instance;
}

// Also when nobody may come in right now: the person can change their mind while they play.
bool Worlds::wanted()
{
    return PeerLink::supported() && Service::available() && APPLICATION->settings()->get("PortalAccountEnabled").toBool();
}

Worlds::Worlds(QObject* parent) : QObject(parent)
{
    Service* service = Service::get();
    connect(service, &Service::heard, this, &Worlds::heard);
    // The service forgets an open world with the line it was opened on.
    connect(service, &Service::lineChanged, this, [this] {
        m_shown = false;
        show();
        if (!Service::get()->online() && (m_visit.step == Visit::Step::Asking || m_visit.step == Visit::Step::Waiting))
            visitFailed(tr("The connection to Portal was lost."));
    });
    connect(service, &Service::stateChanged, this, [this] {
        if (Service::get()->signedIn())
            return;
        // Another account, or none: nobody who came in as a friend of the old one stays.
        for (const Guest& one : QList<Guest>(m_guests))
            dropGuest(one.pass, false);
        show();
    });
    // "Show friends what I play" moved, and with it whether the service takes this world at all.
    connect(service, &Service::sharingSaid, this, [this] { show(); });
    connect(service, &Service::peopleChanged, this, [this](bool list) {
        if (list)
            friendsChanged();
    });
    m_waiting.setSingleShot(true);
    m_waiting.setInterval(static_cast<int>(kKnockLife));
    connect(&m_waiting, &QTimer::timeout, this, [this] {
        if (m_visit.step == Visit::Step::Waiting)
            visitFailed(tr("%1 did not answer.").arg(m_visit.name));
    });
    // A game that never starts, or never connects, does not leave the visit open for ever.
    m_starting.setSingleShot(true);
    connect(&m_starting, &QTimer::timeout, this, [this] {
        if (m_visit.step != Visit::Step::Starting)
            return;
        if (m_visit.byHand)
            visitFailed(tr("Nothing connected to the address in time, so the way into %1's world was closed. Join again when you are ready.").arg(m_visit.name));
        else
            visitFailed(tr("Minecraft did not get to %1's world in time, so the way in was closed. Join again to have another go.").arg(m_visit.name));
    });
    // Goodbyes come before the links' thread stops, whichever of the two the program gets to first.
    connect(qApp, &QCoreApplication::aboutToQuit, this, &Worlds::quitting);
}

// The program is ending. The other side is told through the service, so it does not have to wait for a
// connection to time out; then the links hang up and go, on their thread, and the thread stops.
void Worlds::quitting()
{
    leave();
    for (const Guest& one : QList<Guest>(m_guests))
        dropGuest(one.pass, true);
    // The goodbyes above are only queued until this.
    Service::get()->flushLine();
    PeerLink::endAll();
}

// ---------------------------------------------------------------------------
// The world here

void Worlds::attach(const QString& instanceId, AgentWorld* world)
{
    m_worlds.insert(instanceId, world);
    connect(world, &AgentWorld::playingChanged, this, [this, instanceId] { worldChanged(instanceId); });
    connect(world, &AgentWorld::opened, this, [this, instanceId](quint16 port) {
        if (instanceId != m_here)
            return;
        for (const Guest& one : std::as_const(m_guests)) {
            if (one.link)
                QMetaObject::invokeMethod(one.link, [link = one.link.data(), port] { link->worldAt(port); }, Qt::QueuedConnection);
        }
    });
    connect(world, &AgentWorld::failed, this, [this, instanceId](const QString& reason) {
        if (instanceId != m_here)
            return;
        // The one thing that must be said even with nobody waiting: the world is open wider than was asked for.
        const bool exposed = reason == QLatin1String("exposed");
        if (m_guests.isEmpty() && !exposed)
            return;
        for (const Guest& one : QList<Guest>(m_guests))
            dropGuest(one.pass, true);
        if (exposed)
            emit trouble(tr("Your world is open to your network"),
                         tr("Minecraft opened it to every PC on your network instead of to this one only, and Portal could not close it again. Nobody was "
                            "let in through Portal. Leave the world and enter it again to close it."));
        else if (reason == QLatin1String("not-local"))
            emit trouble(tr("Your world could not be opened"),
                         tr("Minecraft opened it to every PC on your network instead of to this one only, so Portal closed it again. Your friend was told "
                            "that it did not work."));
        else
            emit trouble(tr("Your world could not be opened"), tr("Minecraft refused. Your friend was told that it did not work."));
    });
}

void Worlds::gameStopped(const QString& instanceId)
{
    m_worlds.remove(instanceId);
    m_toldSharing.removeAll(instanceId);
    worldChanged(instanceId);
    if (m_visit.instanceId == instanceId && (m_visit.step == Visit::Step::There || m_visit.step == Visit::Step::Starting))
        visitEnded();
}

void Worlds::worldChanged(const QString& instanceId)
{
    const QPointer<AgentWorld> world = m_worlds.value(instanceId);
    const bool playing = world && world->playing();
    if (!playing && instanceId != m_here)
        return;
    if (instanceId == m_here || playing) {
        // Another world, or none: whoever was in the old one is not in this one.
        for (const Guest& one : QList<Guest>(m_guests))
            dropGuest(one.pass, true);
        m_welcome.clear();
        m_warned.clear();
        m_knocks.clear();
    }
    m_here = playing ? instanceId : QString();
    show();
    emit hostingChanged();
}

// Tells the service what friends may know, and only what changed.
void Worlds::show()
{
    Service* service = Service::get();
    const QPointer<AgentWorld> world = m_worlds.value(m_here);
    const QString who = audience();
    const bool should = service->online() && world && world->playing() && who != QLatin1String("off") && service->playingInstance() == m_here;
    if (who == QLatin1String("off")) {
        for (const Guest& one : QList<Guest>(m_guests))
            dropGuest(one.pass, true);
        m_knocks.clear();
    }
    if (should) {
        const QString game = m_here;
        service->ask(this, message("world.open", { { QStringLiteral("audience"), who } }), [this, game](const Reply& reply) {
            if (reply.ok)
                return;
            m_shown = false;
            emit hostingChanged();
            // The service takes a world only from somebody it shows as playing, and with "Show friends what I
            // play" off the launcher says it is not. The person hears why nobody can come, once for a game.
            const bool sharing = APPLICATION->settings()->get("ModrinthPresenceEnabled").toBool();
            if (reply.error != QLatin1String("not_playing") || sharing) {
                qCDebug(worldsLog) << "open:" << reply.error;
                return;
            }
            if (m_toldSharing.contains(game))
                return;
            m_toldSharing.append(game);
            emit trouble(tr("Friends cannot join this world"),
                         tr("\"Show friends what I play\" is switched off, so nobody hears that you are playing. Switch it on under Settings, Privacy, "
                            "and friends can come in."));
        });
    } else if (m_shown) {
        service->ask(this, message("world.close"));
    }
    if (std::exchange(m_shown, should) != should)
        emit hostingChanged();
}

Worlds::Guest* Worlds::guest(const QString& pass)
{
    const auto at = std::find_if(m_guests.begin(), m_guests.end(), [&](const Guest& one) { return one.pass == pass; });
    return at == m_guests.end() ? nullptr : &*at;
}

void Worlds::letIn(const QString& pass, const QString& who)
{
    const QPointer<AgentWorld> world = m_worlds.value(m_here);
    const QString allowed = audience();
    // The Minecraft name the friends list here has for them, not the one in the message: it decides
    // whose game gets to the world, and that is not for the service to say. Without one nobody would.
    const Person* person = Service::get()->people().find(who);
    const QString minecraftName = person ? person->name : QString();
    const bool known = !minecraftName.isEmpty();
    const bool may = m_shown && world && world->playing() && known && (allowed == QLatin1String("friends") || (allowed == QLatin1String("ask") && m_welcome.contains(who)));
    if (!may) {
        qCWarning(worldsLog) << "turned away somebody the service let through";
        Service::get()->ask(this, message("pass.end", { { QStringLiteral("pass"), pass } }));
        return;
    }
    // one visit at a time for each friend; a new one means the old connection is gone
    for (const Guest& one : QList<Guest>(m_guests)) {
        if (one.id == who)
            dropGuest(one.pass, true);
    }
    Guest fresh;
    fresh.pass = pass;
    fresh.id = who;
    fresh.name = minecraftName;
    m_guests.append(fresh);
    emit hostingChanged();

    makeLink(PeerLink::Side::Host, pass, [this, pass, minecraftName](PeerLink* link) {
        Guest* one = guest(pass);
        if (!one) {
            link->deleteLater();
            return;
        }
        one->link = link;
        connect(link, &PeerLink::connected, this, [this, pass] {
            if (Guest* here = guest(pass)) {
                here->here = true;
                emit guestCame(here->name);
                emit hostingChanged();
            }
        });
        connect(link, &PeerLink::ended, this, [this, pass] { dropGuest(pass, true); });
        connect(link, &PeerLink::turnedAway, this, [this, pass] {
            const Guest* whose = guest(pass);
            if (!whose || m_warned.contains(whose->id))
                return;
            m_warned.append(whose->id);
            emit trouble(tr("Somebody else tried to come in as %1").arg(whose->name),
                         tr("A connection that was not %1 tried to use %1's way into your world and was turned away. %1 can still come in, with a game "
                            "that is signed in as %1.")
                             .arg(whose->name));
        });
        const QStringList early = std::exchange(one->early, {});
        QMetaObject::invokeMethod(
            link,
            [link, early, minecraftName] {
                link->admit(minecraftName);
                link->start();
                for (const QString& note : early)
                    link->hear(note);
            },
            Qt::QueuedConnection);
        if (const QPointer<AgentWorld> opening = m_worlds.value(m_here))
            opening->open();
    });
}

void Worlds::dropGuest(const QString& pass, bool tellThem)
{
    const auto at = std::find_if(m_guests.begin(), m_guests.end(), [&](const Guest& one) { return one.pass == pass; });
    if (at == m_guests.end())
        return;
    const Guest gone = *at;
    m_guests.erase(at);
    if (gone.link) {
        gone.link->disconnect(this);
        QMetaObject::invokeMethod(gone.link, &PeerLink::hangUp, Qt::QueuedConnection);
        gone.link->deleteLater();
    }
    if (tellThem)
        Service::get()->ask(this, message("pass.end", { { QStringLiteral("pass"), pass } }));
    if (gone.here)
        emit guestLeft(gone.name);
    emit hostingChanged();
}

void Worlds::answerKnock(const QString& knockId, bool yes)
{
    const auto at = std::find_if(m_knocks.begin(), m_knocks.end(), [&](const Knock& one) { return one.id == knockId; });
    if (at == m_knocks.end())
        return;
    const Knock knock = *at;
    m_knocks.erase(at);
    if (yes && !m_welcome.contains(knock.who))
        m_welcome.append(knock.who);
    emit hostingChanged();
    Service::get()->ask(this, message("knock.answer", { { QStringLiteral("id"), knock.id }, { QStringLiteral("yes"), yes } }),
                        [this, knock, yes](const Reply& reply) {
                            if (!reply.ok && yes)
                                emit trouble(tr("%1 is no longer waiting").arg(knock.name), tr("They can ask again."));
                        });
}

// Somebody who is not a friend any more does not stay, however the list came to change.
void Worlds::friendsChanged()
{
    const People& people = Service::get()->people();
    for (const Guest& one : QList<Guest>(m_guests)) {
        if (!people.find(one.id))
            dropGuest(one.pass, true);
    }
    m_welcome.removeIf([&](const QString& id) { return people.find(id) == nullptr; });
    if (m_knocks.removeIf([&](const Knock& knock) { return people.find(knock.who) == nullptr; }) > 0)
        emit hostingChanged();
}

void Worlds::sendAway(const QString& friendId)
{
    m_welcome.removeAll(friendId);
    for (const Guest& one : QList<Guest>(m_guests)) {
        if (one.id == friendId)
            dropGuest(one.pass, true);
    }
}

void Worlds::invite(const QString& friendId)
{
    if (!m_shown)
        return;
    // Asking them in is the yes they would otherwise have to wait for.
    if (!m_welcome.contains(friendId))
        m_welcome.append(friendId);
    Service::get()->ask(this, message("invite.send", { { QStringLiteral("to"), friendId }, { QStringLiteral("kind"), QStringLiteral("world") } }),
                        [this](const Reply& reply) {
                            if (!reply.ok)
                                emit trouble(tr("The invite was not sent"), reply.message);
                        });
}

// ---------------------------------------------------------------------------
// What the line says

void Worlds::heard(const QJsonObject& said)
{
    const QString kind = said.value(QStringLiteral("t")).toString();
    const auto text = [&](const char* key) { return said.value(QLatin1String(key)).toString(); };

    if (kind == QLatin1String("knock")) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        m_knocks.removeIf([&](const Knock& one) { return one.who == text("who") || now - one.at > kKnockLife; });
        if (audience() != QLatin1String("ask") || !m_shown)
            return;
        const QString id = text("id");
        m_knocks.append({ id, text("who"), text("name"), now });
        emit hostingChanged();
        emit knocked(text("who"), text("name"));
        QTimer::singleShot(kKnockLife, this, [this, id] {
            if (m_knocks.removeIf([&](const Knock& one) { return one.id == id; }) > 0)
                emit hostingChanged();
        });
    } else if (kind == QLatin1String("joining")) {
        letIn(text("pass"), text("who"));
    } else if (kind == QLatin1String("join.yes")) {
        if (m_visit.step == Visit::Step::Waiting && text("host") == m_visit.host)
            enter(text("pass"));
    } else if (kind == QLatin1String("join.no")) {
        if (m_visit.step == Visit::Step::Waiting && text("host") == m_visit.host)
            visitFailed(tr("%1 would rather play alone right now.").arg(m_visit.name));
    } else if (kind == QLatin1String("signal")) {
        const QString pass = text("pass");
        const QString note = text("data");
        PeerLink* link = nullptr;
        if (Guest* one = guest(pass)) {
            link = one->link;
            if (!link && one->early.size() < 40)
                one->early.append(note);
        } else if (pass == m_visit.pass && !pass.isEmpty()) {
            link = m_link;
            if (!link && m_early.size() < 40)
                m_early.append(note);
        }
        if (link)
            QMetaObject::invokeMethod(link, [link, note] { link->hear(note); }, Qt::QueuedConnection);
    } else if (kind == QLatin1String("pass.gone")) {
        // "line": somebody's connection to Portal blinked. A game that is already going does not need it.
        // Only that one: any other reason is the end, also for a game that is going.
        const bool blink = text("why") == QLatin1String("line");
        const QString pass = text("pass");
        if (const Guest* one = guest(pass)) {
            if (!blink || !one->here)
                dropGuest(pass, false);
        } else if (pass == m_visit.pass && !pass.isEmpty()) {
            if (m_visit.step == Visit::Step::Connecting)
                visitFailed(tr("%1's world is not open any more.").arg(m_visit.name));
            else if (!blink)
                visitEnded();
        }
    } else if (kind == QLatin1String("friend.gone")) {
        sendAway(text("id"));
    }
}

void Worlds::makeLink(PeerLink::Side side, const QString& pass, const std::function<void(PeerLink*)>& then)
{
    Service::get()->call(this, "POST", QStringLiteral("/relay"), { { QStringLiteral("pass"), pass } }, [this, side, pass, then](const Reply& reply) {
        // Without an answer two launchers on the same network still find each other.
        PeerLink* link = PeerLink::make(side, readMeetingPoints(reply.body.value(QStringLiteral("iceServers")).toArray()));
        connect(link, &PeerLink::say, this, [this, pass](const QString& note) {
            Service::get()->ask(this, message("signal", { { QStringLiteral("pass"), pass }, { QStringLiteral("data"), note } }));
        });
        then(link);
    });
}

// ---------------------------------------------------------------------------
// A friend's world

QList<Candidate> Worlds::instances()
{
    QList<Candidate> out;
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); i++) {
        BaseInstance* instance = list->at(i);
        if (!instance->canLaunch() && !instance->isRunning())
            continue;
        out.append({ instance->id(), gameOf(instance), instance->lastLaunch(), instance->isRunning() });
    }
    return out;
}

void Worlds::setStep(Visit::Step step)
{
    m_visit.step = step;
    emit visitChanged();
}

void Worlds::startVisit(const QString& hostId, const QString& instanceId)
{
    leave();
    const Person* host = Service::get()->people().find(hostId);
    m_visit.host = hostId;
    m_visit.name = host ? host->name : QString();
    m_visit.game = host ? host->game : Game();
    m_visit.instanceId = instanceId;
}

void Worlds::join(const QString& hostId, const QString& instanceId)
{
    // A second click on the way in, or once in, must not drop the line and start over.
    if (onTheWayTo(hostId))
        return;
    startVisit(hostId, instanceId);
    setStep(Visit::Step::Asking);
    Service::get()->ask(this, message("join", { { QStringLiteral("host"), hostId } }), [this, hostId](const Reply& reply) {
        if (m_visit.step != Visit::Step::Asking || m_visit.host != hostId)
            return;
        if (!reply.ok) {
            visitFailed(reply.message);
        } else if (reply.body.value(QStringLiteral("answer")).toString() == QLatin1String("yes")) {
            enter(reply.body.value(QStringLiteral("pass")).toString());
        } else {
            m_waiting.start();
            setStep(Visit::Step::Waiting);
        }
    });
}

void Worlds::acceptInvite(const Invite& invite, const QString& instanceId)
{
    startVisit(invite.from, instanceId);
    if (m_visit.name.isEmpty())
        m_visit.name = invite.name;
    m_visit.game = invite.game;
    setStep(Visit::Step::Asking);
    Service::get()->ask(this, message("invite.accept", { { QStringLiteral("id"), invite.id } }), [this, invite](const Reply& reply) {
        Service::get()->inviteAnswered(invite.id);
        if (m_visit.step != Visit::Step::Asking || m_visit.host != invite.from)
            return;
        if (!reply.ok)
            visitFailed(reply.message);
        else
            enter(reply.body.value(QStringLiteral("pass")).toString());
    });
}

void Worlds::enter(const QString& pass)
{
    m_waiting.stop();
    m_early.clear();
    m_visit.pass = pass;
    setStep(Visit::Step::Connecting);
    makeLink(PeerLink::Side::Friend, pass, [this, pass](PeerLink* link) {
        if (m_visit.pass != pass || m_visit.step != Visit::Step::Connecting) {
            link->deleteLater();
            return;
        }
        m_link = link;
        // What a link said can arrive after it was dropped, when the visit is over or another one has begun.
        // Each of these is only for the link the visit has now.
        connect(link, &PeerLink::ready, this, [this, link](quint16 port) {
            if (m_link != link)
                return;
            m_visit.address = QStringLiteral("127.0.0.1:%1").arg(port);
            BaseInstance* instance = APPLICATION->instances()->getInstanceById(m_visit.instanceId);
            m_visit.byHand = instance && instance->isRunning();
            // "There" only once the game talks through the link, also when the person pastes the address in themselves.
            setStep(Visit::Step::Starting);
            m_starting.start(m_visit.byHand ? kByHandTime : kStartTime);
            if (!m_visit.byHand)
                emit startGame(m_visit.instanceId, m_visit.address);
        });
        connect(link, &PeerLink::carrying, this, [this, link](int connections) {
            if (m_link != link)
                return;
            if (connections > 0 && m_visit.step == Visit::Step::Starting) {
                m_starting.stop();
                setStep(Visit::Step::There);
            }
        });
        connect(link, &PeerLink::ended, this, [this, link](const QString& reason) {
            if (m_link != link)
                return;
            if (reason == QLatin1String("unreachable"))
                visitFailed(tr("Your PCs could not reach each other. Some networks do not allow direct connections; a phone's hotspot or another network "
                               "often works."));
            else if (reason == QLatin1String("lost"))
                visitFailed(tr("The connection to %1 was lost.").arg(m_visit.name));
            else
                visitEnded();
        });
        const QStringList early = std::exchange(m_early, {});
        QMetaObject::invokeMethod(
            link,
            [link, early] {
                link->start();
                for (const QString& note : early)
                    link->hear(note);
            },
            Qt::QueuedConnection);
    });
}

void Worlds::leave()
{
    if (m_visit.step != Visit::Step::None)
        visitEnded();
}

void Worlds::startFailed(const QString& instanceId, const QString& why)
{
    if (m_visit.step != Visit::Step::Starting || m_visit.instanceId != instanceId)
        return;
    visitFailed(why.isEmpty() ? tr("Minecraft could not be started.") : why);
}

void Worlds::visitFailed(const QString& problem)
{
    Visit failed = m_visit;
    visitEnded();
    failed.pass.clear();
    failed.address.clear();
    failed.problem = problem;
    m_visit = failed;
    setStep(Visit::Step::Failed);
}

void Worlds::visitEnded()
{
    m_waiting.stop();
    m_starting.stop();
    m_early.clear();
    if (m_link) {
        m_link->disconnect(this);
        QMetaObject::invokeMethod(m_link, &PeerLink::hangUp, Qt::QueuedConnection);
        m_link->deleteLater();
        m_link = nullptr;
    }
    if (!m_visit.pass.isEmpty())
        Service::get()->ask(this, message("pass.end", { { QStringLiteral("pass"), m_visit.pass } }));
    m_visit = {};
    emit visitChanged();
}

}  // namespace PortalAccount
