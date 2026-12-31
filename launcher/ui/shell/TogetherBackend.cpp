// SPDX-License-Identifier: GPL-3.0-only
#include "TogetherBackend.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUuid>

#include <functional>
#include <memory>
#include <utility>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMetaMethod>
#include <QMetaProperty>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQmlEngine>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cmath>

#include "Application.h"
#include "DesktopNote.h"
#include "FileSystem.h"
#include "FriendsBackend.h"
#include "HardwareInfo.h"
#include "InstanceItem.h"
#include "JoinMods.h"
#include "InstancePackArt.h"
#include "NoticesBackend.h"
#include "PackShelf.h"
#include "SettingsBackend.h"
#include "WardrobeFollow.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "YearBackend.h"
#include "discover/DiscoverMatch.h"
#include "discover/DiscoverParse.h"
#include "minecraft/auth/AccountList.h"
#include "InstanceList.h"
#include "archive/ArchiveWriter.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/VisitServers.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "portalaccount/AccountSync.h"
#include "portalaccount/HeldWords.h"
#include "portalaccount/Keeper.h"
#include "portalaccount/Later.h"
#include "portalaccount/PlayLedger.h"
#include "portalaccount/PlayStats.h"
#include "portalaccount/Service.h"
#include "portalaccount/Worlds.h"
#include "portalsocial/PlayerLog.h"
#include "settings/SettingsObject.h"

namespace Portal {

using PortalAccount::Reply;
using PortalAccount::Service;
using PortalAccount::Worlds;

namespace {

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

const QString kKnockNotice = str("knock.");
const QString kJoinNotice = str("join.question");

PortalAccount::Game readGame(const QVariantMap& game)
{
    return PortalAccount::Game::read(QJsonObject::fromVariantMap(game));
}

QVariantMap gameMap(const PortalAccount::Game& game)
{
    QVariantMap out = game.json().toVariantMap();
    out.insert(str("loaderName"), PortalAccount::loaderTitle(game.loader));
    return out;
}

QVariantMap lineMap(const PortalAccount::Line& line)
{
    using Way = PortalAccount::Line::Way;
    return { { str("way"), line.way == Way::SameNetwork ? str("sameNetwork") : line.way == Way::Direct ? str("direct") : line.way == Way::Relayed ? str("relayed") : QString() },
             { str("delay"), line.delay },
             { str("busy"), line.busy },
             { str("quiet"), line.quiet } };
}

const char* stepWord(Worlds::Visit::Step step)
{
    using Step = Worlds::Visit::Step;
    switch (step) {
        case Step::Asking:
            return "asking";
        case Step::Waiting:
            return "waiting";
        case Step::Connecting:
            return "connecting";
        case Step::Matching:
            return "matching";
        case Step::Starting:
            return "starting";
        case Step::There:
            return "there";
        case Step::Over:
            return "over";
        case Step::Failed:
            return "failed";
        case Step::None:
            break;
    }
    return "";
}

// Every window has a Together. What the account keeps for the launcher as a whole has one owner, started with the
// launcher and not by any window: the windows that show it, the settings it reads through (the same store in every
// window, so whichever window is open), the sync itself, and the wider values from another PC that wait for a yes.
struct Keeping {
    QList<Together*> windows;
    QPointer<QObject> settings;
    QPointer<PortalAccount::AccountSync> sync;
    QJsonObject widen;
    // Whose account asked for those: nobody else's yes counts for them.
    QString widenFor;
};

Keeping& keeping()
{
    static Keeping one;
    return one;
}

// How many instances may wait to be fetched one after another.
constexpr int kMostWanted = 20;

// The window whose settings the sync read was closed: another one's, if there is one.
void settingsWindowGone()
{
    if (keeping().settings || !keeping().sync)
        return;
    for (Together* one : std::as_const(keeping().windows)) {
        auto* window = qobject_cast<Window*>(one->parent());
        if (!window || !window->settings())
            continue;
        keeping().settings = window->settings();
        keeping().sync->back(str("settings"));
        return;
    }
}

}  // namespace

Together* Together::of(Window* window)
{
    if (!window || !window->library() || !window->app())
        return nullptr;
    if (auto* there = window->findChild<Together*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new Together(window->library(), window->app(), window);
}

Together::Together(Library* library, App* app, Window* window) : QObject(window), m_window(window), m_library(library), m_app(app)
{
    if (!Service::available())
        return;
    Service* service = Service::get();
    keeping().windows.append(this);
    connect(this, &QObject::destroyed, service, [gone = this] { keeping().windows.removeAll(gone); });
    if (window->settings())
        connect(window->settings(), &QObject::destroyed, service, [] { settingsWindowGone(); }, Qt::QueuedConnection);
    if (app) {
        connect(app, &App::toastActionTriggered, this, [this](const QString& key) {
            static const QString undo = QStringLiteral("together.undoForget:");
            if (key.startsWith(undo) && m_forgetting.remove(key.mid(undo.size())))
                emit packsChanged();
            else if (key == QLatin1String("together.widen"))
                widenNow(false);
            else if (key == QLatin1String("together.early"))
                widenNow(true);
        });
    }
    connect(service, &Service::stateChanged, this, &Together::accountChanged);
    connect(service, &Service::lineChanged, this, &Together::accountChanged);
    connect(service, &Service::meChanged, this, &Together::accountChanged);
    connect(service, &Service::shownChanged, this, &Together::shownChanged);
    connect(this, &Together::accountChanged, this, &Together::shownChanged);
    connect(PortalAccount::PlayStats::get(), &PortalAccount::PlayStats::helpChanged, this, &Together::accountChanged);
    // What was looked up is of the account that asked, and as it was then.
    connect(service, &Service::stateChanged, this, [this] {
        if (!signedIn() && !m_heldState.isEmpty())
            setHeld({});
    });
    connect(PackShelf::get(), &PackShelf::changed, this, &Together::packsChanged);
    m_otherSoon.setSingleShot(true);
    m_otherSoon.setInterval(250);
    connect(&m_otherSoon, &QTimer::timeout, this, &Together::lookAtOthers);
    connect(this, &Together::packsChanged, &m_otherSoon, qOverload<>(&QTimer::start));
    if (library) {
        connect(library, &Library::changed, &m_otherSoon, qOverload<>(&QTimer::start));
        connect(library->packArt(), &PackArt::answered, &m_otherSoon, qOverload<>(&QTimer::start));
        connect(library, &Library::creatingChanged, this, &Together::nextWanted);
        connect(library, &Library::created, this, [this](QObject* made) {
            auto* item = qobject_cast<InstanceItem*>(made);
            if (!item || !std::exchange(m_madeByLibrary, false))
                return;
            const QString key = std::exchange(m_making, QString());
            if (signedIn()) {
                auto& box = Service::get()->box();
                QJsonObject got = box.note(Service::get()->id(), str("packs:got")).toObject();
                got.insert(key, item->instanceId());
                box.setNote(Service::get()->id(), str("packs:got"), got);
            }
            m_otherSoon.start();
            QTimer::singleShot(0, this, &Together::nextWanted);
        });
        connect(library, &Library::createFailed, this, [this](const QString& reason) {
            if (!std::exchange(m_madeByLibrary, false))
                return;
            const QString name = PackShelf::all().value(std::exchange(m_making, QString())).toObject().value(str("name")).toString();
            toast(str("error"), tr("%1 could not be fetched").arg(name), reason);
            m_otherSoon.start();
            QTimer::singleShot(0, this, &Together::nextWanted);
        });
    }
    m_otherSoon.start();
    connect(service, &Service::accountGone, this, [this] {
        // asked for here, and only the answer was lost
        if (std::exchange(m_deleting, false))
            saidGoodbye();
        else if (mine())
            toast(str("info"), tr("Your Portal account was deleted"),
                  tr("It was deleted on another PC or the website. Turning it on again in Settings makes a new one."));
    });
    connect(service, &Service::peopleChanged, this, [this](bool list) {
        if (list)
            emit peopleChanged();
        // who there is to pick from, and what the ones who were asked are doing
        if (Worlds::get()->here().playing && (list || !Worlds::get()->invited().isEmpty()))
            emit worldChanged();
        // whether the world that was left can be joined again
        if (Worlds::get()->visit().step == Worlds::Visit::Step::Over)
            emit visitChanged();
    });
    connect(service, &Service::welcomed, this, &Together::welcomed);
    // Modrinth signed in before or after the Portal account: either way it is linked once /me has answered.
    connect(service, &Service::meChanged, this, &Together::linkModrinthByItself);
    connect(ModrinthShared::SessionNotifier::get(), &ModrinthShared::SessionNotifier::sessionChanged, this, &Together::linkModrinthByItself);
    keepWithAccount();
    // Answers given in the bell, on Home or in a message. Invites and requests get there by NoticeSources.qml.
    connect(NoticeCentre::get(), &NoticeCentre::acted, this, &Together::answered);
    connect(Worlds::get(), &Worlds::knockOver, this, [](const QString& id) { NoticeCentre::settle(kKnockNotice + id); });

    Worlds* worlds = Worlds::get();
    connect(worlds, &Worlds::hostingChanged, this, &Together::worldChanged);
    connect(worlds, &Worlds::visitChanged, this, [this] {
        // Whatever ended it, the window about its mods has nothing to go to any more.
        if (Worlds::get()->visit().step != Worlds::Visit::Step::Matching && !m_comparingFor.isEmpty()) {
            const QString host = std::exchange(m_comparingFor, {});
            if (auto* mods = JoinMods::of(m_window))
                mods->closed(host);
        }
        const QString wayTo = Worlds::get()->onTheWayTo(Worlds::get()->visit().host) ? Worlds::get()->visit().host : QString();
        if (std::exchange(m_wayTo, wayTo) != wayTo)
            emit peopleChanged();
        // On the way there: that it is open is no news any more. What had to be answered first is over once it goes on.
        if (!wayTo.isEmpty())
            NoticeCentre::settle(str("world.") + wayTo);
        if (Worlds::get()->visit().step != Worlds::Visit::Step::Matching)
            NoticeCentre::settle(kJoinNotice);
        emit visitChanged();
    });
    connect(worlds, &Worlds::compareMods, this, &Together::compareMods);
    connect(worlds, &Worlds::chooseInstance, this, [this] {
        if (!mine())
            return;
        const Worlds::Visit& visit = Worlds::get()->visit();
        noticeJoin(tr("%1's world is open to you").arg(visit.name), tr("Portal needs to know which instance to start."));
        emit chooseInstance(visit.host, visit.name, gameMap(visit.game), QString());
    });
    connect(worlds, &Worlds::knocked, this, [this](const QString& id, const QString& who) {
        if (mine())
            noticeKnock(id, who);
    });
    connect(worlds, &Worlds::opensAgain, this, [this](const QString& friendId, const QString& who) {
        if (!mine())
            return;
        const PortalAccount::Person* person = Service::get()->people().find(friendId);
        Notices::Notice n = Friends::worldNotice(friendId, who, person && person->join == PortalAccount::Person::Join::Ask);
        n.stamp = QString::number(QDateTime::currentMSecsSinceEpoch());
        n.title = tr("%1's world is open again").arg(who);
        // Asked for by name, and most likely waited for in the game.
        n.evenPlaying = true;
        NoticeCentre::tell(n);
    });
    connect(worlds, &Worlds::guestCame, this, [this](const QString& who) {
        if (mine())
            toast(str("success"), tr("%1 is joining your world").arg(who), tr("From now on the game no longer pauses when you open the menu."));
    });
    connect(worlds, &Worlds::guestLeft, this, [this](const QString& who) {
        if (mine())
            toast(str("info"), tr("%1 left your world").arg(who));
    });
    connect(worlds, &Worlds::trouble, this, [this](const QString& title, const QString& detail) {
        if (mine())
            toast(str("warning"), title, detail);
    });
    connect(worlds, &Worlds::startGame, this, &Together::startGame);
}

// With two windows open only one says things and starts the game.
bool Together::mine() const
{
    if (!m_window)
        return false;
    // With the window that was opened last closed again, the oldest one still here speaks.
    return Window::active() ? Window::active() == m_window : (!keeping().windows.isEmpty() && keeping().windows.first() == this);
}

void Together::toast(const QString& kind, const QString& title, const QString& detail)
{
    if (m_app)
        m_app->toast(kind, title, detail);
}

namespace {

const QString kLetIn = str("yes");
const QString kNotNow = str("no");

// The answers to a knock that a message of the desktop can carry. "Not now" first, so that a press by mistake opens
// nothing; "Let in" only for somebody who was told what a direct line between two PCs means.
QList<DesktopNote::Answer> knockAnswers()
{
    QList<DesktopNote::Answer> out{ { kNotNow, Together::tr("Not now") } };
    if (Worlds::toldDirect())
        out.append({ kLetIn, Together::tr("Let in") });
    return out;
}

// A question that is over is not among the knocks any more, and an answer to it does nothing.
void answerFromNote(const QString& knockId, const QString& answer)
{
    if (answer == kNotNow)
        Worlds::get()->answerKnock(knockId, false);
    else if (answer == kLetIn && Worlds::toldDirect())
        Worlds::get()->answerKnock(knockId, true);
}

QString knockDetail()
{
    return Together::tr("They can't join until you accept. With a friend in it, the game no longer pauses when you open the menu.");
}

}  // namespace

void Together::noticeKnock(const QString& knockId, const QString& who)
{
    Notices::Notice n;
    n.key = kKnockNotice + knockId;
    n.act = Notices::Act::Answer;
    n.weight = Notices::Weight::Now;
    n.title = tr("%1 asks to join your world").arg(who);
    n.detail = knockDetail();
    n.person = who;
    n.button = tr("Let in");
    n.action = str("together.letIn");
    n.other = tr("Not now");
    n.otherAction = str("together.turnAway");
    n.page = str("friends");
    for (const Worlds::Knock& one : Worlds::get()->knocks()) {
        if (one.id == knockId)
            n.until = one.expires;
    }
    // The card over every page has it while Portal is in front. "Let in" is only on the desktop for somebody who was told
    // what a direct line between two PCs means.
    n.ownCard = n.evenPlaying = n.passing = true;
    n.answerable = Worlds::toldDirect();
    NoticeCentre::tell(n);
}

// On the way into a friend's world Portal has a question. Its window is open by then, so this only brings the player there.
void Together::noticeJoin(const QString& title, const QString& detail)
{
    Notices::Notice n;
    n.key = kJoinNotice;
    n.stamp = Worlds::get()->visit().host + QString::number(QDateTime::currentMSecsSinceEpoch());
    n.act = Notices::Act::Answer;
    n.weight = Notices::Weight::Now;
    n.title = title;
    n.detail = detail;
    n.person = Worlds::get()->visit().name;
    n.button = tr("Show");
    n.page = str("friends");
    n.ownCard = n.evenPlaying = n.passing = true;
    NoticeCentre::tell(n);
}

void Together::answered(const QString& action, const QString& key)
{
    if (!action.startsWith(QLatin1String("together.")) || !mine())
        return;
    const QString about = key.section(QLatin1Char('.'), 1);
    if (action == QLatin1String("together.accept"))
        acceptInvite(about);
    else if (action == QLatin1String("together.decline"))
        declineInvite(about);
    else if (action == QLatin1String("together.letIn"))
        letIn(about);
    else if (action == QLatin1String("together.turnAway"))
        turnAway(about);
}

// ---------------------------------------------------------------------------
// The account

bool Together::available() const
{
    return Service::available();
}

bool Together::enabled() const
{
    return available() && APPLICATION->settings()->get("PortalAccountEnabled").toBool();
}

void Together::setEnabled(bool enabled)
{
    if (available())
        Service::get()->setEnabled(enabled);
}

QString Together::state() const
{
    if (!available())
        return str("off");
    switch (Service::get()->state()) {
        case Service::State::NoAccount:
            return str("noAccount");
        case Service::State::Connecting:
            return str("connecting");
        case Service::State::SignedIn:
            return str("signedIn");
        case Service::State::Failed:
            return str("failed");
        case Service::State::Off:
            break;
    }
    return str("off");
}

bool Together::signedIn() const
{
    return available() && Service::get()->signedIn();
}

QString Together::problem() const
{
    return available() ? Service::get()->problem() : QString();
}

bool Together::accountStale() const
{
    return available() && Service::get()->accountStale();
}

bool Together::outdated() const
{
    return available() && Service::get()->outdated();
}

QString Together::downForAll() const
{
    return available() ? Service::get()->downForAll() : QString();
}

bool Together::introduced() const
{
    return APPLICATION->settings()->get("PortalAccountIntroduced").toBool() || enabled();
}

bool Together::unmentioned() const
{
    if (!available() || introduced() || APPLICATION->settings()->get("PortalAccountTold").toBool())
        return false;
    const MinecraftAccountPtr account = APPLICATION->accounts() ? APPLICATION->accounts()->defaultAccount() : nullptr;
    return account && account->accountType() == AccountType::MSA && account->hasProfile();
}

bool Together::untold() const
{
    return signedIn() && !APPLICATION->settings()->get("PortalAccountTold").toBool();
}

void Together::mentioned()
{
    if (APPLICATION->settings()->get("PortalAccountTold").toBool())
        return;
    APPLICATION->settings()->set("PortalAccountTold", true);
    for (Together* one : std::as_const(keeping().windows))
        emit one->accountChanged();
}

QString Together::name() const
{
    return available() ? Service::get()->name() : QString();
}

QString Together::uuid() const
{
    return available() ? PortalSocial::dashedUuid(Service::get()->id()) : QString();
}

QVariantMap Together::shown() const
{
    if (!online() || prefs().value(str("presence")).toString() == QLatin1String("nobody"))
        return { { str("state"), str("offline") } };
    const Service* service = Service::get();
    const PortalAccount::Game game = service->playing();
    if (game.valid() && APPLICATION->settings()->get("ShowWhatIPlay").toBool())
        return { { str("state"), str("playing") }, { str("playing"), game.name } };
    return { { str("state"), service->away() ? str("away") : str("online") } };
}

bool Together::online() const
{
    return available() && Service::get()->online();
}

// ---------------------------------------------------------------------------
// What follows the account to another PC

namespace {

// About the person, not the PC: no folders, no memory, no Java, no window size, no scale.
// Update automatically is not here: it belongs to this PC, shared with its installer.
const char* const kKept[] = { "language",    "updateChannel",   "doubleClickAction", "closeWhenGameStarts", "theme",
                              "accent",      "reduceMotion",    "libraryView",         "libraryCovers",     "cardSize",            "consoleMode",
                              "discordPresence", "discordDetail", "showPlaying",       "optimizeResourcePacks", "tellWorldMods", "snow" };

// The tests of Portal that following `wanted` brings and following `now` does not.
QStringList missingTests(const QString& now, const QString& wanted)
{
    static const QString named = QStringLiteral("tests:");
    if (now == QLatin1String("beta") || !wanted.startsWith(named))
        return {};
    QStringList there = wanted.mid(named.size()).split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (now.startsWith(named)) {
        for (const QString& test : now.mid(named.size()).split(QLatin1Char(',')))
            there.removeAll(test);
    }
    return there;
}
bool moreTests(const QString& now, const QString& wanted)
{
    return (wanted == QLatin1String("beta") && now != wanted) || !missingTests(now, wanted).isEmpty();
}

// What other people see of you, and which builds this PC takes. Another PC of the account may make these
// stricter here without a word. Wider is only ever chosen on the PC it applies to: whoever holds a sign-in
// somewhere else must not be able to switch on, from there, what is shown from here.
bool widens(const QByteArray& name, const QVariant& now, const QVariant& wanted)
{
    if (name == "showPlaying" || name == "discordPresence" || name == "tellWorldMods")
        return wanted.toBool() && !now.toBool();
    if (name == "discordDetail")
        return wanted.toString() == QLatin1String("pack") && now.toString() == QLatin1String("minecraft");
    if (name == "updateChannel")
        return moreTests(now.toString(), wanted.toString());
    return false;
}

}  // namespace

void Together::startKeeping()
{
    // One for the launcher, from its start. It reads and applies through whichever window's settings are there:
    // they are the same store in every window, and with no window open it waits.
    if (keeping().sync || !Service::available())
        return;
    {
        keeping().sync = new PortalAccount::AccountSync(Service::get(), Service::get());
        keeping().sync->setEnabled(APPLICATION->settings()->get("PortalKeepSettings").toBool());
        // Whether you test Portal is known once the account answered, which can be after its settings came.
        connect(Service::get(), &Service::meChanged, keeping().sync, [] { askToWiden(); });

        PortalAccount::AccountSync::Source source;
        source.key = str("settings");
        source.ofThisPc = true;
        source.ready = [] { return !keeping().settings.isNull(); };
        source.read = [] {
            QJsonObject out;
            if (!keeping().settings)
                return out;
            for (const char* name : kKept) {
                const QVariant value = keeping().settings->property(name);
                if (!value.isValid())
                    continue;
                // A colour travels as its name.
                out.insert(QString::fromLatin1(name), value.userType() == QMetaType::QColor ? QJsonValue(value.toString()) : QJsonValue::fromVariant(value));
            }
            return out;
        };
        source.apply = [](const QJsonObject& changed) {
            if (!keeping().settings)
                return;
            if (keeping().widenFor != Service::get()->id()) {
                keeping().widenFor = Service::get()->id();
                keeping().widen = {};
            }
            for (auto it = changed.begin(); it != changed.end(); ++it) {
                const QByteArray name = it.key().toLatin1();
                // Only what this build keeps: a newer one may keep more.
                if (std::none_of(std::begin(kKept), std::end(kKept), [&](const char* known) { return name == known; }))
                    continue;
                if (widens(name, keeping().settings->property(name.constData()), it.value().toVariant())) {
                    keeping().widen.insert(it.key(), it.value());
                    continue;
                }
                keeping().widen.remove(it.key());
                keeping().settings->setProperty(name.constData(), it.value().toVariant());
            }
            askToWiden();
        };

        // Your own packs: the whole list is one small document, one field for each pack. Saved on
        // purpose, so they are kept whether or not the settings are.
        PortalAccount::AccountSync::Source packs;
        packs.key = str("packs");
        packs.always = true;
        packs.read = [] { return PackShelf::all(); };
        packs.apply = [](const QJsonObject& changed) { PackShelf::takeIn(changed); };
        // Only once the account has the list this PC has, and this PC every other PC's: then the
        // notes no pack points at any more can go, and none of another PC's is among them.
        connect(keeping().sync, &PortalAccount::AccountSync::sent, Service::get(), [](const QString& key, bool changed) {
            Service* at = Service::get();
            // Only after this PC changed the list: with nothing sent, nothing can have lost its last pack here.
            if ((key != QLatin1String("packs") && key != QLatin1String("wardrobe")) || !changed || !at->signedIn())
                return;
            const QJsonObject all = PackShelf::all();
            QJsonArray kept;
            for (auto it = all.begin(); it != all.end(); ++it) {
                const QString blob = it.value().toObject().value(str("blob")).toString();
                if (!blob.isEmpty())
                    kept.append(blob);
            }
            for (const QString& file : WardrobeFollow::files())
                kept.append(file);
            // With nothing kept there is nothing to tidy, and an empty list must never be read as "drop all".
            // Tidying waits for the next round of what can wait; a newer list replaces this one.
            if (!kept.isEmpty()) {
                at->box().setNote(at->id(), str("later:keep"), kept);
                PortalAccount::Later::get()->nudge();
            }
        });
        PortalAccount::Later::Section keep;
        keep.name = str("keep");
        keep.take = [](const QString& account) { return Service::get()->box().note(account, str("later:keep")); };
        keep.done = [](const QString& account, const QJsonValue& sent, const QJsonValue& answer) {
            if (PortalAccount::Later::notNow(answer.toObject().value(str("error")).toString()))
                return;
            // A newer list that was made while this one was out goes next time.
            if (Service::get()->box().note(account, str("later:keep")) == sent)
                Service::get()->box().setNote(account, str("later:keep"), QJsonValue());
        };
        PortalAccount::Later::get()->add(keep);
        // While the service is busy, a burst of changed settings goes after five quiet minutes instead of four seconds.
        connect(PortalAccount::Later::get(), &PortalAccount::Later::paceChanged, Service::get(), [] {
            if (!keeping().sync)
                return;
            const bool calm = PortalAccount::Later::get()->pace() == PortalAccount::Later::Pace::Normal;
            keeping().sync->setPace(calm ? 4000 : 5 * 60 * 1000, calm ? 60 * 1000 : 30 * 60 * 1000);
        });
        keeping().sync->add(source);
        keeping().sync->add(packs);

        // With every window closed (the game runs, the launcher waits behind it) somebody at the door is still said.
        connect(Worlds::get(), &Worlds::knocked, Service::get(), [](const QString& id, const QString& who) {
            if (!keeping().windows.isEmpty())
                return;
            static DesktopNote* note = nullptr;
            if (!note) {
                note = new DesktopNote(Service::get());
                connect(note, &DesktopNote::pressed, Service::get(), [] {
                    note->takeBack();
                    APPLICATION->showMainWindow();
                });
                connect(note, &DesktopNote::answered, Service::get(), &answerFromNote);
                connect(Worlds::get(), &Worlds::knockOver, note, [](const QString& over) { note->takeBack(over); });
            }
            note->show(tr("%1 asks to join your world").arg(who), knockDetail(), id, knockAnswers());
        });
        // A launcher that ended in the middle of a visit left its way in behind, and that leads nowhere.
        VisitServers::get().takeAll();
    }
}

void Together::keep(const PortalAccount::AccountSync::Source& source)
{
    startKeeping();
    if (keeping().sync)
        keeping().sync->add(source);
}

void Together::kept(const QString& key)
{
    if (keeping().sync)
        keeping().sync->touched(key);
}

void Together::asFound(const QString& key)
{
    if (keeping().sync)
        keeping().sync->asFound(key);
}

void Together::keepWithAccount()
{
    if (!m_window || !m_window->settings())
        return;
    QObject* settings = m_window->settings();
    startKeeping();
    if (!keeping().sync)
        return;

    connect(Service::get(), &Service::stateChanged, this, &Together::packsChanged);
    const QMetaObject* meta = settings->metaObject();
    const QMetaMethod touched = metaObject()->method(metaObject()->indexOfMethod("settingTouched()"));
    for (const char* name : kKept) {
        const int index = meta->indexOfProperty(name);
        if (index < 0 || !meta->property(index).hasNotifySignal())
            continue;
        connect(settings, meta->property(index).notifySignal(), this, touched, Qt::UniqueConnection);
    }
    connect(keeping().sync, &PortalAccount::AccountSync::applied, this, [this](const QString& key, int fields) {
        if (!mine() || key != QLatin1String("settings") || fields <= 0)
            return;
        Notices::Notice n;
        n.key = str("settings.arrived");
        n.stamp = QDate::currentDate().toString(Qt::ISODate);
        n.act = Notices::Act::See;
        n.weight = Notices::Weight::Soon;
        n.icon = str("settings");
        n.title = tr("Got your settings from another PC");
        n.detail = tr("They were newer than the ones here. Folders, memory and Java were not changed.");
        n.button = tr("Settings");
        n.page = str("settings");
        n.until = QDateTime::currentMSecsSinceEpoch() + 7 * 24 * 3600 * 1000LL;
        NoticeCentre::tell(n);
    });
    // No window's settings were being read (none was open yet, or that one was closed): go on with these.
    if (!keeping().settings) {
        keeping().settings = settings;
        keeping().sync->back(str("settings"));
    }
}

// ---------------------------------------------------------------------------
// Your own packs on your other PCs

QVariantList Together::packs() const
{
    QVariantList out;
    if (!signedIn())
        return out;
    const QJsonObject mine = Service::get()->box().note(Service::get()->id(), str("packs:here")).toObject();
    const QJsonObject all = PackShelf::all();
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QJsonObject entry = it.value().toObject();
        if (entry.value(str("blob")).toString().isEmpty() || m_forgetting.contains(it.key()))
            continue;
        QVariantMap one = entry.toVariantMap();
        one.insert(str("key"), it.key());
        one.insert(str("loaderName"), PortalAccount::loaderTitle(entry.value(str("loader")).toString()));
        const QString instanceId = mine.value(it.key()).toString();
        one.insert(str("instanceId"), m_library && m_library->itemFor(instanceId) ? instanceId : QString());
        out.append(one);
    }
    std::stable_sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value(str("name")).toString().compare(b.toMap().value(str("name")).toString(), Qt::CaseInsensitive) < 0;
    });
    return out;
}

void Together::setPackBusy(const QString& what)
{
    if (what == m_packBusy)
        return;
    m_packBusy = what;
    emit packsChanged();
}

void Together::savePack(const QString& instanceId)
{
    if (!signedIn() || !m_packBusy.isEmpty())
        return;
    setPackBusy(instanceId);
    PackShelf::get()->save(instanceId, [self = QPointer<Together>(this)](const PackShelf::Saved& saved) {
        if (!self)
            return;
        self->setPackBusy({});
        if (!saved.ok) {
            self->toast(str("error"), tr("That instance was not saved to your account"), saved.why);
            return;
        }
        self->toast(str("success"), tr("%1 was saved to your account").arg(saved.name),
                    saved.leftOut > 0 ? tr("%n file(s) can't be downloaded from a site, so they stay on this PC. You can get everything else on another PC.", nullptr, saved.leftOut)
                                      : tr("On your other PC it is in the library, under On your account."));
    });
}

void Together::forgetPack(const QString& key)
{
    if (!signedIn() || !PackShelf::all().contains(key) || m_forgetting.contains(key))
        return;
    // Gone from the list at once, and from the account a few seconds later: until then Undo costs nothing, and the
    // files kept with the account are still there to come back to.
    const QString name = PackShelf::all().value(key).toObject().value(str("name")).toString();
    m_forgetting.insert(key, Service::get()->id());
    emit packsChanged();
    if (m_app)
        m_app->toastAction(str("info"), tr("%1 was removed from your account").arg(name), tr("Nothing on this PC was removed."), tr("Undo"), str("together.undoForget:") + key);
    // longer than the toast stays up, also when it waits its turn behind another or the pointer rests on it
    QTimer::singleShot(20 * 1000, this, [this, key] { finishForget(key); });
}

void Together::finishForget(const QString& key)
{
    const QString account = m_forgetting.take(key);
    // Undone, or another account was switched to meanwhile: its packs are not this one's to remove.
    if (account.isEmpty() || !signedIn() || Service::get()->id() != account)
        return;
    // An empty entry, newer than the pack: it goes on every PC.
    PackShelf::store({ { key, QJsonObject{ { str("gone"), true }, { str("at"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()) } } } });
    emit packsChanged();
}

Together::~Together()
{
    if (Service::available())
        disconnect(PackShelf::get(), nullptr, this, nullptr);
    // A pack still waiting for its Undo to run out goes now, when the window closes or Portal quits: the person asked for it.
    for (auto it = m_forgetting.cbegin(); it != m_forgetting.cend(); ++it) {
        if (signedIn() && Service::get()->id() == it.value())
            PackShelf::store({ { it.key(), QJsonObject{ { str("gone"), true }, { str("at"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()) } } } });
    }
}

void Together::fetchPack(const QString& key, const std::function<void(const QString& file, const QString& name)>& then)
{
    const QJsonObject entry = PackShelf::all().value(key).toObject();
    const QString blob = entry.value(str("blob")).toString();
    if (!signedIn() || blob.isEmpty()) {
        then({}, {});
        return;
    }
    const QString name = entry.value(str("name")).toString();
    const QString account = Service::get()->id();
    Service::get()->call(this, "GET", str("/files/") + blob, {}, [this, name, account, then](const Reply& reply) {
        // Another account was switched to while it was fetched: one person's pack is not handed to the next.
        if (account != Service::get()->id()) {
            then({}, name);
            return;
        }
        // The note is a pack's list of files; the reply already read it.
        if (!reply.ok || !reply.body.contains(str("files"))) {
            toast(str("error"), tr("%1 could not be downloaded").arg(name), reply.ok ? tr("The saved copy could not be read.") : reply.message);
            then({}, name);
            return;
        }
        const QString folder = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
        // Earlier fetches have long been read by the New instance window; a day is more than any of them needs.
        const QFileInfoList old = QDir(folder).entryInfoList({ str("portal-pack-*.mrpack") }, QDir::Files);
        for (const QFileInfo& one : old) {
            if (one.lastModified().secsTo(QDateTime::currentDateTime()) > 24 * 60 * 60)
                QFile::remove(one.absoluteFilePath());
        }
        const QString zip = QDir(folder).filePath(str("portal-pack-%1.mrpack").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        MMCZip::ArchiveWriter writer(zip);
        if (!writer.open() || !writer.addFile(str("modrinth.index.json"), QJsonDocument(reply.body).toJson(QJsonDocument::Compact)) || !writer.close()) {
            toast(str("error"), tr("%1 could not be downloaded").arg(name), tr("A file could not be written to the temporary folder."));
            then({}, name);
            return;
        }
        then(zip, name);
    });
}

void Together::getPack(const QString& key)
{
    if (!signedIn() || !m_packBusy.isEmpty())
        return;
    setPackBusy(key);
    fetchPack(key, [this](const QString& file, const QString& name) {
        setPackBusy({});
        if (!file.isEmpty())
            emit packFetched(file, name);
    });
}

// ---- the instances of the other PCs, in the library

void Together::bringPack(const QString& key)
{
    if (!signedIn() || m_wanted.contains(key) || key == m_making || m_wanted.size() >= kMostWanted)
        return;
    m_wanted.append(key);
    lookAtOthers();
    nextWanted();
}

void Together::nextWanted()
{
    // One at a time: the library makes one instance after another, and one of the player's own goes first.
    if (m_wanted.isEmpty() || !m_making.isEmpty() || !m_library || m_library->creating())
        return;
    if (!signedIn()) {
        m_wanted.clear();
        lookAtOthers();
        return;
    }
    m_making = m_wanted.takeFirst();
    lookAtOthers();
    fetchPack(m_making, [this](const QString& file, const QString& name) {
        if (file.isEmpty() || !m_library) {
            m_making.clear();
            lookAtOthers();
            QTimer::singleShot(0, this, &Together::nextWanted);
            return;
        }
        // Something else began in the meantime: this one waits its turn again.
        if (m_library->creating()) {
            m_wanted.prepend(std::exchange(m_making, QString()));
            lookAtOthers();
            return;
        }
        m_madeByLibrary = true;
        m_library->create({ { str("from"), str("file") }, { str("file"), file }, { str("name"), name } });
    });
}

void Together::lookAtOthers()
{
    QVariantList out;
    // Until the instances have been read, every one of them would look like one that is missing here.
    if (signedIn() && m_library && m_library->loaded()) {
        const QJsonObject mine = PackShelf::here();
        const QJsonObject got = Service::get()->box().note(Service::get()->id(), str("packs:got")).toObject();
        const QJsonObject all = PackShelf::all();
        for (auto it = all.begin(); it != all.end(); ++it) {
            const QJsonObject entry = it.value().toObject();
            // Saved from this PC it is not another PC's, also when the instance has been deleted here since.
            if (entry.value(str("blob")).toString().isEmpty() || m_forgetting.contains(it.key()) || mine.contains(it.key()))
                continue;
            if (m_library->itemFor(got.value(it.key()).toString()))
                continue;
            const QString name = entry.value(str("name")).toString();
            bool here = false;
            for (Listed* listed : m_library->items()) {
                if (listed->name().compare(name, Qt::CaseInsensitive) == 0 && (listed->mcVersion().isEmpty() || listed->mcVersion() == entry.value(str("minecraft")).toString()))
                    here = true;
            }
            // While it is being made it stays where it was pressed.
            if (here && it.key() != m_making)
                continue;
            const QString pack = entry.value(str("pack")).toString();
            const QString type = pack.section(QLatin1Char(':'), 0, 0);
            const QString project = pack.section(QLatin1Char(':'), 1, 1);
            QString picture;
            if (!project.isEmpty()) {
                m_library->packArt()->want(type, project);
                const PackArt::Answer answer = m_library->packArt()->answer(type, project);
                const QString address = answer.icon.isEmpty() ? answer.picture : answer.icon;
                if (!address.isEmpty())
                    picture = Discovery::imageUrl(address);
            }
            QStringList left;
            for (const QJsonValue& one : entry.value(str("left")).toArray())
                left.append(one.toString());
            out.append(QVariantMap{ { str("key"), it.key() },
                                    { str("name"), name },
                                    { str("minecraft"), entry.value(str("minecraft")).toString() },
                                    { str("loaderName"), PortalAccount::loaderTitle(entry.value(str("loader")).toString()) },
                                    { str("mods"), entry.value(str("mods")).toInt() },
                                    { str("left"), left },
                                    { str("device"), entry.value(str("device")).toString() },
                                    { str("picture"), picture },
                                    { str("played"), entry.value(str("played")).toDouble() },
                                    { str("state"), it.key() == m_making ? str("making") : m_wanted.contains(it.key()) ? str("waiting") : QString() } });
        }
        std::stable_sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) { return a.toMap().value(str("played")).toDouble() > b.toMap().value(str("played")).toDouble(); });
    }
    if (out == m_others)
        return;
    m_others = out;
    emit otherPacksChanged();
}

bool Together::broughtPack(const QString& instanceId) const
{
    if (m_madeByLibrary)
        return true;
    if (!signedIn())
        return false;
    const QJsonObject got = Service::get()->box().note(Service::get()->id(), str("packs:got")).toObject();
    return std::any_of(got.begin(), got.end(), [&instanceId](const QJsonValueConstRef& one) { return one.toString() == instanceId; });
}

bool Together::packsFull() const
{
    return signedIn() && PackShelf::full();
}

void Together::settingTouched()
{
    if (keeping().sync)
        keeping().sync->touched(str("settings"));
}

bool Together::keepSettings() const
{
    return available() && APPLICATION->settings()->get("PortalKeepSettings").toBool();
}

void Together::setKeepSettings(bool keep)
{
    if (!available() || keep == keepSettings())
        return;
    APPLICATION->settings()->set("PortalKeepSettings", keep);
    if (keep)
        PortalAccount::PlayLedger::count(str("sync.on"));
    if (keeping().sync)
        keeping().sync->setEnabled(keep, true);
    emit accountChanged();
}

QVariantMap Together::prefs() const
{
    return available() ? Service::get()->me().value(str("prefs")).toObject().toVariantMap() : QVariantMap();
}

QVariantMap Together::modrinth() const
{
    if (!available())
        return {};
    for (const auto& value : Service::get()->me().value(str("links")).toArray()) {
        const QJsonObject link = value.toObject();
        if (link.value(str("provider")).toString() == QLatin1String("modrinth"))
            return { { str("name"), link.value(str("name")).toString() }, { str("imported"), link.value(str("imported")).toDouble() > 0 } };
    }
    return {};
}

QVariantList Together::waitingFor() const
{
    QVariantList out;
    if (!available())
        return out;
    for (const PortalAccount::Imported& one : Service::get()->people().imported())
        out.append(QVariantMap{ { str("provider"), one.provider }, { str("remote"), one.remote }, { str("name"), one.name } });
    return out;
}

QVariantList Together::blocked() const
{
    QVariantList out;
    if (!available())
        return out;
    for (const PortalAccount::Request& one : Service::get()->people().blocked())
    {
        // A deleted account leaves only its ID behind in a block.
        const QString known = Service::get()->nameFor(one.id);
        out.append(QVariantMap{ { str("userId"), one.id }, { str("name"), known.isEmpty() ? tr("Minecraft player") : known }, { str("uuid"), PortalSocial::dashedUuid(one.id) } });
    }
    return out;
}

void Together::retry()
{
    if (available())
        Service::get()->retry();
}

void Together::setPref(const QString& key, const QVariant& value)
{
    if (!signedIn())
        return;
    Service::get()->setPref(this, key, QJsonValue::fromVariant(value), [this](const Reply& reply) {
        if (!reply.ok)
            toast(str("error"), tr("That was not changed"), reply.message);
    });
}

QString Together::helpAnswer() const
{
    if (!available())
        return {};
    const QJsonValue answer = PortalAccount::PlayStats::get()->helpAnswer();
    return !answer.isBool() ? QString() : answer.toBool() ? str("yes") : str("no");
}

bool Together::helpKnown() const
{
    return available() && PortalAccount::PlayStats::get()->helpKnown();
}

bool Together::helpWaiting() const
{
    return available() && PortalAccount::PlayStats::get()->helpWaiting();
}

void Together::answerHelp(bool on, bool named)
{
    if (available())
        PortalAccount::PlayStats::get()->answerHelp(on, named);
}

QString Together::namesAnswer() const
{
    if (!available())
        return {};
    const QJsonValue answer = PortalAccount::PlayStats::get()->namesAnswer();
    return !answer.isBool() ? QString() : answer.toBool() ? str("yes") : str("no");
}

bool Together::namesUntold() const
{
    return signedIn() && PortalAccount::PlayStats::get()->namesUnasked() && !Service::get()->box().note(Service::get()->id(), str("names:told")).toBool();
}

void Together::namesTold()
{
    if (!signedIn())
        return;
    Service::get()->box().setNote(Service::get()->id(), str("names:told"), true);
    for (Together* one : std::as_const(keeping().windows))
        emit one->accountChanged();
}

bool Together::helpUntold() const
{
    if (!signedIn() || !helpKnown() || !helpAnswer().isEmpty())
        return false;
    // Not "help:told", the note of launchers up to 2.3.2: they said that nothing is sent without an answer.
    return !Service::get()->box().note(Service::get()->id(), str("help:shown")).toBool();
}

bool Together::helpGrown() const
{
    if (!signedIn() || helpAnswer() != QLatin1String("yes"))
        return false;
    return !PortalAccount::PlayLedger::told(Service::get()->box(), Service::get()->id());
}

void Together::helpTold()
{
    if (!available())
        return;
    // Seen in the setup before anybody had signed in, it was still put to whoever sits here.
    const QString who = Service::get()->id();
    Service::get()->box().setNote(who.isEmpty() ? str("pc") : who, str("help:shown"), true);
    for (Together* one : std::as_const(keeping().windows))
        emit one->accountChanged();
}

void Together::answerNames(bool on)
{
    if (available())
        PortalAccount::PlayStats::get()->answerNames(on);
}

void Together::setHeld(const QString& state, const QVariantList& held)
{
    ++m_heldTurn;
    m_heldState = state;
    m_held = held;
    emit heldChanged();
}

void Together::lookUpHeld()
{
    if (!signedIn() || m_heldState == QLatin1String("looking"))
        return;
    setHeld(str("looking"), m_held);
    struct Look {
        QHash<QString, QJsonObject> found;
        int left = 0;
        bool failed = false;
    };
    auto look = std::make_shared<Look>();
    // The same four places the website's own page asks.
    const QStringList paths{ str("/friends"), str("/me/sessions"), str("/sync"), str("/stats") };
    look->left = static_cast<int>(paths.size());
    for (const QString& path : paths) {
        Service::get()->call(this, "GET", path, {}, [this, look, path, turn = m_heldTurn](const Reply& reply) {
            look->failed = look->failed || !reply.ok;
            look->found.insert(path, reply.body);
            if (--look->left > 0 || turn != m_heldTurn)
                return;
            if (look->failed)
                setHeld(str("failed"));
            else
                setHeld(str("known"), PortalAccount::heldWords(Service::get()->me(), look->found.value(str("/friends")), look->found.value(str("/me/sessions")),
                                                               look->found.value(str("/sync")), look->found.value(str("/stats"))));
        });
    }
}

void Together::used(const QString& name)
{
    PortalAccount::PlayLedger::count(name);
}

void Together::fixTried(const QString& instanceId)
{
    if (available())
        PortalAccount::PlayStats::get()->fixTried(instanceId);
}

double Together::usualStart(int mods, const QString& loader)
{
    if (helpAnswer() != QLatin1String("yes"))
        return 0;
    if (!m_startsAsked) {
        m_startsAsked = true;
        Service::get()->call(this, "GET", str("/stats/starts"), {}, [this](const Reply& reply) {
            if (!reply.ok) {
                m_startsAsked = false;  // asked again the next time somebody looks
                return;
            }
            m_starts = reply.body;
            m_startsKnown++;
            emit startsKnownChanged();
        });
    }
    // The step a number is in: the last one that begins at or below it.
    const auto step = [this](const QString& of, int value) {
        const QJsonArray from = m_starts.value(of).toArray();
        int at = 0;
        for (int i = 0; i < from.size(); i++) {
            if (value >= from.at(i).toInt())
                at = i;
        }
        return at;
    };
    const int ramGb = static_cast<int>(std::round(HardwareInfo::totalRamMiB() / 1024.0));
    const QString key = str("%1 %2 %3").arg(step(str("ram"), ramGb)).arg(step(str("mods"), mods)).arg(loader.isEmpty() ? str("vanilla") : loader.toLower());
    return m_starts.value(str("seconds")).toObject().value(key).toDouble();
}

void Together::searched(const QString& where, const QString& before, const QString& now)
{
    PortalAccount::PlayLedger::searched(where, before, now);
}

void Together::signOutOthers()
{
    if (!signedIn())
        return;
    Service::get()->signOutOthers(this, [this](const Reply& reply) {
        if (reply.ok)
            toast(str("success"), tr("Signed out everywhere else"), tr("Other PCs sign in again automatically the next time Portal opens there with your Minecraft account."));
        else
            toast(str("error"), tr("The others are still signed in"), reply.message);
    });
}

void Together::downloadEverything()
{
    if (!signedIn() || m_copying)
        return;
    m_copying = true;
    m_copyFile.clear();
    emit copyChanged();
    const QString account = Service::get()->id();
    Service::get()->fetch(this, str("/me/export"), [this, account](const Reply& reply, const QByteArray& bytes) {
        m_copying = false;
        const QString failed = tr("Your data was not downloaded");
        if (!reply.ok || account != Service::get()->id()) {
            emit copyChanged();
            toast(str("error"), failed, reply.message);
            return;
        }
        // It comes in pieces; one that ends early has no last brace.
        if (!bytes.trimmed().endsWith('}')) {
            emit copyChanged();
            toast(str("error"), failed, tr("It did not arrive whole. Try again."));
            return;
        }
        QString folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        if (folder.isEmpty())
            folder = QDir::homePath();
        QDir().mkpath(folder);
        const QString base = str("Portal account %1 %2").arg(FS::RemoveInvalidFilenameChars(name(), QLatin1Char('-')), QDate::currentDate().toString(Qt::ISODate));
        QString path = QDir(folder).filePath(base + str(".json"));
        for (int n = 2; QFileInfo::exists(path) && n < 1000; ++n)
            path = QDir(folder).filePath(str("%1 (%2).json").arg(base).arg(n));
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            emit copyChanged();
            toast(str("error"), failed, tr("It could not be saved in %1: %2").arg(QDir::toNativeSeparators(folder), file.errorString()));
            return;
        }
        m_copyFile = path;
        emit copyChanged();
        if (m_app)
            m_app->toastAction(str("success"), tr("Everything Portal keeps about you is saved"), QDir::toNativeSeparators(path), tr("Show in folder"), str("library.reveal:") + path);
    });
}

void Together::deleteAccount(const QString& typed)
{
    if (!signedIn())
        return;
    m_deleting = true;
    Service::get()->call(this, "DELETE", str("/me"), { { str("name"), typed.trimmed() } }, [this, id = Service::get()->id()](const Reply& reply) {
        // No answer, or a fault on the way: it may have been done all the same, and nothing brings an account back.
        if (reply.status == 0 || reply.status == 500) {
            if (m_deleting)
                toast(str("warning"), tr("It is not certain that your account was deleted"),
                      tr("Portal did not confirm it. If your account is gone, you are signed out here in a moment. If you are still signed in then, try again."));
            return;
        }
        // it was heard already that the account is gone
        if (!std::exchange(m_deleting, false))
            return;
        if (!reply.ok) {
            toast(str("error"), tr("Your Portal account was not deleted"), reply.message);
            return;
        }
        // The account is new to this PC when Portal is switched on again: nothing is expected to be there still.
        Service::get()->box().setNote(id, str("known"), QJsonValue());
        Service::get()->box().setNote(id, str("door"), QJsonValue());
        // Off, or the launcher would make a new one right away.
        Service::get()->setEnabled(false);
        saidGoodbye();
    });
}

void Together::saidGoodbye()
{
    toast(str("success"), tr("Your Portal account was deleted"), tr("Nothing was removed from this PC, and your Minecraft account is untouched."));
    emit accountDeleted();
}

void Together::forgetStats()
{
    if (!signedIn())
        return;
    Service::get()->call(this, "DELETE", str("/stats"), {}, [this](const Reply& reply) {
        // What still waited to be sent goes too, or it would be back with the next session.
        if (reply.ok)
            PortalAccount::PlayStats::get()->forget();
        if (reply.ok)
            YearBackend::forget(Service::get()->id());
        if (reply.ok)
            toast(str("success"), tr("Your play statistics were deleted"), tr("Nothing about your worlds on this PC was changed."));
        else
            toast(str("error"), tr("Your statistics were not removed"), reply.message);
    });
}

// Letters and digits only, as the website shows them, with or without the dash.
static QString webCode(const QString& typed)
{
    QString code;
    for (const QChar c : typed.toUpper()) {
        if ((c >= QLatin1Char('A') && c <= QLatin1Char('Z')) || (c >= QLatin1Char('0') && c <= QLatin1Char('9')))
            code.append(c);
    }
    return code;
}

bool Together::looksLikeWebCode(const QString& typed) const
{
    return webCode(typed).size() == 8;
}

void Together::approveWebCode(const QString& typed)
{
    if (!signedIn() || !looksLikeWebCode(typed))
        return;
    Service::get()->call(this, "POST", str("/auth/web/approve"), { { str("code"), webCode(typed) } }, [this](const Reply& reply) {
        if (reply.ok)
            toast(str("success"), tr("That browser is signed in"), tr("Go back to your browser. You can sign it out under Other PCs."));
        else if (reply.error == QLatin1String("no_code"))
            toast(str("warning"), tr("That code doesn't work"), tr("Codes last five minutes. Check it, or get a new one on the website."));
        else
            toast(str("error"), tr("The browser was not signed in"), reply.message);
        emit webCodeAnswered(reply.ok);
    });
}

// The account's copy shares more than this PC does (set on another PC, or left here by somebody else using this one).
// Said once for each such choice; nothing changes here without a yes.
void Together::askToWiden()
{
    Service* service = Service::get();
    // What waits is of the account it came with: somebody else who signs in here is not asked about it.
    if (keeping().widen.isEmpty() || keeping().windows.isEmpty() || !service->signedIn() || keeping().widenFor != service->id())
        return;
    QJsonObject asked = service->box().note(service->id(), str("sync:asked")).toObject();
    QStringList what;
    bool early = false;
    for (auto it = keeping().widen.begin(); it != keeping().widen.end();) {
        const QJsonValue wanted = it.value();
        if (asked.value(it.key()) == wanted) {
            it = keeping().widen.erase(it);
            continue;
        }
        // Without the Tester badge it changes nothing, so there is nothing to ask. With it, it is asked then.
        const bool builds = it.key() == QLatin1String("updateChannel");
        if (builds && !service->me().value(str("tester")).toBool()) {
            ++it;
            continue;
        }
        asked.insert(it.key(), wanted);
        if (it.key() == QLatin1String("showPlaying"))
            what.append(tr("friends see what you play"));
        else if (it.key() == QLatin1String("discordPresence"))
            what.append(tr("Discord shows that you play"));
        else if (it.key() == QLatin1String("discordDetail"))
            what.append(tr("Discord shows what you play"));
        else if (it.key() == QLatin1String("tellWorldMods"))
            what.append(tr("friends who join your world can see its mods"));
        else if (builds)
            early = true;
        ++it;
    }
    if (what.isEmpty() && !early)
        return;
    service->box().setNote(service->id(), str("sync:asked"), asked);
    Together* one = keeping().windows.first();
    if (one->m_app && early) {
        // Asked once, and gone after a few seconds: short enough to be read whole beside the button in a small window.
        const QString now = keeping().settings ? keeping().settings->property("updateChannel").toString() : QString();
        const QStringList tests = missingTests(now, keeping().widen.value(str("updateChannel")).toString());
        const QString test = tests.size() == 1 && tests.first() != QLatin1String("beta") ? tests.first() : QString();
        const QString ask = !test.isEmpty()                      ? tr("Test %1 here too?").arg(test.at(0).toUpper() + test.mid(1))
                            : now.startsWith(QLatin1String("tests:")) ? tr("Test the same versions here?")
                                                                 : tr("Get early versions here too?");
        one->m_app->toastAction(str("info"), ask, tr("It's already on for your other PC."), tr("Turn on"), str("together.early"));
    }
    if (one->m_app && !what.isEmpty())
        one->m_app->toastAction(str("info"), tr("This PC shares less than your account does"),
                                tr("On your account, %1. This PC keeps its own settings unless you change them.").arg(QLocale().createSeparatedList(what)), tr("Do the same here"),
                                str("together.widen"));
}

// `early`: the versions of Portal, which are asked about on their own; else everything besides.
void Together::widenNow(bool early)
{
    if (!keeping().settings)
        return;
    QJsonObject wanted;
    for (const QString& key : keeping().widen.keys()) {
        if ((key == QLatin1String("updateChannel")) == early)
            wanted.insert(key, keeping().widen.take(key));
    }
    if (!Service::get()->signedIn() || Service::get()->id() != keeping().widenFor)
        return;
    // "Here too": what this PC tests already stays.
    const QString now = keeping().settings->property("updateChannel").toString();
    const QString there = wanted.value(str("updateChannel")).toString();
    if (!moreTests(now, there))
        wanted.remove(str("updateChannel"));  // chosen in Settings while the question was up
    const QStringList more = missingTests(now, there);
    if (!more.isEmpty() && now.startsWith(QLatin1String("tests:")))
        wanted.insert(str("updateChannel"), now + QLatin1Char(',') + more.join(QLatin1Char(',')));
    for (auto it = wanted.begin(); it != wanted.end(); ++it)
        keeping().settings->setProperty(it.key().toLatin1().constData(), it.value().toVariant());
}

void Together::openWebsite()
{
    if (!signedIn())
        return;
    Service::get()->call(this, "POST", str("/auth/web/ticket"), {}, [this](const Reply& reply) {
        const QUrl url(reply.body.value(str("url")).toString());
        // The link signs a browser in. It is opened only when it leads to Portal's own website.
        if (!reply.ok || !Service::ownSite(url))
            toast(str("error"), tr("The website could not be opened"), reply.message);
        else if (m_app)
            m_app->openExternal(url.toString());
    });
}

// ---------------------------------------------------------------------------
// Friends from elsewhere

void Together::setBringing(const QString& what)
{
    if (m_bringing == what)
        return;
    m_bringing = what;
    emit bringingChanged();
}

void Together::connectModrinth()
{
    if (!signedIn() || !m_bringing.isEmpty())
        return;
    // connected again by hand: linking by itself is allowed again too
    QStringList declined = APPLICATION->settings()->get("PortalModrinthDeclined").toStringList();
    if (declined.removeAll(Service::get()->id()) > 0)
        APPLICATION->settings()->set("PortalModrinthDeclined", declined);
    const QString token = ModrinthShared::token();
    if (token.isEmpty()) {
        // Nobody is signed in to Modrinth on this PC yet: that first, then back here once.
        auto* friends = m_window ? m_window->findChild<Friends*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
        if (!friends)
            return;
        m_connectAfterSignIn = true;
        if (!m_watchingPacks) {
            m_watchingPacks = true;
            connect(friends, &Friends::packSessionChanged, this, [this] {
                if (!m_connectAfterSignIn || ModrinthShared::token().isEmpty())
                    return;
                m_connectAfterSignIn = false;
                connectModrinth();
            });
        }
        friends->signIn();
        return;
    }
    m_connectAfterSignIn = false;
    setBringing(str("modrinth"));
    Service::get()->call(this, "PUT", str("/links/modrinth"), { { str("token"), token } }, [this, token](const Reply& linked) {
        if (!linked.ok) {
            setBringing({});
            toast(str("error"), tr("Modrinth was not connected"), linked.message);
            return;
        }
        // Portal keeps no Modrinth sign-in: it is sent once more for the friends list, used and thrown away.
        Service::get()->call(this, "POST", str("/links/modrinth/import"), { { str("token"), token } }, [this](const Reply& reply) {
            setBringing({});
            Service::get()->refreshMe();
            Service::get()->refreshPeople();
            // already brought over, on another PC or earlier: connected is all there was left to do
            if (reply.ok || reply.error == QLatin1String("imported"))
                toast(str("success"), tr("Modrinth is connected"), reply.ok ? tr("Friends who connect theirs will show up in your list.") : QString());
            else
                toast(str("warning"), tr("Modrinth is connected, without your friends"), reply.message);
        });
    });
}

void Together::linkModrinthByItself()
{
    if (!mine() || !signedIn() || !m_bringing.isEmpty() || ModrinthShared::token().isEmpty())
        return;
    const QJsonObject& me = Service::get()->me();
    if (me.isEmpty())
        return;
    // already linked, here or on another PC
    for (const QJsonValue& link : me.value(str("links")).toArray())
        if (link.toObject().value(str("provider")).toString() == QLatin1String("modrinth"))
            return;
    const QString account = Service::get()->id();
    if (account.isEmpty() || m_autoLinkTried.contains(account) ||
        APPLICATION->settings()->get("PortalModrinthDeclined").toStringList().contains(account))
        return;
    m_autoLinkTried.insert(account);
    connectModrinth();
}

void Together::disconnectModrinth()
{
    if (!signedIn())
        return;
    // undone on purpose: not linked again by itself on this PC
    QStringList declined = APPLICATION->settings()->get("PortalModrinthDeclined").toStringList();
    if (!declined.contains(Service::get()->id())) {
        declined.append(Service::get()->id());
        APPLICATION->settings()->set("PortalModrinthDeclined", declined);
    }
    Service::get()->call(this, "DELETE", str("/links/modrinth"), {}, [this](const Reply& reply) {
        Service::get()->refreshMe();
        if (!reply.ok)
            toast(str("error"), tr("Modrinth is still connected"), reply.message);
    });
}

void Together::forgetWaiting(const QString& provider, const QString& remote)
{
    if (!signedIn())
        return;
    const QString path = str("/friends/imported/%1/%2").arg(provider, QString::fromLatin1(QUrl::toPercentEncoding(remote)));
    Service::get()->call(this, "DELETE", path, {}, [](const Reply&) { Service::get()->refreshPeople(); });
}

void Together::bringMinecraftFriends()
{
    if (!signedIn() || !m_bringing.isEmpty())
        return;
    const MinecraftAccountPtr account = APPLICATION->accounts()->defaultAccount();
    if (!account || account->accessToken().isEmpty())
        return;
    setBringing(str("minecraft"));
    const QString asked = Service::get()->id();
    QNetworkRequest request(QUrl(str("https://api.minecraftservices.com/friends")));
    request.setRawHeader("Authorization", "Bearer " + account->accessToken().toUtf8());
    request.setTransferTimeout(20 * 1000);
    QNetworkReply* reply = APPLICATION->network()->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, asked] {
        reply->deleteLater();
        // The list is this Minecraft account's. Another one was switched to meanwhile: its Portal account does not get it.
        if (!signedIn() || Service::get()->id() != asked) {
            setBringing({});
            return;
        }
        QJsonArray people;
        QJsonObject names;
        for (const auto& value : QJsonDocument::fromJson(reply->readAll()).object().value(str("friends")).toArray()) {
            // as many as the service takes in one go
            if (people.size() >= 200)
                break;
            const QJsonObject one = value.toObject();
            const QString id = PortalSocial::plainUuid(one.value(str("profileId")).toString());
            const QString name = one.value(str("name")).toString();
            if (!id.isEmpty() && !name.isEmpty()) {
                people.append(QJsonObject{ { str("id"), id } });
                names.insert(id, name);
            }
        }
        // Portal takes no name on this PC's word. Until Mojang has vouched for one to it, the request shows the
        // name Minecraft's own list gave here.
        Service::get()->rememberNames(names);
        if (reply->error() != QNetworkReply::NoError || people.isEmpty()) {
            setBringing({});
            if (reply->error() != QNetworkReply::NoError)
                toast(str("error"), tr("Your Minecraft friends could not be read"), tr("Minecraft's services did not answer. Try again in a few minutes."));
            else
                toast(str("info"), tr("Your Minecraft friends list is empty"), tr("You can add friends in Minecraft itself."));
            return;
        }
        Service::get()->call(this, "POST", str("/friends/minecraft"), { { str("friends"), people } }, [this](const Reply& answer) {
            setBringing({});
            if (!answer.ok) {
                toast(str("error"), tr("Your Minecraft friends were not added"), answer.message);
                return;
            }
            Service::get()->refreshPeople();
            const int sent = answer.body.value(str("sent")).toInt();
            const int friends = answer.body.value(str("friends")).toInt();
            if (sent + friends == 0)
                toast(str("info"), tr("You already have all your Minecraft friends here"));
            else
                toast(str("success"), tr("Sent requests to %n of your Minecraft friends", nullptr, sent + friends),
                      friends > 0 ? tr("%n of them are in your list already.", nullptr, friends) : tr("They'll show up in your list once they accept."));
        });
    });
}

void Together::block(const QString& userId, const QString& name)
{
    if (!signedIn())
        return;
    Worlds::get()->sendAway(userId);
    Worlds::get()->parted(userId);
    Service::get()->call(this, "PUT", str("/blocks/") + userId, {}, [this, name](const Reply& reply) {
        Service::get()->refreshPeople();
        if (reply.ok)
            toast(str("success"), tr("%1 is blocked").arg(name), tr("They can't see you, send you requests or join you. They won't be told."));
        else
            toast(str("error"), tr("%1 was not blocked").arg(name), reply.message);
    });
}

void Together::unblock(const QString& userId)
{
    if (signedIn())
        Service::get()->call(this, "DELETE", str("/blocks/") + userId, {}, [](const Reply&) { Service::get()->refreshPeople(); });
}

// ---------------------------------------------------------------------------
// The world here

QString Together::audience() const
{
    return available() ? Worlds::audience() : str("off");
}

void Together::setAudience(const QString& audience)
{
    if (!available() || audience == Worlds::audience())
        return;
    // Friends come in without another question from here on, so this is the moment to say what that means.
    if (audience == QLatin1String("friends") && !toldDirect([this, audience] { setAudience(audience); }))
        return;
    Worlds::setAudience(audience);
}

QVariantMap Together::world() const
{
    if (!available())
        return { { str("here"), false } };
    const Worlds::Here here = Worlds::get()->here();
    QVariantList people;
    if (here.playing) {
        for (const PortalAccount::Person& one : Service::get()->people().friends())
            people.append(QVariantMap{ { str("id"), one.id }, { str("name"), one.name }, { str("uuid"), PortalSocial::dashedUuid(one.id) }, { str("chosen"), here.choice.people.contains(one.id) } });
        std::stable_sort(people.begin(), people.end(), [](const QVariant& a, const QVariant& b) {
            return a.toMap().value(str("name")).toString().compare(b.toMap().value(str("name")).toString(), Qt::CaseInsensitive) < 0;
        });
    }
    return { { str("here"), here.playing },
             { str("instance"), here.instance },
             { str("known"), here.key.known() },
             { str("shared"), !here.key.shared.isEmpty() },
             { str("who"), here.choice.who },
             { str("own"), here.own },
             { str("cannot"), here.cannot },
             { str("title"), here.title },
             { str("people"), people } };
}

void Together::chooseWorld(const QString& who)
{
    if (!available())
        return;
    const Worlds::Here here = Worlds::get()->here();
    if (!here.playing || (here.choice.who == who && here.own))
        return;
    // Somebody may come in without another question from here on, so this is the moment to say what that means.
    if ((who == QLatin1String("friends") || who == QLatin1String("list")) && !toldDirect([this, who] { chooseWorld(who); }))
        return;
    // A new list begins with whoever is in the world: choosing it throws nobody out.
    QSet<QString> people = here.choice.people;
    if (who == QLatin1String("list")) {
        for (const Worlds::Guest& one : Worlds::get()->guests())
            people.insert(one.id);
    }
    Worlds::get()->chooseHere(who, people);
}

void Together::pickForWorld(const QString& userId, bool on)
{
    if (!available() || !Service::get()->people().find(userId))
        return;
    const Worlds::Here here = Worlds::get()->here();
    if (!here.playing || here.choice.who != QLatin1String("list") || here.choice.people.contains(userId) == on)
        return;
    QSet<QString> people = here.choice.people;
    if (on)
        people.insert(userId);
    else
        people.remove(userId);
    Worlds::get()->chooseHere(str("list"), people);
}

bool Together::hosting() const
{
    return available() && Worlds::get()->hosting();
}

bool Together::worldsShut() const
{
    return available() && !Worlds::get()->canOpen();
}

QString Together::hostingInstance() const
{
    return available() ? Worlds::get()->hostingInstance() : QString();
}

QVariantList Together::guests() const
{
    QVariantList out;
    if (!available())
        return out;
    for (const Worlds::Guest& one : Worlds::get()->guests())
        out.append(QVariantMap{ { str("id"), one.id }, { str("name"), one.name }, { str("uuid"), PortalSocial::dashedUuid(one.id) }, { str("here"), one.here },
                                { str("getting"), one.getting }, { str("looking"), one.looking }, { str("playing"), one.playing }, { str("been"), one.been }, { str("line"), lineMap(one.line) } });
    return out;
}

QVariantList Together::invited() const
{
    QVariantList out;
    if (!available())
        return out;
    using Is = Worlds::Invited::Is;
    for (const Worlds::Invited& one : Worlds::get()->invited()) {
        const PortalAccount::Person* person = Service::get()->people().find(one.who);
        const bool busy = person && person->state == PortalAccount::Person::State::Playing;
        out.append(QVariantMap{ { str("id"), one.who },
                                { str("name"), one.name },
                                { str("uuid"), PortalSocial::dashedUuid(one.who) },
                                { str("is"), one.is == Is::Coming ? str("coming") : one.is == Is::Declined ? str("no") : one.is == Is::Silent ? str("silent") : busy ? str("busy") : str("sent") } });
    }
    return out;
}

void Together::takeInviteBack(const QString& userId)
{
    if (available())
        Worlds::get()->takeInviteBack(userId);
}

bool Together::canJoinWorlds()
{
    return Worlds::canJoin();
}

QVariantList Together::knocks() const
{
    QVariantList out;
    if (!available())
        return out;
    for (const Worlds::Knock& one : Worlds::get()->knocks())
        out.append(QVariantMap{ { str("id"), one.id }, { str("who"), one.who }, { str("name"), one.name }, { str("uuid"), PortalSocial::dashedUuid(one.who) },
                                { str("at"), static_cast<double>(one.at) }, { str("expires"), static_cast<double>(one.expires) }, { str("first"), one.first } });
    return out;
}

// Before the first direct line between two PCs it is said once what that means; then what was asked for goes on.
bool Together::toldDirect(std::function<void()> then)
{
    if (Worlds::toldDirect())
        return true;
    m_afterTold = std::move(then);
    emit tellDirect();
    return false;
}

void Together::directUnderstood()
{
    Worlds::setToldDirect();
    if (const auto then = std::exchange(m_afterTold, {}))
        then();
}

void Together::letIn(const QString& knockId)
{
    if (!available() || !toldDirect([this, knockId] { letIn(knockId); }))
        return;
    Worlds::get()->answerKnock(knockId, true);
}

void Together::turnAway(const QString& knockId)
{
    if (available())
        Worlds::get()->answerKnock(knockId, false);
}

void Together::sendAway(const QString& userId)
{
    if (available())
        Worlds::get()->sendAway(userId);
}

void Together::inviteToWorld(const QString& userId, const QString& name)
{
    // They come straight in when they accept: what a direct line means is said before the invite goes out.
    if (!hosting() || !toldDirect([this, userId, name] { inviteToWorld(userId, name); }))
        return;
    Worlds::get()->invite(userId, [self = QPointer<Together>(this), name] {
        if (self)
            self->toast(str("success"), tr("Invited %1").arg(name), tr("They'll join right away when they accept."));
    });
}

// ---------------------------------------------------------------------------
// A friend's world

QVariantMap Together::visit() const
{
    if (!available())
        return { { str("step"), QString() } };
    const Worlds::Visit& visit = Worlds::get()->visit();
    const PortalAccount::Person* host = Service::get()->people().find(visit.host);
    const bool openAgain = visit.step == Worlds::Visit::Step::Over && host && host->join != PortalAccount::Person::Join::No;
    return { { str("step"), QString::fromLatin1(stepWord(visit.step)) },
             { str("host"), visit.host },
             { str("name"), visit.name },
             { str("uuid"), visit.host.isEmpty() ? QString() : PortalSocial::dashedUuid(visit.host) },
             { str("game"), gameMap(visit.game) },
             { str("instanceId"), visit.instanceId },
             { str("address"), visit.address },
             { str("byHand"), visit.byHand },
             { str("left"), visit.left },
             { str("line"), lineMap(visit.line) },
             { str("problem"), visit.problem },
             { str("listed"), visit.listed },
             { str("waitsUntil"), static_cast<double>(visit.waitsUntil) },
             { str("spent"), static_cast<double>(visit.spent) },
             { str("why"), visit.why == Worlds::Visit::Why::Crashed ? str("crashed") : visit.why == Worlds::Visit::Why::Lost ? str("lost") : str("closed") },
             { str("goesBack"), visit.backUntil > 0 },
             { str("open"), openAgain } };
}

void Together::tellWhenOpen()
{
    if (!available())
        return;
    const QString who = Worlds::get()->visit().name;
    Worlds::get()->tellWhenOpen();
    toast(str("info"), tr("Portal tells you once when %1's world is open again").arg(who));
}

QVariantList Together::again() const
{
    QVariantList out;
    if (!available())
        return out;
    for (const QString& id : Worlds::get()->again()) {
        if (const PortalAccount::Person* person = Service::get()->people().find(id))
            out.append(QVariantMap{ { str("id"), id }, { str("name"), person->name } });
    }
    return out;
}

void Together::openAgain()
{
    if (available() && toldDirect([this] { openAgain(); }))
        Worlds::get()->openAgain();
}

QVariantMap Together::keepGoing() const
{
    if (!available() || !signedIn())
        return {};
    const auto offer = Worlds::get()->keepGoing();
    if (!offer)
        return {};
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(offer->world.instance);
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    // Gone since, kept going together already, or an instance that is only there for trying a pack out.
    const auto together = PortalAccount::Keeper::get()->in(offer->world.instance);
    const bool already = std::any_of(together.cbegin(), together.cend(), [&](const PortalAccount::Keeper::Shown& one) { return one.folder == offer->world.folder; });
    if (!minecraft || already || ModrinthShared::isTestVersion(minecraft->instanceRoot()) ||
        !QFileInfo::exists(QDir(minecraft->worldDir()).filePath(offer->world.folder + str("/level.dat"))))
        return {};
    QVariantList people;
    for (const QString& id : offer->people) {
        if (const PortalAccount::Person* person = Service::get()->people().find(id))
            people.append(QVariantMap{ { str("id"), id }, { str("name"), person->name } });
    }
    return { { str("instance"), offer->world.instance }, { str("folder"), offer->world.folder }, { str("name"), offer->name.isEmpty() ? offer->world.folder : offer->name }, { str("people"), people } };
}

void Together::keepGoingDone()
{
    if (available())
        Worlds::get()->keepGoingDone();
}

void Together::notAgain()
{
    if (available())
        Worlds::get()->notAgain();
}

QVariantList Together::invites() const
{
    QVariantList out;
    if (!available())
        return out;
    for (const PortalAccount::Invite& one : Service::get()->people().invites(QDateTime::currentMSecsSinceEpoch())) {
        // on the way in already, or in
        if (one.kind == QLatin1String("world") && Worlds::get()->onTheWayTo(one.from))
            continue;
        out.append(QVariantMap{ { str("id"), one.id },
                                { str("from"), one.from },
                                { str("name"), one.name },
                                { str("uuid"), PortalSocial::dashedUuid(one.from) },
                                { str("kind"), one.kind },
                                { str("game"), gameMap(one.game) },
                                { str("expires"), static_cast<double>(one.expires) } });
    }
    return out;
}

QList<PortalAccount::Candidate> Together::candidates() const
{
    QList<PortalAccount::Candidate> out = Worlds::instances();
    if (!m_library)
        return out;
    for (PortalAccount::Candidate& one : out) {
        if (!one.game.minecraft.isEmpty())
            continue;
        // Its components were not loaded in this run; the library read its version file when it listed it.
        const InstanceItem* item = m_library->itemFor(one.id);
        if (!item || !item->versionKnown() || item->mcVersion().isEmpty())
            continue;
        one.game.minecraft = item->mcVersion();
        const QString loader = item->loader().toLower().remove(QLatin1Char(' '));
        one.game.loader = loader == QLatin1String("vanilla") ? QString() : loader;
        one.game.loaderVersion = item->loaderVersion();
    }
    return out;
}

QVariantList Together::choices(const QVariantMap& game) const
{
    const PortalAccount::Game wanted = readGame(game);
    QList<PortalAccount::Candidate> here;
    for (const PortalAccount::Candidate& one : candidates()) {
        if (one.game.minecraft == wanted.minecraft)
            here.append(one);
    }
    QVariantList out;
    // Best first: whatever wins is taken out and the rest compared again.
    while (!here.isEmpty()) {
        const PortalAccount::Match match = PortalAccount::matchInstance(wanted, here);
        if (match.id.isEmpty())
            break;
        // the very version of the pack, and not only the pack
        const bool exact = !wanted.pack.isEmpty() && std::any_of(here.cbegin(), here.cend(), [&](const PortalAccount::Candidate& one) { return one.id == match.id && one.game.pack == wanted.pack; });
        here.removeIf([&](const PortalAccount::Candidate& one) { return one.id == match.id; });
        const InstanceItem* item = m_library->itemFor(match.id);
        if (!item)
            continue;
        using Fit = PortalAccount::Match::Fit;
        out.append(QVariantMap{ { str("instanceId"), match.id },
                                { str("name"), item->name() },
                                { str("icon"), item->icon() },
                                { str("loader"), item->loader() },
                                { str("fit"), match.fit == Fit::Pack ? str("pack") : match.fit == Fit::Loader ? str("loader") : str("version") },
                                { str("exact"), exact },
                                { str("sure"), match.sure } });
    }
    return out;
}

void Together::join(const QString& userId)
{
    // Out to the title screen with the line still open: a running game can only be told the way.
    if (available() && Worlds::get()->visit().left && Worlds::get()->onTheWayTo(userId)) {
        const QString host = Worlds::get()->visit().name;
        if (Worlds::get()->visit().listed)
            toast(str("info"), tr("%1's world is in Minecraft's server list").arg(host), tr("In Minecraft: Multiplayer, %1's world.").arg(host));
        else
            copyAddress();
        return;
    }
    const PortalAccount::Person* person = available() ? Service::get()->people().find(userId) : nullptr;
    if (!person || person->join == PortalAccount::Person::Join::No || Worlds::get()->onTheWayTo(userId))
        return;
    if (!toldDirect([this, userId] { join(userId); }))
        return;
    // With nothing that fits as well: the friend's launcher says what the world runs, and what is missing can be got
    // then. Only when it does not say, the person is asked.
    const PortalAccount::Match match = PortalAccount::matchInstance(person->game, candidates());
    Worlds::get()->join(userId, match.id, match.sure);
}

void Together::joinWith(const QString& userId, const QString& instanceId)
{
    if (!available() || !toldDirect([this, userId, instanceId] { joinWith(userId, instanceId); }))
        return;
    // Asked while the way is open already.
    if (const Worlds::Visit& visit = Worlds::get()->visit(); visit.step == Worlds::Visit::Step::Matching && visit.host == userId)
        Worlds::get()->goWith(userId, instanceId);
    else
        Worlds::get()->join(userId, instanceId, true);
}

void Together::joinAgain()
{
    if (!available())
        return;
    const QString host = Worlds::get()->visit().host;
    const QString name = Worlds::get()->visit().name;
    const QString instanceId = Worlds::get()->visit().instanceId;
    const bool sure = Worlds::get()->visit().sure;
    const PortalAccount::Person* person = Service::get()->people().find(host);
    if (!person || person->join == PortalAccount::Person::Join::No) {
        Worlds::get()->leave();
        toast(str("info"), tr("%1's world cannot be joined right now").arg(name), tr("They closed it or stopped playing. Join shows on their name when it is open again."));
        return;
    }
    if (m_library->byId(instanceId))
        Worlds::get()->join(host, instanceId, sure);
    else
        join(host);
}

void Together::acceptInvite(const QString& inviteId, const QString& instanceId)
{
    if (!signedIn())
        return;
    const QList<PortalAccount::Invite> all = Service::get()->people().invites(QDateTime::currentMSecsSinceEpoch());
    const auto at = std::find_if(all.begin(), all.end(), [&](const PortalAccount::Invite& one) { return one.id == inviteId; });
    if (at == all.end()) {
        toast(str("info"), tr("That invite has expired"));
        emit peopleChanged();
        return;
    }
    const PortalAccount::Invite invite = *at;
    if (invite.kind == QLatin1String("world") && !toldDirect([this, inviteId, instanceId] { acceptInvite(inviteId, instanceId); }))
        return;
    if (invite.kind != QLatin1String("pack")) {
        QString chosen = instanceId;
        bool sure = true;
        if (chosen.isEmpty()) {
            const PortalAccount::Match match = PortalAccount::matchInstance(invite.game, candidates());
            chosen = match.id;
            sure = match.sure;
        }
        // A world, and nothing else: the game is never started at an address a friend's launcher named.
        if (invite.kind == QLatin1String("world"))
            Worlds::get()->acceptInvite(invite, chosen, sure);
        return;
    }
    Service::get()->ask(this, { { str("t"), str("invite.accept") }, { str("id"), invite.id } }, [this, invite](const Reply& reply) {
        Service::get()->inviteAnswered(invite.id, reply);
        const QString pack = reply.body.value(str("game")).toObject().value(str("pack")).toString();
        if (reply.ok && pack.startsWith(QLatin1String("share:")))
            emit packInviteAccepted(pack.mid(6));
        else
            toast(str("error"), tr("The pack could not be opened"), reply.message);
    });
}

void Together::declineInvite(const QString& inviteId)
{
    if (!signedIn())
        return;
    Service::get()->ask(this, { { str("t"), str("invite.decline") }, { str("id"), inviteId } }, [this, inviteId](const Reply& reply) {
        Service::get()->inviteAnswered(inviteId, reply);
        // Still on the list: they hear why. Gone from it, there is nothing left to say.
        const QList<PortalAccount::Invite> left = Service::get()->people().invites(QDateTime::currentMSecsSinceEpoch());
        if (!reply.ok && std::any_of(left.begin(), left.end(), [&](const PortalAccount::Invite& one) { return one.id == inviteId; }))
            toast(str("error"), tr("Could not decline the invite"), reply.message);
    });
}

// The way into the friend's world is open and this is what it runs.
void Together::compareMods(const PortalAccount::WorldMods& world)
{
    if (!mine())
        return;
    const Worlds::Visit& visit = Worlds::get()->visit();
    JoinMods* mods = JoinMods::of(m_window);
    if (!mods)
        return;
    m_comparingFor = visit.host;
    JoinMods::Way way;
    way.friendId = visit.host;
    way.friendName = visit.name;
    way.friendUuid = PortalSocial::dashedUuid(visit.host);
    way.instanceId = visit.instanceId;
    way.go = [host = visit.host](const QString& instanceId) { Worlds::get()->goWith(host, instanceId); };
    way.back = [host = visit.host] {
        if (Worlds::get()->visit().host == host && Worlds::get()->visit().step == Worlds::Visit::Step::Matching)
            Worlds::get()->leave();
    };
    way.getting = [](int percent) { Worlds::get()->getting(percent); };
    way.sure = visit.sure;
    way.asks = [this, name = visit.name](bool mods) {
        if (mods)
            noticeJoin(tr("%1's world runs mods you don't have").arg(name), tr("Open Portal to see them and get them."));
        else
            noticeJoin(tr("One question before you join %1").arg(name), tr("Open Portal to answer it."));
    };
    mods->look(way, world);
}

QString Together::minecraftAccount()
{
    const AccountList* accounts = APPLICATION->accounts();
    for (int i = 0; accounts && i < accounts->count(); i++) {
        const MinecraftAccountPtr account = accounts->at(i);
        if (account && account->profileId().remove(QLatin1Char('-')).toLower() == Service::get()->id())
            return account->internalId();
    }
    return {};
}

// The link to the friend is up and waits on this PC; the game goes there as to any server.
void Together::startGame(const QString& instanceId, const QString& address)
{
    if (!mine())
        return;
    InstanceItem* item = m_library->itemFor(instanceId);
    if (!item) {
        Worlds::get()->startFailed(instanceId, tr("The instance that was chosen is not in your library any more."));
        return;
    }
    // The friend's side lets in the Minecraft name this Portal account goes by and nobody else. The game is
    // started as that account, whatever the instance would use by itself.
    const QString accountId = minecraftAccount();
    if (accountId.isEmpty()) {
        Worlds::get()->startFailed(instanceId, tr("The Minecraft account you use with Portal is not in the launcher any more. Add it again in Settings, then join."));
        return;
    }
    disconnect(m_startWatch);
    m_library->launch(item, { { str("server"), address }, { str("accountId"), accountId } });
    // A start that comes to nothing (no account, cancelled, a crash on the way) ends the visit too.
    m_started = item;
    m_startWatch = connect(item, &InstanceItem::launchEndChanged, this, [this] {
        if (!m_started || m_started->launchEnd().isEmpty() || m_started->running())
            return;
        disconnect(m_startWatch);
        // Before the game was up it is a start that failed, and the card says why and offers another try.
        // After that it is the game having been closed, which the visit hears of by itself, for the instance it
        // is in: this watch is on the last game started from here, and that may be another visit's by now.
        if (Worlds::get()->visit().step == Worlds::Visit::Step::Starting && Worlds::get()->visit().instanceId == m_started->instanceId())
            Worlds::get()->startFailed(m_started->instanceId(), m_started->launchEndDetail(), m_started->launchEnd() == QLatin1String("cancelled"));
    });
}

void Together::leave()
{
    if (available())
        Worlds::get()->leave();
}

void Together::copyAddress()
{
    const QString address = available() ? Worlds::get()->visit().address : QString();
    if (address.isEmpty())
        return;
    QGuiApplication::clipboard()->setText(address);
    toast(str("success"), tr("Address copied"), tr("In Minecraft: Multiplayer, Direct Connection, paste, Join Server."));
}

bool Together::openPack(const QVariantMap& game)
{
    const QStringList parts = game.value(str("pack")).toString().split(QLatin1Char(':'));
    if (!m_app)
        return false;
    const QString key = Discovery::packKey(game.value(str("pack")).toString());
    if (key.isEmpty())
        return false;
    // The version the friend plays, not the newest: a world only takes who has the same mods.
    emit m_app->navigateRequested(str("discover"), { { str("projectId"), key },
                                                    { str("type"), str("modpack") },
                                                    { str("projectTab"), str("versions") },
                                                    { str("pick"), !parts.value(2).isEmpty() },
                                                    { str("pickVersion"), parts.value(2) } });
    return true;
}

}  // namespace Portal
