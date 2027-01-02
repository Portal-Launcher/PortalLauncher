// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Installing and updating through the list itself: an update keeps what is the player's, an install that is stopped
 *  leaves nothing, and one whose files somebody has open still arrives.
 */
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <functional>
#include <memory>

#include "InstanceCopyPrefs.h"
#include "InstanceCopyTask.h"
#include "InstanceList.h"
#include "InstanceTask.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/InstanceReady.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PlayersFiles.h"
#include "modplatform/helpers/OverrideUtils.h"
#include "settings/INISettingsObject.h"
#include "settings/Setting.h"
#include "SetAside.h"
#include "updates/PackChangeTask.h"

namespace {

void put(const QString& path, const QByteArray& data)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(data), data.size());
}

QByteArray bytesOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(not there)");
}

// An install or an update that has put its files in staging and waits to be told how it went.
class Install : public InstanceTask {
   public:
    explicit Install(const QString& name) { setName(name); }

    void updates(const QString& id, const QStringList& gone)
    {
        setOverride(true, id);
        m_filesToRemove = gone;
        m_afterUpdate = QJsonObject{ { "name", "Pack 2" }, { "nameWas", "Pack 1" }, { "packType", "modrinth" }, { "packId", "abc" },
                                     { "packName", "Pack" }, { "versionId", "v2" }, { "versionName", "2" } };
    }
    QString staging() const { return m_stagingPath; }
    void done() { emitSucceeded(); }

    std::function<void()> work;
    bool canAbort() const override { return !busy; }
    // At a step that has to finish.
    void setBusy(bool on)
    {
        busy = on;
        setAbortable(!on);
    }
    bool busy = false;
    bool abort() override
    {
        if (busy)
            return false;
        // The step that takes "stop" as "skip this", and goes on.
        if (skips)
            emitSucceeded();
        else
            emitAborted();
        return true;
    }
    bool skips = false;

   protected:
    void executeTask() override
    {
        if (work)
            work();
    }
};

}  // namespace

class InstanceUpdateTest : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<INISettingsObject> m_globals;
    std::unique_ptr<InstanceList> m_list;
    QString m_home;

    QString root(const QString& id) const { return m_home + '/' + id; }
    QStringList folders() const { return QDir(m_home).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name); }
    QStringList staged() const { return QDir(m_home + "/.tmp").entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot); }

    // Two mods and another Minecraft, as a change of the whole pack.
    Updates::PackChange::Want change() const
    {
        const QString from = m_dir->filePath("coming");
        put(from + "/new.jar", "new");
        put(from + "/mmc-pack.json", R"({"components":[{"uid":"net.minecraft","version":"1.21.4"}],"formatVersion":1})");
        Updates::PackChange::Want want;
        want.title = "Two mods";
        want.files.append({ "mods/new.jar", from + "/new.jar", QString(), std::nullopt });
        want.files.append({ "mods/old.jar", QString(), QString(), std::nullopt });
        want.files.append({ "mmc-pack.json", from + "/mmc-pack.json", QString(), std::nullopt });
        want.after = QJsonObject{ { "packType", "modrinth" }, { "packId", "abc" }, { "packName", "Pack" }, { "versionId", "v2" }, { "versionName", "2" } };
        want.before = QJsonObject{ { "packType", "modrinth" }, { "packId", "abc" }, { "packName", "Pack" }, { "versionId", "v1" }, { "versionName", "1" } };
        return want;
    }
    MinecraftInstance* pack() const { return dynamic_cast<MinecraftInstance*>(m_list->getInstanceById("pack")); }

   private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_home = QDir(m_dir->path()).canonicalPath() + "/instances";
        m_globals = std::make_unique<INISettingsObject>(m_dir->filePath("launcher.cfg"));
        for (const char* name : { "ShowGameTime", "RecordGameTime", "ShowConsole", "AutoCloseConsole", "ShowConsoleOnError", "LogPrePostOutput",
                                  "ConsoleOverflowStop" })
            m_globals->registerSetting(name, false);
        for (const char* name : { "PreLoadCommand", "PreLaunchCommand", "WrapperCommand", "PostExitCommand" })
            m_globals->registerSetting(name, QString());
        m_globals->registerSetting("ConsoleMaxLines", 100000);
        // What the settings of an instance fall back on.
        for (const char* name :
             { "JavaPath", "JvmArgs", "OptimizedGcArgs", "OptimizedGcPreset", "IgnoreJavaCompatibility", "JavaSignature", "JavaArchitecture",
               "JavaRealArchitecture", "JavaVersion", "JavaVendor", "LaunchMaximized", "MinecraftWinWidth", "MinecraftWinHeight", "MinMemAlloc",
               "MaxMemAlloc", "LowMemWarning", "UseNativeOpenAL", "CustomOpenALPath", "UseNativeGLFW", "CustomGLFWPath", "UseNativeSDL",
               "CustomSDLPath", "EnableFeralGamemode", "EnableMangoHud", "UseDiscreteGpu", "UseZink", "RuntimeBoost", "RuntimeTunedJava",
               "RuntimeLaunchTiming", "RuntimeHighPerformanceGpu", "RuntimeProcessTuning", "RuntimeManagedMods", "RuntimeModTier",
               "RuntimeKeepReady", "CloseAfterLaunch", "QuitAfterGameStop", "OnlineFixes", "Env", "AutomaticJavaSwitch", "Sandbox", "SandboxHelpers" })
            m_globals->registerSetting(name, QVariant());

        const QString pack = m_home + "/pack";
        put(pack + "/instance.cfg", "[General]\nConfigVersion=1.3\nInstanceType=OneSix\nname=Pack 1\nnotes=mine\ntotalTimePlayed=7200\n");
        put(pack + "/mmc-pack.json", R"({"components":[{"uid":"net.minecraft","version":"1.21.1"}],"formatVersion":1})");
        put(pack + "/minecraft/config/a.toml", "a 1");
        PlayersFiles::record(pack, "minecraft");
        put(pack + "/minecraft/options.txt", "fov:0.5\n");
        put(pack + "/minecraft/mods/old.jar", "old");
        put(pack + "/minecraft/saves/Home/level.dat", "my world");

        m_list = std::make_unique<InstanceList>(m_globals.get(), QStringList{ m_home });
        QCOMPARE(m_list->loadList(), InstanceList::NoError);
        QCOMPARE(m_list->count(), 1);
    }

    void cleanup()
    {
        m_list.reset();
        m_globals.reset();
        m_dir.reset();
    }

    void fillUpdate(const QString& staging)
    {
        put(staging + "/instance.cfg", "[General]\nname=Something else\n");
        put(staging + "/mmc-pack.json", R"({"components":[{"uid":"net.minecraft","version":"1.21.4"}],"formatVersion":1})");
        put(staging + "/minecraft/config/a.toml", "a 2");
        put(staging + "/minecraft/options.txt", "fov:0.0\nnew:1\n");
        put(staging + "/minecraft/mods/new.jar", "new");
        put(staging + "/minecraft/saves/Home/level.dat", "the pack's world");
    }

    void anUpdateBringsTheNewVersionAndKeepsWhatIsThePlayers()
    {
        put(root("pack") + "/minecraft/config/a.toml", "a, by hand");
        QSignalSpy kept(m_list.get(), &InstanceList::settingsKept);
        m_list->getInstanceById("pack")->setUpdateAvailableVersion("2");
        m_list->getInstanceById("pack")->setUpdateAvailable(true);
        auto* update = new Install("Pack 2");
        update->updates("pack", { root("pack") + "/minecraft/mods/old.jar" });
        update->work = [this, update] {
            fillUpdate(update->staging());
            update->done();
        };
        std::unique_ptr<Task> task(m_list->wrapInstanceTask(update));
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 20000);
        QVERIFY2(task->wasSuccessful(), qPrintable(task->failReason()));

        const QString game = root("pack") + "/minecraft";
        QCOMPARE(bytesOf(game + "/mods/new.jar"), QByteArray("new"));
        QVERIFY(!QFileInfo::exists(game + "/mods/old.jar"));
        QCOMPARE(bytesOf(game + "/saves/Home/level.dat"), QByteArray("my world"));
        QVERIFY(bytesOf(game + "/options.txt").contains("fov:0.5"));
        QCOMPARE(bytesOf(game + "/config/a.toml"), QByteArray("a 2"));
        QCOMPARE(kept.size(), 1);
        QCOMPARE(bytesOf(kept.first().at(1).toString() + "/minecraft/config/a.toml"), QByteArray("a, by hand"));

        auto* instance = m_list->getInstanceById("pack");
        QVERIFY(instance);
        QCOMPARE(instance->name(), QStringLiteral("Pack 2"));
        QCOMPARE(instance->notes(), QStringLiteral("mine"));
        QCOMPARE(instance->settings()->get("totalTimePlayed").toLongLong(), qint64{ 7200 });
        QCOMPARE(instance->settings()->get("ManagedPackVersionID").toString(), QStringLiteral("v2"));
        // It has the update, so none is waiting any more.
        QVERIFY(!instance->hasUpdateAvailable());
        QVERIFY(instance->updateAvailableVersion().isEmpty());
        // Nothing of the swap is left, and the folder is free for the next one.
        QVERIFY(!QFileInfo::exists(root("pack") + '/' + FolderSwap::Folder));
        QVERIFY(!FolderSwap::underWay(root("pack")));
        QTRY_VERIFY_WITH_TIMEOUT(staged().isEmpty(), 10000);
    }

    // The player renamed it while the update was downloading: that name stays.
    void aNameGivenMeanwhileStays()
    {
        auto* update = new Install("Pack 2");
        update->updates("pack", {});
        update->work = [this, update] {
            fillUpdate(update->staging());
            m_list->getInstanceById("pack")->setName("Ours");
            update->done();
        };
        std::unique_ptr<Task> task(m_list->wrapInstanceTask(update));
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 20000);
        QCOMPARE(m_list->getInstanceById("pack")->name(), QStringLiteral("Ours"));
        QCOMPARE(m_list->getInstanceById("pack")->settings()->get("ManagedPackVersionName").toString(), QStringLiteral("2"));
    }

    // What a version of a pack brought is written down by where it lies in the game, whatever its folders are called.
    void theFilesOfAPackAreNotedByTheirPath()
    {
        for (const char* folder : { "overrides", "files" }) {
            const QString from = m_dir->filePath(folder);
            put(from + "/config/somemod/material_overrides/iron.json", "{}");
            put(from + "/overrides.json", "{}");
            Override::createOverrides("overrides", m_dir->filePath("flame"), from);
            QStringList noted = Override::readOverrides("overrides", m_dir->filePath("flame"));
            noted.removeAll(QString());
            noted.sort();
            QCOMPARE(noted, QStringList({ "config/somemod/material_overrides/iron.json", "overrides.json" }));
        }
    }

    // The player updated a mod of the pack, so the file is not under the name the pack gave it.
    void theModThePlayerUpdatedGoesWithTheOldVersion()
    {
        const QDir game(root("pack") + "/minecraft");
        const auto note = [&game](const QString& slug, const QByteArray& file) {
            put(game.filePath("mods/.index/" + slug + ".pw.toml"),
                "name = 'A mod'\nfilename = '" + file + "'\n[download]\nmode = 'url'\nurl = ''\nhash-format = 'sha512'\nhash = ''\n[update.modrinth]\nmod-id = '" +
                    slug.toUtf8() +
                    "'\nversion = 'v'\n");
        };
        put(game.filePath("mods/a-2.jar.disabled"), "2");
        note("a", "a-2.jar");
        put(game.filePath("mods/b-1.jar"), "1");
        note("b", "b-1.jar");

        const auto notes = Override::notedFiles(game, { "mods", "resourcepacks" }, ModPlatform::ResourceProvider::MODRINTH);
        QCOMPARE(notes.size(), 2);
        QCOMPARE(notes.value("a").path, QString("mods/a-2.jar"));
        QCOMPARE(notes.value("b").path, QString("mods/b-1.jar"));
        QVERIFY(Override::notedFiles(game, { "mods" }, ModPlatform::ResourceProvider::FLAME).isEmpty());

        const auto updated = Override::findOldFile(game, { "mods/a-1.jar" }, notes.value("a"));
        QCOMPARE(updated.paths, QStringList{ "mods/a-2.jar" });
        QVERIFY(updated.on && !*updated.on);
        // As the pack brought it.
        const auto same = Override::findOldFile(game, { "mods/b-1.jar" }, notes.value("b"));
        QCOMPARE(same.paths, QStringList{ "mods/b-1.jar" });
        QVERIFY(same.on && *same.on);
        // The new version of the pack no longer has it: the one the player updated is theirs and is not looked for.
        QVERIFY(Override::findOldFile(game, { "mods/a-1.jar" }, Override::NotedFile()).paths.isEmpty());
        // Deleted by the player.
        QVERIFY(Override::findOldFile(game, { "mods/c-1.jar" }, Override::NotedFile()).paths.isEmpty());
        // CurseForge says what a file is called, not where it went.
        put(game.filePath("resourcepacks/Look 1.zip"), "zip");
        const auto look = Override::findOldFile(game, { "mods/Look 1.zip", "resourcepacks/Look 1.zip" }, Override::NotedFile());
        QCOMPARE(look.paths, QStringList{ "resourcepacks/Look 1.zip" });
    }

    void anUpdateWaitsForACopyAndCanBeStoppedMeanwhile()
    {
        auto reading = std::make_unique<FolderSwap::Reading>(root("pack"));
        auto* update = new Install("Pack 2");
        update->updates("pack", {});
        update->work = [this, update] {
            fillUpdate(update->staging());
            update->done();
        };
        std::unique_ptr<Task> task(m_list->wrapInstanceTask(update));
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTest::qWait(300);
        QCOMPARE(ended.size(), 0);
        QVERIFY(!QFileInfo::exists(root("pack") + "/minecraft/mods/new.jar"));
        QVERIFY(m_list->cancelInstanceTask(task.get()));
        QCOMPARE(ended.size(), 1);
        reading.reset();
        QTest::qWait(1200);
        QVERIFY(!QFileInfo::exists(root("pack") + "/minecraft/mods/new.jar"));
        QCOMPARE(m_list->getInstanceById("pack")->name(), QStringLiteral("Pack 1"));
        QTRY_VERIFY_WITH_TIMEOUT(staged().isEmpty(), 10000);
    }

    // The settings of an update that went in the moment before the PC stopped are taken from the journal by the next start.
    void anUpdateCutOffBeforeItsSettingsIsFinishedByTheNextStart()
    {
        const QString staging = m_home + "/.tmp/by-hand";
        fillUpdate(staging);
        m_list.reset();
        FolderSwap::Plan plan;
        plan.live = root("pack");
        plan.staged = staging;
        plan.leaveOut = [](const QString& path) { return path == "instance.cfg"; };
        plan.after = QJsonObject{ { "name", "Pack 2" }, { "nameWas", "Pack 1" }, { "packType", "modrinth" }, { "versionId", "v2" } };
        QCOMPARE(FolderSwap::swap(plan), QString());

        m_list = std::make_unique<InstanceList>(m_globals.get(), QStringList{ m_home });
        m_list->loadList();
        QCOMPARE(m_list->getInstanceById("pack")->name(), QStringLiteral("Pack 2"));
        QCOMPARE(m_list->getInstanceById("pack")->settings()->get("ManagedPackVersionID").toString(), QStringLiteral("v2"));
        QVERIFY(!FolderSwap::after(root("pack")).has_value());
    }

    // ---- a change of the whole pack (PackChangeTask)

    void aChangeOfThePackGoesInAndBack()
    {
        const QString game = root("pack") + "/minecraft";
        auto task = std::make_unique<Updates::PackChangeTask>(pack(), change());
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 20000);
        QVERIFY2(task->wasSuccessful(), qPrintable(task->failReason()));
        QCOMPARE(bytesOf(game + "/mods/new.jar"), QByteArray("new"));
        QVERIFY(!QFileInfo::exists(game + "/mods/old.jar"));
        QCOMPARE(bytesOf(game + "/saves/Home/level.dat"), QByteArray("my world"));
        QCOMPARE(pack()->settings()->get("ManagedPackVersionID").toString(), QStringLiteral("v2"));
        // The folder is free again, and nothing of the swap is left in it.
        QVERIFY(!FolderSwap::underWay(root("pack")));
        QVERIFY(!QFileInfo::exists(root("pack") + '/' + FolderSwap::Folder));
        QCOMPARE(InstanceReady::whole(pack()), QString());

        const QString id = task->changeId();
        QVERIFY(Updates::PackChange::canUndo(Updates::PackChange::all(root("pack")), id));
        auto undo = std::make_unique<Updates::PackChangeTask>(pack(), Updates::PackChangeTask::Do::Undo, id);
        QSignalSpy undone(undo.get(), &Task::finished);
        undo->start();
        QTRY_COMPARE_WITH_TIMEOUT(undone.size(), 1, 20000);
        QVERIFY2(undo->wasSuccessful(), qPrintable(undo->failReason()));
        QVERIFY(!QFileInfo::exists(game + "/mods/new.jar"));
        QCOMPARE(bytesOf(game + "/mods/old.jar"), QByteArray("old"));
        QVERIFY(bytesOf(root("pack") + "/mmc-pack.json").contains("1.21.1"));
        QCOMPARE(pack()->settings()->get("ManagedPackVersionID").toString(), QStringLiteral("v1"));
        QVERIFY(undo->answer().kept.isEmpty());
    }

    void aChangeWaitsForTheGame()
    {
        const QString jar = root("pack") + "/minecraft/mods/new.jar";
        pack()->setRunning(true);
        auto task = std::make_unique<Updates::PackChangeTask>(pack(), change());
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTest::qWait(1500);
        QCOMPARE(ended.size(), 0);
        QVERIFY(!QFileInfo::exists(jar));
        // Nobody is kept from the instance while it only waits.
        QVERIFY(!FolderSwap::underWay(root("pack")));
        pack()->setRunning(false);
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 20000);
        QVERIFY2(task->wasSuccessful(), qPrintable(task->failReason()));
        QVERIFY(QFileInfo::exists(jar));
    }

    void aChangeThatMayNotWaitStaysReady()
    {
        const QString jar = root("pack") + "/minecraft/mods/new.jar";
        pack()->setRunning(true);
        auto task = std::make_unique<Updates::PackChangeTask>(pack(), change());
        task->dontWait();
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 20000);
        QCOMPARE(task->getState(), Task::State::AbortedByUser);
        QVERIFY(!QFileInfo::exists(jar));
        pack()->setRunning(false);

        auto later = std::make_unique<Updates::PackChangeTask>(pack(), Updates::PackChangeTask::Do::PutIn, task->changeId());
        QSignalSpy done(later.get(), &Task::finished);
        later->start();
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY2(later->wasSuccessful(), qPrintable(later->failReason()));
        QVERIFY(QFileInfo::exists(jar));
    }

    void aChangeWaitingForACopyCanBeStopped()
    {
        auto reading = std::make_unique<FolderSwap::Reading>(root("pack"));
        auto task = std::make_unique<Updates::PackChangeTask>(pack(), change());
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTRY_VERIFY_WITH_TIMEOUT(!task->changeId().isEmpty(), 20000);
        QVERIFY(task->abort());
        QCOMPARE(ended.size(), 1);
        reading.reset();
        QTest::qWait(1200);
        QVERIFY(!QFileInfo::exists(root("pack") + "/minecraft/mods/new.jar"));
        QVERIFY(Updates::PackChange::all(root("pack")).isEmpty());
    }

    // The files are in, and Portal closed before the settings knew: the next start takes them and keeps the way back.
    void aChangeCutOffBeforeItsSettingsIsFinishedByTheNextStart()
    {
        using Updates::PackChange;
        const auto grounds = Updates::PackChangeTask::groundsOf(pack());
        const auto want = change();
        m_list.reset();
        const auto ready = PackChange::prepare(grounds, want);
        QVERIFY(ready.ok());
        QVERIFY(PackChange::putIn(grounds, ready.id).ok());
        QVERIFY(FolderSwap::after(root("pack")).has_value());

        m_list = std::make_unique<InstanceList>(m_globals.get(), QStringList{ m_home });
        m_list->loadList();
        QCOMPARE(pack()->settings()->get("ManagedPackVersionID").toString(), QStringLiteral("v2"));
        QVERIFY(!FolderSwap::after(root("pack")).has_value());
        QVERIFY(PackChange::canUndo(PackChange::all(root("pack")), ready.id));
    }

    void anInstallArrives()
    {
        auto* install = new Install("Fresh");
        install->work = [install] {
            put(install->staging() + "/instance.cfg", "[General]\nConfigVersion=1.3\nInstanceType=OneSix\nname=Fresh\n");
            install->done();
        };
        std::unique_ptr<Task> task(m_list->wrapInstanceTask(install));
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 10000);
        QVERIFY(task->wasSuccessful());
        QCOMPARE(folders(), QStringList({ "Fresh", "pack" }));
    }

    void anInstallThatIsStoppedLeavesNothing_data()
    {
        QTest::addColumn<bool>("skips");
        QTest::newRow("it stops") << false;
        QTest::newRow("it takes stop for skip") << true;
    }
    void anInstallThatIsStoppedLeavesNothing()
    {
        QFETCH(bool, skips);
        auto* install = new Install("Fresh");
        install->skips = skips;
        install->work = [install] { put(install->staging() + "/instance.cfg", "[General]\nname=Fresh\n"); };
        std::unique_ptr<Task> task(m_list->wrapInstanceTask(install));
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QVERIFY(m_list->cancelInstanceTask(task.get()));
        QTRY_COMPARE(ended.size(), 1);
        QVERIFY(!task->wasSuccessful());
        QCOMPARE(folders(), QStringList{ "pack" });
        QTRY_VERIFY_WITH_TIMEOUT(staged().isEmpty(), 10000);
    }

    // Cancel at a step that has to finish: refused then, and done as soon as the step is over.
    void aStopThatHasToWaitIsNotForgotten()
    {
        auto* install = new Install("Fresh");
        install->work = [install] {
            put(install->staging() + "/instance.cfg", "[General]\nname=Fresh\n");
            install->setBusy(true);
        };
        std::unique_ptr<Task> task(m_list->wrapInstanceTask(install));
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QVERIFY(!m_list->cancelInstanceTask(task.get()));
        QCOMPARE(ended.size(), 0);
        install->setBusy(false);
        QTRY_COMPARE(ended.size(), 1);
        QVERIFY(!task->wasSuccessful());
        QCOMPARE(folders(), QStringList{ "pack" });
    }

    // The game has the world open, and on Windows nobody else can read the lock then.
    void aCopyLeavesTheLockOfAnOpenWorld_data()
    {
        QTest::addColumn<bool>("links");
        QTest::addColumn<QString>("game");
        QTest::newRow("copied") << false << "minecraft";
        QTest::newRow("hard links") << true << "minecraft";
        QTest::newRow("hard links, a hidden game folder") << true << ".minecraft";
    }
    void aCopyLeavesTheLockOfAnOpenWorld()
    {
        QFETCH(bool, links);
        QFETCH(QString, game);
        if (game != "minecraft") {
            QVERIFY(QDir(root("pack")).rename("minecraft", game));
        }
        const QString original = root("pack") + "/" + game + "/saves/Home";
        put(original + "/session.lock", "lock");
        put(original + "/data/my session.lock.txt", "a file of the player's");
        put(root("pack") + "/" + game + "/config/mine.txt", "mine");
        InstanceCopyPrefs prefs;
        prefs.linkRecursively = links;
        prefs.useHardLinks = links;
        prefs.dontLinkSaves = links;
        auto* copy = new InstanceCopyTask(m_list->getInstanceById("pack"), prefs);
        copy->setName("Copy");
        std::unique_ptr<Task> task(m_list->wrapInstanceTask(copy));
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 20000);
        QVERIFY2(task->wasSuccessful(), qPrintable(task->failReason()));
        QCOMPARE(bytesOf(root("Copy") + "/" + game + "/config/mine.txt"), QByteArray("mine"));
        QCOMPARE(QFileInfo::exists(root("Copy") + "/minecraft"), game == "minecraft");
        const QString world = root("Copy") + "/" + game + "/saves/Home";
        QCOMPARE(bytesOf(world + "/level.dat"), QByteArray("my world"));
        QVERIFY(QFileInfo::exists(world + "/data/my session.lock.txt"));
        QVERIFY(!QFileInfo::exists(world + "/session.lock"));
        QVERIFY(QFileInfo::exists(original + "/session.lock"));
        // Its worlds are its own: playing in the copy leaves the original's alone.
        QFile played(world + "/level.dat");
        QVERIFY(played.open(QIODevice::WriteOnly | QIODevice::Truncate));
        played.write("played on");
        played.close();
        QCOMPARE(bytesOf(original + "/level.dat"), QByteArray("my world"));
    }

    void aLinkedCopyNeedsNoWorlds()
    {
        QVERIFY(QDir(root("pack") + "/minecraft/saves").removeRecursively());
        InstanceCopyPrefs prefs;
        prefs.linkRecursively = true;
        prefs.useHardLinks = true;
        prefs.dontLinkSaves = true;
        auto* copy = new InstanceCopyTask(m_list->getInstanceById("pack"), prefs);
        copy->setName("Copy");
        std::unique_ptr<Task> task(m_list->wrapInstanceTask(copy));
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 20000);
        QVERIFY2(task->wasSuccessful(), qPrintable(task->failReason()));
        QCOMPARE(bytesOf(root("Copy") + "/minecraft/mods/old.jar"), QByteArray("old"));
    }

    // A test of a pack stands beside it: no world of the pack goes along, no backup of one, and nobody played it yet.
    void aTestHasNoWorldOfThePack()
    {
        put(root("pack") + "/minecraft/saves/Home/level.dat", "my world");
        put(root("pack") + "/backups/worlds/Home.zip", "my world, last week");
        m_list->getInstanceById("pack")->setLastLaunch(1'700'000'000'000);
        InstanceCopyPrefs prefs;
        prefs.copySaves = false;
        auto* copy = new InstanceCopyTask(m_list->getInstanceById("pack"), prefs);
        copy->setName("Test");
        copy->setTestNote("{}");
        std::unique_ptr<Task> task(m_list->wrapInstanceTask(copy));
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 20000);
        QVERIFY2(task->wasSuccessful(), qPrintable(task->failReason()));
        QCOMPARE(bytesOf(root("Test") + "/portal-test.json"), QByteArray("{}"));
        QCOMPARE(bytesOf(root("Test") + "/minecraft/mods/old.jar"), QByteArray("old"));
        QVERIFY(!QFileInfo::exists(root("Test") + "/minecraft/saves/Home"));
        QVERIFY(!QFileInfo::exists(root("Test") + "/backups/worlds/Home.zip"));
        QVERIFY(!bytesOf(root("Test") + "/instance.cfg").contains("lastLaunchTime=1700000000000"));
        QCOMPARE(bytesOf(root("pack") + "/minecraft/saves/Home/level.dat"), QByteArray("my world"));
        QCOMPARE(m_list->getInstanceById("pack")->lastLaunch(), qint64(1'700'000'000'000));
    }

    // The player went back from a newer Portal. Its groups are not damaged, and not to be lost either.
    void groupsOfANewerPortalAreKept()
    {
        const QByteArray theirs = R"({"formatVersion":"9","groups":{"Modded":["pack"]}})";
        const QString before = QDir::currentPath();
        QVERIFY(QDir::setCurrent(m_dir->path()));
        const auto back = qScopeGuard([before] { QDir::setCurrent(before); });
        put(m_dir->filePath("instgroups.json"), theirs);
        SetAside::take();
        InstanceList list(m_globals.get(), QStringList{ m_home });
        QCOMPARE(list.loadList(), InstanceList::NoError);
        QCOMPARE(bytesOf(m_dir->filePath("instgroups.json")), theirs);
        const auto told = SetAside::take();
        QCOMPARE(told.size(), 1);
        QCOMPARE(told.first().what, SetAside::Kept::What::Newer);

        list.setInstanceGroup("pack", "Mine");
        QVERIFY(bytesOf(m_dir->filePath("instgroups.json")).contains("Mine"));
        QCOMPARE(bytesOf(m_dir->filePath("instgroups.json.bad")), theirs);
        QVERIFY(SetAside::take().isEmpty());
    }

    // The drive with the instances is not connected: another folder does not take its place, and nothing is written beside
    // Portal's own files, where the instance would never be found. Once the folder is back it is the main one again.
    void nothingIsMadeWhileTheInstancesFolderIsNotThere()
    {
        const QString drive = m_dir->filePath("unplugged");
        put(drive, "no folder can be made below a file");
        const QString gone = drive + "/instances";
        InstanceList list(m_globals.get(), QStringList{ gone, m_home });
        QCOMPARE(list.missingMainDir(), gone);
        QVERIFY(list.primaryDir().isEmpty());
        QVERIFY(list.getStagedInstancePath({}).isEmpty());
        QVERIFY(!list.getStagedInstancePath(list.instanceDirs().first()).isEmpty());

        QVERIFY(QFile::remove(drive));
        QVERIFY(QDir().mkpath(gone));
        QSignalSpy told(&list, &InstanceList::foldersChanged);
        list.lookForFolders();
        QTRY_COMPARE(told.size(), 1);
        QVERIFY(list.missingMainDir().isEmpty());
        QCOMPARE(list.primaryDir(), QDir(gone).canonicalPath());
        QVERIFY(!list.getStagedInstancePath({}).isEmpty());
    }

    // Two folders of instances with the same name in them: one cannot be shown, and the player hears it once.
    void twoInstancesOfOneFolderNameAreToldOnce()
    {
        const QString other = QDir(m_dir->path()).canonicalPath() + "/more";
        put(other + "/pack/instance.cfg", "[General]\nConfigVersion=1.3\nInstanceType=OneSix\nname=The other pack\n");
        InstanceList list(m_globals.get(), QStringList{ m_home, other });
        QSignalSpy found(&list, &InstanceList::twinsFound);
        QCOMPARE(list.loadList(), InstanceList::NoError);
        QCOMPARE(list.count(), 1);
        QCOMPARE(found.size(), 1);
        const auto twins = list.takeTwins();
        QCOMPARE(twins.size(), 1);
        QCOMPARE(twins.first().shown, m_home + "/pack");
        QCOMPARE(twins.first().hidden, other + "/pack");

        QCOMPARE(list.loadList(), InstanceList::NoError);
        QCOMPARE(found.size(), 1);
        QVERIFY(list.takeTwins().isEmpty());
    }

#ifndef Q_OS_WIN
    // A link that leads into another instances folder is that instance, but "instances-old" is not one of the folders.
    void aLinkedInstanceShowsUnlessItLeadsIntoAnInstancesFolder()
    {
        const QString cfg = "/instance.cfg";
        put(m_home + "-old/Linked" + cfg, "[General]\nname=Linked\n");
        QVERIFY(QFile::link(m_home + "-old/Linked", root("Linked")));
        QVERIFY(QFile::link(root("pack"), root("Twice")));
        const QString gone = m_dir->filePath("not-there");
        const auto found = InstanceList::scanInstanceDirs({ m_home, gone }, false);
        QCOMPARE(QSet<QString>(found.ids.begin(), found.ids.end()), QSet<QString>({ "pack", "Linked" }));
    }
#endif

#ifdef Q_OS_WIN
    // A virus scanner that never lets go of a file: the folder cannot be moved, but it can be copied.
    void anInstallWhoseFilesAreHeldIsCopiedIn()
    {
        auto held = std::make_unique<QFile>();
        auto* install = new Install("Fresh");
        install->work = [install, &held] {
            put(install->staging() + "/instance.cfg", "[General]\nConfigVersion=1.3\nInstanceType=OneSix\nname=Fresh\n");
            put(install->staging() + "/minecraft/mods/a.jar", "jar");
            held->setFileName(install->staging() + "/minecraft/mods/a.jar");
            QVERIFY(held->open(QIODevice::ReadOnly));
            install->done();
        };
        std::unique_ptr<Task> task(m_list->wrapInstanceTask(install));
        QSignalSpy ended(task.get(), &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 60000);
        QVERIFY2(task->wasSuccessful(), qPrintable(task->failReason()));
        QCOMPARE(bytesOf(root("Fresh") + "/minecraft/mods/a.jar"), QByteArray("jar"));
        held->close();
        QTRY_VERIFY_WITH_TIMEOUT(staged().isEmpty(), 30000);
    }
#endif
};

QTEST_GUILESS_MAIN(InstanceUpdateTest)

#include "InstanceUpdate_test.moc"
