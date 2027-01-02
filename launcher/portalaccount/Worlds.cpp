// SPDX-License-Identifier: GPL-3.0-only
#include "Worlds.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QFutureWatcher>
#include <QLoggingCategory>
#include <QtConcurrentRun>

#include <algorithm>
#include <functional>
#include <iterator>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "Keeper.h"
#include "PrivateServers.h"
#include "Service.h"
#include "SharedWorld.h"
#include "VoiceWay.h"
#include "sandbox/BoxSession.h"
#include "launch/LaunchTask.h"
#include "minecraft/AgentWorld.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/VisitServers.h"
#include "minecraft/WorldModList.h"
#include "minecraft/auth/AccountList.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#include "PlayLedger.h"

Q_LOGGING_CATEGORY(worldsLog, "portal.worlds")

namespace PortalAccount {

namespace {

// Where who is known at this PC is kept, for each account.
const QString kDoorNote = QStringLiteral("door");
// Who may come into this account's worlds, and whether it was told what a direct line is.
const QString kHostingNote = QStringLiteral("hosting");
const QString kDirectNote = QStringLiteral("directTold");
// Who may come into which of its worlds.
const QString kGuestsNote = QStringLiteral("guests");
const QString kNightsNote = QStringLiteral("nights");

// How long a knock stays, on both PCs: who asked gives up then, and the question leaves the page of who was asked. The
// one who asks says how long, and the service tells both launchers the same. Where one of the three is from before that,
// it is the minute it always was.
constexpr qint64 kKnockWait = 15 * 60 * 1000;
constexpr qint64 kKnockLife = 60 * 1000;
// How long after a crash the same people can be asked back in with one press, and a guest is taken back in by itself.
constexpr qint64 kComeBack = 60 * 60 * 1000;
// Whether a line broke or was hung up is known a moment later: the host's word comes through the service.
constexpr int kSettle = 6000;
// Told once that a world is open again, if that is this evening.
constexpr qint64 kTellFor = 12 * 60 * 60 * 1000;
// How long the game may take to get to the friend's world once the way there is open. A big pack takes
// its time to start, and somebody who types the address in themselves takes longer still.
constexpr int kStartTime = 4 * 60 * 1000;
constexpr int kByHandTime = 10 * 60 * 1000;
// How long an invite stands, as the service keeps it.
constexpr int kInviteLife = 30 * 60 * 1000;
// And until then: a pack that is brought up to date first, or mods that are fetched. As long as the host waits.
constexpr int kReadyTime = HostTalk::kPatience;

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
    game.name = PrivateServers::nameWithout(instance->name());
    if (game.name.isEmpty())
        game.name = QStringLiteral("Minecraft");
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
    Service* service = Service::get();
    const QString own = service->box().note(service->id(), kHostingNote).toString();
    if (own == QLatin1String("off") || own == QLatin1String("friends") || own == QLatin1String("ask"))
        return own;
    // Somebody who has not chosen yet. A PC where nobody was to come in stays one; coming in without a question is
    // never taken over from somebody else.
    return APPLICATION->settings()->get("WorldHosting").toString() == QLatin1String("off") ? QStringLiteral("off") : QStringLiteral("ask");
}

void Worlds::setAudience(const QString& audience)
{
    Service* service = Service::get();
    if (service->id().isEmpty())
        APPLICATION->settings()->set("WorldHosting", audience == QLatin1String("off") ? QStringLiteral("off") : QStringLiteral("ask"));
    else
        service->box().setNote(service->id(), kHostingNote, audience);
    // Nobody means nobody, also in the worlds that had a list of their own.
    if (audience == QLatin1String("off")) {
        get()->m_blind.reset();
        if (!get()->lists().empty()) {
            get()->lists().clear();
            get()->keepLists();
        }
    }
    get()->show();
    emit get()->hostingChanged();
}

bool Worlds::toldDirect()
{
    return Service::get()->box().note(Service::get()->id(), kDirectNote).toBool();
}

void Worlds::setToldDirect()
{
    Service::get()->box().setNote(Service::get()->id(), kDirectNote, true);
}

// Up to 2.2.0 there was one choice for the PC. With one account on it that was this person's, and it stays theirs. With
// more nobody can tell whose it was, so "friends come in without asking" is chosen again by whoever wants it.
void Worlds::settleChoices()
{
    Service* service = Service::get();
    const QString id = service->id();
    SettingsObject* settings = APPLICATION->settings();
    if (id.isEmpty() || !service->signedIn())
        return;
    const bool alone = APPLICATION->accounts()->count() == 1;
    if (settings->get("WorldHosting").toString() == QLatin1String("friends")) {
        if (alone && service->box().note(id, kHostingNote).toString().isEmpty())
            service->box().setNote(id, kHostingNote, QStringLiteral("friends"));
        settings->set("WorldHosting", QStringLiteral("ask"));
    }
    if (settings->get("PortalDirectTold").toBool()) {
        if (alone)
            service->box().setNote(id, kDirectNote, true);
        settings->set("PortalDirectTold", false);
    }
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

void Worlds::setCanOpen(bool can)
{
    if (std::exchange(m_canOpen, can) != can)
        emit hostingChanged();
}

Worlds::Worlds(QObject* parent) : QObject(parent), m_awake(new StayAwake(this))
{
    connect(this, &Worlds::hostingChanged, this, &Worlds::stayAwake);
    connect(Keeper::get(), &Keeper::changed, this, &Worlds::stayAwake);
    Service* service = Service::get();
    connect(service, &Service::heard, this, &Worlds::heard);
    m_voice.setInterval(1000);
    connect(&m_voice, &QTimer::timeout, this, &Worlds::tellVoicePorts);
    // The service forgets an open world with the line it was opened on.
    connect(service, &Service::lineChanged, this, [this] {
        const bool was = std::exchange(m_shown, false);
        m_told.clear();
        // and with it the questions at the door; whoever still waits asks again
        if (!m_knocks.isEmpty()) {
            dropKnocks([](const Knock&) { return true; });
            emit hostingChanged();
        }
        show();
        // the card must not go on saying that friends can come in
        if (was && !m_shown)
            emit hostingChanged();
        if (!Service::get()->online() && (m_visit.step == Visit::Step::Asking || m_visit.step == Visit::Step::Waiting))
            visitFailed(tr("The connection to Portal was lost."), QStringLiteral("offline"));
    });
    m_account = service->signedIn() ? service->id() : QString();
    settleChoices();
    connect(service, &Service::stateChanged, this, &Worlds::accountChanged);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &Worlds::show);
    // "Show friends what I play" moved, and with it whether the service takes this world at all.
    connect(service, &Service::sharingSaid, this, [this] { show(); });
    connect(service, &Service::peopleChanged, this, [this](bool list) {
        if (list)
            friendsChanged();
        hostsChanged();
    });
    m_counting.setSingleShot(true);
    m_counting.setInterval(3000);
    connect(&m_counting, &QTimer::timeout, this, &Worlds::show);
    m_back.setSingleShot(true);
    connect(&m_back, &QTimer::timeout, this, [this] {
        if (m_visit.step != Visit::Step::Over)
            return;
        if (!std::exchange(m_settled, true)) {
            // The host had nothing to say about it. This way in is done with either way; another one is asked for.
            if (const QString pass = std::exchange(m_visit.pass, {}); !pass.isEmpty())
                Service::get()->ask(this, message("pass.end", { { QStringLiteral("pass"), pass } }));
            if (m_visit.backUntil > 0)
                m_back.start(static_cast<int>(kComeBack));
            hostsChanged();
            return;
        }
        // long enough: they come back by asking, like anybody
        m_visit.backUntil = 0;
        emit visitChanged();
    });
    // Counts at once, also for whoever is in already.
    if (const auto telling = APPLICATION->settings()->getSetting("TellFriendsMods")) {
        connect(telling.get(), &Setting::SettingChanged, this, [this] {
            if (!m_guests.isEmpty())
                tellMods();
        });
    }
    m_waiting.setSingleShot(true);

    connect(&m_waiting, &QTimer::timeout, this, [this] {
        if (m_visit.step == Visit::Step::Waiting)
            visitFailed(tr("%1 did not answer.").arg(m_visit.name));
    });
    // A game that never starts, or never connects, does not leave the visit open for ever.
    m_starting.setSingleShot(true);
    connect(&m_starting, &QTimer::timeout, this, [this] {
        if (m_visit.step == Visit::Step::Matching)
            return visitFailed(tr("The connection to %1's world was closed after half an hour. Join again when you're ready.").arg(m_visit.name));
        if (m_visit.step != Visit::Step::Starting)
            return;
        if (m_visit.byHand)
            visitFailed(tr("Nothing connected to the address in time, so the connection to %1's world was closed. Join again when you're ready.").arg(m_visit.name));
        else
            visitFailed(tr("Minecraft didn't reach %1's world in time. Try joining again.").arg(m_visit.name), QStringLiteral("other"));
    });
    connect(Keeper::get(), &Keeper::openChanged, this, [this](const QString& instanceId) {
        if (instanceId.isEmpty() || instanceId == m_here)
            keepChanged();
    });
    connect(Keeper::get(), &Keeper::cannotTell, this, [this](const QString& instanceId) {
        const QString key = QStringLiteral("which:") + instanceId;
        if (instanceId != m_here || choiceHere().who == QLatin1String("off") || m_toldSharing.contains(key))
            return;
        m_toldSharing.append(key);
        emit trouble(tr("Friends can't join yet"),
                     tr("Portal is still checking whether this world is only shared with certain people. Friends can join once it knows."));
    });
    // Goodbyes come before the links' thread stops, whichever of the two the program gets to first.
    connect(qApp, &QCoreApplication::aboutToQuit, this, &Worlds::quitting);
}

void Worlds::stayAwake()
{
    const int inside = static_cast<int>(std::count_if(m_guests.cbegin(), m_guests.cend(), [](const Guest& one) { return one.playing; }));
    const bool guest = inside > 0;
    // Told a moment later, so that a game that comes and goes is one message and not five.
    if (std::exchange(m_inside, inside) != inside && m_shown && Service::get()->tellsRooms())
        m_counting.start();
    m_awake->set(guest || Keeper::get()->working(), guest ? tr("A friend is in your world") : tr("A world is on its way to your friends"));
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

// A new sign-in of the same account (its token ran out) keeps everybody: the friends are the same friends.
// Another account, or none, ends everything that was done as the old one.
void Worlds::accountChanged()
{
    Service* service = Service::get();
    const bool same = !m_account.isEmpty() && service->id() == m_account;
    if (service->signedIn() && (same || m_account.isEmpty())) {
        m_account = service->id();
        settleChoices();
        if (!same) {
            m_lists.reset();
            m_nights.reset();
        }
        show();
        if (!same)
            emit hostingChanged();
        return;
    }
    // proving who it is again, or waiting to have another go at it: still the same person, with the same friends
    if (same && (service->state() == Service::State::Connecting || service->state() == Service::State::Failed))
        return;
    const bool other = service->signedIn() || (!service->id().isEmpty() && service->id() != m_account);
    m_account = service->signedIn() ? service->id() : QString();
    settleChoices();
    // Nobody who came in as a friend of the old account stays, and the world closes what it opened for them.
    if (!m_guests.isEmpty() || m_shown)
        closeWorld(m_here);
    // the next account has friends of its own
    m_door.reset();
    m_lists.reset();
    m_nights.reset();
    m_wereIn.clear();
    m_blind.reset();
    m_fell.reset();
    m_tell.reset();
    m_stays.clear();
    m_warned.clear();
    if (!m_knocks.isEmpty() || !m_invited.isEmpty()) {
        dropKnocks([](const Knock&) { return true; });
        m_invited.clear();
        emit hostingChanged();
    }
    m_hostPoints.reset();
    // A visit on its way under the old account would arrive as somebody else, or as nobody.
    if (m_visit.step == Visit::Step::Over) {
        visitEnded();
    } else if (m_visit.step != Visit::Step::None && m_visit.step != Visit::Step::Failed) {
        const QString host = m_visit.name;
        if (other)
            visitFailed(tr("Portal is signed in with another account now, so the connection to %1's world was closed.").arg(host));
        else
            visitFailed(tr("Portal isn't signed in any more, so the connection to %1's world was closed.").arg(host));
    }
    show();
    // and what they chose about their worlds is their own
    emit hostingChanged();
}

// ---------------------------------------------------------------------------
// The world here

void Worlds::attach(const QString& instanceId, AgentWorld* world)
{
    m_worlds.insert(instanceId, world);
    // Who is in for this game can be shown from here on.
    QTimer::singleShot(0, this, &Worlds::hostingChanged);
    // The game itself starts now, whatever had to be fetched before it.
    if (m_visit.step == Visit::Step::Starting && m_visit.instanceId == instanceId && !m_visit.byHand)
        m_starting.start(kStartTime);
    connect(world, &AgentWorld::playingChanged, this, [this, instanceId] { worldChanged(instanceId); });
    connect(world, &AgentWorld::opened, this, [this, instanceId](quint16 port) {
        if (instanceId != m_here)
            return;
        for (const Guest& one : std::as_const(m_guests)) {
            if (one.link)
                QMetaObject::invokeMethod(one.link, [link = one.link.data(), port] { link->worldAt(port); }, Qt::QueuedConnection);
        }
    });
    connect(world, &AgentWorld::failed, this, [this, instanceId](const QString& reason) { worldFailed(instanceId, reason); });
    connect(world, &AgentWorld::canChanged, this, [this, instanceId] {
        if (instanceId != m_here)
            return;
        show();
        emit hostingChanged();
    });
}

void Worlds::worldFailed(const QString& instanceId, const QString& reason)
{
    // Said whichever world it is: hosting was switched off, and the game did not say that it closed.
    if (reason == QLatin1String("not-closed")) {
        emit trouble(tr("Portal couldn't confirm that your world closed"),
                     tr("Nobody new can join through Portal. Leave the world to be sure it is closed."));
        return;
    }
    if (instanceId != m_here)
        return;
    // The one thing that must be said even with nobody waiting: the world is open wider than was asked for.
    const bool exposed = reason == QLatin1String("exposed");
    if (m_guests.isEmpty() && !exposed)
        return;
    for (const Guest& one : QList<Guest>(m_guests))
        dropGuest(one.pass, true);
    const QString failed = tr("Your world could not be opened");
    const QString told = tr("Your friend was told that it did not work.");
    if (exposed)
        emit trouble(tr("Your world is open to your network"),
                     tr("Minecraft opened it to every PC on your network instead of to this one only, and Portal could not close it again. Nobody was "
                        "let in through Portal. Leave the world and enter it again to close it."));
    else if (reason == QLatin1String("not-local"))
        emit trouble(failed, tr("Minecraft opened it to every PC on your network instead of to this one only, so Portal closed it again. %1").arg(told));
    else if (reason == QLatin1String("announced"))
        emit trouble(failed, tr("Minecraft started to announce your world to every PC on your network, so Portal closed it again. A mod that changes "
                                "Open to LAN can do this. %1")
                                 .arg(told));
    else if (reason == QLatin1String("no-door"))
        emit trouble(failed, tr("Portal could not make sure that only your friends get in, so your world was not opened. %1").arg(told));
    else if (reason == QLatin1String("lan-open"))
        emit trouble(tr("Your world is open to your network already"),
                     tr("You opened it with Open to LAN, so friends can't join through Portal. Leave the world and enter it again without Open to LAN. %1")
                         .arg(told));
    else if (reason == QLatin1String("no-answer"))
        emit trouble(failed, tr("Minecraft did not answer in time. %1").arg(told));
    else if (reason == QLatin1String("no-game"))
        emit trouble(failed, tr("Minecraft closed before your world could be opened. %1").arg(told));
    else
        emit trouble(failed, tr("Minecraft refused. %1").arg(told));
}

// Everybody goes, and the game closes the listener it opened for them and whoever came in through it.
void Worlds::closeWorld(const QString& instanceId)
{
    if (instanceId == m_here) {
        for (const Guest& one : QList<Guest>(m_guests))
            dropGuest(one.pass, true);
    }
    if (const QPointer<AgentWorld> world = m_worlds.value(instanceId))
        world->close();
}

void Worlds::gameStarting(BaseInstance* instance)
{
    const auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    if (!minecraft || (m_visit.step == Visit::Step::Starting && m_visit.instanceId == instance->id()))
        return;
    VisitServers::get().take(minecraft->gameRoot() + QStringLiteral("/servers.dat"));
}

void Worlds::gameStopped(const QString& instanceId, bool crashed)
{
    // Left as it should be, whatever it looked like when the game went: nobody is asked back in.
    if (!crashed && m_fell && m_fell->key.instance == instanceId)
        m_fell.reset();
    m_worlds.remove(instanceId);
    m_toldSharing.removeAll(instanceId);
    m_toldSharing.removeAll(QStringLiteral("elsewhere:") + instanceId);
    m_toldSharing.removeAll(QStringLiteral("which:") + instanceId);
    worldChanged(instanceId);
    // Once nothing is played any more there may be something to ask about tonight.
    QTimer::singleShot(0, this, &Worlds::hostingChanged);
    if (m_visit.instanceId == instanceId && (m_visit.step == Visit::Step::There || m_visit.step == Visit::Step::Starting))
        visitEnded();
    // There is no game to go back in with, and none is started unasked.
    if (m_visit.instanceId == instanceId && m_visit.step == Visit::Step::Over && std::exchange(m_visit.backUntil, 0) > 0)
        emit visitChanged();
}

void Worlds::worldChanged(const QString& instanceId)
{
    const QPointer<AgentWorld> world = m_worlds.value(instanceId);
    const bool playing = world && world->playing();
    const bool was = m_entered.removeAll(instanceId) > 0;
    if (playing)
        m_entered.append(instanceId);
    // The game went down with friends in the world. They hear that it was no goodbye, before anything else says it is over.
    if (was && world && !playing && world->cut() && instanceId == m_here && !m_guests.isEmpty()) {
        Fell fell;
        fell.key = keyHere();
        fell.until = QDateTime::currentMSecsSinceEpoch() + kComeBack;
        for (const Guest& one : std::as_const(m_guests)) {
            if (one.been)
                fell.people.append(one.id);
        }
        // A world friends keep going together has its own way back in.
        if (fell.key.known() && fell.key.shared.isEmpty() && !fell.people.isEmpty())
            m_fell = fell;
        if (std::exchange(m_shown, false)) {
            m_told.clear();
            Service::get()->ask(this, message("world.close", { { QStringLiteral("why"), QStringLiteral("crashed") } }));
        }
        for (const Guest& one : QList<Guest>(m_guests))
            dropGuest(one.pass, false);
    }
    // Which one friends were in is only known until it is said to be over.
    const WorldKey inWorld = keyHere();
    const QString inName = m_here.isEmpty() ? QString() : Keeper::get()->openIn(m_here).name;
    // First, so that a world friends share is told apart before anybody hears that one is open.
    if (playing && !was)
        Keeper::get()->worldEntered(instanceId);
    else if (was && !playing)
        Keeper::get()->worldLeft(instanceId);
    const QString before = m_here;
    m_here = pickHere();
    // Another world, or none: whoever was in the old one is not in this one. A world entered or left in
    // another game changes nothing for the one friends are in.
    if (instanceId == before || m_here != before) {
        for (const Guest& one : QList<Guest>(m_guests))
            dropGuest(one.pass, true);
        // the world friends were in is not theirs to come into any more, while it goes on being played
        if (m_here != before) {
            if (const QPointer<AgentWorld> old = m_worlds.value(before))
                old->close();
        }
        QStringList stayed;
        for (auto it = m_wereIn.cbegin(); it != m_wereIn.cend(); ++it) {
            if (it.value() >= WorldNights::kLongEnough)
                stayed.append(it.key());
        }
        m_wereIn.clear();
        stayed.sort();
        if (!stayed.isEmpty() && nights().note(inWorld, inName, stayed, WorldNights::evening(QDateTime::currentDateTime())))
            keepNights();
        if (m_door)
            m_door->newWorld();
        m_stays.clear();
        m_blind.reset();
        ++m_worldTurn;
        m_mods.reset();
        m_readingMods = false;
        m_warned.clear();
        dropKnocks([](const Knock&) { return true; });
        m_invited.clear();
        m_hostPoints.reset();
        m_retry.stop();
        m_retryPause = 0;
    }
    show();
    emit hostingChanged();
}

QStringList Worlds::again() const
{
    if (!m_fell || !m_shown || QDateTime::currentMSecsSinceEpoch() > m_fell->until || !(keyHere() == m_fell->key))
        return {};
    QStringList out;
    for (const QString& id : m_fell->people) {
        const bool in = std::any_of(m_guests.cbegin(), m_guests.cend(), [&](const Guest& one) { return one.id == id; });
        if (!in && Service::get()->people().find(id))
            out.append(id);
    }
    return out;
}

void Worlds::openAgain()
{
    const QStringList people = again();
    m_fell.reset();
    for (const QString& id : people) {
        // Whoever is at the door already has their answer, and needs no invite.
        const auto at = std::find_if(m_knocks.cbegin(), m_knocks.cend(), [&](const Knock& one) { return one.who == id; });
        if (at != m_knocks.cend())
            answerKnock(QString(at->id), true);
        else
            invite(id);
    }
    emit hostingChanged();
}

void Worlds::notAgain()
{
    m_fell.reset();
    emit hostingChanged();
}

QString Worlds::pickHere() const
{
    const QString now = Service::get()->playingInstance();
    if (m_entered.contains(now))
        return now;
    return m_entered.isEmpty() ? QString() : m_entered.constLast();
}

namespace {

QString titleOf(const Keeper::Open& open)
{
    if (open.world.isEmpty())
        return open.name;
    const auto shared = Keeper::get()->world(open.world);
    return shared ? shared->world.name : QString();
}

}  // namespace

// Tells the service what friends may know, and only what changed.
void Worlds::show()
{
    Service* service = Service::get();
    const QPointer<AgentWorld> world = m_worlds.value(m_here);
    const GuestLists::Choice choice = choiceHere();
    const QString who = choice.who;
    // First, whatever else is so: with "off" every yes that was given for this world is taken back here. A door that was
    // not read yet holds none, and it is not read before the friends list is here.
    if (m_door)
        m_door->setAudience(who, choice.people);
    const Keeper::Open open = m_here.isEmpty() ? Keeper::Open{} : Keeper::get()->openIn(m_here);
    const bool could =
        service->online() && world && world->playing() && world->can() == AgentWorld::Can::Yes && open.known && who != QLatin1String("off") &&
        service->playingInstance() == m_here;
    // The service takes a world only from somebody it shows as playing, and closes it when they are not. With "Show friends
    // what I play" off the launcher says they are not, so no world is open then.
    const bool should = could && APPLICATION->settings()->get("ShowWhatIPlay").toBool();
    if (who == QLatin1String("off")) {
        // Nobody may come in: whoever is in goes, and what was opened for them closes, also when the last of them left a
        // while ago. A world that is not open has nothing to close.
        closeWorld(m_here);
        dropKnocks([](const Knock&) { return true; });
        m_invited.clear();
        m_fell.reset();
    }
    if (who == QLatin1String("list")) {
        // Whoever is not on it is not in this world, however they came in, and doesn't wait at its door.
        for (const Guest& one : QList<Guest>(m_guests)) {
            if (!door().straightIn(one.id))
                dropGuest(one.pass, true);
        }
        for (const Knock& one : QList<Knock>(m_knocks))
            answerKnock(one.id, door().straightIn(one.who));
    }
    if (!should) {
        m_retry.stop();
        m_retryPause = 0;
    }
    const QString say = should ? door().told(service->people()) : who;
    const QStringList allow = should && say == QLatin1String("list") ? door().toldList(service->people()) : QStringList();
    // What it is called is only for those who come in without asking, and how many are in it is a number and no names.
    const bool rooms = service->tellsRooms();
    const QString title = rooms && (say == QLatin1String("friends") || say == QLatin1String("list")) ? titleOf(open) : QString();
    const int inside = rooms ? m_inside : 0;
    const QString told = m_here + QLatin1Char('|') + say + QLatin1Char('|') + open.world + QLatin1Char('|') + allow.join(QLatin1Char(',')) + QLatin1Char('|')
                         + QString::number(inside) + QLatin1Char('|') + title;
    const bool tell = should && !(m_shown && m_told == told);
    const bool closing = !should && m_shown;
    const bool changed = std::exchange(m_shown, should) != should;
    if (tell) {
        const QString game = m_here;
        m_told = told;
        QJsonObject opening = message("world.open", { { QStringLiteral("audience"), say } });
        if (say == QLatin1String("list"))
            opening.insert(QStringLiteral("allow"), QJsonArray::fromStringList(allow));
        if (rooms)
            opening.insert(QStringLiteral("waits"), true);
        if (!title.isEmpty())
            opening.insert(QStringLiteral("title"), title);
        if (inside > 0)
            opening.insert(QStringLiteral("inside"), inside);
        if (!open.world.isEmpty())
            opening.insert(QStringLiteral("keep"), open.world);
        service->ask(this, opening, [this, game, told](const Reply& reply) {
            // an answer about what is no longer so is not news
            if (game != m_here || told != m_told)
                return;
            if (reply.ok) {
                m_retryPause = 0;
                return;
            }
            m_told.clear();
            if (std::exchange(m_shown, false))
                emit hostingChanged();
            // Too many questions at once, no answer in time, or a service that has not heard yet that this game
            // is being played: asked again after a pause that grows each time.
            const bool later =
                reply.error == QLatin1String("slow_down") || reply.error == QLatin1String("timeout") || reply.error == QLatin1String("not_playing");
            if (later) {
                m_retryPause = m_retryPause == 0 ? 2000 : std::min(m_retryPause * 2, 60 * 1000);
                m_retry.start(std::max(m_retryPause, reply.retryAfter * 1000));
            }
            // The same account has a world open on another PC: friends go to that one. This one is offered again a
            // little later, so it opens by itself once the other is closed. Said once for a game.
            if (reply.error == QLatin1String("hosted_elsewhere")) {
                m_retry.start(2 * 60 * 1000);
                const QString key = QStringLiteral("elsewhere:") + game;
                if (!m_toldSharing.contains(key)) {
                    m_toldSharing.append(key);
                    emit trouble(tr("Your world is open on your other PC"),
                                 tr("Friends can join the world you have open there. Close it to let them join this one."));
                }
                return;
            }
            qCDebug(worldsLog) << "open:" << reply.error;
        });
    } else if (closing) {
        m_told.clear();
        service->ask(this, message("world.close"));
    }
    if (changed)
        emit hostingChanged();
    // The person hears why nobody can come, once for a game.
    if (could && !should && !m_toldSharing.contains(m_here)) {
        m_toldSharing.append(m_here);
        emit trouble(tr("Friends cannot join this world"),
                     tr("\"What I am playing\" is off, so friends can't see that you're playing. Switch it on under Settings, Sharing and privacy, to let them join."));
    }
}

Worlds::Guest* Worlds::guest(const QString& pass)
{
    const auto at = std::find_if(m_guests.begin(), m_guests.end(), [&](const Guest& one) { return one.pass == pass; });
    return at == m_guests.end() ? nullptr : &*at;
}

GuestLists& Worlds::lists()
{
    if (!m_lists)
        m_lists = GuestLists::read(Service::get()->box().note(Service::get()->id(), kGuestsNote));
    return *m_lists;
}

void Worlds::keepLists()
{
    if (const auto kept = lists().json())
        Service::get()->box().setNote(Service::get()->id(), kGuestsNote, *kept);
}

void Worlds::countIn(const Guest& guest)
{
    if (guest.since.isValid())
        m_wereIn[guest.id] += guest.since.elapsed();
}

WorldNights& Worlds::nights()
{
    if (!m_nights)
        m_nights = WorldNights::read(Service::get()->box().note(Service::get()->id(), kNightsNote));
    return *m_nights;
}

void Worlds::keepNights()
{
    if (const auto kept = nights().json())
        Service::get()->box().setNote(Service::get()->id(), kNightsNote, *kept);
}

std::optional<WorldNights::Offer> Worlds::keepGoing()
{
    // Never beside a game.
    if (Service::get()->id().isEmpty() || !Service::get()->playingInstance().isEmpty() || !m_entered.isEmpty())
        return std::nullopt;
    auto offer = nights().offer(WorldNights::evening(QDateTime::currentDateTime()));
    if (!offer)
        return std::nullopt;
    offer->people.removeIf([](const QString& id) { return !Service::get()->people().find(id); });
    return offer->people.isEmpty() ? std::nullopt : offer;
}

void Worlds::keepGoingDone()
{
    if (const auto offer = nights().offer(WorldNights::evening(QDateTime::currentDateTime()))) {
        nights().done(offer->world);
        keepNights();
        emit hostingChanged();
    }
}

WorldKey Worlds::keyHere() const
{
    WorldKey key;
    if (m_here.isEmpty())
        return key;
    const Keeper::Open open = Keeper::get()->openIn(m_here);
    key.instance = m_here;
    key.shared = open.world;
    if (open.world.isEmpty() && open.known) {
        key.folder = open.folder;
        key.born = open.born;
    }
    return key;
}

GuestLists::Choice Worlds::choiceHere()
{
    const WorldKey key = keyHere();
    if (m_blind) {
        // Known now: it is that world's choice from here on.
        if (key.known()) {
            lists().choose(key, *m_blind, QDateTime::currentMSecsSinceEpoch());
            m_blind.reset();
            keepLists();
        } else {
            return { m_blind->who == QLatin1String("off") ? QStringLiteral("off") : QStringLiteral("ask"), {} };
        }
    }
    return GuestLists::inForce(audience(), key, lists().of(key));
}

Worlds::Here Worlds::here()
{
    Here out;
    const QPointer<AgentWorld> world = m_worlds.value(m_here);
    out.playing = world && world->playing() && Service::get()->online();
    out.instance = m_here;
    out.key = keyHere();
    out.choice = choiceHere();
    out.own = m_blind.has_value() || lists().of(out.key).has_value();
    if (out.playing && world->can() == AgentWorld::Can::No)
        out.cannot = world->cannot();
    if (out.playing)
        out.title = titleOf(Keeper::get()->openIn(m_here));
    return out;
}

void Worlds::chooseHere(const QString& who, const QSet<QString>& people)
{
    if (m_here.isEmpty() || Service::get()->id().isEmpty())
        return;
    m_blind = GuestLists::Choice{ who, who == QLatin1String("list") ? people : QSet<QString>() };
    // Written down for this world as soon as it is known which it is, which it mostly is already.
    show();
    emit hostingChanged();
}

// Whoever asks the door asks it as the settings are now.
WorldDoor& Worlds::door()
{
    const GuestLists::Choice choice = choiceHere();
    if (m_door) {
        if (m_door->follow(Service::get()->people()))
            keepDoor();
        m_door->setOnly(onlyHere());
        m_door->setAudience(choice.who, choice.people);
        return *m_door;
    }
    Service* service = Service::get();
    const QJsonValue kept = service->box().note(service->id(), kDoorNote);
    // Nothing to go by yet: the list comes with the line. Until then nobody is known, and nothing is written down.
    if (!kept.isObject() && !service->online()) {
        static WorldDoor nobody;
        nobody = {};
        nobody.setOnly(onlyHere());
        nobody.setAudience(choice.who, choice.people);
        return nobody;
    }
    m_door = WorldDoor::read(kept, service->people());
    if (m_door->follow(service->people()) || !kept.isObject())
        keepDoor();
    m_door->setOnly(onlyHere());
    m_door->setAudience(choice.who, choice.people);
    return *m_door;
}

std::optional<QSet<QString>> Worlds::onlyHere() const
{
    if (m_here.isEmpty())
        return std::nullopt;
    const Keeper::Open open = Keeper::get()->openIn(m_here);
    if (open.known && open.world.isEmpty())
        return std::nullopt;
    // With the world told apart its people count, also while the service hasn't said yet that it is still this PC's: a line
    // that was gone for a moment throws nobody out. Until it has, nobody new comes in, see show().
    QSet<QString> out;
    if (const auto shared = open.world.isEmpty() ? std::nullopt : Keeper::get()->world(open.world)) {
        const auto add = [&](const QString& id) {
            if (Keeper::get()->lets(open.world, id))
                out.insert(id);
        };
        add(shared->world.ownerId);
        for (const SharedWorld::Member& one : shared->world.people)
            add(one.id);
    }
    return out;
}

void Worlds::keepChanged()
{
    const WorldDoor& asked = door();
    for (const Guest& one : QList<Guest>(m_guests)) {
        if (!asked.allows(one.id))
            dropGuest(one.pass, true);
    }
    dropKnocks([&](const Knock& one) { return !asked.allows(one.who); });
    m_invited.removeIf([&](const Invited& one) { return !asked.allows(one.who); });
    // Another world than the one that went down: nobody is asked back into it.
    if (const WorldKey key = keyHere(); m_fell && !m_here.isEmpty() && key.known() && !(key == m_fell->key))
        m_fell.reset();
    show();
    // which world it is shows on its card
    emit hostingChanged();
}

void Worlds::keepDoor()
{
    if (m_door)
        Service::get()->box().setNote(Service::get()->id(), kDoorNote, m_door->json());
}

void Worlds::met(const QString& id)
{
    door().meet(id);
    keepDoor();
    show();
}

void Worlds::metByName(const QString& name)
{
    door().asked(name);
    keepDoor();
}

bool Worlds::parted(const QString& id)
{
    const bool known = door().knows(id);
    door().forget(id);
    keepDoor();
    if (lists().keepOnly([&id](const QString& one) { return one != id; }))
        keepLists();
    for (const Guest& one : QList<Guest>(m_guests)) {
        if (one.id == id)
            dropGuest(one.pass, true);
    }
    // It ends the other way round as well, and before the service hears of it: that can wait for an Undo.
    if (onTheWayTo(id))
        leave();
    show();
    return known;
}

void Worlds::letIn(const QString& pass, const QString& who)
{
    const QPointer<AgentWorld> world = m_worlds.value(m_here);
    // The Minecraft name the friends list here has for them, not the one in the message: it decides
    // whose game gets to the world, and that is not for the service to say. Without one nobody would.
    const Person* person = Service::get()->people().find(who);
    const QString minecraftName = person ? person->name : QString();
    const bool known = !minecraftName.isEmpty();
    const bool may = m_shown && world && world->playing() && known && door().straightIn(who);
    if (!may) {
        qCWarning(worldsLog) << "turned away somebody the service let through";
        Service::get()->ask(this, message("pass.end", { { QStringLiteral("pass"), pass } }));
        // They were let through by what the service was told before they came onto the list or were sent away. Told
        // again, it has them ask, and the question shows here.
        show();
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
    // no longer somebody who was only asked
    m_invited.removeIf([&](const Invited& one) { return one.who == who; });
    emit hostingChanged();

    makeLink(PeerLink::Side::Host, pass, [this, pass, minecraftName](PeerLink* link) {
        Guest* one = guest(pass);
        if (!one) {
            link->deleteLater();
            return;
        }
        one->link = link;
        std::shared_ptr<HostTalk::Stay>& stay = m_stays[one->id];
        if (!stay)
            stay = std::make_shared<HostTalk::Stay>();
        // On this thread, beside the link and not inside it.
        one->talk = new HostTalk(
            link,
            [this, pass, target = QPointer<PeerLink>(link)] {
                const Guest* asking = guest(pass);
                const QPointer<AgentWorld> played = m_worlds.value(m_here);
                return asking && target && asking->link.data() == target.data() && played && played->playing();
            },
            this, stay);
        connect(one->talk, &HostTalk::gettingChanged, this, [this, pass](int percent) {
            if (Guest* here = guest(pass)) {
                here->getting = percent;
                here->looking = here->talk && here->talk->looking();
                emit hostingChanged();
            }
        });
        connect(one->talk, &HostTalk::nonsense, this, [this, pass] { dropGuest(pass, true); });
        connect(one->talk, &HostTalk::tookTooLong, this, [this, pass] {
            // The way in was held open long enough. Next time they ask, whatever was said before.
            if (const Guest* late = guest(pass))
                sendAway(QString(late->id));
        });
        connect(link, &PeerLink::lineIs, this, [this, pass](const Line& line) {
            if (Guest* here = guest(pass)) {
                here->line = line;
                emit hostingChanged();
            }
        });
        connect(link, &PeerLink::carrying, this, [this, pass](int connections) {
            if (Guest* here = guest(pass); here && connections == 0 && here->playing) {
                countIn(*here);
                here->playing = false;
                emit hostingChanged();
            }
        });
        tellMods();
        connect(link, &PeerLink::connected, this, [this, pass] {
            if (Guest* here = guest(pass)) {
                here->here = true;
                emit guestCame(here->name);
                emit hostingChanged();
            }
        });
        connect(link, &PeerLink::ended, this, [this, pass](const QString& reason) { dropGuest(pass, true, reason == QLatin1String("lost")); });
        // The world lets in a connection only when it was told of it, by the port it comes from, and only for a
        // guest who is still let in, into the world friends are in now.
        connect(link, &PeerLink::wantsDoor, this, [this, pass, target = QPointer<PeerLink>(link)](quint16 from, bool login) {
            const auto answer = [target, from](bool yes) {
                if (PeerLink* to = target.data())
                    QMetaObject::invokeMethod(to, [to, from, yes] { yes ? to->doorOpen(from) : to->doorShut(from); }, Qt::QueuedConnection);
            };
            const Guest* one = guest(pass);
            const QPointer<AgentWorld> world = m_worlds.value(m_here);
            if (!one || one->link.data() != target.data() || !world || !world->playing()) {
                answer(false);
                return;
            }
            // Only a game that logged in as the friend gets as far as this door.
            world->allow(from, this, [this, pass, login, answer](bool yes) {
                answer(yes);
                Guest* in = guest(pass);
                // A look at the server list is nobody in the world, and does not end the wait for them.
                if (!yes || !login || !in || in->playing)
                    return;
                in->playing = in->been = true;
                in->since.start();
                if (in->talk)
                    in->talk->arrived();
                tellVoicePorts();
                emit hostingChanged();
            });
        });
        connect(link, &PeerLink::turnedAway, this, [this, pass] {
            const Guest* whose = guest(pass);
            if (!whose || m_warned.contains(whose->id))
                return;
            m_warned.append(whose->id);
            emit trouble(tr("Someone else tried to join as %1").arg(whose->name),
                         tr("Someone who isn't %1 tried to join your world as %1 and was blocked. %1 can still join with a game that is signed in as %1.")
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

bool Worlds::tellsMods()
{
    return APPLICATION->settings()->get("TellFriendsMods").toBool();
}

void Worlds::tellMods()
{
    const auto give = [this] {
        const std::optional<WorldMods> world = tellsMods() ? m_mods : std::nullopt;
        for (const Guest& one : std::as_const(m_guests)) {
            if (one.talk)
                one.talk->setWorld(world, m_sharedPack);
        }
    };
    if (m_mods || !tellsMods()) {
        give();
        return;
    }
    if (m_readingMods)
        return;
    auto* minecraft = dynamic_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(m_here));
    if (!minecraft) {
        give();
        return;
    }
    WorldModList::Of of;
    of.modsFolder = minecraft->modsRoot();
    of.loader = RuntimeLaunch::loaderOf(minecraft, &of.loaderVersion, &of.minecraft);
    const auto attachment = ModrinthShared::Attachment::load(minecraft->instanceRoot());
    m_sharedPack = attachment ? attachment->id : QString();
    m_readingMods = true;
    auto* reading = new QFutureWatcher<WorldMods>(this);
    connect(reading, &QFutureWatcher<WorldMods>::finished, this, [this, reading, give, turn = m_worldTurn] {
        reading->deleteLater();
        if (turn != m_worldTurn)
            return;
        m_readingMods = false;
        m_mods = reading->result();
        give();
    });
    // Which version of a published pack it is, and the sum of its scripts: with the same mods a recipe can still differ.
    const Game game = gameOf(minecraft);
    const QString version = game.pack.isEmpty() ? QString() : minecraft->getManagedPackVersionName();
    reading->setFuture(QtConcurrent::run([of, pack = game.pack, version, folder = minecraft->gameRoot()] {
        WorldMods world = WorldModList::read(of);
        world.pack = pack;
        world.packVersion = version;
        const QString rules = rulesOf(folder);
        world.rules = rules.isEmpty() ? QString(kNoRules) : rules;
        return world;
    }));
}

// A voice chat mod opens its port with the world and can move to another one when friends come in, so it is looked
// for again for as long as somebody is here.
void Worlds::tellVoicePorts()
{
    const bool anybody = std::any_of(m_guests.begin(), m_guests.end(), [](const Guest& one) { return one.playing && one.link; });
    auto* minecraft = anybody ? dynamic_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(m_here)) : nullptr;
    LaunchTask* task = minecraft ? minecraft->getLaunchTask() : nullptr;
    if (!task || !hasVoiceMod(minecraft->modsRoot())) {
        m_voice.stop();
        m_voiceSeen.clear();
        return;
    }
    if (!m_voice.isActive())
        m_voice.start();
    const QPointer<AgentWorld> world = m_worlds.value(m_here);
    // Other mods open one for a moment, to ask for an address. What is there twice in a row is there to stay.
    const QList<quint16> open = udpPortsOf(task->pid());
    QList<quint16> stays;
    std::copy_if(open.begin(), open.end(), std::back_inserter(stays), [this](quint16 port) { return m_voiceSeen.contains(port); });
    m_voiceSeen = open;
    const QList<quint16> ports = voicePorts(stays, world ? world->portInGame() : quint16(0));
    if (const auto box = minecraft->boxSession())
        box->way()->openVoice(ports);
    for (const Guest& one : std::as_const(m_guests)) {
        if (one.playing && one.link)
            QMetaObject::invokeMethod(one.link, [link = one.link.data(), ports] { link->voiceAt(ports); }, Qt::QueuedConnection);
    }
}

void Worlds::dropGuest(const QString& pass, bool tellThem, bool lost)
{
    const auto at = std::find_if(m_guests.begin(), m_guests.end(), [&](const Guest& one) { return one.pass == pass; });
    if (at == m_guests.end())
        return;
    const Guest gone = *at;
    m_guests.erase(at);
    if (gone.playing)
        countIn(gone);
    // It may be the one that says so.
    if (gone.talk) {
        gone.talk->over();
        gone.talk->disconnect(this);
        gone.talk->deleteLater();
    }
    if (gone.link) {
        gone.link->disconnect(this);
        QMetaObject::invokeMethod(gone.link, &PeerLink::hangUp, Qt::QueuedConnection);
        gone.link->deleteLater();
    }
    if (tellThem) {
        QJsonObject goodbye = message("pass.end", { { QStringLiteral("pass"), pass } });
        if (lost)
            goodbye.insert(QStringLiteral("lost"), true);
        Service::get()->ask(this, goodbye);
    }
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
    emit knockOver(knock.id);
    // They may have been taken off the list of a shared world while they waited.
    yes = yes && door().allows(knock.who);
    if (yes) {
        door().welcome(knock.who);
        // "Friends come in without asking": a yes makes them one of those. With "ask me" it is for this world.
        if (choiceHere().who == QLatin1String("friends")) {
            door().meet(knock.who);
            keepDoor();
        }
    }
    emit hostingChanged();
    Service::get()->ask(this, message("knock.answer", { { QStringLiteral("id"), knock.id }, { QStringLiteral("yes"), yes } }),
                        [this, knock, yes](const Reply& reply) {
                            if (!reply.ok && yes)
                                emit trouble(tr("%1 is no longer waiting").arg(knock.name), tr("They can ask again."));
                        });
    show();
}

// Somebody who is not a friend any more does not stay, however the list came to change.
void Worlds::friendsChanged()
{
    const People& people = Service::get()->people();
    for (const Guest& one : QList<Guest>(m_guests)) {
        if (!people.find(one.id))
            dropGuest(one.pass, true);
    }
    if (door().recognise(people))
        keepDoor();
    if (people.loaded() && lists().keepOnly([&people](const QString& id) { return people.find(id) != nullptr; }))
        keepLists();
    // Whoever is not a friend any more has no visitor here either.
    if (people.loaded() && !m_visit.host.isEmpty() && onTheWayTo(m_visit.host) && !people.find(m_visit.host))
        visitFailed(tr("%1 isn't on your friends list any more, so the connection to their world was closed.").arg(m_visit.name));
    if (people.loaded() && m_visit.step == Visit::Step::Over && !people.find(m_visit.host))
        visitEnded();
    const bool fewer = m_invited.removeIf([&](const Invited& one) { return people.find(one.who) == nullptr; }) > 0;
    const qsizetype asked = m_knocks.size();
    dropKnocks([&](const Knock& knock) { return people.find(knock.who) == nullptr; });
    if (m_knocks.size() != asked || fewer)
        emit hostingChanged();
    // somebody new on the list may have to ask, and whoever had to may be gone
    show();
}

void Worlds::sendAway(const QString& friendId)
{
    // Until this world is left, or they are asked in again. They may ask.
    door().sendAway(friendId);
    takeInviteBack(friendId);
    m_stays.remove(friendId);
    for (const Guest& one : QList<Guest>(m_guests)) {
        if (one.id == friendId)
            dropGuest(one.pass, true);
    }
    show();
}

void Worlds::invite(const QString& friendId, const std::function<void()>& sent)
{
    if (!m_shown)
        return;
    if (!door().allows(friendId)) {
        emit trouble(tr("They can't join this world"), tr("This world is only shared with certain friends. Its owner can add them."));
        return;
    }
    // Asking them in is the yes they would otherwise have to wait for.
    door().welcome(friendId);
    door().meet(friendId);
    keepDoor();
    const Person* person = Service::get()->people().find(friendId);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_invited.removeIf([&](const Invited& one) { return one.who == friendId; });
    m_invited.append({ {}, friendId, person ? person->name : QString(), now, Invited::Is::Sent });
    emit hostingChanged();
    Service::get()->ask(this, message("invite.send", { { QStringLiteral("to"), friendId }, { QStringLiteral("kind"), QStringLiteral("world") } }),
                        [this, friendId, now, sent](const Reply& reply) {
                            const auto at = std::find_if(m_invited.begin(), m_invited.end(), [&](const Invited& one) { return one.who == friendId && one.at == now; });
                            if (!reply.ok) {
                                if (at != m_invited.end())
                                    m_invited.erase(at);
                                emit hostingChanged();
                                emit trouble(tr("The invite was not sent"), reply.message);
                                return;
                            }
                            if (sent)
                                sent();
                            const QString id = reply.body.value(QStringLiteral("id")).toString();
                            if (at == m_invited.end() || id.isEmpty())
                                return;
                            at->id = id;
                            QTimer::singleShot(kInviteLife, this, [this, id] {
                                const auto still = std::find_if(m_invited.cbegin(), m_invited.cend(), [&](const Invited& one) { return one.id == id; });
                                if (still != m_invited.cend() && still->is == Invited::Is::Sent)
                                    inviteIs(id, Invited::Is::Silent);
                            });
                        });
    show();
}

void Worlds::inviteIs(const QString& inviteId, Invited::Is is)
{
    const auto at = std::find_if(m_invited.begin(), m_invited.end(), [&](const Invited& one) { return !inviteId.isEmpty() && one.id == inviteId; });
    if (at == m_invited.end())
        return;
    at->is = is;
    emit hostingChanged();
}

void Worlds::takeInviteBack(const QString& friendId)
{
    const auto at = std::find_if(m_invited.begin(), m_invited.end(), [&](const Invited& one) { return one.who == friendId; });
    if (at == m_invited.end())
        return;
    const bool open = at->is == Invited::Is::Sent;
    m_invited.erase(at);
    door().unwelcome(friendId);
    if (open)
        Service::get()->ask(this, message("invite.cancel", { { QStringLiteral("to"), friendId } }));
    show();
    emit hostingChanged();
}

// ---------------------------------------------------------------------------
// What the line says

void Worlds::dropKnocks(const std::function<bool(const Knock&)>& over)
{
    QStringList gone;
    m_knocks.removeIf([&](const Knock& one) {
        if (!over(one))
            return false;
        gone.append(one.id);
        return true;
    });
    for (const QString& id : std::as_const(gone))
        emit knockOver(id);
}

void Worlds::knockGone(const QString& id)
{
    const qsizetype before = m_knocks.size();
    dropKnocks([&](const Knock& one) { return one.id == id; });
    if (m_knocks.size() != before)
        emit hostingChanged();
}

void Worlds::heard(const QJsonObject& said)
{
    const QString kind = said.value(QStringLiteral("t")).toString();
    const auto text = [&](const char* key) { return said.value(QLatin1String(key)).toString(); };

    if (kind == QLatin1String("knock")) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        dropKnocks([&](const Knock& one) { return one.who == text("who") || now >= one.expires; });
        const QString allowed = choiceHere().who;
        if (allowed == QLatin1String("off") || !m_shown)
            return;
        // Asked by the name this PC knows them by: what the message says is the service's word, and only a
        // friend on this PC's own list can knock at all.
        const Person* person = Service::get()->people().find(text("who"));
        if (!person || person->name.isEmpty()) {
            qCWarning(worldsLog) << "a knock from somebody who is not on the friends list here was ignored";
            return;
        }
        const QString id = text("id");
        if (!door().allows(text("who"))) {
            Service::get()->ask(this, message("knock.answer", { { QStringLiteral("id"), id }, { QStringLiteral("yes"), false } }));
            return;
        }
        // The service has everybody ask because one friend has to. The others are not kept waiting for an answer. Nor is
        // somebody the person here has said yes to for this world already, whose game closed or who went to get mods.
        if (door().straightIn(text("who"))) {
            Service::get()->ask(this, message("knock.answer", { { QStringLiteral("id"), id }, { QStringLiteral("yes"), true } }));
            return;
        }
        // Somebody who asked just before this world got its list, and isn't on it. They hear no more than a no.
        if (allowed == QLatin1String("list")) {
            Service::get()->ask(this, message("knock.answer", { { QStringLiteral("id"), id }, { QStringLiteral("yes"), false } }));
            return;
        }
        const qint64 wait = static_cast<qint64>(said.value(QStringLiteral("wait")).toDouble());
        const qint64 life = wait > 0 ? std::min(wait, kKnockWait) : kKnockLife;
        m_knocks.append({ id, text("who"), person->name, now, now + life, allowed == QLatin1String("friends") && !door().knows(text("who")) });
        emit hostingChanged();
        emit knocked(id, person->name);
        QTimer::singleShot(static_cast<int>(life), this, [this, id] { knockGone(id); });
    } else if (kind == QLatin1String("knock.gone")) {
        knockGone(text("id"));
    } else if (kind == QLatin1String("joining")) {
        letIn(text("pass"), text("who"));
    } else if (kind == QLatin1String("invite.accepted")) {
        inviteIs(text("id"), Invited::Is::Coming);
    } else if (kind == QLatin1String("invite.declined")) {
        inviteIs(text("id"), Invited::Is::Declined);
    } else if (kind == QLatin1String("join.yes")) {
        if (m_visit.step == Visit::Step::Waiting && text("host") == m_visit.host)
            enter(text("pass"));
        else if (text("pass") != m_visit.pass)
            giveBack(text("pass"));
    } else if (kind == QLatin1String("join.no")) {
        if (m_visit.step == Visit::Step::Waiting && text("host") == m_visit.host) {
            // The question is off the service's books either way, and there is nothing left to take back.
            m_visit.waitsUntil = text("why") == QLatin1String("line") ? m_visit.waitsUntil : 0;
            if (text("why") == QLatin1String("line"))
                m_askAgain = true;
            else if (text("why") == QLatin1String("closed"))
                visitFailed(tr("%1's world isn't open any more.").arg(m_visit.name));
            else
                visitFailed(tr("%1 declined your request to join.").arg(m_visit.name));
        }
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
        } else if (pass == m_visit.pass && !pass.isEmpty() && m_visit.step == Visit::Step::Over) {
            // The word on a line that ended a moment ago. Without a cause it was hung up, and nothing goes back in by itself.
            m_visit.pass.clear();
            const bool crashed = said.value(QStringLiteral("crashed")).toBool();
            if (crashed) {
                m_visit.why = Visit::Why::Crashed;
                m_visit.backUntil = backUntil();
            } else if (!blink && !said.value(QStringLiteral("lost")).toBool()) {
                m_back.stop();
                m_settled = true;
                m_visit.why = Visit::Why::Closed;
                m_visit.backUntil = 0;
            }
            emit visitChanged();
        } else if (pass == m_visit.pass && !pass.isEmpty()) {
            // The world may be closed, or it is open and this visit was ended: the words are true for both.
            if (m_visit.step == Visit::Step::Connecting || (!blink && (m_visit.step == Visit::Step::Starting || m_visit.step == Visit::Step::Matching)))
                visitFailed(tr("The connection to %1's world was closed before you got in. You can ask to join again.").arg(m_visit.name));
            else if (!blink)
                visitOver(said.value(QStringLiteral("crashed")).toBool() ? Visit::Why::Crashed : said.value(QStringLiteral("lost")).toBool() ? Visit::Why::Lost : Visit::Why::Closed, true);
        }
    } else if (kind == QLatin1String("friend.gone")) {
        // Wherever that was done. On the list again, they ask like anybody new.
        door().forget(text("id"));
        keepDoor();
        if (lists().keepOnly([gone = text("id")](const QString& one) { return one != gone; }))
            keepLists();
        sendAway(text("id"));
    }
}

void Worlds::makeLink(PeerLink::Side side, const QString& pass, const std::function<void(PeerLink*)>& then)
{
    const auto made = [this, side, pass, then](const QList<MeetingPoint>& points) {
        PeerLink* link = PeerLink::make(side, points);
        connect(link, &PeerLink::say, this, [this, pass](const QString& note) {
            Service::get()->ask(this, message("signal", { { QStringLiteral("pass"), pass }, { QStringLiteral("data"), note } }));
        });
        then(link);
    };
    // The host takes a relay credential for the first friend in a world only; the ones after that meet through the
    // same servers without one, and their own side's relay carries them where a direct way cannot be found. So one
    // friend cannot use up the host's share by coming and going.
    if (side == PeerLink::Side::Host && m_hostPoints) {
        made(*m_hostPoints);
        return;
    }
    const QString here = m_here;
    Service::get()->call(this, "POST", QStringLiteral("/relay"), { { QStringLiteral("pass"), pass } }, [this, side, here, made](const Reply& reply) {
        // Without an answer two launchers on the same network still find each other.
        const QList<MeetingPoint> points = readMeetingPoints(reply.body.value(QStringLiteral("iceServers")).toArray());
        if (side == PeerLink::Side::Host && reply.ok && here == m_here) {
            QList<MeetingPoint> plain;
            for (const MeetingPoint& point : points) {
                if (!point.relay)
                    plain.append(point);
            }
            // without a server that tells this PC its own address a later friend would have no way in at all
            if (!plain.isEmpty())
                m_hostPoints = plain;
        }
        made(points);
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
    if (step == Visit::Step::There || m_visit.step == Visit::Step::There)
        Keeper::get()->visiting(m_visit.host);
    if (step == Visit::Step::There && m_visit.entered == 0)
        m_visit.entered = QDateTime::currentMSecsSinceEpoch();
    m_visit.step = step;
    emit visitChanged();
}

void Worlds::startVisit(const QString& hostId, const QString& instanceId, bool sure)
{
    leave();
    ++m_visitTurn;
    const Person* host = Service::get()->people().find(hostId);
    m_visit.host = hostId;
    m_visit.name = host ? host->name : QString();
    m_visit.game = host ? host->game : Game();
    m_visit.instanceId = instanceId;
    m_visit.sure = sure && !instanceId.isEmpty();
}

void Worlds::join(const QString& hostId, const QString& instanceId, bool sure)
{
    // A second click on the way in, or once in, must not drop the line and start over.
    if (onTheWayTo(hostId))
        return;
    startVisit(hostId, instanceId, sure);
    if (!canJoin()) {
        visitFailed(tr("This version of Portal Launcher can't connect two PCs, so you can't join friends' worlds with it."), QStringLiteral("version"));
        return;
    }
    setStep(Visit::Step::Asking);
    askToJoin(kKnockWait);
}

void Worlds::askToJoin(qint64 wait)
{
    const QString hostId = m_visit.host;
    Service::get()->ask(this, message("join", { { QStringLiteral("host"), hostId }, { QStringLiteral("wait"), wait } }), [this, turn = m_visitTurn](const Reply& reply) {
        const bool again = m_visit.step == Visit::Step::Waiting;
        if ((m_visit.step != Visit::Step::Asking && !again) || turn != m_visitTurn) {
            giveBack(reply.body.value(QStringLiteral("pass")).toString());
            return;
        }
        if (!reply.ok) {
            visitFailed(reply.message, reply.status == 0 ? QStringLiteral("offline") : reply.status >= 500 ? QStringLiteral("server") : QStringLiteral("refused"));
        } else if (reply.body.value(QStringLiteral("answer")).toString() == QLatin1String("yes")) {
            enter(reply.body.value(QStringLiteral("pass")).toString());
        } else {
            // As long as the host's launcher keeps the question, which it does not say when it is an older one.
            const qint64 said = static_cast<qint64>(reply.body.value(QStringLiteral("wait")).toDouble());
            const qint64 life = said > 0 ? std::min(said, kKnockWait) : kKnockLife;
            m_visit.waitsUntil = QDateTime::currentMSecsSinceEpoch() + life;
            m_waiting.start(static_cast<int>(life));
            setStep(Visit::Step::Waiting);
        }
    });
}

// The question went with the host's line, and the world is back: it is asked again for the time that is left.
void Worlds::askAgain()
{
    const Person* host = Service::get()->people().find(m_visit.host);
    const qint64 left = m_visit.waitsUntil - QDateTime::currentMSecsSinceEpoch();
    if (!m_askAgain || m_visit.step != Visit::Step::Waiting || !host || host->join == Person::Join::No || left <= 0)
        return;
    m_askAgain = false;
    askToJoin(left);
}

void Worlds::hostsChanged()
{
    askAgain();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto open = [](const QString& id) {
        const Person* host = Service::get()->people().find(id);
        return host && host->join != Person::Join::No;
    };
    if (m_tell) {
        const bool was = std::exchange(m_tell->open, open(m_tell->host));
        if (now > m_tell->until) {
            m_tell.reset();
        } else if (!was && m_tell->open) {
            const Tell tell = *std::exchange(m_tell, std::nullopt);
            if (!onTheWayTo(tell.host))
                emit opensAgain(tell.host, tell.name);
        }
    }
    // Back in, once: when that does not work either, the person decides. Not before it is clear why the line ended.
    if (m_visit.step != Visit::Step::Over || m_visit.backUntil < now || !m_settled || !open(m_visit.host))
        return;
    const BaseInstance* instance = APPLICATION->instances()->getInstanceById(m_visit.instanceId);
    const QString host = m_visit.host;
    const QString name = m_visit.name;
    m_visit.backUntil = 0;
    if (instance && instance->isRunning()) {
        join(host, instance->id(), true);
        return;
    }
    emit visitChanged();
    emit opensAgain(host, name);
}

void Worlds::tellWhenOpen()
{
    if (m_visit.step != Visit::Step::Over)
        return;
    const Person* host = Service::get()->people().find(m_visit.host);
    // Open already, as it is for somebody who was sent away: then it is the next time that counts.
    m_tell = Tell{ m_visit.host, m_visit.name, host && host->join != Person::Join::No, QDateTime::currentMSecsSinceEpoch() + kTellFor };
    leave();
}

void Worlds::acceptInvite(const Invite& invite, const QString& instanceId, bool sure)
{
    // A second click on the invite must not drop the way in and start over.
    if (onTheWayTo(invite.from))
        return;
    startVisit(invite.from, instanceId, sure);
    if (m_visit.name.isEmpty())
        m_visit.name = invite.name;
    m_visit.game = invite.game;
    if (!canJoin()) {
        visitFailed(tr("This version of Portal Launcher can't connect two PCs, so you can't join friends' worlds with it."), QStringLiteral("version"));
        return;
    }
    setStep(Visit::Step::Asking);
    Service::get()->ask(this, message("invite.accept", { { QStringLiteral("id"), invite.id } }), [this, invite, turn = m_visitTurn](const Reply& reply) {
        Service::get()->inviteAnswered(invite.id, reply);
        if (m_visit.step != Visit::Step::Asking || turn != m_visitTurn) {
            giveBack(reply.body.value(QStringLiteral("pass")).toString());
            return;
        }
        if (!reply.ok)
            visitFailed(reply.message, reply.status == 0 ? QStringLiteral("offline") : reply.status >= 500 ? QStringLiteral("server") : QStringLiteral("refused"));
        else
            enter(reply.body.value(QStringLiteral("pass")).toString());
    });
}

void Worlds::enter(const QString& pass)
{
    m_waiting.stop();
    m_early.clear();
    // a yes without a way in is no way in; nothing would ever connect
    if (pass.isEmpty()) {
        visitFailed(tr("Portal couldn't connect you to %1's world. Try joining again.").arg(m_visit.name), QStringLiteral("server"));
        return;
    }
    m_visit.pass = pass;
    // Joining a friend's world counts for the play statistics.
    PlayLedger::count(QStringLiteral("friends.join"));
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
            m_portHost = m_visit.host;
            m_port = port;
            Sandbox::BoxWay::lendWorld(port);
            m_visit.address = QStringLiteral("127.0.0.1:%1").arg(port);
            match(link);
        });
        connect(link, &PeerLink::lineIs, this, [this, link](const Line& line) {
            if (m_link != link)
                return;
            m_visit.line = line;
            emit visitChanged();
        });
        connect(link, &PeerLink::stuck, this, [this, link](Stuck why) {
            if (m_link == link)
                m_stuck = why;
        });
        connect(link, &PeerLink::carrying, this, [this, link](int connections) {
            if (m_link != link)
                return;
            if (connections > 0 && m_visit.step == Visit::Step::Starting) {
                m_starting.stop();
                setStep(Visit::Step::There);
            } else if (m_visit.step == Visit::Step::There && m_visit.left != (connections == 0)) {
                m_visit.left = connections == 0;
                emit visitChanged();
            }
        });
        connect(link, &PeerLink::ended, this, [this, link](const QString& reason) {
            if (m_link != link)
                return;
            if (reason == QLatin1String("unreachable"))
                visitFailed(stuckWords(m_stuck, m_visit.name), QStringLiteral("offline"));
            else if (m_visit.step == Visit::Step::There)
                visitOver(reason == QLatin1String("lost") ? Visit::Why::Lost : Visit::Why::Closed, false);
            else if (reason == QLatin1String("lost"))
                visitFailed(tr("The connection to %1 was lost.").arg(m_visit.name), m_visit.step == Visit::Step::There ? QString() : QStringLiteral("offline"));  // once in the world, joining worked
            else
                visitEnded();
        });
        const QStringList early = std::exchange(m_early, {});
        const quint16 known = m_portHost == m_visit.host ? m_port : quint16(0);
        QMetaObject::invokeMethod(
            link,
            [link, early, known] {
                link->prefer(known);
                link->start();
                for (const QString& note : early)
                    link->hear(note);
            },
            Qt::QueuedConnection);
    });
}

// The way is open. Before the game starts, what the world runs is asked for and compared with what is here.
void Worlds::match(PeerLink* link)
{
    const BaseInstance* instance = APPLICATION->instances()->getInstanceById(m_visit.instanceId);
    // A game that is up already has the mods it has. One that was only guessed at is still compared: it may be the wrong one.
    if (instance && instance->isRunning() && m_visit.sure) {
        begin();
        return;
    }
    setStep(Visit::Step::Matching);
    m_starting.start(kReadyTime);
    m_talk = new GuestTalk(link, this);
    connect(m_talk, &GuestTalk::heard, this, [this, link](const std::optional<WorldMods>& world) {
        if (m_link != link || m_visit.step != Visit::Step::Matching)
            return;
        if (world)
            emit compareMods(*world);
        else if (m_visit.sure)
            begin();
        else
            emit chooseInstance();
    });
}

void Worlds::goWith(const QString& hostId, const QString& instanceId)
{
    if (m_visit.step != Visit::Step::Matching || m_visit.host != hostId)
        return;
    m_visit.instanceId = instanceId;
    m_visit.sure = true;
    getting(100);
    begin();
}

void Worlds::getting(int percent)
{
    if (m_talk && m_visit.step == Visit::Step::Matching)
        m_talk->getting(percent);
}

void Worlds::begin()
{
    const BaseInstance* instance = APPLICATION->instances()->getInstanceById(m_visit.instanceId);
    if (!instance) {
        visitFailed(tr("The instance that was chosen is not in your library any more."));
        return;
    }
    m_visit.byHand = instance->isRunning();
    m_visit.listed = listVisit(instance);
    // "There" only once the game talks through the link, also when the person pastes the address in themselves.
    m_starting.start(m_visit.byHand ? kByHandTime : kReadyTime);
    setStep(Visit::Step::Starting);
    if (!m_visit.byHand)
        emit startGame(m_visit.instanceId, m_visit.address);
}

bool Worlds::listVisit(const BaseInstance* instance)
{
    const auto* minecraft = dynamic_cast<const MinecraftInstance*>(instance);
    if (!minecraft || m_visit.address.isEmpty())
        return false;
    const QString list = minecraft->gameRoot() + QStringLiteral("/servers.dat");
    VisitServers::get().takeAll(list);
    m_listedIn = list;
    //: The name of an entry in Minecraft's own server list. %1 is a friend.
    return VisitServers::get().put(list, tr("%1's world").arg(m_visit.name), m_visit.address);
}

void Worlds::leave()
{
    if (m_visit.step != Visit::Step::None)
        visitEnded();
}

void Worlds::startFailed(const QString& instanceId, const QString& why, bool cancelled)
{
    if (m_visit.step != Visit::Step::Starting || m_visit.instanceId != instanceId)
        return;
    visitFailed(why.isEmpty() ? tr("Minecraft could not be started.") : why, cancelled ? QString() : QStringLiteral("other"));
}

// Only a game that is still up goes back in by itself: none is started unasked.
qint64 Worlds::backUntil() const
{
    const BaseInstance* instance = APPLICATION->instances()->getInstanceById(m_visit.instanceId);
    return instance && instance->isRunning() ? QDateTime::currentMSecsSinceEpoch() + kComeBack : 0;
}

// They were in, and it ended from the other side. The card stays and says so, and a line that broke is not the end yet.
// `settled`: the host's word on it is here already.
void Worlds::visitOver(Visit::Why why, bool settled)
{
    Visit over = m_visit;
    if (over.step != Visit::Step::There)
        return visitEnded();
    over.step = Visit::Step::Over;
    over.why = why;
    over.spent = over.entered > 0 ? QDateTime::currentMSecsSinceEpoch() - over.entered : 0;
    over.backUntil = why == Visit::Why::Closed ? 0 : backUntil();
    // Not taken back yet: the host may still say what it was.
    m_visit.pass.clear();
    visitEnded();
    over.address.clear();
    over.listed = false;
    over.left = false;
    over.line = {};
    if (settled)
        over.pass.clear();
    m_visit = over;
    // Not at once in any case: what friends are told about the host's world comes right after this.
    m_settled = false;
    m_back.start(kSettle);
    emit visitChanged();
}

void Worlds::visitFailed(const QString& problem, const QString& why)
{
    if (!why.isEmpty())
        PlayLedger::failed(QStringLiteral("join"), why);
    Visit failed = m_visit;
    visitEnded();
    failed.pass.clear();
    failed.address.clear();
    failed.listed = false;
    failed.waitsUntil = 0;
    failed.problem = problem;
    m_visit = failed;
    setStep(Visit::Step::Failed);
}

void Worlds::giveBack(const QString& pass)
{
    if (!pass.isEmpty())
        Service::get()->ask(this, message("pass.end", { { QStringLiteral("pass"), pass } }));
}

void Worlds::visitEnded()
{
    m_waiting.stop();
    m_starting.stop();
    m_back.stop();
    m_early.clear();
    m_stuck = Stuck::No;
    // Whoever does not wait any more is not at the host's door any more either.
    if (m_visit.step == Visit::Step::Waiting && m_visit.waitsUntil > 0 && Service::get()->tellsRooms())
        Service::get()->ask(this, message("join.withdraw", { { QStringLiteral("host"), m_visit.host } }));
    m_askAgain = false;
    // The port is closed with the line, so the entry in the game's list leads nowhere from here on.
    if (!m_listedIn.isEmpty())
        VisitServers::get().take(std::exchange(m_listedIn, {}));
    if (m_talk) {
        m_talk->disconnect(this);
        m_talk->deleteLater();
        m_talk = nullptr;
    }
    if (m_link) {
        m_link->disconnect(this);
        QMetaObject::invokeMethod(m_link, &PeerLink::hangUp, Qt::QueuedConnection);
        m_link->deleteLater();
        m_link = nullptr;
    }
    giveBack(m_visit.pass);
    // The question goes from the host's screen. A service that does not know this message leaves it there until it runs out.
    if (m_visit.step == Visit::Step::Asking || m_visit.step == Visit::Step::Waiting)
        Service::get()->ask(this, message("knock.cancel", { { QStringLiteral("host"), m_visit.host } }));
    if (m_visit.step == Visit::Step::There)
        Keeper::get()->visiting(m_visit.host);
    m_visit = {};
    emit visitChanged();
}

}  // namespace PortalAccount
