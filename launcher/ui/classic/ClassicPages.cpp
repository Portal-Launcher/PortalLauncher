// SPDX-License-Identifier: GPL-3.0-only
#include "ClassicPages.h"

#include <QDir>
#include <QInputDialog>
#include <QMainWindow>
#include <QMessageBox>

#include "Application.h"
#include "ClassicWords.h"
#include "DesktopServices.h"
#include "InstanceList.h"
#include "JoinDialogs.h"
#include "MessagesDialog.h"
#include "ProfileDialog.h"
#include "SharedWorldsDialog.h"
#include "StatsView.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/mod/ModFolderModel.h"
#include "minecraft/mod/ResourcePackFolderModel.h"
#include "minecraft/mod/ShaderPackFolderModel.h"
#include "tasks/ConcurrentTask.h"
#include "ui/InstanceWindow.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/ModrinthJoinDialog.h"
#include "ui/dialogs/ProgressDialog.h"
#include "ui/dialogs/ResourceDownloadDialog.h"
#include "ui/shell/ChatBackend.h"
#include "ui/shell/FriendsBackend.h"
#include "ui/shell/HelpDesk.h"
#include "ui/shell/JoinMods.h"
#include "ui/shell/PackCrew.h"
#include "ui/shell/PeopleBackend.h"
#include "ui/shell/PlayWayIn.h"
#include "ui/shell/SharedWorlds.h"
#include "ui/shell/ShellApp.h"
#include "ui/shell/ShellLibrary.h"
#include "ui/shell/ShellSandbox.h"
#include "ui/shell/ShellWindow.h"
#include "ui/shell/TogetherBackend.h"
#include "ui/widgets/FriendsPanel.h"

using namespace Classic;

namespace {
void front(QDialog* dialog)
{
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

MinecraftInstance* instanceOf(const QString& id)
{
    return qobject_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(id));
}
}  // namespace

ClassicPages::ClassicPages(Portal::Window* backend, FriendsPanel* friends, QMainWindow* window) : QObject(window), m_backend(backend), m_friends(friends), m_window(window)
{
    connect(backend, &Portal::Window::pageWanted, this, &ClassicPages::open);
    hearFriends();
    hearGame();
    hearWorlds();
    connect(backend->library(), &Portal::Library::settingsKept, this, [this](const QString& name, const QString& folder, int carried) {
        m_backend->app()->toast(QStringLiteral("info"), carried > 0 ? tr("%Ln settings you changed in %1 stayed yours", "", carried).arg(name) : tr("Your older settings for %1 are kept").arg(name),
                                tr("The files as they were before the update are in %1.").arg(QDir::toNativeSeparators(folder)));
    });

    // One thing at a time, and never the moment the launcher opens.
    m_mention.setSingleShot(true);
    m_mention.setInterval(8000);
    connect(&m_mention, &QTimer::timeout, this, &ClassicPages::mention);
    connect(Portal::Together::of(backend), &Portal::Together::accountChanged, this, [this] {
        const auto* together = Portal::Together::of(m_backend);
        // The message speaks to one account. With another one, or after a no, it goes and counts for nobody.
        if (!m_helpSaid.isEmpty() && (m_helpSaid != together->uuid() || together->helpAnswer() == QLatin1String("no"))) {
            if (m_helpSaid != together->uuid())
                m_helpSaid.clear();
            m_backend->app()->withdrawToasts(QStringLiteral("together.help."));
        }
        if (!m_mention.isActive())
            m_mention.start();
    });
    m_mention.start();
}

// ---- pages

void ClassicPages::open(const QString& page, const QVariantMap& args)
{
    if (page == QLatin1String("friends")) {
        if (args.value(QStringLiteral("invite")).toBool()) {
            ModrinthJoinDialog dialog(m_window);
            dialog.exec();
        } else {
            showFriends();
        }
    } else if (page == QLatin1String("players")) {
        findPlayer();
    } else if (page == QLatin1String("person") || page == QLatin1String("badges")) {
        auto* people = Portal::PeopleBackend::of(m_backend);
        const QString id = word(args, "id");
        const bool own = id.isEmpty() || id == QLatin1String("me");
        showProfile(own ? people->myId() : id, own ? people->myName() : word(args, "name"));
    } else if (page == QLatin1String("stats")) {
        showStats();
    } else if (page == QLatin1String("wardrobe")) {
        emit skinsWanted();
    } else if (page == QLatin1String("instance")) {
        showInstance(word(args, "id"), word(args, "tab"));
    } else if (page == QLatin1String("settings")) {
        showSettings(word(args, "section"));
    } else if (page == QLatin1String("discover")) {
        showProject(args);
    } else {
        // Home and the library are the classic window itself.
        APPLICATION->showMainWindow();
    }
}

void ClassicPages::showFriends()
{
    m_friends->show();
    m_friends->raise();
}

void ClassicPages::showStats()
{
    if (!m_stats)
        m_stats = new StatsDialog(m_window);
    front(m_stats);
}

void ClassicPages::showMessages()
{
    if (!m_messages) {
        m_messages = new MessagesDialog(m_backend, m_window);
        connect(m_messages, &MessagesDialog::profileWanted, this, &ClassicPages::showProfile);
    }
    front(m_messages);
}

void ClassicPages::showSharedWorlds(const QString& id)
{
    if (!m_worlds)
        m_worlds = new SharedWorldsDialog(m_backend, m_window);
    front(m_worlds);
    if (!id.isEmpty())
        m_worlds->showWorld(id);
}

void ClassicPages::findPlayer()
{
    if (!m_finder)
        m_finder = new FindPlayerDialog(Portal::PeopleBackend::of(m_backend), m_window);
    front(m_finder);
}

void ClassicPages::showProfile(const QString& id, const QString& name)
{
    // Without an account there is no profile yet; it is made there.
    if (id.isEmpty()) {
        showSettings(QStringLiteral("portal"));
        return;
    }
    QPointer<QDialog>& there = m_profiles[id];
    if (!there) {
        auto* dialog = new ProfileDialog(m_backend, id, name, m_window);
        connect(dialog, &ProfileDialog::profileWanted, this, &ClassicPages::showProfile);
        connect(dialog, &ProfileDialog::settingsWanted, this, [this] { showSettings(QStringLiteral("portal")); });
        there = dialog;
    }
    front(there);
}

void ClassicPages::showInstance(const QString& id, const QString& tab)
{
    MinecraftInstance* instance = instanceOf(id);
    if (!instance) {
        m_backend->app()->toast(QStringLiteral("warning"), tr("That instance is not in your library"), {});
        return;
    }
    static const QHash<QString, QString> pages{ { QStringLiteral("content"), QStringLiteral("mods") },         { QStringLiteral("stats"), QStringLiteral("statistics") },
                                                { QStringLiteral("worlds"), QStringLiteral("worlds") },        { QStringLiteral("servers"), QStringLiteral("servers") },
                                                { QStringLiteral("screenshots"), QStringLiteral("screenshots") }, { QStringLiteral("logs"), QStringLiteral("console") },
                                                { QStringLiteral("settings"), QStringLiteral("settings") },    { QStringLiteral("sharing"), QStringLiteral("sharing") },
                                                { QStringLiteral("pack"), QStringLiteral("managed_pack") },   { QStringLiteral("mod-settings"), QStringLiteral("mod-settings") } };
    APPLICATION->showInstanceWindow(instance, pages.value(tab));
}

void ClassicPages::showSettings(const QString& section)
{
    static const QHash<QString, QString> pages{ { QStringLiteral("portal"), QStringLiteral("portal") },
                                                { QStringLiteral("storage"), QStringLiteral("storage") },
                                                { QStringLiteral("accounts"), QStringLiteral("accounts") },
                                                { QStringLiteral("appearance"), QStringLiteral("appearance-settings") },
                                                { QStringLiteral("java"), QStringLiteral("java-settings") },
                                                { QStringLiteral("minecraft"), QStringLiteral("minecraft-settings") } };
    APPLICATION->ShowGlobalSettings(m_window, pages.value(section, QStringLiteral("launcher-settings")));
}

// A pack opens in the dialog for new instances. Anything else needs an instance to go into, and opens in the dialog
// that instance downloads its mods with.
void ClassicPages::showProject(const QVariantMap& args)
{
    using namespace ResourceDownload;
    QString id = word(args, "projectId");
    const QString type = word(args, "type");
    if (id.isEmpty()) {
        emit packWanted({}, {});
        return;
    }
    const bool curse = id.startsWith(QLatin1String("cf:"));
    if (id.startsWith(QLatin1String("mr:")) || curse)
        id = id.mid(3);
    if (type == QLatin1String("modpack") && !curse) {
        emit packWanted(QStringLiteral("modrinth://modpack/") + id, { { QStringLiteral("pack_id"), id } });
        return;
    }
    // What kind of thing it is stands only on its page.
    if (type == QLatin1String("modpack") || type.isEmpty() || type == QLatin1String("datapack")) {
        const QString path = type.isEmpty() ? QStringLiteral("project") : type;
        DesktopServices::openUrl(QUrl(curse ? QStringLiteral("https://www.curseforge.com/projects/") + id : QStringLiteral("https://modrinth.com/%1/%2").arg(path, id)));
        return;
    }

    MinecraftInstance* instance = instanceOf(word(args, "instanceId"));
    if (!instance) {
        QStringList names;
        QList<MinecraftInstance*> all;
        InstanceList* list = APPLICATION->instances();
        for (int i = 0; i < list->count(); i++) {
            if (auto* one = qobject_cast<MinecraftInstance*>(list->at(i))) {
                all.append(one);
                names.append(one->name());
            }
        }
        if (all.isEmpty()) {
            m_backend->app()->toast(QStringLiteral("info"), tr("Make an instance first"), tr("Then open the link again to add it there."));
            return;
        }
        // Two may have the same name.
        for (qsizetype i = 0; i < names.size(); i++) {
            if (names.count(names.at(i)) > 1)
                names[i] = tr("%1 (%2)").arg(names.at(i), all.at(i)->id());
        }
        bool ok = false;
        const QString picked = QInputDialog::getItem(m_window, tr("Add to an instance"), tr("Which instance should it go into?"), names, 0, false, &ok);
        const qsizetype at = names.indexOf(picked);
        if (!ok || at < 0)
            return;
        instance = all.at(at);
    }

    const bool shaders = type == QLatin1String("shader");
    const bool textures = type == QLatin1String("resourcepack");
    ResourceFolderModel* model = shaders ? static_cast<ResourceFolderModel*>(instance->shaderPackList()) : textures ? static_cast<ResourceFolderModel*>(instance->resourcePackList()) : instance->loaderModList();
    if (!shaders && !textures && instance->getPackProfile()->getModLoaders().isEmpty()) {
        QMessageBox::information(m_window, tr("No mod loader"), tr("\"%1\" has no mod loader, so it can't use mods. Install one on its Version page first.").arg(instance->name()));
        return;
    }
    auto* dialog = shaders    ? ResourceDownloadDialog::createShaderPack(m_window, model, instance, true)
                   : textures ? ResourceDownloadDialog::createResourcePack(m_window, model, instance, true)
                              : ResourceDownloadDialog::createMod(m_window, model, instance, true);
    connect(dialog, &QDialog::finished, this, [this, dialog, model](int result) {
        dialog->deleteLater();
        if (result == 0)
            return;
        ConcurrentTask tasks(tr("Download"), APPLICATION->settings()->get("NumberOfConcurrentDownloads").toInt());
        connect(&tasks, &Task::failed, this, [this](const QString& reason) { CustomMessageBox::selectable(m_window, tr("Error"), reason, QMessageBox::Critical)->show(); });
        for (auto& task : dialog->getTasks())
            tasks.addTask(task);
        ProgressDialog progress(m_window);
        progress.showSkipButton();
        progress.execWithTask(&tasks);
        model->update();
    });
    dialog->open();
    dialog->findProject(curse ? ModPlatform::ResourceProvider::FLAME : ModPlatform::ResourceProvider::MODRINTH, id);
}

// ---- friends

void ClassicPages::hearFriends()
{
    auto* together = Portal::Together::of(m_backend);
    auto* friends = Portal::Friends::forWindow(m_backend);
    auto* people = Portal::PeopleBackend::of(m_backend);
    auto* join = Portal::JoinMods::of(m_backend);

    connect(together, &Portal::Together::chooseInstance, this, [this, together](const QString& userId, const QString& name, const QVariantMap& game, const QString& inviteId) {
        // Whoever asks is in the middle of something; the dialog waits until it is done.
        QTimer::singleShot(0, this, [this, together, userId, name, game, inviteId] {
            ChooseInstanceDialog dialog(together, name, game, m_window);
            if (dialog.exec() != QDialog::Accepted)
                return;
            if (dialog.packWanted())
                together->openPack(game);
            else if (dialog.instanceId().isEmpty())
                return;
            else if (inviteId.isEmpty())
                together->joinWith(userId, dialog.instanceId());
            else
                together->acceptInvite(inviteId, dialog.instanceId());
        });
    });
    connect(together, &Portal::Together::tellDirect, this, [this, together] {
        QTimer::singleShot(0, this, [this, together] {
            QMessageBox box(QMessageBox::Information, tr("Playing together"), tr("Playing together connects your two PCs"), QMessageBox::Cancel, m_window);
            box.setInformativeText(tr("When you play in a friend's world, or a friend plays in yours, the game goes straight from one PC to the other. It is encrypted and does not pass through Portal.\n\n"
                                      "On a direct connection each of you can see the other's internet address, the way it is on any game server you join. Play this way with people you know. "
                                      "Nobody gets into a world unless its owner lets them in, and Minecraft still checks that they own the game."));
            auto* go = box.addButton(tr("Continue"), QMessageBox::AcceptRole);
            box.setDefaultButton(go);
            box.exec();
            if (box.clickedButton() == go)
                together->directUnderstood();
        });
    });
    connect(together, &Portal::Together::packInviteAccepted, this, [this, friends](const QString& link) {
        friends->takeInvite(link);
        showFriends();
    });
    connect(together, &Portal::Together::packFetched, this, [this](const QString& file, const QString&) { emit packWanted(file, {}); });

    if (join) {
        connect(join, &Portal::JoinMods::changed, this, [this, join] {
            if (join->phase().isEmpty() || m_joinMods)
                return;
            m_joinMods = new JoinModsDialog(join, m_window);
            front(m_joinMods);
        });
    }

    connect(Portal::ChatBackend::of(m_backend), &Portal::ChatBackend::wanted, this, &ClassicPages::showMessages);
    connect(people, &Portal::PeopleBackend::openRequested, this, &ClassicPages::showProfile);
    connect(people, &Portal::PeopleBackend::findRequested, this, &ClassicPages::findPlayer);
    connect(people, &Portal::PeopleBackend::badgesRequested, this, [this, people] { showProfile(people->myId(), people->myName()); });

    // A link the launcher was started with may have come before anybody listened.
    const auto links = [this, friends] {
        for (const QVariant& one : friends->takeLinks())
            openLink(word(one.toMap(), "kind"), word(one.toMap(), "id"));
    };
    connect(friends, &Portal::Friends::linkReceived, this, links, Qt::QueuedConnection);
    QTimer::singleShot(0, this, links);

    if (auto* way = m_backend->wayIn()) {
        connect(way, &Portal::WayIn::navigateRequested, this, &ClassicPages::open);
        connect(way, &Portal::WayIn::importRequested, this, [this](const QString& source) { emit packWanted(source, {}); });
        connect(way, &Portal::WayIn::linkRequested, this, &ClassicPages::openLink);
    }

    // Reading through a friend's crash, and packs that several people look after, have no window here yet.
    connect(Portal::HelpDesk::of(m_backend), &Portal::HelpDesk::showWanted, this, [this] { onlyInPortal(tr("Helping a friend with a crash")); });
    connect(Portal::PackCrew::of(m_backend), &Portal::PackCrew::showWanted, this, [this] { onlyInPortal(tr("Looking after a pack together")); });
    connect(Portal::PackCrew::of(m_backend), &Portal::PackCrew::newsWanted, this, [this] { onlyInPortal(tr("Looking after a pack together")); });
    connect(Portal::PackCrew::of(m_backend), &Portal::PackCrew::instanceWanted, this, [this](const QString& id) { showInstance(id, {}); });
}

void ClassicPages::onlyInPortal(const QString& what)
{
    QMessageBox::information(m_window, what, tr("%1 is only in the Portal style so far. You can switch with View > UI Style, and back again in its settings.").arg(what));
}

void ClassicPages::openLink(const QString& kind, const QString& id)
{
    auto* friends = Portal::Friends::forWindow(m_backend);
    if (kind == QLatin1String("pack")) {
        showFriends();
        friends->openInvite(id);
    } else if (kind == QLatin1String("friend")) {
        showFriends();
        m_friends->addSoon(id);
        if (!friends->signedIn())
            m_backend->app()->toast(QStringLiteral("info"), tr("Sign in to add %1").arg(id), tr("The name is ready as soon as you are signed in."));
    } else if (kind == QLatin1String("instance")) {
        showInstance(id, {});
    }
}

// What is said once about the Portal account, each at its time.
void ClassicPages::mention()
{
    auto* together = Portal::Together::of(m_backend);
    auto* app = m_backend->app();
    const QString uuid = together->uuid();
    if (together->unmentioned() && !together->signedIn()) {
        together->mentioned();
        app->toastAction(QStringLiteral("info"), tr("Friends, without a second account"),
                         tr("Portal can show your Minecraft friends and let you play in each other's worlds. It is off, and nothing is sent, until you switch it on."), tr("Take a look"), QStringLiteral("together.look"));
    } else if (together->untold()) {
        together->mentioned();
        app->toastAction(QStringLiteral("info"), tr("You're on Portal as %1").arg(together->name()),
                         tr("Your Portal account is your Minecraft account. Friends add you by your Minecraft name, and you add them by theirs. You can switch it off in Settings, under Portal Account."), tr("Find friends"),
                         QStringLiteral("together.look"));
    } else if (together->namesUntold()) {
        together->namesTold();
        app->toastAction(QStringLiteral("info"), tr("Share the names of your processor and graphics card?"),
                         tr("You help make Portal better. It can now also send the names of your processor and graphics card. This is off until you switch it on."), tr("Open settings"), QStringLiteral("together.names"));
    } else if (together->helpGrown() && m_helpSaid != uuid) {
        m_helpSaid = uuid;
        app->toastAction(QStringLiteral("info"), tr("You help make Portal better"),
                         tr("Portal now also sends frame rates, kinds of crashes, what failed and where you install from. See it all or turn it off in Settings."), tr("Open settings"),
                         QStringLiteral("together.help.grown.") + uuid);
    } else if (together->helpUntold() && m_helpSaid != uuid) {
        m_helpSaid = uuid;
        app->toastAction(QStringLiteral("info"), tr("You help make Portal better"),
                         tr("Portal sends which features you use, how games run and the names of your processor and graphics card. You can turn it off in Settings."), tr("Open settings"),
                         QStringLiteral("together.help.untold.") + uuid);
    }
}

void ClassicPages::left(const QString& key)
{
    static const QString help = QStringLiteral("together.help.");
    if (!key.startsWith(help))
        return;
    auto* together = Portal::Together::of(m_backend);
    const QString kind = key.mid(help.size()).section(QLatin1Char('.'), 0, 0);
    const QString who = key.mid(help.size()).section(QLatin1Char('.'), 1, 1);
    if (who.isEmpty() || who != together->uuid())
        return;
    if (together->helpUntold() && kind == QLatin1String("untold")) {
        together->helpTold();
        together->answerHelp(true, true);  // the words name the hardware
    } else if (!together->helpAnswer().isEmpty()) {
        together->helpTold();  // answered in the settings while it was up: that is the answer
    } else {
        m_helpSaid.clear();  // the account cannot be read now: said again once it can
    }
}

bool ClassicPages::pressed(const QString& key)
{
    const auto rest = [&key](const char* start) { return key.startsWith(QLatin1String(start)) ? key.mid(static_cast<qsizetype>(qstrlen(start))) : QString(); };
    if (key == QLatin1String("together.names") || key.startsWith(QLatin1String("together.help."))) {
        showSettings(QStringLiteral("portal"));
    } else if (key == QLatin1String("together.look")) {
        if (Portal::Together::of(m_backend)->signedIn())
            showFriends();
        else
            showSettings(QStringLiteral("portal"));
    } else if (const QString id = rest("discover.open:"); !id.isEmpty()) {
        showInstance(id, {});
    } else if (const QString copy = rest("library.openCopy:"); !copy.isEmpty()) {
        showInstance(copy, {});
    } else if (const QString fix = rest("play.fix:"); !fix.isEmpty()) {
        fixLaunch(fix.section(QLatin1Char(':'), 0, 0), fix.section(QLatin1Char(':'), 1, 1));
    } else if (const QString removal = rest("library.undoRemove:"); !removal.isEmpty()) {
        m_backend->library()->undoRemove(removal.toInt());
    } else {
        return false;
    }
    return true;
}

// ---- starting a game

void ClassicPages::hearGame()
{
    auto* library = m_backend->library();
    // The one that asks starts to wait for the answer only after this.
    connect(library, &Portal::Library::launchAsked, this, [this](const QVariantMap& question) { QTimer::singleShot(0, this, [this, question] { askLaunch(question); }); });
    connect(library, &Portal::Library::launchQuestionClosed, this, [this](const QString& id) {
        if (auto* dialog = m_window->findChild<QDialog*>(QStringLiteral("ask.") + id))
            dialog->reject();
        else
            m_over.insert(id);
    });
    connect(library, &Portal::Library::packUpdateForPlay, this, [this](const QString& instanceId) { showInstance(instanceId, QStringLiteral("pack")); });
}

void ClassicPages::askLaunch(const QVariantMap& question)
{
    const QString id = word(question, "id");
    if (m_over.remove(id))
        return;
    const bool blocked = question.value(QStringLiteral("blocked")).toBool();
    const QVariantMap choice = askLaunchQuestion(question, m_window);
    const bool fix = choice.value(QStringLiteral("fix")).toBool();
    // Something to open rather than an answer: a start that was still waiting stops.
    if (!blocked)
        m_backend->library()->answerLaunch(id, choice.isEmpty() || fix ? QStringLiteral("cancel") : word(choice, "key"));
    if (fix)
        fixLaunch(word(choice, "key"), word(question, "instanceId"));
}

void ClassicPages::fixLaunch(const QString& fix, const QString& instanceId)
{
    auto* library = m_backend->library();
    if (fix == QLatin1String("signIn") || fix == QLatin1String("signInAgain"))
        showSettings(QStringLiteral("accounts"));
    else if (fix == QLatin1String("java") || fix == QLatin1String("memory"))
        showInstance(instanceId, QStringLiteral("settings"));
    else if (fix == QLatin1String("mods"))
        showInstance(instanceId, QStringLiteral("content"));
    else if (fix == QLatin1String("files"))
        library->repairGameFiles(library->byId(instanceId));
    else if (fix == QLatin1String("sandbox"))
        Portal::GameSandbox::get()->playWithout(library->itemFor(instanceId));
    else if (fix == QLatin1String("stop"))
        library->stop(library->byId(instanceId));
    else if (fix == QLatin1String("instance"))
        showInstance(instanceId, {});
}

// ---- worlds friends keep going together

void ClassicPages::hearWorlds()
{
    using Portal::SharedWorlds;
    auto* worlds = SharedWorlds::of(m_backend);
    connect(worlds, &SharedWorlds::showWanted, this, [this, worlds](const QString& id) {
        showSharedWorlds(id);
        const QString state = word(worlds->world(id), "state");
        if (state == QLatin1String("question") || state == QLatin1String("over"))
            SharedWorldsDialog::ask(worlds, id, state, m_worlds);
    });
    connect(worlds, &SharedWorlds::placeWanted, this, [this, worlds](const QString& id, const QVariantList& options) {
        QTimer::singleShot(0, this, [this, worlds, id, options] { SharedWorldsDialog::askPlace(worlds, id, options, m_window); });
    });
    connect(worlds, &SharedWorlds::driveWanted, this, [this, worlds] { (new DriveDialog(worlds, m_window))->open(); });
    connect(worlds, &SharedWorlds::restStopWanted, this, [this, worlds](const QString& id) { DriveDialog::stopBack(worlds, id, m_window); });
    connect(worlds, &SharedWorlds::differs, this, [this, worlds](const QString& id, bool scriptsOnly) {
        QTimer::singleShot(0, this, [this, worlds, id, scriptsOnly] {
            if (scriptsOnly)
                SharedWorldsDialog::ask(worlds, id, QStringLiteral("scripts"), m_window);
            else
                worlds->getMods(id);
        });
    });
    const auto place = [this, worlds] {
        if (m_placing.isEmpty())
            return;
        const QString state = word(worlds->world(m_placing), "state");
        if (state == QLatin1String("offered"))
            return;
        const QString id = std::exchange(m_placing, {});
        if (state == QLatin1String("noDrive"))
            (new DriveDialog(worlds, m_window))->open();
        else if (state == QLatin1String("noPlace"))
            worlds->play(id);
    };
    connect(worlds, &SharedWorlds::changed, this, place);
    connect(worlds, &SharedWorlds::told, this, [this, place](const QString& id, const QString& what, const QString& problem) {
        if (!problem.isEmpty()) {
            m_backend->app()->toast(QStringLiteral("error"), tr("That didn't work"), problem);
        } else if (what == QLatin1String("agree")) {
            m_placing = id;
            place();
        }
    });
}
