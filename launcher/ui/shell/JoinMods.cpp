// SPDX-License-Identifier: GPL-3.0-only
#include "JoinMods.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUrl>

#include <algorithm>
#include <memory>

#include "Application.h"
#include "BaseInstance.h"
#include "DesktopServices.h"
#include "DiscoverBackend.h"
#include "DiscoverJob.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "PlayMods.h"
#include "ShellApp.h"
#include "ShellCatalog.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverInstall.h"
#include "meta/Index.h"
#include "meta/VersionList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/VanillaInstanceCreationTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "portalaccount/SharedWorld.h"
#include "portalaccount/Worlds.h"
#include "tasks/Task.h"

namespace Portal {

namespace {

using Discovery::WorldMatch;
using PortalAccount::WorldMod;

// What Portal keeps in an instance it made for playing in one friend's worlds: whose, and the sums of the files it
// put in. Only those are ever switched off again; what the player adds there is the player's.
struct ForFriend {
    QString friendId;
    QStringList sums;
};

QString noteFile(const QString& instanceRoot)
{
    return QDir(instanceRoot).filePath(QStringLiteral("friend-world.json"));
}

ForFriend readNote(const QString& instanceRoot)
{
    QFile file(noteFile(instanceRoot));
    ForFriend out;
    if (!file.open(QIODevice::ReadOnly))
        return out;
    const QJsonObject said = QJsonDocument::fromJson(file.readAll()).object();
    out.friendId = said.value(QLatin1String("friend")).toString();
    for (const QJsonValue& sum : said.value(QLatin1String("files")).toArray())
        out.sums.append(sum.toString());
    return out;
}

bool writeNote(const QString& instanceRoot, const ForFriend& note)
{
    QSaveFile file(noteFile(instanceRoot));
    const QByteArray json = QJsonDocument(QJsonObject{ { QStringLiteral("friend"), note.friendId }, { QStringLiteral("files"), QJsonArray::fromStringList(note.sums) } }).toJson(QJsonDocument::Compact);
    return file.open(QIODevice::WriteOnly) && file.write(json) == json.size() && file.commit();
}

QString wordOf(::Runtime::Loader loader)
{
    switch (loader) {
        case ::Runtime::Loader::Fabric:
            return QStringLiteral("fabric");
        case ::Runtime::Loader::Quilt:
            return QStringLiteral("quilt");
        case ::Runtime::Loader::Forge:
            return QStringLiteral("forge");
        case ::Runtime::Loader::NeoForge:
            return QStringLiteral("neoforge");
        default:
            return {};
    }
}

QString nameOf(const QString& loader)
{
    return loader == QLatin1String("fabric") ? QStringLiteral("Fabric") : loader == QLatin1String("quilt") ? QStringLiteral("Quilt") : loader == QLatin1String("forge") ? QStringLiteral("Forge") : loader == QLatin1String("neoforge") ? QStringLiteral("NeoForge") : QString();
}

// For a person: the name the site has, else the one the mod gives itself, else the file's.
QString titleOf(const WorldMatch& match)
{
    return !match.title.isEmpty() ? match.title : !match.mod.name.isEmpty() ? match.mod.name : match.mod.file;
}

QString whereWord(WorldMatch::Where where)
{
    switch (where) {
        case WorldMatch::Where::Modrinth:
            return QStringLiteral("modrinth");
        case WorldMatch::Where::CurseForge:
            return QStringLiteral("curseforge");
        case WorldMatch::Where::CurseForgePage:
            return QStringLiteral("page");
        case WorldMatch::Where::Unknown:
            return QStringLiteral("unknown");
        case WorldMatch::Where::NotListed:
            break;
    }
    return QStringLiteral("notListed");
}

bool canCome(const WorldMatch& match)
{
    return match.where == WorldMatch::Where::Modrinth || match.where == WorldMatch::Where::CurseForge || match.where == WorldMatch::Where::CurseForgePage;
}

}  // namespace

JoinMods* JoinMods::of(Window* window)
{
    if (!window || !window->library() || !window->app())
        return nullptr;
    if (auto* there = window->findChild<JoinMods*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new JoinMods(window, window->library(), window->app());
}

JoinMods::JoinMods(Window* window, Library* library, App* app) : QObject(window), m_library(library), m_app(app) {}

QString JoinMods::game() const
{
    return m_world.loader.isEmpty() ? QStringLiteral("Minecraft %1").arg(m_world.minecraft) : QStringLiteral("%1 %2").arg(nameOf(m_world.loader), m_world.minecraft);
}

// The world as a sentence names it.
QString JoinMods::placeName() const
{
    return m_way.worldName.isEmpty() ? tr("%1's world").arg(m_way.friendName) : m_way.worldName;
}

bool JoinMods::loaderMoves() const
{
    return !m_targetId.isEmpty() && !m_world.loader.isEmpty() && !m_into.of.loaderVersion.isEmpty() && m_into.of.loaderVersion != m_world.loaderVersion;
}

QString JoinMods::loaderNow() const
{
    return loaderMoves() ? QStringLiteral("%1 %2").arg(nameOf(m_world.loader), m_into.of.loaderVersion) : QString();
}

QString JoinMods::loaderThen() const
{
    return loaderMoves() ? QStringLiteral("%1 %2").arg(nameOf(m_world.loader), m_world.loaderVersion) : QString();
}

QString JoinMods::chosen() const
{
    if (!m_way.worldName.isEmpty() && !m_way.anyway)
        return {};
    // One for another Minecraft version or another loader is no way in at all.
    const InstanceItem* item = m_chosen.id.isEmpty() || (m_phase != QLatin1String("rules") && !sameGame(m_chosen.of)) ? nullptr : m_library->itemFor(m_chosen.id);
    return item ? item->name() : QString();
}

QVariantList JoinMods::manual() const
{
    return m_job ? m_job->manual() : m_labManual;
}

void JoinMods::setPhase(const QString& phase)
{
    m_phase = phase;
    emit changed();
}

void JoinMods::setProgress(const QString& stage, double progress)
{
    m_stage = stage;
    m_progress = std::clamp(progress, 0.0, 1.0);
    emit progressed();
    // Every ten: enough for somebody waiting on the other end, and few enough for the line they go over.
    const int percent = static_cast<int>(m_progress * 10) * 10;
    if (percent > m_toldPercent && m_way.getting) {
        m_toldPercent = percent;
        m_way.getting(percent);
    }
}

void JoinMods::clear()
{
    ++m_turn;
    delete m_find;
    if (m_job)
        m_job->disconnect(this);
    m_job = nullptr;
    m_making = nullptr;
    m_way = {};
    m_world = {};
    m_chosen = {};
    m_into = {};
    m_targetId.clear();
    m_targetName.clear();
    m_matches.clear();
    m_haveInstead.clear();
    m_looksOnly.clear();
    m_labManual.clear();
    m_rows.clear();
    m_fetchable = m_byHand = m_notListed = m_unknown = 0;
    m_bytes = 0;
    m_looks = 0;
    m_withLooks = true;
    m_progress = 0;
    m_toldPercent = -1;
    m_stage.clear();
    m_problem.clear();
}

WorldModList::Of JoinMods::ofInstance(BaseInstance* instance)
{
    WorldModList::Of out;
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    if (!minecraft)
        return out;
    out.modsFolder = minecraft->modsRoot();
    // One that is no longer shared, or whose newest version was declined, is not what the friend runs: its mods are compared.
    if (const auto attachment = ModrinthShared::Attachment::load(minecraft->instanceRoot()); attachment && !attachment->ended && attachment->declinedVersion < 0)
        out.sharedPack = attachment->id;
    return out;
}

bool JoinMods::sameGame(const WorldModList::Of& here) const
{
    return here.minecraft == m_world.minecraft && wordOf(here.loader) == m_world.loader;
}

void JoinMods::look(const Way& way, const PortalAccount::WorldMods& world)
{
    clear();
    m_way = way;
    m_world = world;
    setPhase(QString());

    QList<Here> all;
    QHash<QString, QStringList> put;
    QHash<QString, QString> folders;
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); i++) {
        BaseInstance* instance = list->at(i);
        const InstanceItem* item = m_library->itemFor(instance->id());
        if (!item)
            continue;
        const ::Runtime::LoaderFacts facts = gameFactsOf(item);
        const bool picked = instance->id() == way.instanceId;
        if (!picked && (facts.minecraftVersion != world.minecraft || wordOf(facts.loader) != world.loader))
            continue;
        Here here;
        here.id = instance->id();
        here.of = ofInstance(instance);
        here.of.minecraft = facts.minecraftVersion;
        here.of.loader = facts.loader;
        here.of.loaderVersion = facts.loaderVersion;
        const ForFriend note = readNote(instance->instanceRoot());
        here.ours = !note.friendId.isEmpty() && note.friendId == way.friendId;
        if (here.ours)
            put.insert(here.id, note.sums);
        here.shared = !world.shared.isEmpty() && PortalAccount::sharedMark(here.of.sharedPack, world.salt) == world.shared;
        if (picked && !here.shared && !world.shared.isEmpty()) {
            const auto attachment = ModrinthShared::Attachment::load(instance->instanceRoot());
            here.leftOut = attachment && !attachment->ended && attachment->isMember() && attachment->declinedVersion >= 0 &&
                           PortalAccount::sharedMark(attachment->id, world.salt) == world.shared;
        }
        here.pack = PortalAccount::gameOf(instance).pack;
        here.packVersion = here.pack.isEmpty() ? QString() : instance->getManagedPackVersionName();
        // Any other is the player's own business, and there can be a hundred of them to read.
        const bool same = !world.pack.isEmpty() && here.pack == world.pack;
        if (!picked && !here.ours && !here.shared && !same)
            continue;
        if (!world.rules.isEmpty())
            folders.insert(here.id, instance->gameRoot());
        if (picked && way.sure && way.worldName.isEmpty() && instance->isRunning()) {
            // The game is up already, and the player chose it; its mods are what they are.
            go(here.id);
            return;
        }
        all.append(here);
    }
    const int turn = m_turn;
    Discovery::offThread<QList<Here>>(
        this,
        [all, put, folders, theirs = world.mods]() mutable {
            for (Here& here : all) {
                if (const QString folder = folders.value(here.id); !folder.isEmpty()) {
                    here.rules = PortalAccount::rulesOf(folder);
                    if (here.rules.isEmpty())
                        here.rules = PortalAccount::kNoRules;
                }
                here.apart = PortalAccount::compareMods(theirs, WorldModList::readForComparing(here.of));
                const QStringList sums = put.value(here.id);
                here.leftOver = static_cast<int>(std::count_if(here.apart.extra.begin(), here.apart.extra.end(), [&sums](const WorldMod& mod) { return sums.contains(mod.sha1); }));
            }
            return all;
        },
        [this, turn](const QList<Here>& read) {
            if (turn == m_turn)
                compared(read);
        });
}

// Recipes, quests and scripts somebody changed by hand. A shared pack brings its own up to date on the way to the start.
bool JoinMods::rulesApart(const Here& here) const
{
    return !here.shared && !m_world.mods.isEmpty() && !m_world.rules.isEmpty() && !here.rules.isEmpty() && here.rules != m_world.rules &&
           !m_rulesFine.contains(m_way.friendId + m_world.rules + here.rules);
}

void JoinMods::ask(const QString& phase)
{
    setPhase(phase);
    if (m_way.asks)
        m_way.asks(false);
}

// The version that was left out is taken after all, in the one press that also joins: the start fetches it, and asks
// what it always asks about files nobody has checked.
void JoinMods::updateShared()
{
    const BaseInstance* instance = APPLICATION->instances()->getInstanceById(m_chosen.id);
    auto attachment = instance ? ModrinthShared::Attachment::load(instance->instanceRoot()) : std::nullopt;
    if (attachment) {
        attachment->declinedVersion = -1;
        attachment->declinedLive.clear();
        if (attachment->save(instance->instanceRoot()))
            return go(m_chosen.id);
    }
    // The question stays, with what went wrong under it: the same press tries again.
    m_problem = attachment ? tr("Portal could not write to %1. Check that the drive has room, then try again.").arg(instance->name())
                           : tr("The instance is no longer in your library.");
    emit changed();
}

void JoinMods::compared(QList<Here> all)
{
    const bool exact = !m_way.worldName.isEmpty();
    const auto good = [this, exact](const Here& here) {
        if (exact)
            return here.of.minecraft == m_world.minecraft && wordOf(here.of.loader) == m_world.loader && here.of.loaderVersion == m_world.loaderVersion && here.apart.same();
        // A world that asks for nothing takes any loader of the same version.
        return here.of.minecraft == m_world.minecraft && here.apart.inTheWay() == 0 && (wordOf(here.of.loader) == m_world.loader || here.apart.extra.isEmpty());
    };
    // The chosen one first, then the friend's own pack, then the one made for this friend before.
    for (const Here& here : std::as_const(all)) {
        if (here.id == m_way.instanceId) {
            m_chosen = here;
            // Its own pack brings it up to date by itself on the way to the start.
            if ((good(here) || (here.shared && !exact)) && (exact || !rulesApart(here)))
                return go(here.id);
        }
    }
    // The pack itself is asked about first: its settings and quests come with a version, and mods alone are half of one.
    if (!exact && !m_chosen.id.isEmpty()) {
        for (const Here& here : std::as_const(all)) {
            if (here.id != m_chosen.id && !m_world.pack.isEmpty() && here.pack == m_world.pack && good(here) && !rulesApart(here))
                return go(here.id);
        }
        if (m_chosen.leftOut)
            return ask(QStringLiteral("update"));
        if (PortalAccount::samePack(m_world.pack, m_chosen.pack) && m_world.pack != m_chosen.pack)
            return ask(QStringLiteral("version"));
        if (good(m_chosen))
            return ask(QStringLiteral("rules"));
    }
    for (const Here& here : std::as_const(all)) {
        if (exact ? here.shared && good(here) : here.shared)
            return go(here.id);
    }
    for (const Here& here : std::as_const(all)) {
        // One the player put mods of their own into since is theirs now, and a world that is opened here wants none of them.
        if (!here.ours || (exact && here.apart.extra.size() > here.leftOver))
            continue;
        // Another build of the loader is no reason to stay out while the mods are the same.
        if (good(here) && here.leftOver == 0)
            return go(here.id);
        m_into = here;
        m_targetId = here.id;
        if ((good(here) && !loaderMoves()) || (exact && here.apart.inTheWay() == 0 && here.of.minecraft == m_world.minecraft && here.of.loaderVersion == m_world.loaderVersion)) {
            // Only what Portal put in itself has to go, so there is nothing to ask.
            const InstanceItem* item = m_library->itemFor(here.id);
            m_targetName = item ? item->name() : QString();
            setPhase(QStringLiteral("getting"));
            setProgress(tr("Getting ready"), 0);
            return prepare();
        }
    }
    if (const InstanceItem* item = m_library->itemFor(m_targetId)) {
        m_targetName = item->name();
    } else {
        m_targetId.clear();
        QStringList taken;
        InstanceList* list = APPLICATION->instances();
        for (int i = 0; i < list->count(); i++)
            taken.append(list->at(i)->name());
        m_targetName = Discovery::freeInstanceName(placeName(), taken);
        // Nothing is there yet, so all of it is missing.
        m_into = {};
        m_into.apart = PortalAccount::compareMods(m_world.mods, {});
    }
    askSites();
}

void JoinMods::askSites()
{
    QList<WorldMod> wanted = m_into.apart.missing;
    m_haveInstead.clear();
    for (const auto& one : std::as_const(m_into.apart.changed)) {
        wanted.append(one.theirs);
        m_haveInstead.insert(one.theirs.sha1, one.mine.version);
    }
    m_looksOnly.clear();
    for (const WorldMod& mod : std::as_const(m_into.apart.onlyLooks)) {
        wanted.append(mod);
        m_looksOnly.append(mod.sha1);
    }
    m_problem.clear();
    setPhase(QStringLiteral("asking"));
    const int turn = m_turn;
    delete m_find;
    m_find = new Discovery::WorldModsFind(
        wanted,
        [this, turn](const QList<WorldMatch>& matches) {
            if (turn != m_turn)
                return;
            m_matches = matches;
            m_find->deleteLater();
            m_find = nullptr;
            offer();
        },
        this);
    m_find->start();
}

void JoinMods::setWithLooks(bool with)
{
    if (m_withLooks == with)
        return;
    m_withLooks = with;
    count();
    emit changed();
}

void JoinMods::count()
{
    m_rows.clear();
    m_fetchable = m_byHand = m_notListed = m_unknown = 0;
    m_bytes = 0;
    m_looks = 0;
    // What the player cannot leave to Portal comes first.
    QList<WorldMatch> sorted = m_matches;
    const auto weight = [](const WorldMatch& match) {
        switch (match.where) {
            case WorldMatch::Where::NotListed:
                return 0;
            case WorldMatch::Where::Unknown:
                return 1;
            case WorldMatch::Where::CurseForgePage:
                return 2;
            default:
                return 3;
        }
    };
    std::stable_sort(sorted.begin(), sorted.end(), [&](const WorldMatch& a, const WorldMatch& b) {
        return weight(a) != weight(b) ? weight(a) < weight(b) : QString::localeAwareCompare(titleOf(a), titleOf(b)) < 0;
    });
    for (const WorldMatch& match : std::as_const(sorted)) {
        const bool looks = m_looksOnly.contains(match.mod.sha1);
        if (looks) {
            // One that cannot be had is no loss, and nothing to tell anybody about.
            if (!canCome(match))
                continue;
            // Only for the friend's own screen: not worth a walk to a website.
            if (match.where == WorldMatch::Where::CurseForgePage)
                continue;
            ++m_looks;
        }
        // Left out, it stays on the list, so nothing in the window moves under the mouse.
        const bool left = looks && !m_withLooks;
        if (!left && match.where == WorldMatch::Where::CurseForgePage) {
            ++m_byHand;
        } else if (!left && canCome(match)) {
            ++m_fetchable;
            m_bytes += match.version.fileSize;
        } else if (!left) {
            ++(match.where == WorldMatch::Where::Unknown ? m_unknown : m_notListed);
        }
        m_rows.append(QVariantMap{ { QStringLiteral("name"), titleOf(match) },
                                   // As the site has it. Only for what no site lists the friend's own word is all there is.
                                   { QStringLiteral("version"), canCome(match) && !match.version.versionNumber.isEmpty() ? match.version.versionNumber : match.mod.version },
                                   { QStringLiteral("have"), m_haveInstead.value(match.mod.sha1) },
                                   { QStringLiteral("size"), static_cast<double>(canCome(match) ? match.version.fileSize : match.mod.size) },
                                   { QStringLiteral("where"), whereWord(match.where) },
                                   { QStringLiteral("looks"), looks },
                                   { QStringLiteral("left"), left },
                                   { QStringLiteral("page"), match.page } });
    }
}

void JoinMods::offer()
{
    count();
    setPhase(QStringLiteral("offer"));
    if (m_way.asks)
        m_way.asks(m_chosen.id.isEmpty() ? m_fetchable + m_byHand + m_notListed + m_unknown > 0 : m_chosen.apart.inTheWay() > 0);
}

void JoinMods::again()
{
    if (m_phase == QLatin1String("offer") || (m_phase == QLatin1String("failed") && m_matches.isEmpty()))
        askSites();
    else if (m_phase == QLatin1String("failed"))
        get();
}

void JoinMods::fail(const QString& why)
{
    m_problem = why;
    setPhase(QStringLiteral("failed"));
}

void JoinMods::openPage(const QString& address)
{
    const QUrl url(address);
    if (url.scheme() == QLatin1String("https"))
        DesktopServices::openUrl(url);
}

void JoinMods::get()
{
    if (m_phase == QLatin1String("update"))
        return updateShared();
    if (m_phase != QLatin1String("offer") && m_phase != QLatin1String("failed"))
        return;
    m_problem.clear();
    setPhase(QStringLiteral("getting"));
    setProgress(tr("Getting ready"), 0);
    prepare();
}

// The game and the loader come from the launcher's own lists. A version they do not know is not installed, whatever
// the friend's launcher calls it.
void JoinMods::prepare()
{
    const int turn = m_turn;
    Meta::Index* index = APPLICATION->metadataIndex();
    const QString loaderUid = Catalog::loaderUid(nameOf(m_world.loader));
    QStringList lists{ QStringLiteral("net.minecraft") };
    if (!loaderUid.isEmpty())
        lists.append(loaderUid);
    auto open = std::make_shared<int>(1);
    const auto done = [this, turn, open, loaderUid, index] {
        if (--*open > 0 || turn != m_turn)
            return;
        if (!index->get(QStringLiteral("net.minecraft"))->hasVersion(m_world.minecraft))
            return fail(tr("Minecraft %1 is not in Portal's version list, or the list could not be loaded.").arg(m_world.minecraft));
        if (!loaderUid.isEmpty() && !index->get(loaderUid)->hasVersion(m_world.loaderVersion))
            return fail(tr("%1 %2 is not in Portal's version list, or the list could not be loaded.").arg(nameOf(m_world.loader), m_world.loaderVersion));
        if (m_targetId.isEmpty())
            return make();
        BaseInstance* instance = APPLICATION->instances()->getInstanceById(m_targetId);
        auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
        if (!minecraft)
            return fail(tr("The instance for %1 is no longer in your library. Try again, and Portal makes a new one.").arg(placeName()));
        if (minecraft->isRunning())
            return fail(tr("%1 is running. Close it, then try again.").arg(m_targetName));
        if (!loaderUid.isEmpty() && m_into.of.loaderVersion != m_world.loaderVersion) {
            // The friend is on another build of the loader; this instance is there to follow them, and the player said yes.
            PackProfile* profile = minecraft->getPackProfile();
            if (!profile->isLoaded())
                (void)profile->reload(Net::Mode::Offline);
            if (!profile->getComponent(loaderUid) || !profile->setComponentVersion(loaderUid, m_world.loaderVersion, true))
                return fail(tr("%1 could not be moved to %2 %3.").arg(m_targetName, nameOf(m_world.loader), m_world.loaderVersion));
            profile->saveNow();
        }
        fill(m_targetId);
    };
    for (const QString& uid : std::as_const(lists)) {
        const Meta::VersionList::Ptr list = index->get(uid);
        if (list->isLoaded())
            continue;
        const Task::Ptr task = list->getLoadTask();
        if (!task)
            continue;
        ++*open;
        // Held until it is over; what it loaded is asked for above, not taken from how it ended.
        connect(task.get(), &Task::finished, this, [task, done] { done(); }, Qt::SingleShotConnection);
        if (!task->isRunning())
            task->start();
    }
    done();
}

void JoinMods::make()
{
    const int turn = m_turn;
    Meta::Index* index = APPLICATION->metadataIndex();
    const BaseVersion::Ptr game = index->get(QStringLiteral("net.minecraft"))->getVersion(m_world.minecraft);
    const QString loaderUid = Catalog::loaderUid(nameOf(m_world.loader));
    auto* creation = loaderUid.isEmpty() ? new VanillaCreationTask(game) : new VanillaCreationTask(game, loaderUid, index->get(loaderUid)->getVersion(m_world.loaderVersion));
    creation->setName(m_targetName);
    creation->setIcon(QStringLiteral("default"));
    // The start fetches the game's own files, with its progress on the instance.
    creation->setFetchGameFiles(false);
    InstanceList* list = APPLICATION->instances();
    Task* staged = list->wrapInstanceTask(creation);
    m_making = staged;
    auto made = std::make_shared<QString>();
    // The list says which one is new; a name could belong to another.
    connect(list, &InstanceList::instanceSelectRequest, staged, [made](const QString& id) { *made = id; });
    setProgress(tr("Making the instance"), 0.02);
    connect(staged, &Task::succeeded, this, [this, turn, made] {
        if (turn != m_turn)
            return;
        BaseInstance* instance = APPLICATION->instances()->getInstanceById(*made);
        if (!instance || !writeNote(instance->instanceRoot(), { m_way.friendId, {} }))
            return fail(tr("The instance was made, but Portal could not note whose world it is for. Check that the drive has room, then try again."));
        m_targetId = *made;
        emit changed();
        fill(*made);
    });
    connect(staged, &Task::failed, this, [this, turn](const QString& reason) {
        if (turn == m_turn)
            fail(reason.isEmpty() ? tr("The instance could not be made.") : reason);
    });
    connect(staged, &Task::finished, staged, &QObject::deleteLater);
    staged->start();
}

void JoinMods::fill(const QString& instanceId)
{
    auto* instance = dynamic_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(instanceId));
    if (!instance)
        return fail(tr("The instance is no longer in your library."));
    const QString folder = instance->modsRoot();
    QList<Discovery::InstallStep> steps;
    QList<int> byHand;
    ForFriend note = readNote(instance->instanceRoot());
    note.friendId = m_way.friendId;
    // Before this evening's are added: what else is in there is the player's own.
    const QStringList portalPut = note.sums;
    for (const WorldMatch& match : std::as_const(m_matches)) {
        const bool looks = m_looksOnly.contains(match.mod.sha1);
        if (!canCome(match) || (looks && (!m_withLooks || match.where == WorldMatch::Where::CurseForgePage)))
            continue;
        Discovery::InstallStep step;
        step.pack = match.pack;
        step.version = match.version;
        step.folder = folder;
        step.indexDir = QDir(folder).filePath(QStringLiteral(".index"));
        step.title = titleOf(match);
        step.switchOff = true;
        step.portalPut = portalPut;
        if (match.where == WorldMatch::Where::CurseForgePage)
            byHand.append(static_cast<int>(steps.size()));
        steps.append(step);
        if (!note.sums.contains(match.mod.sha1))
            note.sums.append(match.mod.sha1);
    }
    // What Portal put in for an earlier evening and the world runs no longer is switched off, not thrown away.
    QList<Discovery::FilesTask::Wake> rest;
    for (const WorldMod& mod : std::as_const(m_into.apart.extra)) {
        if (note.sums.contains(mod.sha1))
            rest.append({ folder, mod.file, mod.name.isEmpty() ? mod.file : mod.name });
    }
    // Written before the files are there: one that is named and never came does no harm, the other way round it would
    // later pass for the player's own.
    if (!writeNote(instance->instanceRoot(), note))
        return fail(tr("Portal could not write to %1. Check that the drive has room, then try again.").arg(m_targetName));
    if (steps.isEmpty() && rest.isEmpty())
        return go(instanceId);
    Discover* discover = Discover::ensure(m_library, m_app, m_library->parent());
    QStringList files{ instanceId };
    for (const Discovery::InstallStep& step : std::as_const(steps))
        files.append(step.version.fileName + QLatin1Char('|') + step.version.hash);
    for (const Discovery::FilesTask::Wake& one : std::as_const(rest))
        files.append(QLatin1Char('-') + one.fileName);
    const bool goesOn = discover && m_lastJob && m_lastJob->instanceId() == instanceId && m_lastJob->phase() != QLatin1String("done") && m_lastJob->phase() != QLatin1String("failed");
    if (goesOn && m_lastFiles == files) {
        // They were here before, and this is still on its way from then.
        m_job = m_lastJob;
    } else {
        if (goesOn)
            discover->cancel(m_lastJob);
        m_job = discover ? qobject_cast<DiscoverJob*>(discover->addGiven(steps, byHand, rest, instanceId, tr("The mods of %1").arg(placeName()))) : nullptr;
    }
    if (!m_job)
        return fail(tr("It could not be added to the install queue."));
    m_lastJob = m_job;
    m_lastFiles = files;
    connect(m_job, &DiscoverJob::changed, this, &JoinMods::watchJob);
    connect(m_job, &DiscoverJob::phaseChanged, this, &JoinMods::watchJob);
    // Taken off the install list, there or on another page.
    connect(m_job, &QObject::destroyed, this, [this, turn = m_turn] {
        if (turn == m_turn && (m_phase == QLatin1String("getting") || m_phase == QLatin1String("byHand")))
            fail(tr("The download was stopped."));
    });
    watchJob();
}

void JoinMods::watchJob()
{
    if (!m_job || (m_phase != QLatin1String("getting") && m_phase != QLatin1String("byHand")))
        return;
    const QString phase = m_job->phase();
    if (phase == QLatin1String("done")) {
        go(m_targetId);
    } else if (phase == QLatin1String("failed")) {
        const QString why = m_job->error();
        m_job->disconnect(this);
        m_job = nullptr;
        // What did arrive is kept, so trying again only fetches the rest.
        fail(why.isEmpty() ? tr("The download did not finish.") : why);
    } else if (phase == QLatin1String("blocked")) {
        setPhase(QStringLiteral("byHand"));
    } else {
        if (m_phase != QLatin1String("getting"))
            setPhase(QStringLiteral("getting"));
        setProgress(m_job->stage(), m_job->progress());
    }
}

void JoinMods::go(const QString& instanceId)
{
    const auto then = m_way.go;
    const auto getting = m_toldPercent >= 0 ? m_way.getting : nullptr;
    clear();
    setPhase(QString());
    if (getting)
        getting(100);
    if (then)
        then(instanceId);
}

void JoinMods::goAnyway()
{
    static const QStringList open{ QStringLiteral("offer"), QStringLiteral("failed"), QStringLiteral("asking"), QStringLiteral("version"), QStringLiteral("update"), QStringLiteral("rules") };
    if (m_chosen.id.isEmpty() || !open.contains(m_phase))
        return;
    if (m_phase == QLatin1String("rules"))
        m_rulesFine.append(m_way.friendId + m_world.rules + m_chosen.rules);
    if (!m_way.worldName.isEmpty()) {
        if (!m_way.anyway)
            return;
        m_way.go = m_way.anyway;
    }
    go(m_chosen.id);
}

void JoinMods::turnBack()
{
    const auto back = m_way.back;
    Task* making = m_making;
    QObject* job = m_job;
    clear();
    setPhase(QString());
    if (making)
        APPLICATION->instances()->cancelInstanceTask(making);
    if (job && Discover::active())
        Discover::active()->cancel(job);
    if (back)
        back();
}

void JoinMods::closed(const QString& friendId)
{
    if (m_way.friendId != friendId || m_way.friendId.isEmpty())
        return;
    const QString name = m_way.friendName;
    QObject* job = m_job;
    Task* making = m_making;
    clear();
    setPhase(QString());
    // An instance that is not whole yet would stay in the library with nothing to say whom it is for.
    if (making)
        APPLICATION->instances()->cancelInstanceTask(making);
    if (!job)
        return;
    if (Discover::active())
        Discover::active()->cancel(job);
    m_app->toast(QStringLiteral("info"), tr("%1's world is not open to you any more").arg(name), tr("Portal stopped fetching its mods."));
}

void JoinMods::lab(const QVariantMap& command)
{
    clear();
    m_way.friendName = command.value(QStringLiteral("name"), QStringLiteral("Juniper")).toString();
    m_way.friendUuid = command.value(QStringLiteral("uuid")).toString();
    m_way.worldName = command.value(QStringLiteral("world")).toString();
    if (command.value(QStringLiteral("owner")).toBool())
        m_way.anyway = [](const QString&) {};
    m_world.minecraft = QStringLiteral("1.21.1");
    m_world.loader = QStringLiteral("fabric");
    m_chosen.id = command.value(QStringLiteral("instance")).toString();
    m_chosen.of.minecraft = m_world.minecraft;
    m_chosen.of.loader = ::Runtime::Loader::Fabric;
    m_world.packVersion = command.value(QStringLiteral("theirVersion")).toString();
    m_chosen.packVersion = command.value(QStringLiteral("myVersion")).toString();
    m_targetName = command.value(QStringLiteral("target"), placeName()).toString();
    m_into.of.loaderVersion = command.value(QStringLiteral("loaderNow")).toString();
    m_world.loaderVersion = command.value(QStringLiteral("loaderThen")).toString();
    if (!m_into.of.loaderVersion.isEmpty())
        m_targetId = QStringLiteral("lab");
    for (const QVariant& value : command.value(QStringLiteral("mods")).toList()) {
        const QVariantMap one = value.toMap();
        WorldMatch match;
        match.mod.name = one.value(QStringLiteral("name")).toString();
        match.mod.file = match.mod.name + QStringLiteral(".jar");
        match.mod.version = one.value(QStringLiteral("version")).toString();
        match.mod.size = one.value(QStringLiteral("size")).toLongLong();
        match.version.fileSize = match.mod.size;
        match.mod.sha1 = match.mod.name;
        match.page = one.value(QStringLiteral("page")).toString();
        const QString where = one.value(QStringLiteral("where"), QStringLiteral("modrinth")).toString();
        match.where = where == QLatin1String("modrinth")     ? WorldMatch::Where::Modrinth
                      : where == QLatin1String("curseforge") ? WorldMatch::Where::CurseForge
                      : where == QLatin1String("page")       ? WorldMatch::Where::CurseForgePage
                      : where == QLatin1String("unknown")    ? WorldMatch::Where::Unknown
                                                             : WorldMatch::Where::NotListed;
        if (one.contains(QStringLiteral("have")))
            m_haveInstead.insert(match.mod.sha1, one.value(QStringLiteral("have")).toString());
        if (one.value(QStringLiteral("looks")).toBool())
            m_looksOnly.append(match.mod.sha1);
        m_matches.append(match);
    }
    count();
    m_labManual = command.value(QStringLiteral("manual")).toList();
    m_problem = command.value(QStringLiteral("problem")).toString();
    m_stage = command.value(QStringLiteral("stage")).toString();
    m_progress = command.value(QStringLiteral("progress")).toDouble();
    emit progressed();
    setPhase(command.value(QStringLiteral("phase")).toString());
}

}  // namespace Portal
