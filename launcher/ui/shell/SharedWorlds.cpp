// SPDX-License-Identifier: GPL-3.0-only
#include "SharedWorlds.h"

#include <QDateTime>
#include <QMap>
#include <QUrl>

#include <algorithm>
#include <utility>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "ContentImageProvider.h"
#include "DateText.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "JoinMods.h"
#include "NoticesBackend.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "TogetherBackend.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "portalaccount/GoogleDrive.h"
#include "portalaccount/Keeper.h"
#include "portalaccount/PlayLedger.h"
#include "portalaccount/Service.h"
#include "portalsocial/PlayerLog.h"

namespace Portal {

using PortalAccount::Keeper;
using PortalAccount::Service;
using PortalAccount::SharedWorld;
using PortalAccount::WorldCard;
using PortalAccount::WorldNeeds;

namespace {

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

const char* wordOf(WorldCard::Is is)
{
    using Is = WorldCard::Is;
    switch (is) {
        case Is::Offered:
            return "offered";
        case Is::NoDrive:
            return "noDrive";
        case Is::NoPlace:
            return "noPlace";
        case Is::Free:
            return "free";
        case Is::Getting:
            return "getting";
        case Is::Missing:
            return "missing";
        case Is::Played:
            return "played";
        case Is::Left:
            return "left";
        case Is::OtherPc:
            return "otherPc";
        case Is::Open:
            return "open";
        case Is::Starting:
            return "starting";
        case Is::Saving:
            return "saving";
        case Is::Waiting:
            return "waiting";
        case Is::Question:
            return "question";
        case Is::Closed:
            return "closed";
        case Is::Offline:
            return "offline";
        case Is::Unclear:
            return "unclear";
        case Is::Over:
            return "over";
    }
    return "closed";
}

// Whether some other PC than this one has the newest evening.
bool elsewhere(const SharedWorld& world)
{
    if (!world.save)
        return true;
    const QString me = Service::get()->id();
    const QString device = Keeper::get()->device();
    return std::any_of(world.copies.cbegin(), world.copies.cend(), [&](const SharedWorld::Copy& one) { return one.number >= world.save->number && (one.id != me || (!one.device.isEmpty() && one.device != device)); });
}

QString timeLeft(qint64 seconds)
{
    if (seconds < 0)
        return {};
    const qint64 most = seconds < 90 ? std::max<qint64>(seconds, 1) : (seconds + 30) / 60;
    if (seconds < 90)
        return SharedWorlds::tr("%Ln seconds", "", static_cast<int>(most));
    return SharedWorlds::tr("%Ln minutes", "", static_cast<int>(most));
}

// What is tried out must not reach a world others play too.
bool isTest(const QString& instanceId)
{
    const BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
    return instance && ModrinthShared::isTestVersion(instance->instanceRoot());
}

QString listOf(const QStringList& names)
{
    if (names.size() < 2)
        return names.join(QString());
    return SharedWorlds::tr("%1 and %2").arg(names.mid(0, names.size() - 1).join(QStringLiteral(", ")), names.constLast());
}

QString noticeKey(const QString& world, const char* what)
{
    return str("keep.") + world + QLatin1Char('.') + str(what);
}

// Of those only the way to the world leads on, so none of them stays when it is gone. That an evening became a world of
// the player's own goes on being true.
constexpr const char* kAboutIt[] = { "offer", "question", "handOn", "arrived", "over" };

}  // namespace

SharedWorlds* SharedWorlds::of(Window* window)
{
    if (!window || !window->library() || !window->app())
        return nullptr;
    if (auto* there = window->findChild<SharedWorlds*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new SharedWorlds(window, window->library(), window->app());
}

SharedWorlds::SharedWorlds(Window* window, Library* library, App* app) : QObject(window), m_window(window), m_library(library), m_app(app)
{
    if (!Service::available())
        return;
    Keeper* keeper = Keeper::get();
    connect(keeper, &Keeper::changed, this, &SharedWorlds::follow);
    // A friend can come onto the list or leave it.
    connect(Service::get(), &Service::peopleChanged, this, [this](bool list) {
        if (list)
            follow();
    });
    connect(keeper, &Keeper::start, this, &SharedWorlds::start);
    connect(keeper, &Keeper::differs, this, [this](const QString& world, const WorldNeeds& needs, bool rulesOnly) {
        if (!mine())
            return;
        m_needs.insert(world, needs);
        emit differs(world, rulesOnly);
    });
    connect(keeper, &Keeper::news, this, &SharedWorlds::news);
    connect(this, &SharedWorlds::told, this, [this](const QString& id) {
        if (m_making && id == m_asking)
            askNext();
    });
    connect(keeper, &Keeper::dropped, this, [](const QString& world) {
        for (const char* what : kAboutIt)
            NoticeCentre::settle(noticeKey(world, what));
    });
    if (keeper->drive())
        connect(keeper->drive(), &PortalAccount::GoogleDrive::changed, this, &SharedWorlds::followDrive);
    if (NoticeCentre* centre = NoticeCentre::get()) {
        connect(centre, &NoticeCentre::acted, this, [this](const QString& action, const QString&) {
            static const QString play = QStringLiteral("keep.play:");
            static const QString show = QStringLiteral("keep.show:");
            if (!mine())
                return;
            if (action.startsWith(play))
                this->play(action.mid(play.size()));
            else if (action.startsWith(show))
                emit showWanted(action.mid(show.size()));
        });
    }
    if (const Activity* activity = window->activity()) {
        connect(activity, &Activity::stoppingChanged, this, [this, activity] {
            if (!activity->stopping())
                return;
            m_quitting = true;
            follow();
        });
    }
    follow();
}

bool SharedWorlds::mine() const
{
    return m_window && (!Window::active() || Window::active() == m_window);
}

bool SharedWorlds::available() const
{
    return !m_lab.isEmpty() || (Service::available() && Keeper::get()->available());
}

// For whoever is signed in to Portal: without that there is nobody to share a world with.
bool SharedWorlds::driveOffered()
{
    if (!Service::available())
        return false;
    const PortalAccount::GoogleDrive* drive = Keeper::get()->drive();
    return drive && (Keeper::get()->available() || drive->state() != PortalAccount::GoogleDrive::State::None);
}

bool SharedWorlds::anyEnded()
{
    return Service::available() && !Keeper::get()->resting().isEmpty();
}

bool SharedWorlds::isOut(const QString& instanceId, const QString& folder)
{
    if (!Service::available())
        return false;
    const QList<Keeper::Shown> all = Keeper::get()->in(instanceId);
    return std::any_of(all.cbegin(), all.cend(), [&](const Keeper::Shown& one) { return one.folder.compare(folder, Qt::CaseInsensitive) == 0; });
}

QStringList SharedWorlds::onlyIn(const QString& instanceId)
{
    QStringList out;
    if (!Service::available())
        return out;
    for (const Keeper::Shown& one : Keeper::get()->in(instanceId)) {
        const bool newestHere = one.world.save && one.here.mark == one.world.save->mark;
        if (one.here.waiting || one.here.question || one.here.taken || (one.here.over && one.here.number > 0) || (newestHere && !one.shelved && !elsewhere(one.world)))
            out.append(one.world.name);
    }
    // Of these it can't be told, and their name can't be read either: the folder has most likely the same.
    for (const QStringList& folders : Keeper::get()->unreadIn(instanceId)) {
        if (!folders.isEmpty())
            out.append(folders.constLast());
    }
    return out;
}

void SharedWorlds::followDrive()
{
    if (!m_lab.isEmpty())
        return;
    QVariantMap now{ { str("offered"), false }, { str("state"), str("none") }, { str("address"), QString() }, { str("problem"), QString() }, { str("worlds"), 0 }, { str("bytes"), 0.0 }, { str("leaving"), false },
                     { str("resting"), QVariantList() }, { str("only"), QVariantList() }, { str("uploading"), QStringList() } };
    if (const PortalAccount::GoogleDrive* drive = Keeper::get()->drive()) {
        using State = PortalAccount::GoogleDrive::State;
        const State state = drive->state();
        const Keeper::Shelved shelved = Keeper::get()->shelved();
        now.insert(str("offered"), driveOffered());
        now.insert(str("state"), str(state == State::Connected ? "connected" : state == State::Connecting ? "connecting" : state == State::Lost ? "lost" : "none"));
        now.insert(str("address"), drive->address());
        now.insert(str("problem"), drive->problem());
        now.insert(str("worlds"), shelved.worlds);
        now.insert(str("bytes"), static_cast<double>(shelved.bytes));
        now.insert(str("leaving"), m_leavingDrive);
        QStringList uploading;
        for (const Keeper::Shown& one : Keeper::get()->worlds()) {
            if (one.shelf.is == PortalAccount::Shelf::Is::Going)
                uploading.append(one.world.name);
        }
        now.insert(str("uploading"), uploading);
        QVariantList resting;
        for (const Keeper::Rest& one : Keeper::get()->resting()) {
            QVariantMap game = one.game.toVariantMap();
            game.insert(str("loaderName"), PortalAccount::loaderTitle(PortalAccount::Game::read(one.game).loader));
            resting.append(QVariantMap{ { str("id"), one.id },
                                        { str("name"), one.name },
                                        { str("game"), game },
                                        { str("until"), static_cast<double>(one.until) },
                                        { str("bytes"), static_cast<double>(one.bytes) },
                                        { str("address"), one.address },
                                        { str("connected"), one.connected },
                                        { str("getting"), one.getting },
                                        { str("wanted"), one.wanted },
                                        { str("older"), static_cast<double>(one.olderAt) },
                                        { str("before"), static_cast<double>(one.before) },
                                        { str("offered"), one.offered },
                                        { str("have"), static_cast<double>(one.have) },
                                        { str("empty"), one.empty },
                                        { str("here"), one.here },
                                        { str("progress"), one.progress },
                                        { str("left"), timeLeft(one.secondsLeft) },
                                        { str("problem"), one.problem } });
        }
        now.insert(str("resting"), resting);
        QVariantList only;
        for (const Keeper::OnlyThere& one : Keeper::get()->onlyInDrive())
            only.append(QVariantMap{ { str("id"), one.id }, { str("name"), one.name }, { str("bytes"), static_cast<double>(one.bytes) } });
        now.insert(str("only"), only);
    }
    if (now == m_drive)
        return;
    m_drive = now;
    emit driveChanged();
}

void SharedWorlds::connectDrive()
{
    if (PortalAccount::GoogleDrive* drive = Keeper::get()->drive())
        drive->connectNow();
}

void SharedWorlds::stopConnectingDrive()
{
    if (PortalAccount::GoogleDrive* drive = Keeper::get()->drive())
        drive->stopConnecting();
}

void SharedWorlds::leaveDrive(bool files)
{
    m_leavingDrive = true;
    followDrive();
    Keeper::get()->leaveDrive(files, [self = QPointer<SharedWorlds>(this)](bool gone) {
        if (!self)
            return;
        self->m_leavingDrive = false;
        self->followDrive();
        emit self->driveLeft(gone);
    });
}

std::optional<Keeper::Rest> SharedWorlds::restOf(const QString& id) const
{
    if (!Service::available())
        return std::nullopt;
    const auto all = Keeper::get()->resting();
    const auto it = std::find_if(all.cbegin(), all.cend(), [&](const Keeper::Rest& one) { return one.id == id; });
    return it == all.cend() ? std::nullopt : std::optional(*it);
}

void SharedWorlds::getFirst()
{
    const auto only = Keeper::get()->onlyInDrive();
    Keeper::get()->forgetOnlyInDrive();
    m_toAsk.clear();
    m_asking.clear();
    for (const Keeper::OnlyThere& one : only) {
        const auto world = Keeper::get()->world(one.id);
        const auto rest = restOf(one.id);
        const bool asks = rest ? rest->instanceId.isEmpty() : world && world->card.is == WorldCard::Is::NoPlace;
        if (asks)
            m_toAsk.append(one.id);
        else if (rest)
            getBack(one.id);
        else
            Keeper::get()->getWhole(one.id);
    }
    followDrive();
    askNext();
}

// One question after the other.
void SharedWorlds::askNext()
{
    m_making = false;
    m_asking.clear();
    while (!m_toAsk.isEmpty()) {
        const QString id = m_toAsk.takeFirst();
        const auto rest = restOf(id);
        const auto world = Keeper::get()->world(id);
        if (!rest && !world)
            continue;
        m_asking = id;
        return askPlace(id, rest ? rest->game.toVariantMap() : world->world.game.json().toVariantMap());
    }
}

std::function<void()> SharedWorlds::passer(const QString& id)
{
    return [self = QPointer<SharedWorlds>(this), id] {
        if (self && self->m_making && id == self->m_asking)
            self->askNext();
    };
}

void SharedWorlds::placeAnswered(const QString& id, bool making)
{
    if (id != m_asking || m_asking.isEmpty())
        return;
    if (making)
        m_making = true;
    else if (!m_making)
        askNext();
}

void SharedWorlds::getBack(const QString& id)
{
    const auto rest = restOf(id);
    if (!rest)
        return;
    if (rest->instanceId.isEmpty())
        return askPlace(id, rest->game.toVariantMap());
    Keeper::get()->getBack(id, rest->instanceId, teller(id, str("back")));
}

void SharedWorlds::getBefore(const QString& id)
{
    Keeper::get()->getBefore(id);
}

void SharedWorlds::stopBack(const QString& id)
{
    Keeper::get()->stopBack(id);
}

void SharedWorlds::dropRest(const QString& id)
{
    Keeper::get()->dropRest(id);
}

void SharedWorlds::follow()
{
    followDrive();
    const QList<Keeper::Shown> all = Keeper::get()->worlds();
    if (m_lab.isEmpty()) {
        QStringList ids;
        // What waits for an answer first; otherwise the one played last.
        for (const bool offers : { true, false }) {
            for (const Keeper::Shown& one : all) {
                if ((one.card.is == WorldCard::Is::Offered) == offers)
                    ids.append(one.world.id);
            }
        }
        ++m_revision;
        if (ids != m_ids) {
            m_ids = ids;
            emit idsChanged();
        }
        emit changed();
    }
    tidyNotices();
    if (!mine())
        return;
    followWork(all);
    for (const Keeper::Shown& one : all) {
        const QString offer = noticeKey(one.world.id, "offer");
        if (one.card.is == WorldCard::Is::Offered) {
            Notices::Notice notice;
            notice.key = offer;
            notice.stamp = one.world.offered;
            notice.act = Notices::Act::Answer;
            notice.weight = Notices::Weight::Now;
            notice.title = tr("%1 wants to share %2 with you").arg(one.card.who, one.world.name);
            notice.detail = one.world.offered == QLatin1String("carry") ? tr("You can play it even when they're not online.") : tr("You can join whenever someone has it open.");
            notice.person = one.card.who;
            notice.button = tr("Take a look");
            notice.action = str("keep.show:") + one.world.id;
            NoticeCentre::tell(notice);
        } else {
            NoticeCentre::settle(offer);
        }
        if (one.card.is != WorldCard::Is::Question)
            NoticeCentre::settle(noticeKey(one.world.id, "question"));
        if (one.card.is != WorldCard::Is::Free)
            NoticeCentre::settle(noticeKey(one.world.id, "handOn"));
    }
}

// An offer that was taken back while no window was there to hear of it would wait for an answer forever.
void SharedWorlds::tidyNotices()
{
    // Before the service said which worlds there are, one that isn't there may still come.
    if (!Keeper::get()->available()) {
        m_tidied = false;
        return;
    }
    NoticeCentre* centre = NoticeCentre::get();
    if (m_tidied || !centre)
        return;
    m_tidied = true;
    const QVariantList rows = centre->rows();
    for (const QVariant& row : rows) {
        const QString key = row.toMap().value(str("key")).toString();
        const QStringList parts = key.split(QLatin1Char('.'));
        if (parts.size() != 3 || parts.at(0) != QLatin1String("keep") || Keeper::get()->world(parts.at(1)) || Keeper::get()->unread(parts.at(1)))
            continue;
        // That one is no longer shared can be put away, and is said about worlds that aren't here, too.
        if (parts.at(2) == QLatin1String("offer") || parts.at(2) == QLatin1String("question") || parts.at(2) == QLatin1String("handOn"))
            NoticeCentre::settle(key);
    }
}

// Whoever closes Portal now sees what they would cut off.
void SharedWorlds::followWork(const QList<Keeper::Shown>& all)
{
    Activity* activity = m_window ? m_window->activity() : nullptr;
    if (!activity)
        return;
    QHash<QString, Row> rows;
    const auto row = [&](const char* kind, const Keeper::Shown& one, const QString& title, const QString& detail, double progress, Activity::Hooks hooks) {
        const QString key = str(kind) + one.world.id;
        QString at = m_rows.take(key).at;
        if (at.isEmpty())
            at = activity->add(str("world"), title, one.instanceId, std::move(hooks));
        rows.insert(key, { at, progress, one.world.id });
        activity->setDetail(at, detail);
        activity->setProgress(at, progress);
    };
    for (const Keeper::Shown& one : all) {
        // Not to be stopped: until it is kept, the evening is only in the folder the game had.
        if (one.here.doing == PortalAccount::WorldHere::Doing::Saving)
            row("keep", one, tr("Saving your session in %1").arg(one.world.name), timeLeft(one.secondsLeft), one.progress, {});
        if (!one.givingTo.isEmpty()) {
            Activity::Hooks hooks;
            hooks.cancel = [id = one.world.id] { Keeper::get()->stopGiving(id); };
            row("give", one, tr("Sending %1 to %2").arg(one.world.name, listOf(one.givingTo)), timeLeft(one.givingLeft), one.givingProgress, std::move(hooks));
        }
        // Going on by itself the next time Portal is open, so nobody who quits has to wait for it.
        if (!m_quitting && one.shelf.is == PortalAccount::Shelf::Is::Going)
            row("shelf", one, tr("Uploading %1 to your Google Drive").arg(one.world.name), timeLeft(one.shelf.secondsLeft), one.shelf.progress, {});
    }
    const auto resting = Keeper::get()->resting();
    for (const Keeper::Rest& one : resting) {
        // Like an upload it goes on by itself the next time. Stopped with everything else, it wouldn't.
        if (!one.getting || m_quitting)
            continue;
        const QString key = str("back") + one.id;
        QString at = m_rows.take(key).at;
        if (at.isEmpty()) {
            Activity::Hooks hooks;
            hooks.cancel = [this, id = one.id] {
                const auto rest = restOf(id);
                if (rest && (rest->before != 0 || rest->here))
                    emit restStopWanted(id);
                else
                    Keeper::get()->stopBack(id);
            };
            at = activity->add(str("world"), tr("Getting %1 back from Google Drive").arg(one.name), one.instanceId, std::move(hooks));
        }
        rows.insert(key, { at, one.progress, one.id });
        activity->setDetail(at, one.problem.isEmpty() ? timeLeft(one.secondsLeft) : one.problem);
        activity->setProgress(at, one.progress);
    }
    // What is left of the old ones is over. It only gets a tick when it got there: a friend can also have gone offline in
    // the middle of it.
    for (auto it = m_rows.cbegin(); it != m_rows.cend(); ++it) {
        const auto now = Keeper::get()->world(it->world);
        const bool there = it.key().startsWith(QLatin1String("give"))    ? it->progress > 0.999
                           : it.key().startsWith(QLatin1String("back"))  ? m_cameBack.contains(it->world)
                           : it.key().startsWith(QLatin1String("shelf")) ? now && now->shelf.is == PortalAccount::Shelf::Is::Nothing && it->progress > 0.9
                                                                         : now && now->problem.isEmpty();
        if (there)
            activity->succeed(it->at);
        else
            activity->drop(it->at);
    }
    m_rows = rows;
    m_cameBack.clear();
}

QString SharedWorlds::nameOf(const QString& id) const
{
    const auto one = Keeper::get()->world(id);
    return one ? one->world.name : QString();
}

QVariantMap SharedWorlds::mapOf(const Keeper::Shown& one) const
{
    const SharedWorld& world = one.world;
    const QString me = Service::get()->id();
    const auto uuid = [](const QString& id) { return id.isEmpty() ? QString() : PortalSocial::dashedUuid(id); };
    const auto isFriend = [&](const QString& id) { return id == me || Service::get()->people().find(id) != nullptr; };
    // How far each of them is: the newest evening they have, on any PC.
    const auto has = [&](const QString& id) {
        int number = 0;
        for (const SharedWorld::Copy& copy : world.copies) {
            if (copy.id == id)
                number = std::max(number, copy.number);
        }
        return number;
    };
    QVariantList people;
    const auto add = [&](const QString& id, const QString& name, bool owner, bool carries, bool agreed) {
        people.append(QVariantMap{ { str("id"), id }, { str("name"), name }, { str("uuid"), uuid(id) }, { str("me"), id == me }, { str("owner"), owner }, { str("carries"), carries },
                                   { str("agreed"), agreed }, { str("friend"), isFriend(id) }, { str("has"), has(id) }, { str("out"), world.out && world.out->id == id } });
    };
    add(world.ownerId, world.ownerName, true, true, true);
    for (const SharedWorld::Member& member : world.people)
        add(member.id, member.name, false, member.carries, member.agreed);

    QVariantList aside;
    if (world.mine()) {
        for (const SharedWorld::Aside& left : world.aside)
            aside.append(QVariantMap{ { str("batch"), left.batch }, { str("saves"), left.saves }, { str("at"), static_cast<double>(left.at) } });
    }

    QVariantMap game = world.game.json().toVariantMap();
    game.insert(str("loaderName"), PortalAccount::loaderTitle(world.game.loader));
    const InstanceItem* item = one.instanceId.isEmpty() ? nullptr : m_library->itemFor(one.instanceId);
    return {
        { str("id"), world.id },
        { str("name"), world.name },
        { str("state"), str(wordOf(one.card.is)) },
        { str("mine"), world.mine() },
        { str("sharing"), one.sharing },
        { str("carries"), world.carries() },
        { str("offered"), world.offered },
        { str("ownerId"), world.ownerId },
        { str("ownerName"), world.ownerName },
        { str("game"), game },
        { str("instanceId"), one.instanceId },
        { str("instanceName"), item ? item->name() : QString() },
        { str("placeGone"), one.here.place == PortalAccount::WorldHere::Place::Gone },
        { str("who"), one.card.who },
        { str("whoId"), one.card.whoId },
        { str("whoUuid"), uuid(one.card.whoId) },
        { str("whoIsFriend"), one.card.whoId.isEmpty() || isFriend(one.card.whoId) },
        { str("without"), one.card.without },
        { str("withoutFrom"), static_cast<double>(one.card.withoutFrom) },
        { str("alone"), one.card.alone },
        { str("sealed"), one.card.sealed },
        { str("unasked"), one.unasked },
        { str("shelf"), str(one.shelf.is == PortalAccount::Shelf::Is::Going     ? "going"
                            : one.shelf.is == PortalAccount::Shelf::Is::Full    ? "full"
                            : one.shelf.is == PortalAccount::Shelf::Is::Refused ? "refused"
                                                                                : "") },
        { str("shelfLeft"), timeLeft(one.shelf.secondsLeft) },
        { str("shelved"), one.shelved },
        { str("inMyDrive"), one.inDrive },
        { str("shelfless"), one.shelfless },
        { str("aside"), aside },
        { str("progress"), one.progress },
        { str("left"), timeLeft(one.secondsLeft) },
        { str("givingTo"), listOf(one.givingTo) },
        { str("givingProgress"), one.givingProgress },
        { str("givingLeft"), timeLeft(one.givingLeft) },
        { str("problem"), one.problem },
        { str("gone"), one.here.gone },
        { str("damage"), one.damage },
        { str("number"), world.save ? world.save->number : 0 },
        { str("here"), one.here.number },
        { str("unsure"), one.unsure },
        { str("lastBy"), world.save ? (world.save->by == me ? tr("you") : world.save->byName) : QString() },
        { str("lastMine"), world.save && world.save->by == me },
        { str("lastAt"), world.save ? static_cast<double>(world.save->at) : 0.0 },
        { str("bytes"), world.save ? static_cast<double>(world.save->bytes) : 0.0 },
        { str("onlyHere"), world.save && one.here.mark == world.save->mark && !one.shelved && !elsewhere(world) },
        { str("picture"), one.picture.isEmpty() ? QUrl() : ContentImageProvider::fileUrl(one.picture) },
        { str("folder"), one.folder },
        { str("people"), people },
    };
}

QVariantMap SharedWorlds::world(const QString& id) const
{
    if (!m_lab.isEmpty())
        return m_lab.value(id).toMap();
    if (!Service::available())
        return {};
    const auto one = Keeper::get()->world(id);
    return one ? mapOf(*one) : QVariantMap();
}

QStringList SharedWorlds::inInstance(const QString& instanceId) const
{
    QStringList out;
    if (!m_lab.isEmpty()) {
        for (const QString& id : m_ids) {
            if (m_lab.value(id).toMap().value(str("instanceId")).toString() == instanceId)
                out.append(id);
        }
        return out;
    }
    if (Service::available()) {
        for (const Keeper::Shown& one : Keeper::get()->in(instanceId))
            out.append(one.world.id);
    }
    return out;
}

QStringList SharedWorlds::foldersIn(const QString& instanceId) const
{
    QStringList out;
    if (Service::available()) {
        for (const Keeper::Shown& one : Keeper::get()->in(instanceId)) {
            if (!one.folder.isEmpty())
                out.append(one.folder);
        }
    }
    return out;
}

QStringList SharedWorlds::formerFolders(const QString& instanceId)
{
    QStringList out;
    if (Service::available()) {
        for (const Keeper::Shown& one : Keeper::get()->in(instanceId))
            out.append(one.folders);
        for (const QStringList& folders : Keeper::get()->unreadIn(instanceId))
            out.append(folders);
    }
    return out;
}

QVariantList SharedWorlds::friendsFor(const QString& id) const
{
    if (!m_lab.isEmpty() && m_lab.contains(str("friends")))
        return m_lab.value(str("friends")).toList();
    QVariantList in;
    QVariantList others;
    if (!Service::available())
        return in;
    const auto one = id.isEmpty() ? std::nullopt : Keeper::get()->world(id);
    QStringList seen;
    if (one) {
        for (const SharedWorld::Member& member : one->world.people) {
            seen.append(member.id);
            in.append(QVariantMap{ { str("id"), member.id }, { str("name"), member.name }, { str("uuid"), PortalSocial::dashedUuid(member.id) }, { str("may"), member.carries ? str("carry") : str("play") },
                                   { str("agreed"), member.agreed } });
        }
    }
    for (const PortalAccount::Person& person : Service::get()->people().friends()) {
        if (!seen.contains(person.id))
            others.append(QVariantMap{ { str("id"), person.id }, { str("name"), person.name }, { str("uuid"), PortalSocial::dashedUuid(person.id) }, { str("may"), QString() }, { str("agreed"), false } });
    }
    std::sort(others.begin(), others.end(), [](const QVariant& a, const QVariant& b) { return QString::localeAwareCompare(a.toMap().value(str("name")).toString(), b.toMap().value(str("name")).toString()) < 0; });
    return in + others;
}

std::function<void(const QString&)> SharedWorlds::teller(const QString& id, const QString& what)
{
    return [self = QPointer<SharedWorlds>(this), id, what](const QString& problem) {
        if (self)
            emit self->told(id, what, problem);
    };
}

QString SharedWorlds::share(const QString& instanceId, const QString& folder, const QString& name, const QVariantList& people)
{
    if (!Service::available()) {
        emit told({}, str("share"), Keeper::tr("Portal can't be reached right now."));
        return {};
    }
    if (isTest(instanceId)) {
        emit told({}, str("share"), tr("This instance is a test version of a pack. Share a world from the pack itself."));
        return {};
    }
    QMap<QString, bool> chosen;
    for (const QVariant& one : people) {
        const QVariantMap person = one.toMap();
        chosen.insert(person.value(str("id")).toString(), person.value(str("carries")).toBool());
    }
    const auto id = std::make_shared<QString>();
    *id = Keeper::get()->share(
        instanceId, folder, name,
        [self = QPointer<SharedWorlds>(this), id](const QString& problem) {
            if (!self)
                return;
            if (problem.isEmpty())
                PortalAccount::PlayLedger::count(str("world.share"));
            emit self->told(*id, str("share"), problem);
        },
        chosen);
    return *id;
}

void SharedWorlds::unshare(const QString& id)
{
    Keeper::get()->unshare(id);
}

void SharedWorlds::let(const QString& id, const QString& who, bool carries)
{
    Keeper::get()->let(id, who, carries, teller(id, str("let")));
}

void SharedWorlds::unlet(const QString& id, const QString& who)
{
    Keeper::get()->unlet(id, who, teller(id, str("unlet")));
}

void SharedWorlds::agree(const QString& id, bool yes, bool carries)
{
    Keeper::get()->agree(id, yes, carries, teller(id, yes ? str("agree") : str("decline")));
}

void SharedWorlds::end(const QString& id)
{
    Keeper::get()->end(id, teller(id, str("end")));
}

void SharedWorlds::play(const QString& id)
{
    const auto one = Keeper::get()->world(id);
    if (!one)
        return;
    if (one->card.is == WorldCard::Is::NoDrive) {
        emit driveWanted(id);
        return;
    }
    if (one->card.is == WorldCard::Is::NoPlace) {
        askPlace(id, one->world.game.json().toVariantMap());
        return;
    }
    Keeper::get()->play(id);
}

void SharedWorlds::askPlace(const QString& id, const QVariantMap& game)
{
    QVariantList places;
    if (!game.value(str("minecraft")).toString().isEmpty()) {
        places = Together::of(m_window)->choices(game);
    } else {
        // Nobody remembers what it ran, so any of them can be the right one.
        for (const auto& one : Keeper::get()->instances()) {
            if (const InstanceItem* item = m_library->itemFor(one))
                places.append(QVariantMap{ { str("instanceId"), one }, { str("name"), item->name() }, { str("loader"), item->loader() }, { str("fit"), QString() } });
        }
    }
    places.removeIf([](const QVariant& one) { return isTest(one.toMap().value(str("instanceId")).toString()); });
    emit placeWanted(id, places);
}

void SharedWorlds::playUnseen(const QString& id)
{
    Keeper::get()->playUnseen(id);
}

void SharedWorlds::playAsIs(const QString& id)
{
    Keeper::get()->play(id, true);
}

void SharedWorlds::join(const QString& id)
{
    const auto one = Keeper::get()->world(id);
    if (one && one->world.out && !one->world.out->id.isEmpty())
        Together::of(m_window)->join(one->world.out->id);
}

void SharedWorlds::setPlace(const QString& id, const QString& instanceId)
{
    if (isTest(instanceId)) {
        emit told(id, str("place"), tr("This instance is a test version of a pack. Worlds you share with friends belong in the pack itself."));
        return;
    }
    // One that ended has no place of its own any more: it goes among the player's own worlds there.
    if (!Keeper::get()->world(id) && restOf(id))
        return Keeper::get()->getBack(id, instanceId, teller(id, str("back")));
    Keeper::get()->setPlace(id, instanceId, teller(id, str("place")));
}

void SharedWorlds::getMods(const QString& id)
{
    if (const auto needs = m_needs.constFind(id); needs != m_needs.cend())
        lookFor(id, *needs, false);
}

void SharedWorlds::makePlace(const QString& id)
{
    const auto one = Keeper::get()->world(id);
    if (const auto rest = restOf(id); !one && rest) {
        JoinMods* mods = JoinMods::of(m_window);
        const PortalAccount::Game game = PortalAccount::Game::read(rest->game);
        if (!mods || game.minecraft.isEmpty())
            return passer(id)();
        WorldNeeds needs;
        needs.mods.minecraft = game.minecraft;
        needs.mods.loader = game.loader;
        needs.mods.loaderVersion = game.loaderVersion;
        JoinMods::Way way;
        way.friendId = str("world:") + id;
        way.worldName = rest->name;
        way.go = [this, id](const QString& instanceId) { Keeper::get()->getBack(id, instanceId, teller(id, str("back"))); };
        way.back = passer(id);
        // It was said already that one is made, so it isn't asked a second time.
        way.asks = [mods](bool) { QMetaObject::invokeMethod(mods, &JoinMods::get, Qt::QueuedConnection); };
        mods->look(way, needs.mods);
        return;
    }
    if (!one)
        return;
    // Which mods it has comes with the world itself. Until that is here only the game is known, and the rest is asked
    // for when it is played the first time.
    WorldNeeds needs;
    needs.mods.minecraft = one->world.game.minecraft;
    needs.mods.loader = one->world.game.loader;
    needs.mods.loaderVersion = one->world.game.loaderVersion;
    lookFor(id, needs, true);
}

void SharedWorlds::lookFor(const QString& id, const WorldNeeds& needs, bool make)
{
    const auto one = Keeper::get()->world(id);
    JoinMods* mods = JoinMods::of(m_window);
    if (!one || !mods)
        return;
    const SharedWorld& world = one->world;
    const QString me = Service::get()->id();
    JoinMods::Way way;
    way.friendId = str("world:") + id;
    way.worldName = world.name;
    // Who can say where a mod comes from: whoever played it last, or its owner.
    if (world.save && world.save->by != me)
        way.friendName = world.save->byName;
    else if (world.ownerId != me)
        way.friendName = world.ownerName;
    way.instanceId = make ? QString() : one->instanceId;
    way.sure = !make;
    way.go = [this, id, make](const QString& instanceId) {
        const auto now = Keeper::get()->world(id);
        if (!now)
            return;
        if (now->instanceId == instanceId)
            return Keeper::get()->play(id);
        Keeper::get()->setPlace(id, instanceId, [self = QPointer<SharedWorlds>(this), id, make](const QString& problem) {
            if (!self)
                return;
            emit self->told(id, str("place"), problem);
            if (problem.isEmpty() && !make)
                Keeper::get()->play(id);
        });
    };
    if (world.mine() && !make)
        way.anyway = [this, id](const QString&) { playAsIs(id); };
    if (make) {
        way.back = passer(id);
        // It was said already that one is made, so it isn't asked a second time.
        way.asks = [mods](bool) { QMetaObject::invokeMethod(mods, &JoinMods::get, Qt::QueuedConnection); };
    }
    mods->look(way, needs.mods);
}

void SharedWorlds::goOnWithout(const QString& id)
{
    Keeper::get()->goOnWithout(id, teller(id, str("without")));
}

void SharedWorlds::bringBack(const QString& id, int batch)
{
    Keeper::get()->bringBack(id, batch, teller(id, str("undo")));
}

void SharedWorlds::useEvening(const QString& id)
{
    Keeper::get()->useEvening(id);
}

void SharedWorlds::leaveEvening(const QString& id)
{
    Keeper::get()->leaveEvening(id);
}

void SharedWorlds::letGo(const QString& id)
{
    Keeper::get()->letGo(id);
}

void SharedWorlds::again(const QString& id)
{
    Keeper::get()->again(id);
}

void SharedWorlds::keepAsOwn(const QString& id)
{
    Keeper::get()->keepAsOwn(id);
}

void SharedWorlds::forget(const QString& id)
{
    Keeper::get()->forget(id);
}

void SharedWorlds::askPast(const QString& id)
{
    if (!m_lab.isEmpty()) {
        emit pastKnown(id, m_lab.value(str("past")).toList());
        return;
    }
    Keeper::get()->past(id, this, [this, id](const QList<Keeper::Past>& all) {
        QVariantList out;
        for (const Keeper::Past& one : all)
            out.append(QVariantMap{ { str("number"), one.number }, { str("mark"), QString::fromLatin1(one.mark.toHex()) }, { str("by"), one.byName }, { str("at"), static_cast<double>(one.at) } });
        emit pastKnown(id, out);
    });
}

void SharedWorlds::goBack(const QString& id, const QString& mark)
{
    Keeper::get()->goBack(id, QByteArray::fromHex(mark.toLatin1()));
}

// The world lies among Minecraft's own now, and this PC is the one that has it.
void SharedWorlds::start(const QString& world, const QString& instanceId, const QString& folder, bool running)
{
    if (!mine())
        return;
    const QString name = nameOf(world);
    if (running) {
        // The player is in the game, or on their way back to it.
        Notices::Notice ready;
        ready.key = noticeKey(world, "here");
        ready.stamp = QString::number(QDateTime::currentMSecsSinceEpoch());
        ready.act = Notices::Act::See;
        ready.weight = Notices::Weight::Now;
        ready.icon = str("globe");
        ready.title = tr("%1 is ready").arg(name);
        ready.detail = tr("It's in Singleplayer now. Leave the list of worlds and open it again if you don't see it.");
        ready.evenPlaying = ready.passing = true;
        ready.until = QDateTime::currentMSecsSinceEpoch() + 3600'000;
        NoticeCentre::tell(ready);
        return;
    }
    InstanceItem* item = m_library->itemFor(instanceId);
    if (!item) {
        Keeper::get()->startFailed(world, tr("Its instance is not in your library any more."));
        return;
    }
    // As the player the others know: with another account they would wake up as somebody else.
    const QString accountId = Together::minecraftAccount();
    if (accountId.isEmpty()) {
        Keeper::get()->startFailed(world, tr("The Minecraft account you use with Portal is not in the launcher any more. Add it again in Settings, then play."));
        return;
    }
    disconnect(m_startWatch);
    m_started = item;
    m_startWatch = connect(item, &InstanceItem::launchEndChanged, this, [this, world] {
        if (!m_started || m_started->launchEnd().isEmpty() || m_started->running())
            return;
        disconnect(m_startWatch);
        // Once the game was up it was closed, which the Keeper hears by itself.
        if (const auto one = Keeper::get()->world(world); one && one->card.is == WorldCard::Is::Starting)
            Keeper::get()->startFailed(world, m_started->launchEndDetail());
    });
    m_library->launch(item, { { str("world"), folder }, { str("accountId"), accountId } });
}

void SharedWorlds::news(const QString& kind, const QString& world, const QString& detail)
{
    if (!mine())
        return;
    const QString name = nameOf(world);
    const auto say = [&](const char* what, const QString& stamp, Notices::Act act, Notices::Weight weight, const QString& title, const QString& text, const QString& button, const QString& action) {
        Notices::Notice notice;
        notice.key = noticeKey(world, what);
        notice.stamp = stamp;
        notice.act = act;
        notice.weight = weight;
        notice.title = title;
        notice.detail = text;
        notice.icon = str("globe");
        notice.button = button;
        notice.action = button.isEmpty() ? QString() : action + world;
        // The others wait in front of a closed world, and this player as well: their game is most likely still up.
        notice.evenPlaying = act == Notices::Act::Answer;
        NoticeCentre::tell(notice);
    };
    const QString now = QString::number(QDateTime::currentMSecsSinceEpoch());
    using Notices::Act;
    using Notices::Weight;
    if (kind == QLatin1String("own")) {
        say("own", detail, Act::See, Weight::Now, tr("Your session in %1 was saved as a separate world").arg(name),
            tr("Your friends had already continued from another session, so yours couldn't be added. It's called \"%1\".").arg(detail), tr("Show me"), str("keep.show:"));
    } else if (kind == QLatin1String("kept")) {
        say("kept", now, Act::See, Weight::Quiet, tr("%1 is one of your own worlds now").arg(detail), tr("It's in Singleplayer now."), {}, {});
    } else if (kind == QLatin1String("back")) {
        m_cameBack.insert(world);
        say("back", now, Act::See, Weight::Now, tr("%1 is back on this PC").arg(detail), tr("It's in Singleplayer now."), {}, {});
    } else if (kind == QLatin1String("older")) {
        m_cameBack.insert(world);
        const qint64 at = Keeper::get()->olderFrom(world);
        say("back", now, Act::See, Weight::Now, tr("An older save of %1 is back on this PC").arg(detail),
            at > 0 ? tr("It's the save from %1. Google Drive doesn't have the newer ones any more.").arg(DateText::say(QDateTime::fromMSecsSinceEpoch(at), DateText::Style::DayYear)) : tr("Google Drive doesn't have the newer ones any more."), {}, {});
    } else if (kind == QLatin1String("before")) {
        const qint64 at = Keeper::get()->olderFrom(world);
        say("back", now, Act::See, Weight::Now, tr("An older save of %1 is back on this PC").arg(detail),
            at > 0 ? tr("It's the save from %1. The newest one couldn't be read, and Portal keeps trying.").arg(DateText::say(QDateTime::fromMSecsSinceEpoch(at), DateText::Style::DayYear)) : tr("The newest one couldn't be read, and Portal keeps trying."), {}, {});
    } else if (kind == QLatin1String("arrived")) {
        say("arrived", now, Act::See, Weight::Quiet, tr("%1 is up to date").arg(name), detail.isEmpty() ? QString() : tr("You have everything from %1's session.").arg(detail), {}, {});
    } else if (kind == QLatin1String("handOn")) {
        const QString title = tr("%1 left").arg(detail);
        const QString text = tr("Open %1 so everyone can keep playing?").arg(name);
        say("handOn", now, Act::Answer, Weight::Now, title, text, tr("Open it"), str("keep.play:"));
    } else if (kind == QLatin1String("question")) {
        say("question", now, Act::Fix, Weight::Now, tr("Minecraft closed unexpectedly in %1").arg(name), tr("Use this save, or go back to the one before it?"), tr("Choose"), str("keep.show:"));
    } else if (kind == QLatin1String("ended") || kind == QLatin1String("gone")) {
        // Nothing of it was here, or not any more: there is nothing to look at, and only the Keeper still knows its name.
        const bool here = Keeper::get()->world(world).has_value();
        say("over", kind, Act::See, Weight::Soon, tr("%1 is no longer shared with you").arg(here ? name : detail),
            here ? tr("Your copy stays on this PC until you choose what to do with it.") : QString(), here ? tr("Take a look") : QString(), str("keep.show:"));
    } else if (kind == QLatin1String("taken")) {
        m_app->toast(str("info"), detail.isEmpty() ? tr("Someone else opened it first") : tr("%1 opened it first").arg(detail), tr("They have %1 open now. Join them.").arg(name));
    } else if (kind == QLatin1String("connect")) {
        emit driveWanted(world);
    } else if (kind == QLatin1String("shared") || kind == QLatin1String("notShared")) {
        emit told(world, str("share"), detail);
    } else if (kind == QLatin1String("notLet")) {
        emit told(world, str("let"), detail);
    } else if (kind == QLatin1String("problem")) {
        m_app->toast(str("error"), tr("%1 wasn't opened").arg(name), detail);
    }
}

// { worlds: [the map of world(), with what is left out filled in], friends: [...], past: [...], drive: { ... } }; nothing
// ends it.
void SharedWorlds::lab(const QVariantMap& command)
{
    m_lab.clear();
    m_ids.clear();
    const QVariantMap plain{ { str("state"), str("free") }, { str("mine"), true }, { str("sharing"), false }, { str("carries"), true }, { str("offered"), QString() }, { str("ownerId"), QString() }, { str("ownerName"), QString() },
                             { str("game"), QVariantMap() }, { str("instanceId"), QString() }, { str("instanceName"), QString() }, { str("placeGone"), false }, { str("who"), QString() }, { str("whoId"), QString() },
                             { str("whoUuid"), QString() }, { str("whoIsFriend"), true }, { str("without"), false }, { str("withoutFrom"), 0.0 }, { str("alone"), false }, { str("progress"), -1.0 },
                             { str("left"), QString() }, { str("givingTo"), QString() }, { str("givingProgress"), -1.0 }, { str("givingLeft"), QString() }, { str("problem"), QString() }, { str("gone"), false },
                             { str("sealed"), false }, { str("unasked"), false }, { str("shelf"), QString() }, { str("shelfLeft"), QString() }, { str("shelved"), false }, { str("inMyDrive"), false }, { str("shelfless"), false }, { str("aside"), QVariantList() },
                             { str("damage"), QStringList() }, { str("number"), 1 }, { str("here"), 1 }, { str("unsure"), false }, { str("lastBy"), QString() }, { str("lastMine"), false }, { str("lastAt"), 0.0 },
                             { str("bytes"), 0.0 }, { str("onlyHere"), false }, { str("picture"), QUrl() }, { str("folder"), QString() }, { str("people"), QVariantList() } };
    for (const QVariant& value : command.value(str("worlds")).toList()) {
        const QVariantMap given = value.toMap();
        QVariantMap one = plain;
        for (auto it = given.cbegin(); it != given.cend(); ++it)
            one.insert(it.key(), it.value());
        // How long ago, so that a script stays true.
        if (given.contains(str("hoursAgo")))
            one.insert(str("lastAt"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()) - given.value(str("hoursAgo")).toDouble() * 3600'000);
        const QString id = one.value(str("id")).toString();
        m_ids.append(id);
        m_lab.insert(id, one);
    }
    for (const char* list : { "friends", "past" }) {
        if (command.contains(str(list)))
            m_lab.insert(str(list), command.value(str(list)));
    }
    if (command.contains(str("drive"))) {
        QVariantMap drive{ { str("offered"), true }, { str("state"), str("none") }, { str("address"), QString() }, { str("problem"), QString() }, { str("worlds"), 0 }, { str("bytes"), 0.0 }, { str("leaving"), false },
                           { str("resting"), QVariantList() }, { str("only"), QVariantList() }, { str("uploading"), QStringList() } };
        const QVariantMap given = command.value(str("drive")).toMap();
        for (auto it = given.cbegin(); it != given.cend(); ++it)
            drive.insert(it.key(), it.value());
        m_drive = drive;
        emit driveChanged();
    } else {
        followDrive();
    }
    ++m_revision;
    emit idsChanged();
    emit changed();
}

}  // namespace Portal
