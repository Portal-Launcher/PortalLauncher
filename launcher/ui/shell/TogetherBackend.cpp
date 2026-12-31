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
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cmath>

#include "Application.h"
#include "DesktopNote.h"
#include "FriendsBackend.h"
#include "HardwareInfo.h"
#include "InstanceItem.h"
#include "JoinMods.h"
#include "SettingsBackend.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "discover/DiscoverMatch.h"
#include "minecraft/auth/AccountList.h"
#include "InstanceList.h"
#include "archive/ArchiveReader.h"
#include "archive/ArchiveWriter.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "modplatform/modrinth/ModrinthPackExportTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "portalaccount/AccountSync.h"
#include "portalaccount/HeldWords.h"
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

QJsonObject allPacks()
{
    Service* at = Service::get();
    return at->signedIn() ? at->box().note(at->id(), str("packs:all")).toObject() : QJsonObject();
}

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
    });
    connect(service, &Service::welcomed, this, &Together::welcomed);
    // Modrinth signed in before or after the Portal account: either way it is linked once /me has answered.
    connect(service, &Service::meChanged, this, &Together::linkModrinthByItself);
    connect(ModrinthShared::SessionNotifier::get(), &ModrinthShared::SessionNotifier::sessionChanged, this, &Together::linkModrinthByItself);
    keepWithAccount();
    connect(service, &Service::heard, this, [this](const QJsonObject& message) {
        if (!mine())
            return;
        const QString kind = message.value(str("t")).toString();
        const QString from = message.value(str("name")).toString();
        if (kind == QLatin1String("invite")) {
            const QString what = message.value(str("game")).toObject().value(str("name")).toString();
            if (message.value(str("kind")).toString() == QLatin1String("pack"))
                notice(tr("%1 invites you to their pack").arg(from), what);
            else
                notice(tr("%1 invites you to play").arg(from), what);
        } else if (kind == QLatin1String("request")) {
            notice(tr("%1 wants to be friends").arg(from), tr("Answer on the Friends page in Portal."));
        }
    });

    Worlds* worlds = Worlds::get();
    connect(worlds, &Worlds::hostingChanged, this, &Together::worldChanged);
    connect(worlds, &Worlds::visitChanged, this, [this] {
        // Whatever ended it, the window about its mods has nothing to go to any more.
        if (Worlds::get()->visit().step != Worlds::Visit::Step::Matching && !m_comparingFor.isEmpty()) {
            const QString host = std::exchange(m_comparingFor, {});
            if (auto* mods = JoinMods::of(m_window))
                mods->closed(host);
        }
        emit visitChanged();
    });
    connect(worlds, &Worlds::compareMods, this, &Together::compareMods);
    connect(worlds, &Worlds::chooseInstance, this, [this] {
        if (!mine())
            return;
        const Worlds::Visit& visit = Worlds::get()->visit();
        notice(tr("%1's world is open to you").arg(visit.name), tr("Portal needs to know which instance to start."), true);
        emit chooseInstance(visit.host, visit.name, gameMap(visit.game), QString());
    });
    connect(worlds, &Worlds::knocked, this, [this](const QString&, const QString& who) {
        if (mine())
            notice(tr("%1 asks to join your world").arg(who), tr("Open Portal to accept. They can't join until you do."), true);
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

void Together::notice(const QString& title, const QString& detail, bool alsoWhilePlaying)
{
    // During a game only somebody at the door is worth it, or the answer at a door one waits at; the bell sums the rest up.
    if (!alsoWhilePlaying && !APPLICATION->updatesAreAllowed())
        return;
    // While the launcher is in front its own notices are enough.
    if (QGuiApplication::applicationState() == Qt::ApplicationActive)
        return;
    if (!m_note) {
        m_note = new DesktopNote(this);
        connect(m_note, &DesktopNote::pressed, this, [this] {
            if (m_window)
                m_window->raise();
            if (m_app)
                emit m_app->navigateRequested(str("friends"), {});
        });
    }
    m_note->show(title, detail);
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
        packs.read = [] { return allPacks(); };
        packs.apply = [](const QJsonObject& changed) {
            Service* at = Service::get();
            if (!at->signedIn())
                return;
            QJsonObject all = at->box().note(at->id(), str("packs:all")).toObject();
            for (auto it = changed.begin(); it != changed.end(); ++it)
                all.insert(it.key(), it.value());
            at->box().setNote(at->id(), str("packs:all"), all);
            for (Together* one : std::as_const(keeping().windows))
                emit one->packsChanged();
        };
        // Only once the account has the list this PC has, and this PC every other PC's: then the
        // notes no pack points at any more can go, and none of another PC's is among them.
        connect(keeping().sync, &PortalAccount::AccountSync::sent, Service::get(), [](const QString& key, bool changed) {
            Service* at = Service::get();
            // Only after this PC changed the list: with nothing sent, nothing can have lost its last pack here.
            if (key != QLatin1String("packs") || !changed || !at->signedIn())
                return;
            const QJsonObject all = allPacks();
            QJsonArray kept;
            for (auto it = all.begin(); it != all.end(); ++it) {
                const QString blob = it.value().toObject().value(str("blob")).toString();
                if (!blob.isEmpty())
                    kept.append(blob);
            }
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
        connect(Worlds::get(), &Worlds::knocked, Service::get(), [](const QString&, const QString& who) {
            if (!keeping().windows.isEmpty())
                return;
            static DesktopNote* note = nullptr;
            if (!note) {
                note = new DesktopNote(Service::get());
                connect(note, &DesktopNote::pressed, Service::get(), [] {
                    note->takeBack();
                    APPLICATION->showMainWindow();
                });
            }
            note->show(tr("%1 asks to join your world").arg(who), tr("Open Portal to accept. They can't join until you do."));
            QTimer::singleShot(60 * 1000, note, [] { note->takeBack(); });
        });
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
        if (mine() && key == QLatin1String("settings") && fields > 0)
            toast(str("info"), tr("Got your settings from another PC"), tr("They were newer than the ones here. Folders, memory and Java were not changed."));
    });
    // No window's settings were being read (none was open yet, or that one was closed): go on with these.
    if (!keeping().settings) {
        keeping().settings = settings;
        keeping().sync->back(str("settings"));
    }
}

// ---------------------------------------------------------------------------
// Your own packs on your other PCs

namespace {

// Inside these folders is what a pack is made of; everything else stays on the PC.
bool partOfPack(const QString& relative)
{
    static const QStringList folders = { str("mods"), str("resourcepacks"), str("shaderpacks") };
    const QString top = relative.section(QLatin1Char('/'), 0, 0);
    return folders.contains(top);
}

void storePack(const QString& key, const QJsonObject& entry)
{
    Service* at = Service::get();
    QJsonObject all = allPacks();
    all.insert(key, entry);
    at->box().setNote(at->id(), str("packs:all"), all);
    // The notes nothing points at any more are tidied once the account has this list and this PC has every other PC's.
    if (keeping().sync)
        keeping().sync->touched(str("packs"));
}

}  // namespace

QVariantList Together::packs() const
{
    QVariantList out;
    if (!signedIn())
        return out;
    const QJsonObject mine = Service::get()->box().note(Service::get()->id(), str("packs:here")).toObject();
    const QJsonObject all = allPacks();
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
    MinecraftInstance* instance = APPLICATION->instances() ? APPLICATION->instances()->getInstanceById(instanceId) : nullptr;
    if (!instance)
        return;
    const QDir root(instance->gameRoot());
    // The export leaves out whatever this says yes to.
    const auto leaveOut = [root](const QFileInfo& info) { return !partOfPack(root.relativeFilePath(info.absoluteFilePath())); };
    // The account keeps the list of what the pack is made of, not the files: no archive is written for it.
    auto* task = new ModrinthPackExportTask(instance->name(), str("1"), QString(), false, instance, QString(), leaveOut);
    task->setIndexOnly(true);
    // Whose save this is travels with it: another window may start one for another account meanwhile.
    const QString account = Service::get()->id();
    setPackBusy(instanceId);
    connect(task, &Task::succeeded, this, [this, task, instanceId, account] {
        task->deleteLater();
        packRead(instanceId, account, task->index(), task->leftOut());
    });
    connect(task, &Task::failed, this, [this, task](const QString& reason) {
        task->deleteLater();
        setPackBusy({});
        toast(str("error"), tr("That instance was not saved to your account"), reason);
    });
    connect(task, &Task::aborted, this, [this, task] {
        task->deleteLater();
        setPackBusy({});
    });
    task->start();
}

void Together::packRead(const QString& instanceId, const QString& startedFor, const QByteArray& index, QStringList left)
{
    MinecraftInstance* instance = APPLICATION->instances() ? APPLICATION->instances()->getInstanceById(instanceId) : nullptr;
    const QJsonObject parsed = QJsonDocument::fromJson(index).object();
    // Another account was switched to while the files were looked up: it is not theirs to keep.
    if (signedIn() && Service::get()->id() != startedFor) {
        setPackBusy({});
        return;
    }
    if (!signedIn() || !instance || parsed.isEmpty() || index.size() > 1000 * 1000) {
        setPackBusy({});
        toast(str("error"), tr("That instance was not saved to your account"),
              index.size() > 1000 * 1000 ? tr("Its list of files is too long to save.") : tr("Its contents could not be read."));
        return;
    }
    Service* service = Service::get();
    const QString account = service->id();
    // The same instance saved again replaces its earlier note.
    QJsonObject mine = service->box().note(account, str("packs:here")).toObject();
    QString key;
    for (auto it = mine.begin(); it != mine.end(); ++it) {
        if (it.value().toString() == instanceId)
            key = it.key();
    }
    if (key.isEmpty())
        key = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString blob = QString::fromLatin1(QCryptographicHash::hash(index, QCryptographicHash::Sha256).toHex());
    const PortalAccount::Game game = PortalAccount::gameOf(instance);
    left.sort(Qt::CaseInsensitive);
    while (left.size() > 40)
        left.removeLast();
    const QJsonObject entry{ { str("name"), instance->name() },
                             { str("minecraft"), game.minecraft },
                             { str("loader"), game.loader },
                             { str("loaderVersion"), game.loaderVersion },
                             { str("mods"), parsed.value(str("files")).toArray().size() },
                             { str("left"), QJsonArray::fromStringList(left) },
                             { str("blob"), blob },
                             { str("at"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()) },
                             { str("device"), QSysInfo::prettyProductName().left(40) } };
    service->send(this, "PUT", str("/files/") + blob, "application/octet-stream", index, [this, service, account, key, instanceId, entry](const Reply& reply) {
        setPackBusy({});
        if (!reply.ok || account != service->id()) {
            toast(str("error"), tr("That instance was not saved to your account"), reply.message);
            return;
        }
        QJsonObject here = service->box().note(account, str("packs:here")).toObject();
        here.insert(key, instanceId);
        service->box().setNote(account, str("packs:here"), here);
        storePack(key, entry);
        emit packsChanged();
        const int leftOut = static_cast<int>(entry.value(str("left")).toArray().size());
        toast(str("success"), tr("%1 was saved to your account").arg(entry.value(str("name")).toString()),
              leftOut > 0 ? tr("%n file(s) can't be downloaded from a site, so they stay on this PC. You can get everything else on another PC.", nullptr, leftOut)
                          : tr("Get it on another PC in Settings, under Account."));
    });
}

void Together::forgetPack(const QString& key)
{
    if (!signedIn() || !allPacks().contains(key) || m_forgetting.contains(key))
        return;
    // Gone from the list at once, and from the account a few seconds later: until then Undo costs nothing, and the
    // files kept with the account are still there to come back to.
    const QString name = allPacks().value(key).toObject().value(str("name")).toString();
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
    storePack(key, QJsonObject{ { str("gone"), true }, { str("at"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()) } });
    emit packsChanged();
}

Together::~Together()
{
    // A pack still waiting for its Undo to run out goes now, when the window closes or Portal quits: the person asked for it.
    for (auto it = m_forgetting.cbegin(); it != m_forgetting.cend(); ++it) {
        if (signedIn() && Service::get()->id() == it.value())
            storePack(it.key(), QJsonObject{ { str("gone"), true }, { str("at"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()) } });
    }
}

void Together::getPack(const QString& key)
{
    const QJsonObject entry = allPacks().value(key).toObject();
    const QString blob = entry.value(str("blob")).toString();
    if (!signedIn() || blob.isEmpty() || !m_packBusy.isEmpty())
        return;
    setPackBusy(key);
    const QString name = entry.value(str("name")).toString();
    const QString account = Service::get()->id();
    Service::get()->call(this, "GET", str("/files/") + blob, {}, [this, name, account](const Reply& reply) {
        setPackBusy({});
        // Another account was switched to while it was fetched: one person's pack is not handed to the next.
        if (account != Service::get()->id())
            return;
        // The note is a pack's list of files; the reply already read it.
        if (!reply.ok || !reply.body.contains(str("files"))) {
            toast(str("error"), tr("%1 could not be downloaded").arg(name), reply.ok ? tr("The saved copy could not be read.") : reply.message);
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
            return;
        }
        emit packFetched(zip, name);
    });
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
             { str("problem"), visit.problem } };
}

QVariantList Together::invites() const
{
    QVariantList out;
    if (!available())
        return out;
    for (const PortalAccount::Invite& one : Service::get()->people().invites(QDateTime::currentMSecsSinceEpoch()))
        out.append(QVariantMap{ { str("id"), one.id },
                                { str("from"), one.from },
                                { str("name"), one.name },
                                { str("uuid"), PortalSocial::dashedUuid(one.from) },
                                { str("kind"), one.kind },
                                { str("game"), gameMap(one.game) },
                                { str("expires"), static_cast<double>(one.expires) } });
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
                                { str("sure"), match.sure } });
    }
    return out;
}

void Together::join(const QString& userId)
{
    // Out to the title screen with the line still open: a running game can only be told the way.
    if (available() && Worlds::get()->visit().left && Worlds::get()->onTheWayTo(userId)) {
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
            notice(tr("%1's world runs mods you don't have").arg(name), tr("Open Portal to see them and get them."), true);
        else
            notice(tr("One question before you join %1").arg(name), tr("Open Portal to answer it."), true);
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
