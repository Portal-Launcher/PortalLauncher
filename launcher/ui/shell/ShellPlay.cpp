// SPDX-License-Identifier: GPL-3.0-only
// Play from the new window: what Library::launch and Library::stop do, kept apart from the
// rest of the library. Every question a start asks goes to the window as launchAsked, every
// way it ends comes back to the instance as a launch end, and no widget is ever opened.
#include "ShellLibrary.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <memory>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "CrashJava.h"
#include "FileSystem.h"
#include "FriendsSharing.h"
#include "HardwareInfo.h"
#include "InstanceItem.h"
#include "PlayMods.h"
#include "LaunchController.h"
#include "LaunchMode.h"
#include "NoticesBackend.h"
#include "SettingsStorage.h"
#include "ShellApp.h"
#include "WorldMove.h"
#include "minecraft/InstanceReady.h"
#include "discover/DiscoverMatch.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/launch/MinecraftTarget.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "modplatform/modrinth/shared/ModrinthSharedPublishTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedSyncTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#include "net/Online.h"
#include "playflow/PlayRun.h"
#include "playflow/ProvedMods.h"
#include "settings/SettingsObject.h"
#include "tasks/WorkerTask.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

using PlayFlow::PlayRun;

namespace {

bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

MinecraftAccountPtr accountById(const QString& id)
{
    AccountList* accounts = APPLICATION->accounts();
    for (int i = 0; i < accounts->count(); i++) {
        if (accounts->at(i)->internalId() == id)
            return accounts->at(i);
    }
    return nullptr;
}

QList<MinecraftAccountPtr> usableAccounts()
{
    QList<MinecraftAccountPtr> out;
    AccountList* accounts = APPLICATION->accounts();
    for (int i = 0; i < accounts->count(); i++) {
        const MinecraftAccountPtr account = accounts->at(i);
        const AccountState state = account->accountState();
        if (state != AccountState::Expired && state != AccountState::Disabled && state != AccountState::Gone)
            out.append(account);
    }
    return out;
}

// The account a start of this instance would use: the one asked for, the instance's own,
// the default, or the only one there is. Null when it has to be chosen.
MinecraftAccountPtr accountFor(BaseInstance* instance, const QString& asked)
{
    if (!asked.isEmpty())
        return accountById(asked);
    AccountList* accounts = APPLICATION->accounts();
    // The account stays noted when the instance goes back to the usual one.
    const bool ownAccount = instance && instance->settings()->get("UseAccountForInstance").toBool();
    const QString own = ownAccount ? instance->settings()->get("InstanceAccountId").toString() : QString();
    if (!own.isEmpty()) {
        const int at = accounts->findAccountByProfileId(own);
        if (at >= 0)
            return accounts->at(at);
    }
    if (MinecraftAccountPtr fallback = accounts->defaultAccount())
        return fallback;
    const QList<MinecraftAccountPtr> usable = usableAccounts();
    return usable.size() == 1 ? usable.first() : nullptr;
}

// "Show the game log" in the settings: the Logs tab of the instance comes up. In its own turn, because a page is built for it.
void showLog(const QString& instanceId)
{
    if (!App::current())
        return;
    QMetaObject::invokeMethod(
        App::current(),
        [instanceId] {
            emit App::current()->navigateRequested(QStringLiteral("instance"), QVariantMap{ { "id", instanceId }, { "tab", QStringLiteral("logs") } });
        },
        Qt::QueuedConnection);
}

// The account as Play would meet it (see PlayFlow::Facts::account).
QString accountWord(const MinecraftAccountPtr& account)
{
    if (APPLICATION->accounts()->count() == 0)
        return QStringLiteral("none");
    if (!account)
        return usableAccounts().isEmpty() ? QStringLiteral("none") : QStringLiteral("choose");
    if (account->accountType() == AccountType::Offline)
        return QStringLiteral("ready");
    switch (account->accountState()) {
        case AccountState::Expired:
        case AccountState::Disabled:
        case AccountState::Gone:
            return QStringLiteral("expired");
        case AccountState::Online:
            if (!account->ownsMinecraft())
                return account->shouldRefresh() ? QStringLiteral("check") : QStringLiteral("noGame");
            return account->shouldRefresh() ? QStringLiteral("check") : QStringLiteral("ready");
        default:
            if (!account->ownsMinecraft())
                return account->shouldRefresh() ? QStringLiteral("check") : QStringLiteral("noGame");
            return QStringLiteral("check");
    }
}

}  // namespace

QVariantMap Library::playBlock() const
{
    return m_playBlock;
}

// The one thing worth saying on every Play before it is pressed: the default account cannot play.
void Library::refreshPlayBlock()
{
    PlayFlow::Facts facts;
    const MinecraftAccountPtr account = accountFor(nullptr, QString());
    facts.account = accountWord(account);
    facts.accountName = account ? account->profileName() : QString();
    const PlayFlow::Stop stop = PlayFlow::accountStop(facts);
    QVariantMap next;
    if (!stop.go()) {
        next = QVariantMap{ { "what", stop.what },   { "word", stop.word },         { "title", stop.title },
                            { "detail", stop.detail }, { "fix", stop.fix },         { "fixLabel", stop.fixLabel },
                            { "accountId", account ? account->internalId() : QString() } };
    }
    if (next == m_playBlock)
        return;
    m_playBlock = next;
    emit playBlockChanged();
}

void Library::watchAccounts()
{
    AccountList* accounts = APPLICATION->accounts();
    if (!accounts)
        return;
    const auto again = [this] { refreshPlayBlock(); };
    connect(accounts, &AccountList::listChanged, this, again);
    connect(accounts, &AccountList::defaultAccountChanged, this, again);
    connect(accounts, &AccountList::listActivityChanged, this, again);
    connect(accounts, &QAbstractItemModel::dataChanged, this, again);
    refreshPlayBlock();
}

QVariantMap Library::playAgainAfterUpdate(const QVariantMap& target, const QString& chosenAccount)
{
    QVariantMap again = target;
    if (!chosenAccount.isEmpty())
        again.insert(QStringLiteral("accountId"), chosenAccount);
    again.insert(QStringLiteral("packChecked"), true);
    return again;
}

void Library::press(QObject* object)
{
    InstanceItem* item = cast(object);
    if (!item)
        return;
    // On its way: one more press would ask whether to close it.
    if (item->asideState() == QLatin1String("going"))
        return;
    if (item->asideState() == QLatin1String("aside"))
        launch(object);
    else if (!item->running() && !item->launching())
        launch(object);
    else if (!item->justAsked())
        stop(object);
}

void Library::launchWithoutSandbox(InstanceItem* item)
{
    QVariantMap target = m_playedWith.value(item->instanceId());
    target.insert(QStringLiteral("noSandbox"), true);
    launch(item, target);
}

void Library::launch(QObject* object, const QVariantMap& target)
{
    InstanceItem* item = cast(object);
    if (item && item->asideState() == QLatin1String("aside")) {
        item->noteAsked();
        wakeGame(item, true);
        return;
    }
    if (!item || !item->instance() || item->running() || item->launching() || m_runs.value(item->instanceId()))
        return;
    item->noteAsked();
    const QString instanceId = item->instanceId();
    // Said anew for every start, so one that was called off leaves nothing for the next.
    if (auto* minecraft = dynamic_cast<MinecraftInstance*>(item->instance()))
        minecraft->requestOpenLaunch(target.value(QStringLiteral("noSandbox")).toBool());
    // Files still coming in the background (a new instance): the launch fetches what is missing itself.
    if (item->fetching())
        stopFetching(item);

    // The same pieces the classic window and the command line hand to the launcher.
    MinecraftTarget::Ptr join;
    const QString server = target.value(QStringLiteral("server")).toString().trimmed();
    const QString world = target.value(QStringLiteral("world")).toString();
    if (!server.isEmpty())
        join = std::make_shared<MinecraftTarget>(MinecraftTarget::parse(server, false));
    else if (!world.isEmpty())
        join = std::make_shared<MinecraftTarget>(MinecraftTarget::parse(world, true));
    const bool offline = target.value(QStringLiteral("offline")).toBool();
    const QString offlineName = target.value(QStringLiteral("offlineName")).toString();
    const QString askedAccount = target.value(QStringLiteral("accountId")).toString();
    // Started by the update that was chosen on the way here: it is not offered again.
    const bool packChecked = target.value(QStringLiteral("packChecked")).toBool();
    // A test of the search for a broken mod: half a pack must never be pulled over or pushed to friends.
    // Or mods that such a search left off and that cannot go back on: the start then stops and says which.
    const bool test = target.value(QStringLiteral("test")).toBool() || !InstanceReady::unsettled(item->instance()).isEmpty();
    // What an earlier start had read of the mods says nothing about this one.
    PlayFlow::modsStarting(item->instanceId(), {});

    QPointer<InstanceItem> guard(item);
    QPointer<Library> self(this);
    // Set once the start was only written down (a scripted run), so it ends without a word.
    auto dry = std::make_shared<bool>(false);

    PlayRun::Hooks hooks;
    hooks.facts = [guard, offline, askedAccount, packChecked, test] {
        PlayFlow::Facts facts;
        MinecraftInstance* inst = guard ? guard->instance() : nullptr;
        if (!inst) {
            facts.cantLaunch = true;
            facts.cantLaunchWhy = tr("The instance is gone.");
            return facts;
        }
        facts.offline = offline;
        facts.modsMissing = !test && WorldMove::active() && WorldMove::active()->owes(inst->id());
        facts.filesMissing = !test && Storage::active() ? Storage::active()->missingIn(inst->id()) : 0;
        if (!askedAccount.isEmpty() && !accountById(askedAccount)) {
            facts.account = QStringLiteral("none");
        } else {
            const MinecraftAccountPtr account = accountFor(inst, askedAccount);
            facts.account = accountWord(account);
            facts.accountName = account ? account->profileName() : QString();
            facts.accountId = account ? account->internalId() : QString();
        }
        // Nothing gets through: nobody can sign in, and a game somebody owns does not need it.
        const bool silent = Net::Online::silent();
        if (silent && (facts.account == QLatin1String("check") || facts.account == QLatin1String("expired")))
            facts.account = QStringLiteral("ready");
        // Started by something else (the classic window), or a start still being torn down.
        facts.runningElsewhere = inst->isRunning();
        facts.cantLaunch = !inst->isRunning() && !inst->canLaunch();
        if (facts.cantLaunch)
            facts.cantLaunchWhy = inst->hasVersionBroken() ? tr("Its version files could not be read. Open it to see what is wrong and repair them.")
                                                           : tr("Open it to see what it needs.");

        SettingsObject* settings = inst->settings();
        // With the automatic switch on, the launcher finds or fetches a Java that fits by itself.
        facts.javaChosenByHand = !APPLICATION->settings()->get("AutomaticJavaSwitch").toBool();
        if (facts.javaChosenByHand) {
            const QString path = inst->startJava().path;
            facts.javaPath = path;
            facts.javaFound = !path.isEmpty() && !QStandardPaths::findExecutable(FS::ResolveExecutable(path)).isEmpty();
        }
        // Portal Runtime often picks another size than the one in the settings.
        facts.maxMemory = RuntimeLaunch::expectedHeapMiB(inst);
        facts.availableMemory = HardwareInfo::availableRamMiB();
        facts.totalMemory = HardwareInfo::totalRamMiB();
        facts.warnLowMemory = settings->get("LowMemWarning").toBool();

        facts.packUpdateWaiting = !silent && inst->isManagedPack() && inst->hasUpdateAvailable() && !inst->updateAvailableVersion().isEmpty();
        facts.packUpdateOnPlay = !packChecked && !test && settings->get("ManagedPackUpdateOnLaunch").toBool();
        facts.packFrom = inst->getManagedPackVersionName();
        facts.packTo = inst->updateAvailableVersion();
        return facts;
    };
    hooks.accounts = [] {
        QVariantList out;
        for (const MinecraftAccountPtr& account : usableAccounts())
            out.append(QVariantMap{ { "key", account->internalId() }, { "label", account->profileName() } });
        return out;
    };
    hooks.sharedUpdate = [guard, dry, test](const PlayRun::Asker& ask) {
        PlayRun::Shared none;
        MinecraftInstance* inst = guard ? guard->instance() : nullptr;
        // A scripted run sends nothing to the shared-instance service.
        if (!inst || test || scripted())
            return none;
        // An update the PC went off in the middle of is undone before anything is started, signed in or not.
        // One that is running right now, from the Friends page, is no such thing: the task below waits for it.
        if (const QString half = InstanceReady::whole(inst); !half.isEmpty()) {
            none.refused = half;
            return none;
        }
        const auto attachment = ModrinthShared::Attachment::load(inst->instanceRoot());
        if (!attachment || !attachment->isMember())
            return none;
        // Without a connection or signed out there is nothing to ask, but a pack that was never downloaded still says why it
        // can't be played.
        if ((Net::Online::silent() || !ModrinthShared::isSignedIn()) && attachment->appliedVersion >= 0)
            return none;
        // The update runs on every press; one that does not go through never stops the game.
        auto* task = new ModrinthSharedSyncTask(inst, /*softFail*/ true);
        task->setAsker(ask);
        QPointer<ModrinthSharedSyncTask> held(task);
        connect(task, &Task::finished, task, &QObject::deleteLater);
        if (Activity* activity = Activity::current())
            activity->track(task, QStringLiteral("share"), tr("Updating %1").arg(inst->name()), guard->instanceId());
        PlayRun::Shared out;
        out.task = task;
        out.changes = [held] { return held && held->updated() ? held->changeLog() : QStringList(); };
        out.trouble = [held] { return held ? held->trouble() : QString(); };
        out.mustNotPlay = [held] { return held ? held->mustNotPlay() : QString(); };
        return out;
    };
    // Half a pack is what a test start is about, so what is missing from it is no news.
    if (!test)
        hooks.mods = lookAtMods(this, item);
    hooks.sharedPush = [guard, test]() -> Task* {
        MinecraftInstance* inst = guard ? guard->instance() : nullptr;
        if (!inst || test || scripted() || Net::Online::silent() || !ModrinthShared::isSignedIn())
            return nullptr;
        const auto attachment = ModrinthShared::Attachment::load(inst->instanceRoot());
        if (!attachment || !attachment->isOwner() || !attachment->autoPush)
            return nullptr;
        auto* task = new ModrinthSharedPublishTask(inst, /*force*/ false);
        connect(task, &Task::succeeded, task, [task, name = inst->name()] { Sharing::tellHeld(task, name); });
        connect(task, &Task::finished, task, &QObject::deleteLater);
        if (Activity* activity = Activity::current())
            activity->track(task, QStringLiteral("share"), tr("Sending your changes to %1").arg(inst->name()), guard->instanceId());
        return task;
    };
    hooks.signIn = [guard, askedAccount](const QString& chosen) -> Task* {
        MinecraftInstance* inst = guard ? guard->instance() : nullptr;
        // Microsoft is never asked from a scripted run.
        if (!inst || scripted() || Net::Online::silent())
            return nullptr;
        const MinecraftAccountPtr account = accountFor(inst, chosen.isEmpty() ? askedAccount : chosen);
        if (!account || account->accountType() == AccountType::Offline)
            return nullptr;
        const AccountState state = account->accountState();
        const bool needed = state == AccountState::Unchecked || state == AccountState::Errored || state == AccountState::Offline ||
                            state == AccountState::Working || account->shouldRefresh();
        if (!needed)
            return nullptr;
        // The same check the launcher makes before every start, done here so it can show on Play and be cancelled.
        return account->refresh().get();
    };
    hooks.start = [self, guard, dry, join, server, world, offline, offlineName, askedAccount](const QString& chosen, QString* why) -> Task* {
        if (!self || !guard || !guard->instance()) {
            *why = tr("The instance is gone.");
            return nullptr;
        }
        const QString accountId = chosen.isEmpty() ? askedAccount : chosen;
#ifdef LAUNCHER_UI_DRIVER
        // A scripted run never starts the game. What it would have started is kept for the script to read.
        if (UiDriver::requested() && !self->realLaunchAllowed(guard, offline)) {
            self->m_scriptedLaunch = QVariantMap{ { "instanceId", guard->instanceId() }, { "server", server },     { "world", world },
                                                  { "accountId", accountId },          { "offline", offline } };
            qInfo() << "Scripted run, not starting" << guard->instanceId();
            *dry = true;
            return nullptr;
        }
#endif
        const MinecraftAccountPtr account = accountId.isEmpty() ? accountFor(guard->instance(), QString()) : accountById(accountId);
        // Chosen, or because there is no way to sign in. Then the files are not looked for on a server either.
        const bool silent = !offline && Net::Online::silent();
        const AccountState state = account ? account->accountState() : AccountState::Online;
        const bool without = !offline && account && account->accountType() != AccountType::Offline && (silent || state == AccountState::Offline || state == AccountState::Errored);
        LaunchController* controller = APPLICATION->launchQuietly(guard->instance(), offline || silent ? LaunchMode::Offline : LaunchMode::Normal, join, account,
                                                                  offlineName.isEmpty() && silent && account ? account->profileName() : offlineName, why);
        if (controller)
            emit self->launchStarting();
        if (controller && without && App::current())
            App::current()->toast(QStringLiteral("info"), tr("%1 starts without signing in").arg(guard->name()),
                                  silent ? tr("There is no internet right now. You can play your worlds, but servers may not let you in.")
                                         : tr("Microsoft did not answer. You can play your worlds, but servers may not let you in."));
        return controller;
    };

    auto* run = new PlayRun(std::move(hooks), this);
    m_runs.insert(instanceId, run);
    item->setDriven(true);
    item->markLaunchRequested();

    // A server that takes its time is waited for. A line that is dead is found out in a few seconds and not waited for.
    connect(Net::Online::get(), &Net::Online::changed, run, [run] {
        if (Net::Online::silent())
            run->lineLost();
    });
    auto* slow = new QTimer(run);
    slow->setInterval(4000);
    connect(slow, &QTimer::timeout, run, [run, slow] {
        if (run->waitsForServer())
            Net::Online::get()->wonder();
        else if (run->phase() == PlayRun::Phase::Starting || run->phase() == PlayRun::Phase::Up || run->phase() == PlayRun::Phase::Over)
            slow->stop();
    });
    slow->start();

    connect(run, &PlayRun::stage, item, [guard](const QString& text, double progress) {
        if (guard)
            guard->setPlayStage(text, progress);
    });
    connect(run, &PlayRun::asked, this, [this, guard, instanceId, askedAccount](const QVariantMap& question) {
        QVariantMap out = question;
        out["instanceId"] = instanceId;
        out["instanceName"] = guard ? guard->name() : QString();
        // Signing in again is for the account that ran out, not for a new one.
        const MinecraftAccountPtr account = accountFor(guard ? guard->instance() : nullptr, askedAccount);
        out["accountId"] = account ? account->internalId() : QString();
        if (!out.value("blocked").toBool())
            m_questions.insert(out.value("id").toString(), instanceId);
        emit launchAsked(out);
    });
    connect(run, &PlayRun::questionClosed, this, [this](const QString& id) {
        m_questions.remove(id);
        emit launchQuestionClosed(id);
    });
    // How the instance's shared pack went on the way into the game. When that took a while the player has gone on to
    // something else, or is in the game by now: the bell has it for afterwards.
    const auto shared = [instanceId](Notices::Act act, const QString& title, const QString& detail) {
        Notices::Notice n;
        n.key = QStringLiteral("shared.") + instanceId;
        n.act = act;
        n.weight = act == Notices::Act::Fix ? Notices::Weight::Now : Notices::Weight::Soon;
        n.icon = act == Notices::Act::Fix ? QStringLiteral("triangle-alert") : QStringLiteral("package-check");
        n.title = title;
        n.detail = detail;
        n.button = tr("Open");
        n.page = QStringLiteral("instance");
        n.args = { { "id", instanceId }, { "tab", QStringLiteral("content") } };
        n.until = QDateTime::currentMSecsSinceEpoch() + 7 * 24 * 3600 * 1000LL;
        return n;
    };
    const qint64 pressed = QDateTime::currentMSecsSinceEpoch();
    connect(run, &PlayRun::sharedChanged, this, [guard, shared, pressed](const QStringList& changes) {
        const QString name = guard ? guard->name() : QString();
        QStringList shown = changes.mid(0, 3);
        if (changes.size() > 3)
            shown.append(tr("and %n more", nullptr, static_cast<int>(changes.size() - 3)));
        NoticeCentre::outcome(pressed, QStringLiteral("success"),
                              shared(Notices::Act::See, tr("%1 has the owner's latest version").arg(name), shown.join(QStringLiteral(", "))));
    });
    connect(run, &PlayRun::sharedTrouble, this, [guard, shared, pressed](const QString& reason) {
        NoticeCentre::outcome(pressed, QStringLiteral("warning"),
                              shared(Notices::Act::Fix, tr("The update for %1 did not finish").arg(guard ? guard->name() : QString()), reason));
    });
    connect(run, &PlayRun::pushTrouble, this, [guard, shared, pressed](const QString& reason) {
        // Nothing for the player to do when it goes out by itself the next time.
        NoticeCentre::outcome(pressed, QStringLiteral("warning"),
                              shared(reason.isEmpty() ? Notices::Act::See : Notices::Act::Fix, tr("Your changes to %1 were not sent").arg(guard ? guard->name() : QString()),
                                     reason.isEmpty() ? tr("They'll be sent with the next push.") : reason));
    });
    connect(run, &PlayRun::packUpdateWanted, this, [this, guard, instanceId, target, run] {
        const QString key = guard ? Discovery::projectKey(Discovery::sourceOfPack(guard->packType()), guard->packProject())
                                  : QString();
        emit packUpdateForPlay(instanceId, guard && !guard->packProject().isEmpty() ? key : QString(), playAgainAfterUpdate(target, run->chosenAccount()));
    });
    connect(run, &PlayRun::worldModsWanted, this, [instanceId] {
        // The start is over by now, and the game is not in the way of its mods.
        if (WorldMove::active())
            QMetaObject::invokeMethod(WorldMove::active(), [instanceId] { WorldMove::active()->bring(instanceId); }, Qt::QueuedConnection);
    });
    connect(run, &PlayRun::missingFilesWanted, this, [instanceId] {
        // The start is over by now, see above.
        if (Storage::active())
            QMetaObject::invokeMethod(Storage::active(), [instanceId] { Storage::active()->getMissing(instanceId); }, Qt::QueuedConnection);
    });
    // Once the launch task runs, a failure is not asked about in a dialog; its fix comes with the message.
    auto started = std::make_shared<bool>(false);
    connect(run, &PlayRun::gameStarting, this, [this, started, guard, test, instanceId, target, run] {
        *started = true;
        // Who plays and how, for a restart. Where to is looked at then.
        QVariantMap with = target;
        with.remove(QStringLiteral("world"));
        with.remove(QStringLiteral("server"));
        with.remove(QStringLiteral("packChecked"));
        with.remove(QStringLiteral("noSandbox"));
        if (!run->chosenAccount().isEmpty())
            with.insert(QStringLiteral("accountId"), run->chosenAccount());
        m_playedWith.insert(instanceId, with);
        if (guard)
            CrashJava::instance()->warnOnce(guard);
        // The search for a broken mod has its own page, and it stays on that.
        if (guard && guard->instance() && !test && guard->instance()->settings()->get("ShowConsole").toBool())
            showLog(guard->instanceId());
    });
    connect(run, &PlayRun::ended, this, [this, guard, instanceId, run, dry, started, test, target](const QString& how, const QString& detail, const QString& fix, const QString& fixLabel) {
        m_runs.remove(instanceId);
        run->deleteLater();
        if (!guard)
            return;
        guard->setDriven(false);
        // "crash" is the game itself; what stopped a start before that is told where Play was pressed.
        const auto* controller = qobject_cast<LaunchController*>(run->game());
        if (controller && controller->stoppedAt() == QLatin1String("crash") && !test && guard->instance() &&
            guard->instance()->settings()->get("ShowConsoleOnError").toBool())
            showLog(instanceId);
        if (*dry || how == QLatin1String("handedOff") || how == QLatin1String("closed")) {
            guard->markLaunchOver();
            return;
        }
        // Going without it goes to the same world or server.
        if (fix == QLatin1String("sandbox"))
            m_playedWith.insert(instanceId, target);
        guard->playEnded(how, detail, fix, fixLabel);
        if (how == QLatin1String("failed") && *started && !fix.isEmpty() && App::current()) {
            const MinecraftAccountPtr account = accountFor(guard->instance(), QString());
            App::current()->toastAction(QStringLiteral("error"), tr("%1 didn't start").arg(guard->name()), detail, fixLabel,
                                        QStringLiteral("play.fix:%1:%2:%3").arg(fix, instanceId, account ? account->internalId() : QString()));
        }
    });
    // The game window came up: from here a stop loses what was not saved, so it asks first.
    connect(item, &InstanceItem::activityChanged, run, [guard, run] {
        if (guard && guard->running())
            run->gameCameUp();
    });
    // Whether there is really no way to sign in is asked once more, if that was not just now. It rarely takes a second.
    Net::Online* line = Net::Online::get();
    if (offline || !line->worthAsking()) {
        run->begin();
        return;
    }
    const auto begin = [run] {
        if (run->phase() == PlayRun::Phase::Idle && !run->property("begun").toBool()) {
            run->setProperty("begun", true);
            run->begin();
        }
    };
    item->setPlayStage(tr("Looking for a connection"), -1);
    connect(line, &Net::Online::asked, run, begin);
    QTimer::singleShot(2500, run, begin);
    line->wonder();
}

#ifdef LAUNCHER_UI_DRIVER
// A scripted run may go all the way into the launch task only when the data folder is a
// fixture, the start is offline (no account service is asked), and the instance's Java is a
// stand-in kept inside that fixture: then nothing can show a window or reach the game.
bool Library::realLaunchAllowed(InstanceItem* item, bool offline) const
{
    if (qEnvironmentVariable("PORTAL_UI_REAL_LAUNCH") != QLatin1String("standin") || !offline || !item || !item->instance())
        return false;
    const QString data = QDir(APPLICATION->dataRoot()).absolutePath();
    if (!QFileInfo::exists(QDir(data).filePath(QStringLiteral(".portal-fixture"))))
        return false;
    SettingsObject* settings = item->instance()->settings();
    const QString java = QFileInfo(settings->get("JavaPath").toString()).absoluteFilePath();
    return settings->get("OverrideJavaLocation").toBool() && java.startsWith(data + QLatin1Char('/'), Qt::CaseInsensitive) &&
           !APPLICATION->settings()->get("AutomaticJavaSwitch").toBool();
}
#endif

void Library::stop(QObject* object)
{
    InstanceItem* item = cast(object);
    if (!item || !item->instance())
        return;
    if (PlayRun* run = m_runs.value(item->instanceId())) {
        // Before the game is up there is nothing to lose: the start just stops.
        if (!item->running() && run->phase() != PlayRun::Phase::Up) {
            run->cancel();
            return;
        }
    } else if (!item->running() && !item->instance()->isRunning()) {
        return;
    }
    askToStop(item);
}

void Library::answerLaunch(const QString& questionId, const QString& choice)
{
    if (const auto waiting = m_answers.constFind(questionId); waiting != m_answers.constEnd()) {
        const auto done = waiting.value();
        m_answers.remove(questionId);
        done(choice);
        return;
    }
    const QString instanceId = m_questions.take(questionId);
    if (instanceId.isEmpty())
        return;
    if (questionId.startsWith(QLatin1String("stop:"))) {
        emit launchQuestionClosed(questionId);
        InstanceItem* item = m_byId.value(instanceId);
        if (item && item->instance())
            stopAnswered(item, choice);
        return;
    }
    if (PlayRun* run = m_runs.value(instanceId))
        run->answer(questionId, choice);
}

bool Library::askToTrustFiles(const QString& packName, const QStringList& files)
{
    if (files.isEmpty())
        return true;
    const int count = static_cast<int>(files.size());
    return askInPlace(packName, tr("Add %Ln unchecked files?", "", count),
                      tr("This pack has %Ln files that did not come from Modrinth or CurseForge, so neither site has checked them. Only add them if you trust where the pack came from.", "", count),
                      files);
}

bool Library::askAboutGitHub(const QString& packName, const QStringList& places, const QStringList& files)
{
    if (places.isEmpty())
        return askToTrustFiles(packName, files);
    const int count = static_cast<int>(places.size());
    QString detail = tr("Neither Modrinth nor CurseForge has checked this pack, and it downloads files from websites a modpack normally doesn't use. Only go on if you trust whoever made it.");
    if (!files.isEmpty())
        detail += QLatin1Char(' ') + tr("It also brings %Ln unchecked files of its own.", "", static_cast<int>(files.size()));
    return askInPlace(packName, tr("Download from %Ln other websites?", "", count), detail, places + files, tr("Download them"));
}

bool Library::askAboutPack(const QString& packName, const ModrinthShared::PackQuestion& question)
{
    return question.nothing() || askInPlace(packName, question.title(), question.detail(), question.lines());
}

bool Library::askInPlace(const QString& packName, const QString& title, const QString& detail, const QStringList& items, const QString& yes)
{
    const QString id = QStringLiteral("files:%1").arg(++m_askSerial);
    const QVariantMap question{
        { "id", id },
        { "what", QStringLiteral("untrusted") },
        { "instanceName", packName },
        { "title", title },
        { "detail", detail },
        { "items", QVariant(items) },
        { "choices", QVariantList{ QVariantMap{ { "key", "stop" }, { "label", tr("Don't install") }, { "tone", "secondary" }, { "fix", false } },
                                   QVariantMap{ { "key", "take" }, { "label", yes.isEmpty() ? tr("Add them") : yes }, { "tone", "primary" }, { "fix", false } } } },
    };
    // The pack's task waits here, as a question from Play does, until the window answers. Closing
    // the window, or the question, is a no.
    QString answer = QStringLiteral("cancel");
    QEventLoop loop;
    m_answers.insert(id, [&answer, &loop](const QString& choice) {
        answer = choice;
        loop.quit();
    });
    connect(qApp, &QCoreApplication::aboutToQuit, &loop, &QEventLoop::quit);
    qInfo() << "Asking about" << items.size() << "files of" << packName;
    emit launchAsked(question);
    loop.exec();
    m_answers.remove(id);
    emit launchQuestionClosed(id);
    qInfo() << "What nobody has checked in" << packName << (answer == QLatin1String("take") ? "put in" : "refused");
    return answer == QLatin1String("take");
}

void Library::stageAsk(QObject* object, const QString& what)
{
#ifdef LAUNCHER_UI_DRIVER
    InstanceItem* item = cast(object);
    if (!item || !UiDriver::requested())
        return;
    if (what == QLatin1String("stopGame")) {
        askToStop(item);
        return;
    }
    // The words a real start would use, from the same checks, with made-up facts that lead there.
    PlayFlow::Facts facts;
    facts.accountName = item->name().isEmpty() ? QString() : QStringLiteral("WrenHollow");
    QSet<QString> answered;
    if (what == QLatin1String("signIn"))
        facts.account = QStringLiteral("none");
    else if (what == QLatin1String("signInAgain"))
        facts.account = QStringLiteral("expired");
    else if (what == QLatin1String("java")) {
        facts.javaChosenByHand = true;
        facts.javaFound = false;
        facts.javaPath = QStringLiteral("C:\\Program Files\\Java\\jdk-17\\bin\\javaw.exe");
    } else if (what == QLatin1String("memory")) {
        facts.maxMemory = 12288;
        facts.availableMemory = 3584;
        facts.totalMemory = 16384;
    } else if (what == QLatin1String("packUpdate")) {
        facts.packUpdateWaiting = true;
        facts.packUpdateOnPlay = true;
        facts.packFrom = QStringLiteral("2.1.0");
        facts.packTo = QStringLiteral("2.2.0");
    } else if (what == QLatin1String("running")) {
        facts.runningElsewhere = true;
    } else if (what == QLatin1String("chooseAccount")) {
        facts.account = QStringLiteral("choose");
    }
    PlayRun::Hooks hooks;
    hooks.facts = [facts] { return facts; };
    hooks.accounts = [] {
        return QVariantList{ QVariantMap{ { "key", "fixture-1" }, { "label", "WrenHollow" } }, QVariantMap{ { "key", "fixture-2" }, { "label", "Alex_Builds" } } };
    };
    hooks.start = [](const QString&, QString* why) -> Task* {
        *why = QString();
        return nullptr;
    };
    hooks.sharedUpdate = [what](const PlayRun::Asker& ask) {
        // The unverified-files question comes from inside a shared pack's update.
        if (what == QLatin1String("unverified")) {
            ModrinthShared::PackQuestion question;
            question.files = { QStringLiteral("better-chunks-1.4.2.jar"), QStringLiteral("owner-tweaks.zip") };
            question.settings = 12;
            question.changes = { QStringLiteral("Added: better-chunks-1.4.2.jar"), QStringLiteral("Added: owner-tweaks.zip"), QStringLiteral("Updated: Sodium 0.6.1") };
            ask(question, [](bool) {});
        }
        return PlayRun::Shared();
    };
    // The words for the mods, with made-up mods.
    if (what.startsWith(QLatin1String("mods"))) {
        hooks.mods.look = [] { return new WorkerTask([](WorkerTask::Job&) { return Result<>{}; }); };
        hooks.mods.question = [what] {
            if (what == QLatin1String("modsMany"))
                return PlayRun::ModQuestion{ tr("%Ln problems will stop the game from starting", "", 4),
                                             tr("Portal can fix %Ln of them.", "", 3),
                                             { QStringLiteral("Fabric API is missing, for Sodium Extra, Litematica and 6 more"), QStringLiteral("MaLiLib is switched off, and Litematica can't run without it"),
                                               QStringLiteral("Cloth Config 11.1.118 is too old for Better Statistics Screen"), QStringLiteral("Old Combat Mod is not made for Minecraft 1.21.1") },
                                             { QString(), QString(), QString(), tr("Portal found no version that fits. Turn it off to play without it.") },
                                             tr("Fix what Portal can") };
            return PlayRun::ModQuestion{ QStringLiteral("MaLiLib is missing"),
                                         QStringLiteral("Litematica needs version 0.21.0 or newer, and it is not in this instance. The game would stop before it opens."),
                                         {},
                                         {},
                                         what == QLatin1String("modsStuck") ? QString() : QStringLiteral("Add it and play") };
        };
        hooks.mods.fix = []() -> Task* { return nullptr; };
    }
    auto* run = new PlayRun(std::move(hooks), this);
    const QString instanceId = item->instanceId();
    const QString name = item->name();
    connect(run, &PlayRun::asked, this, [this, run, instanceId, name](const QVariantMap& question) {
        QVariantMap out = question;
        out["instanceId"] = instanceId;
        out["instanceName"] = name;
        out["accountId"] = QString();
        emit launchAsked(out);
        // Nothing waits for the answer: the question is all a scripted run wants to see.
        run->deleteLater();
    });
    connect(run, &PlayRun::ended, run, &QObject::deleteLater);
    run->begin();
#else
    Q_UNUSED(object)
    Q_UNUSED(what)
#endif
}

}  // namespace Portal
