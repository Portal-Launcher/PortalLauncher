// SPDX-License-Identifier: GPL-3.0-only
#include "WorldTrial.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStorageInfo>
#include <QThread>
#include <QUuid>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>
#include <utility>

#include "Application.h"
#include "InstanceImportTask.h"
#include "InstanceList.h"
#include "LaunchController.h"
#include "TrialMods.h"
#include "care/Housekeeper.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverPrompts.h"
#include "launch/LaunchTask.h"
#include "logs/CrashAnalyzer.h"
#include "logs/GameLogText.h"
#include "meta/Index.h"
#include "minecraft/Component.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/launch/MinecraftTarget.h"
#include "settings/INISettingsObject.h"
#include "store/FolderMove.h"
#include "ui/shell/ActivityLedger.h"
#include "ui/shell/InstanceContentFacts.h"
#include "ui/shell/InstanceGame.h"
#include "ui/shell/NoticesBackend.h"
#include "updates/UpdateFacts.h"
#include "updates/UpdateScan.h"
#include "worldspace/WorldFiles.h"
#include "worldspace/WorldIds.h"

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <csignal>
#endif

namespace WorldTest {

namespace {

const QString GAME = QStringLiteral("net.minecraft");

constexpr qint64 ROOM = 2LL << 30;                 // for the new version's own files, and to leave the drive some air
constexpr qint64 UP_MS = 20LL * 60 * 1000;         // a big pack on a slow PC takes this long
constexpr qint64 OPEN_MS = 15LL * 60 * 1000;
constexpr qint64 WONDER_MS = 45LL * 1000;          // up and not opening: it probably asks something
constexpr qint64 LOOK_MS = 30LL * 1000;
constexpr qint64 CLOSE_MS = 120LL * 1000;
constexpr int KEPT = 200;
constexpr int HAND_DAYS = 60;
// And of so many, the exact files each mod became. An older one is tried again before the instance changes.
constexpr int KEPT_FILES = 6;

// The questions a pack's import can stop to ask. Nobody is there to answer for a test, so what needs a person ends it.
class TrialPrompts : public Discovery::Prompts {
   public:
    QString refused;

    bool updateExisting(const QString&) override { return false; }
    bool takeNewName(const QString&, const QString&) override { return false; }
    bool chooseOptional(const QStringList&, QStringList* chosen) override
    {
        chosen->clear();
        return true;
    }
    bool blockedFiles(QList<BlockedMod>&, const QString&) override
    {
        refused = WorldTrial::tr("This version of the pack has files that only you can download, so Portal cannot try it by itself.");
        return false;
    }
    bool carryOn(const QString&, const QString&) override { return true; }
    bool trustFiles(const QStringList&) override
    {
        refused = WorldTrial::tr("This version of the pack brings files that neither Modrinth nor CurseForge has checked, so Portal does not run it without you.");
        return false;
    }
};

TrialPrompts& prompts()
{
    static TrialPrompts one;
    return one;
}

QString stampOf(const QString& world)
{
    const QFileInfo level(world + QLatin1String("/level.dat"));
    return level.isFile() ? QString::number(level.lastModified().toMSecsSinceEpoch()) + QLatin1Char('-') + QString::number(level.size()) : QString();
}

// The mods that are switched on, so that a result can tell whether they are still the ones it was made with.
QString modsStampOf(const QString& game)
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    for (const QFileInfo& info : QDir(game + QStringLiteral("/mods")).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files, QDir::Name))
        hash.addData((info.fileName() + QLatin1Char('/') + QString::number(info.size()) + QLatin1Char('\n')).toUtf8());
    return QString::fromLatin1(hash.result().toHex());
}

// What the instance runs: "1.21.1" and its loader, as one word.
QString runsOf(MinecraftInstance* instance)
{
    const PackProfile* profile = instance->loadedPackProfile();
    if (!profile)
        return {};
    QStringList out{ profile->getComponentVersion(QStringLiteral("net.minecraft")) };
    for (const char* uid : { "net.fabricmc.fabric-loader", "org.quiltmc.quilt-loader", "net.neoforged", "net.minecraftforge", "com.mumfrey.liteloader" }) {
        if (const QString version = profile->getComponentVersion(QLatin1String(uid)); !version.isEmpty())
            out.append(QLatin1String(uid) + QLatin1Char(' ') + version);
    }
    return out.join(QLatin1Char(' '));
}

QByteArray bytesOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The mods the player put into an instance made from a pack.
QStringList ownMods(const QString& root, const QString& mods)
{
    using namespace Portal;
    const QByteArray manifest = bytesOf(root + QStringLiteral("/flame/manifest.json"));
    const ContentFacts::PackFiles pack =
        manifest.isEmpty() ? ContentFacts::modrinthPack(bytesOf(root + QStringLiteral("/mrpack/modrinth.index.json")),
                                                        bytesOf(root + QStringLiteral("/mrpack/overrides.txt")) + '\n' + bytesOf(root + QStringLiteral("/mrpack/client-overrides.txt")))
                           : ContentFacts::flamePack(manifest, bytesOf(root + QStringLiteral("/flame/overrides.txt")));
    QStringList out;
    if (!pack.known)
        return out;
    QHash<QString, Updates::Have> known;
    for (const Updates::Have& have : Updates::scanPlaces({ { QStringLiteral("mod"), mods } }).haves)
        known.insert(have.fileName, have);
    for (const QFileInfo& info : QDir(mods).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files)) {
        const Updates::Have have = known.value(info.fileName());
        if (have.origin == QLatin1String("pack"))
            continue;
        if (have.origin == QLatin1String("added")
            || !ContentFacts::fromPack(pack, QStringLiteral("mods/") + info.fileName(), Discovery::rawIdOfKey(have.key)))
            out.append(info.fileName());
    }
    return out;
}

QStringList jarsIn(const QString& mods)
{
    QStringList out;
    for (const QFileInfo& info : QDir(mods).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files))
        out.append(info.filePath());
    return out;
}

// As if the player pressed the window's cross: the game saves and goes.
bool askToClose(qint64 pid)
{
    if (pid <= 0)
        return false;
#ifdef Q_OS_WIN
    struct Search {
        DWORD pid;
        bool asked;
    } search{ static_cast<DWORD>(pid), false };
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            auto* of = reinterpret_cast<Search*>(data);
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            if (owner == of->pid && IsWindowVisible(window) && !GetWindow(window, GW_OWNER))
                of->asked = PostMessageW(window, WM_CLOSE, 0, 0) != 0 || of->asked;
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.asked;
#else
    // Minecraft saves the world on its way out of this one.
    return ::kill(static_cast<pid_t>(pid), SIGTERM) == 0;
#endif
}

struct Copied {
    QString problem;
};

struct Read {
    WorldSpace::WorldIds world;
    WorldSpace::KnownIds had;
    Heads heads;
};

struct Seen {
    WorldSpace::WorldIds after;
    Changed changed;
    WorldSpace::KnownIds has;
    QString crash;
    QString crashWhy;
};

}  // namespace

WorldTrial* WorldTrial::get()
{
    static QPointer<WorldTrial> one;
    if (!one)
        one = new WorldTrial(APPLICATION);
    return one;
}

WorldTrial::WorldTrial(QObject* parent)
    : QObject(parent)
    , m_file(QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("portal/world-tests.json")), tr("What Portal found out when it tried your worlds on other versions is gone. The worlds are fine."))
{
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &WorldTrial::tick);
}

WorldTrial::~WorldTrial()
{
    if (m_stop)
        *m_stop = true;
}

template <typename T>
void WorldTrial::aside(std::function<T()> work, std::function<void(const T&)> done)
{
    const int turn = m_turn;
    Discovery::offThread<T>(this, std::move(work), [this, turn, done = std::move(done)](const T& result) {
        // Stopped, or another one by now.
        if (turn == m_turn && busy())
            done(result);
    });
}

void WorldTrial::go(Step step, double progress)
{
    if (m_step == step && std::abs(m_progress - progress) < 0.004)
        return;
    m_step = step;
    m_progress = progress;
    emit changed();
}

QString WorldTrial::game() const
{
    return m_instance ? m_instance->gameRoot() : m_root + QStringLiteral("/minecraft");
}

QString WorldTrial::world() const
{
    return game() + QStringLiteral("/saves/") + m_folder;
}

QString WorldTrial::begin(MinecraftInstance* instance, const QString& folder, const QString& worldName, const Target& target)
{
    if (busy())
        return tr("Another world is being tried. One at a time.");
    if (!APPLICATION->updatesAreAllowed())
        return tr("A game is running. Close it first, or both would be slow.");
    if (FolderMove::underWay())
        return tr("Your instances are being moved. Try it once that is done.");
    if (target.ofPack() && Discovery::Prompts::active())
        return tr("Something is being installed. Try it once that is done.");
    if (!APPLICATION->accounts()->defaultAccount())
        return tr("Sign in first. Minecraft only starts for someone who has it.");
    m_worldPath = instance->gameRoot() + QStringLiteral("/saves/") + folder;
    if (WorldSpace::lockOf(m_worldPath) == WorldSpace::Lock::Held)
        return tr("The world is open. Close it first.");
    m_root = APPLICATION->instances()->getStagedInstancePath({});
    if (m_root.isEmpty())
        return tr("There is no place for the copy beside your instances.");
    m_below = QFileInfo(m_root).path();

    m_turn++;
    m_instanceId = instance->id();
    m_folder = folder;
    m_worldName = worldName;
    m_realRoot = instance->instanceRoot();
    m_realGame = instance->gameRoot();
    m_stamp = stampOf(m_worldPath);
    m_modsStamp = modsStampOf(m_realGame);
    m_ran = runsOf(instance);
    m_bring = {};
    m_target = target;
    m_stop = std::make_shared<std::atomic_bool>(false);
    m_facts = {};
    m_facts.version = target.name;
    m_heads.clear();
    m_asking = m_stopping = m_gameUp = m_closing = m_modsDone = m_idsDone = false;
    m_launchProblem.clear();
    // What it is made of may not be on the disk yet.
    if (PackProfile* profile = instance->loadedPackProfile())
        profile->saveNow();
    instance->saveNow();

    if (Portal::Activity* activity = Portal::Activity::current()) {
        const QString job = activity->add(QStringLiteral("world"), tr("Trying %1 on %2").arg(worldName, target.name), m_instanceId, { .cancel = [this] { stop(); }, .retry = {}, .dismiss = {} });
        const QPointer<Portal::Activity> ledger(activity);
        auto* until = new QObject(this);
        connect(this, &WorldTrial::ended, until, [until, ledger, job](const QString&, const QString&, const QString&, const QString& problem, bool answered) {
            if (ledger && answered)
                ledger->succeed(job);
            else if (ledger && !problem.isEmpty())
                ledger->fail(job, problem);
            else if (ledger)
                ledger->drop(job);
            until->deleteLater();
        });
    }
    // What was taken over from the player's downloads for earlier ones is only a copy, and not kept for ever.
    m_hand = QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("portal/world-mods"));
    for (const QFileInfo& old : QDir(m_hand).entryInfoList(QDir::Files)) {
        if (old.lastModified().daysTo(QDateTime::currentDateTime()) > HAND_DAYS)
            QFile::remove(old.filePath());
    }
    go(Step::Copying, 0);
    copyFiles();
    return {};
}

void WorldTrial::copyFiles()
{
    const QPointer<WorldTrial> self(this);
    const int turn = m_turn;
    aside<Copied>(
        [self, turn, stop = m_stop, root = m_realRoot, game = m_realGame, from = m_worldPath, copy = m_root, to = m_target.ofPack() ? m_root + QStringLiteral("/kept/world") : world(), toGame = this->game(), pack = m_target.ofPack()] {
            Copied out;
            CopyPlan plan = planWorld(from, to, stop.get());
            if (!pack) {
                plan += planInstance(root, copy, stop.get());
                plan += planGame(game, toGame, stop.get());
            } else {
                const QString options = game + QStringLiteral("/options.txt");
                if (QFileInfo::exists(options))
                    plan.items.append({ options, copy + QStringLiteral("/kept/options.txt"), QFileInfo(options).size() });
                plan.folders.append(copy + QStringLiteral("/kept/mods"));
                for (const QString& name : ownMods(root, game + QStringLiteral("/mods"))) {
                    const QFileInfo info(game + QStringLiteral("/mods/") + name);
                    plan.items.append({ info.filePath(), copy + QStringLiteral("/kept/mods/") + name, info.size() });
                    plan.bytes += info.size();
                }
            }
            if (!plan.link.isEmpty()) {
                out.problem = WorldTrial::tr("\"%1\" is a link to a folder somewhere else, so Portal cannot make a copy that is safe to play with.").arg(plan.link);
                return out;
            }
            const QStorageInfo drive(copy);
            if (drive.isValid() && drive.bytesAvailable() < plan.bytes + ROOM) {
                out.problem = WorldTrial::tr("The copy needs %1 and the drive has %2 left.").arg(WorldSpace::sizeWord(plan.bytes + ROOM), WorldSpace::sizeWord(drive.bytesAvailable()));
                return out;
            }
            // Said twenty times on the way and not for every file.
            qint64 said = 0;
            const auto told = [&](qint64 done) {
                if (plan.bytes <= 0 || done - said < plan.bytes / 50)
                    return;
                said = done;
                QMetaObject::invokeMethod(
                    qApp,
                    [self, turn, part = static_cast<double>(done) / static_cast<double>(plan.bytes)] {
                        if (self && self->m_turn == turn && self->m_step == Step::Copying)
                            self->go(Step::Copying, part);
                    },
                    Qt::QueuedConnection);
            };
            const QString before = stampOf(from);
            if (!WorldTest::copy(plan, stop.get(), told, &out.problem) && out.problem.isEmpty())
                return out;
            // A world that was opened meanwhile was copied half before and half after.
            if (out.problem.isEmpty() && (WorldSpace::lockOf(from) == WorldSpace::Lock::Held || stampOf(from) != before))
                out.problem = WorldTrial::tr("The world was opened while it was being copied. Close it and try again.");
            return out;
        },
        [this](const Copied& copied) {
            if (m_stopping)
                finish({}, false);
            else if (!copied.problem.isEmpty())
                finish(copied.problem, false);
            else if (m_target.ofPack())
                importPack();
            else
                makeInstance();
        });
}

void WorldTrial::makeInstance()
{
    go(Step::Preparing);
    m_instance = std::make_unique<MinecraftInstance>(APPLICATION->settings(), std::make_unique<INISettingsObject>(m_root + QStringLiteral("/instance.cfg")), m_root);
    m_instance->setTrial(true);
    prepareSettings();
    changeVersion();
}

// Nothing of the player's besides the game itself is started for a test, nothing is counted, and no window opens.
void WorldTrial::prepareSettings()
{
    m_instance->regenerateUuid();
    SettingsObject* settings = m_instance->settings();
    const SettingsObject::Lock lock(settings);
    settings->set("OverrideCommands", true);
    for (const char* command : { "PreLoadCommand", "PreLaunchCommand", "WrapperCommand", "PostExitCommand" })
        settings->set(QString::fromLatin1(command), QString());
    settings->set("OverrideConsole", true);
    for (const char* console : { "ShowConsole", "ShowConsoleOnError", "AutoCloseConsole" })
        settings->set(QString::fromLatin1(console), false);
    settings->set("OverrideMiscellaneous", true);
    settings->set("CloseAfterLaunch", false);
    settings->set("QuitAfterGameStop", false);
    settings->set("OverrideRuntime", true);
    settings->set("RuntimeBoost", false);
    settings->set("OverrideGameTime", true);
    settings->set("RecordGameTime", false);
    settings->set("OverrideWindow", true);
    settings->set("LaunchMaximized", false);
    settings->set("NoPortalAgent", true);
    settings->set("JoinServerOnLaunch", false);
    settings->set("BackupWorldsOnLaunch", false);
    settings->set("ManagedPackUpdateOnLaunch", false);
    settings->set("GlobalDataPacksEnabled", false);
    settings->set("Profiler", QString());
    settings->set("linkedInstances", QStringLiteral("[]"));
    settings->set("shortcuts", QString());
    // The Java chosen for the old version may not run the new one.
    if (APPLICATION->settings()->get("AutomaticJavaSwitch").toBool() && settings->get("AutomaticJava").toBool()) {
        settings->set("OverrideJavaLocation", false);
        settings->set("JavaPath", QString());
    }
}

void WorldTrial::changeVersion()
{
    PackProfile* profile = m_instance->loadedPackProfile();
    if (!profile) {
        finish(tr("What the instance is made of (mmc-pack.json) cannot be read."), false);
        return;
    }
    QList<Portal::InstanceGame::Component> now;
    for (int row = 0; row < profile->rowCount(); row++) {
        if (const ComponentPtr component = profile->getComponent(static_cast<size_t>(row)))
            now.append({ component->getID(), component->getVersion() });
    }
    // The same steps the change itself takes, see InstanceGame::change.
    const auto steps = Portal::InstanceGame::plan(now, m_target.minecraft, m_target.loaderUid, m_target.loaderVersion);
    for (const auto& component : steps.set) {
        const ComponentPtr there = profile->getComponent(component.uid);
        if (there && there->isCustom()) {
            finish(tr("%1 is edited by hand in this instance, so its version cannot change.").arg(there->getName()), false);
            return;
        }
    }
    for (const QString& uid : steps.remove)
        profile->remove(uid);
    for (const auto& component : steps.set) {
        profile->setComponentVersion(component.uid, component.version, component.uid == GAME);
        if (const ComponentPtr there = profile->getComponent(component.uid); there && !there->isEnabled())
            there->setEnabled(true);
    }
    profile->saveNow();
    profile->resolve(Net::Mode::Online);
    m_task = profile->getCurrentTask();
    if (!m_task || !m_task->isRunning()) {
        mods();
        return;
    }
    const int turn = m_turn;
    connect(m_task.get(), &Task::finished, this, [this, turn] {
        if (turn != m_turn || !busy() || !m_instance)
            return;
        const bool fine = m_task && m_task->wasSuccessful();
        m_task.reset();
        if (m_stopping) {
            finish({}, false);
        } else if (!fine) {
            finish(tr("The details of %1 could not be fetched. Check the connection.").arg(m_target.name), false);
        } else {
            m_instance->getPackProfile()->saveNow();
            mods();
        }
    }, Qt::QueuedConnection);
}

void WorldTrial::importPack()
{
    go(Step::Fetching);
    if (Discovery::Prompts::active()) {
        finish(tr("Something is being installed. Try it once that is done."), false);
        return;
    }
    const auto* real = dynamic_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(m_instanceId));
    if (!real) {
        finish(tr("The instance is gone."), false);
        return;
    }
    // Said without the instance it belongs to and under a name no pack has: with either, the import would take the
    // player's own instance for the one to update.
    auto* import = new InstanceImportTask(QUrl(m_target.packUrl), true, nullptr, { { QStringLiteral("pack_id"), real->getManagedPackID() }, { QStringLiteral("pack_version_id"), m_target.packVersionId } });
    import->setParentSettings(APPLICATION->settings());
    import->setStagingPath(m_root);
    import->setOriginalName(QStringLiteral("portal-trial-") + QUuid::createUuid().toString(QUuid::Id128), m_target.packVersion);
    import->setName(m_target.name);
    // Any icon but "default", which would put the pack's own among the player's.
    import->setIcon(real->iconKey() == QLatin1String("default") ? QStringLiteral("grass") : real->iconKey());
    import->setConfirmUpdate(false);
    import->setFetchGameFiles(false);
    prompts().refused.clear();
    Discovery::Prompts::setActive(&prompts());
    m_task.reset(import);
    connect(import, &Task::progress, this, [this](qint64 current, qint64 total) {
        if (m_step == Step::Fetching)
            go(Step::Fetching, total > 0 ? static_cast<double>(current) / static_cast<double>(total) : -1);
    });
    const int turn = m_turn;
    const auto why = std::make_shared<QString>();
    connect(import, &Task::failed, this, [why](const QString& reason) { *why = reason; });
    connect(import, &Task::finished, this, [this, turn, why] {
        if (Discovery::Prompts::active() == &prompts())
            Discovery::Prompts::setActive(nullptr);
        if (turn != m_turn || !busy())
            return;
        const bool fine = m_task && m_task->wasSuccessful();
        m_task.reset();
        if (m_stopping) {
            finish({}, false);
            return;
        }
        if (!fine) {
            finish(!prompts().refused.isEmpty() ? prompts().refused : why->isEmpty() ? tr("%1 could not be put together.").arg(m_target.name) : *why, false);
            return;
        }
        go(Step::Preparing);
        m_instance = std::make_unique<MinecraftInstance>(APPLICATION->settings(), std::make_unique<INISettingsObject>(m_root + QStringLiteral("/instance.cfg")), m_root);
        m_instance->setTrial(true);
        prepareSettings();
        PackProfile* profile = m_instance->loadedPackProfile();
        if (!profile) {
            finish(tr("%1 could not be put together.").arg(m_target.name), false);
            return;
        }
        m_target.minecraft = profile->getComponentVersion(GAME);
        for (const QString& uid : Portal::InstanceGame::loaderUids()) {
            if (const QString version = profile->getComponentVersion(uid); !version.isEmpty()) {
                m_target.loaderUid = uid;
                m_target.loaderVersion = version;
            }
        }
        profile->resolve(Net::Mode::Online);
        m_task = profile->getCurrentTask();
        if (!m_task || !m_task->isRunning()) {
            mods();
            return;
        }
        connect(m_task.get(), &Task::finished, this, [this, turn] {
            if (turn != m_turn || !busy())
                return;
            m_task.reset();
            if (m_stopping)
                finish({}, false);
            else
                mods();
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
    import->start();
}

void WorldTrial::mods()
{
    go(Step::Fetching, 0);
    // The mods and what is in the world are looked at side by side: one waits for the network, the other for the disk.
    const QString folder = game() + QStringLiteral("/mods");
    QSet<QString> only;
    if (m_target.ofPack()) {
        // The pack is put together. The world and what the player added go where its game will look.
        QDir().mkpath(game() + QStringLiteral("/saves"));
        if (!QDir().rename(m_root + QStringLiteral("/kept/world"), world())) {
            finish(tr("The copy of the world could not be put into the new version."), false);
            return;
        }
        const QDir kept(m_root + QStringLiteral("/kept/mods"));
        QDir().mkpath(folder);
        for (const QString& name : kept.entryList({ QStringLiteral("*.jar") }, QDir::Files)) {
            if (QFileInfo::exists(folder + QLatin1Char('/') + name) || QFile::rename(kept.filePath(name), folder + QLatin1Char('/') + name))
                only.insert(name);
        }
    }
    readIds();
    Discovery::Target target;
    target.mcVersion = m_target.minecraft;
    static const QHash<QString, QString> words{ { "net.fabricmc.fabric-loader", "fabric" }, { "net.neoforged", "neoforge" }, { "net.minecraftforge", "forge" },
                                                { "org.quiltmc.quilt-loader", "quilt" },     { "com.mumfrey.liteloader", "liteloader" } };
    target.loader = words.value(m_target.loaderUid);
    if (m_target.ofPack() && only.isEmpty())
        target.loader.clear();
    m_mods = std::make_unique<TrialMods>(folder, target, Updates::channelsFrom(APPLICATION->settings()->get("ModUpdateReleaseTypes").toString()));
    m_mods->setOnly(only);
    m_mods->setHand(APPLICATION->settings()->get("DownloadsDir").toString(), m_hand);
    connect(m_mods.get(), &TrialMods::progressed, this, [this](double part) {
        if (m_step == Step::Fetching)
            go(Step::Fetching, part);
    });
    connect(m_mods.get(), &TrialMods::finished, this, [this](const QString& problem) {
        if (!busy())
            return;
        if (m_stopping || !problem.isEmpty()) {
            finish(m_stopping ? QString() : problem, false);
            return;
        }
        const TrialMods::Outcome& outcome = m_mods->outcome();
        m_facts.titles.insert(outcome.titles);
        m_facts.without = outcome.without;
        m_facts.byHand = outcome.byHand;
        m_facts.unsure = outcome.unsure;
        // An answer from before what only the player can download was asked for has no "byHand", and does not count.
        m_bring = { { "byHand", static_cast<int>(outcome.byHand.size()) } };
        if (!m_target.ofPack()) {
            m_bring.insert(QStringLiteral("taken"), outcome.taken);
            m_bring.insert(QStringLiteral("off"), outcome.off);
        }
        m_modsDone = true;
        if (m_idsDone)
            launch();
        else
            go(Step::Preparing);
    }, Qt::QueuedConnection);
    m_mods->start();
}

void WorldTrial::readIds()
{
    aside<Read>(
        [stop = m_stop, copy = world(), mods = m_realGame + QStringLiteral("/mods")] {
            Read out;
            out.world = WorldSpace::idsOf(copy, WorldSpace::contentOf(copy, stop.get()), stop.get());
            out.had = WorldSpace::idsIn(jarsIn(mods), stop.get());
            out.heads = headsOf(copy);
            return out;
        },
        [this](const Read& read) {
            m_facts.world = read.world;
            m_facts.had = read.had;
            m_heads = read.heads;
            m_idsDone = true;
            if (m_modsDone && !m_stopping)
                launch();
        });
}

void WorldTrial::launch()
{
    // A mod that makes backups may be set to a folder outside the game's, and would clear the player's own out of it to make
    // room for ones of the copy. It adds nothing to a world, so the copy goes without.
    for (const QFileInfo& info : QDir(game() + QStringLiteral("/mods")).entryInfoList({ QStringLiteral("*backup*.jar"), QStringLiteral("*fastback*.jar") }, QDir::Files))
        QFile::remove(info.filePath());
    go(Step::Fetching);
    const auto profile = m_instance->getPackProfile()->getProfile();
    if (!profile || !profile->hasTrait(QStringLiteral("feature:is_quick_play_singleplayer"))) {
        m_facts.end = Facts::End::NotAble;
        judgeIt();
        return;
    }
    const QString options = game() + QStringLiteral("/options.txt");
    QByteArray before = bytesOf(options);
    if (before.isEmpty())
        before = bytesOf(m_root + QStringLiteral("/kept/options.txt"));
    if (QFile file(options); file.open(QIODevice::WriteOnly))
        file.write(quietOptions(before));

    connect(m_instance.get(), &BaseInstance::launchTaskChanged, this, &WorldTrial::watch);
    connect(m_instance.get(), &BaseInstance::minecraftRunningChanged, this, [this](bool running) {
        if (!running || m_gameUp)
            return;
        m_gameUp = true;
        m_since.start();
        m_tick.start();
        go(Step::Starting);
    });
    const auto account = APPLICATION->accounts()->defaultAccount();
    QString why;
    LaunchController* controller = APPLICATION->launchQuietly(m_instance.get(), LaunchMode::Offline, std::make_shared<MinecraftTarget>(MinecraftTarget::parse(m_folder, true)), account,
                                                              account ? account->profileName() : QString(), &why);
    if (!controller) {
        finish(why, false);
        return;
    }
    connect(controller, &Task::failed, this, [this](const QString& reason) { m_launchProblem = reason; });
    const int turn = m_turn;
    connect(controller, &Task::finished, this, [this, turn] {
        if (turn == m_turn && busy())
            gameEnded();
    }, Qt::QueuedConnection);
}

void WorldTrial::watch(LaunchTask* task)
{
    if (!task)
        return;
    connect(task, &Task::progress, this, [this](qint64 current, qint64 total) {
        if (!m_gameUp && m_step == Step::Fetching)
            go(Step::Fetching, total > 0 ? static_cast<double>(current) / static_cast<double>(total) : -1);
    });
    LogModel* model = task->getLogModel().get();
    connect(model, &QAbstractItemModel::rowsInserted, this, [this, model](const QModelIndex&, int first, int last) {
        for (int row = first; row <= last; row++)
            m_facts.log.add(model->data(model->index(row), Qt::DisplayRole).toString());
    });
}

void WorldTrial::tick()
{
    if (!m_gameUp || !m_instance)
        return;
    if (m_closing) {
        // It hangs, or something in it asks before it goes.
        if (m_shut.elapsed() > CLOSE_MS)
            APPLICATION->stopQuietly(m_instance.get());
        return;
    }
    const TrialLog& log = m_facts.log;
    const auto next = [this](Step step) {
        if (m_step == step)
            return;
        m_since.start();
        m_asking = false;
        go(step);
    };
    if (log.entered()) {
        next(Step::Looking);
        if (m_since.elapsed() > LOOK_MS)
            closeGame();
        else
            go(Step::Looking, static_cast<double>(m_since.elapsed()) / static_cast<double>(LOOK_MS));
        return;
    }
    if (!log.up()) {
        if (m_since.elapsed() > UP_MS) {
            m_facts.end = Facts::End::NeverUp;
            closeGame();
        }
        return;
    }
    next(Step::Opening);
    if (const bool asking = !log.opening() && m_since.elapsed() > WONDER_MS; asking != m_asking) {
        m_asking = asking;
        emit changed();
    }
    if (m_since.elapsed() > OPEN_MS) {
        m_facts.end = log.opening() ? Facts::End::NeverUp : Facts::End::Asked;
        closeGame();
    }
}

void WorldTrial::closeGame()
{
    m_closing = true;
    m_asking = false;
    m_shut.start();
    go(Step::Closing);
    LaunchTask* task = m_instance->getLaunchTask();
    if (!task || !askToClose(task->pid()))
        APPLICATION->stopQuietly(m_instance.get());
}

void WorldTrial::gameEnded()
{
    m_tick.stop();
    if (m_stopping) {
        finish({}, false);
        return;
    }
    if (!m_gameUp) {
        finish(m_launchProblem.isEmpty() ? tr("The game could not be started.") : m_launchProblem, false);
        return;
    }
    const BaseInstance::Exit exit = m_instance->lastExit();
    const bool badly = exit.known && !exit.stoppedByLauncher && (exit.crashExit || exit.code != 0);
    m_facts.saved = m_facts.log.saved();
    if (m_closing) {
        if (m_facts.log.entered())
            m_facts.end = Facts::End::Entered;
    } else if (badly) {
        m_facts.end = Facts::End::Crashed;
    } else {
        // The player closed it: in the world that is as good as Portal doing it.
        m_facts.end = m_facts.log.entered() ? Facts::End::Entered : Facts::End::Closed;
    }
    judgeIt();
}

void WorldTrial::judgeIt()
{
    go(Step::Judging);
    const bool crashed = m_facts.end == Facts::End::Crashed;
    aside<Seen>(
        [stop = m_stop, copy = world(), mods = game() + QStringLiteral("/mods"), reports = game() + QStringLiteral("/crash-reports"), before = m_heads, crashed, tail = crashed ? m_facts.log.tail() : QString()] {
            Seen out;
            out.has = WorldSpace::idsIn(jarsIn(mods), stop.get());
            out.after = WorldSpace::playersOf(copy);
            out.changed = changedSince(before, headsOf(copy));
            if (crashed) {
                QString text = tail;
                const QFileInfoList written = QDir(reports).entryInfoList({ QStringLiteral("*.txt") }, QDir::Files, QDir::Time);
                if (!written.isEmpty())
                    text += QLatin1Char('\n') + gameLogText(bytesOf(written.constFirst().filePath()));
                if (const auto findings = CrashAnalyzer::analyze(text); !findings.isEmpty()) {
                    out.crash = findings.constFirst().title;
                    out.crashWhy = findings.constFirst().explanation;
                }
            }
            return out;
        },
        [this](const Seen& seen) {
            m_facts.has = seen.has;
            m_facts.after = seen.after;
            m_facts.visited = seen.changed.saved;
            m_facts.vanished = seen.changed.vanished;
            m_facts.crash = seen.crash;
            m_facts.crashWhy = seen.crashWhy;
            const Verdict verdict = judge(m_facts);
            load();
            m_results.insert(m_instanceId + QLatin1Char('/') + m_folder,
                             QJsonObject{ { "target", m_target.name },
                                          { "minecraft", m_target.minecraft },
                                          { "loader", m_target.loader },
                                          { "loaderVersion", m_target.loaderVersion },
                                          { "packVersionId", m_target.packVersionId },
                                          { "at", QDateTime::currentMSecsSinceEpoch() },
                                          { "stamp", m_stamp },
                                          { "modsStamp", m_modsStamp },
                                          { "ran", m_ran },
                                          { "bring", m_bring },
                                          { "verdict", verdict.toJson() } });
            save();
            finish({}, true);
        });
}

void WorldTrial::stop()
{
    if (!busy() || m_stopping)
        return;
    m_stopping = true;
    *m_stop = true;
    m_tick.stop();
    if (m_mods)
        m_mods->stop();
    emit changed();
    if (m_instance && m_instance->isRunning()) {
        // gameEnded() goes on from here.
        APPLICATION->stopQuietly(m_instance.get());
        return;
    }
    if (m_task && m_task->isRunning() && m_task->canAbort()) {
        m_task->abort();
        return;
    }
    // Copying and reading look at the stop sign themselves and are waited for: the copy cannot go while it is written.
    if (m_step == Step::Copying || (m_task && m_task->isRunning()))
        return;
    finish({}, false);
}

void WorldTrial::finish(const QString& problem, bool answered)
{
    if (!busy())
        return;
    const QString instanceId = m_instanceId;
    const QString folder = m_folder;
    const QString name = m_worldName;
    *m_stop = true;
    m_tick.stop();
    m_turn++;
    m_task.reset();
    if (m_mods) {
        m_mods->stop();
        m_mods.release()->deleteLater();
    }
    if (m_instance) {
        m_instance->disconnect(this);
        // The version it was tried on goes again one day, unless something comes to need it.
        Care::Housekeeper::borrowed(m_instance.get());
        // It may be what called.
        m_instance.release()->deleteLater();
    }
    // Something may still read in it, and Windows lets go of a game's files a moment after the game is gone.
    (void)QtConcurrent::run([root = m_root, below = m_below] {
        for (int i = 0; i < 20 && !removeCopy(root, below); i++)
            QThread::msleep(500);
    });
    m_step = Step::Idle;
    m_progress = -1;
    m_asking = false;
    m_facts = {};
    m_heads.clear();
    // Told before it is over: a page that shows it anyway takes it back at once.
    if (answered || !problem.isEmpty()) {
        const QJsonObject kept = answered ? m_results.value(instanceId + QLatin1Char('/') + folder).toObject() : QJsonObject();
        const Verdict verdict = Verdict::fromJson(kept.value(QStringLiteral("verdict")).toObject());
        Notices::Notice notice;
        notice.key = QStringLiteral("worldtest.") + instanceId + QLatin1Char('/') + folder;
        notice.stamp = QString::number(QDateTime::currentMSecsSinceEpoch());
        notice.act = Notices::Act::See;
        notice.weight = Notices::Weight::Now;
        notice.icon = QStringLiteral("flask-conical");
        notice.title = answered ? verdict.title : tr("%1 could not be tried").arg(name);
        // Which world it is, before what came of it.
        notice.detail = answered ? tr("%1. %2").arg(name, verdict.detail) : problem;
        notice.button = tr("Show");
        notice.page = QStringLiteral("instance");
        notice.args = { { "id", instanceId }, { "tab", "worlds" }, { "trial", folder } };
        Portal::NoticeCentre::tell(notice);
    }
    emit changed();
    emit ended(instanceId, folder, name, problem, answered);
}

void WorldTrial::load()
{
    if (m_loaded)
        return;
    m_loaded = true;
    const auto bytes = m_file.read();
    if (!bytes)
        return;
    const QJsonDocument document = QJsonDocument::fromJson(*bytes);
    if (!document.isObject())
        m_file.damaged();
    m_results = document.object().value(QStringLiteral("worlds")).toObject();
}

void WorldTrial::save()
{
    // The oldest answers go once there are very many.
    while (m_results.size() > KEPT) {
        QString oldest;
        double at = 0;
        for (auto it = m_results.constBegin(); it != m_results.constEnd(); ++it) {
            const double when = it.value().toObject().value(QStringLiteral("at")).toDouble();
            if (oldest.isEmpty() || when < at) {
                oldest = it.key();
                at = when;
            }
        }
        m_results.remove(oldest);
    }
    QList<QPair<double, QString>> full;
    for (auto it = m_results.constBegin(); it != m_results.constEnd(); ++it) {
        if (const QJsonObject one = it.value().toObject(); one.contains(QStringLiteral("bring")))
            full.append({ one.value(QStringLiteral("at")).toDouble(), it.key() });
    }
    std::sort(full.begin(), full.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (qsizetype i = KEPT_FILES; i < full.size(); i++) {
        QJsonObject one = m_results.value(full.at(i).second).toObject();
        one.remove(QStringLiteral("bring"));
        m_results.insert(full.at(i).second, one);
    }
    m_file.write(QJsonDocument(QJsonObject{ { "version", 1 }, { "worlds", m_results } }).toJson(QJsonDocument::Compact));
}

QJsonObject WorldTrial::result(MinecraftInstance* instance, const QString& worldFolder)
{
    load();
    QJsonObject out = m_results.value(instance->id() + QLatin1Char('/') + worldFolder).toObject();
    if (out.isEmpty())
        return out;
    // The first of these that is so: what it was tried with is not what is there now.
    QString over;
    const QString ran = out.take(QStringLiteral("ran")).toString();
    const QString stamp = out.take(QStringLiteral("stamp")).toString();
    const QString mods = out.take(QStringLiteral("modsStamp")).toString();
    if (ran != runsOf(instance))
        over = QStringLiteral("version");
    else if (stamp != stampOf(instance->gameRoot() + QStringLiteral("/saves/") + worldFolder))
        over = QStringLiteral("played");
    else if (mods != modsStampOf(instance->gameRoot()))
        over = QStringLiteral("mods");
    else if (!out.value(QStringLiteral("bring")).toObject().contains(QStringLiteral("byHand")))
        over = QStringLiteral("old");
    out.insert(QStringLiteral("over"), over);
    out.insert(QStringLiteral("stale"), !over.isEmpty());
    return out;
}

}  // namespace WorldTest
