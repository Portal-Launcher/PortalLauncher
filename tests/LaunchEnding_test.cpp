// SPDX-License-Identifier: GPL-3.0-only
/*
 *  How a start of the game ends, on a real instance in a temporary folder: finished, crashed or
 *  stopped, what the instance says about it afterwards, and the time it counts as played.
 */
// the launcher's headers come first: the test support pulls in windows.h, whose macros break some of them
#include "QObjectPtr.h"
#include "LoggedProcess.h"
#include "home/HomeRecorder.h"
#include "launch/LaunchStep.h"
#include "launch/LaunchTask.h"
#include "launch/steps/LaunchCommand.h"
#include "launch/steps/LookupServerAddress.h"
#include "launch/steps/QuitAfterGameStop.h"
#include "minecraft/MinecraftInstance.h"
#include "settings/INISettingsObject.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

namespace {

struct Rig {
    QTemporaryDir root;
    std::unique_ptr<INISettingsObject> settings;
    std::unique_ptr<MinecraftInstance> instance;

    Rig()
    {
        settings = std::make_unique<INISettingsObject>(QDir(root.path()).filePath("prismlauncher.cfg"));
        for (const char* name : { "ShowGameTime", "RecordGameTime" })
            settings->registerSetting(name, true);
        for (const char* name : { "ShowConsole", "AutoCloseConsole", "ShowConsoleOnError", "LogPrePostOutput", "ConsoleOverflowStop",
                                  "CloseAfterLaunch", "QuitAfterGameStop" })
            settings->registerSetting(name, false);
        for (const char* name : { "PreLoadCommand", "PreLaunchCommand", "WrapperCommand", "PostExitCommand" })
            settings->registerSetting(name, QString());
        settings->registerSetting("ConsoleMaxLines", 100000);
        // The settings an instance can have its own answer to; the launcher always has them.
        for (const char* name : {
                 "JavaPath", "JvmArgs", "OptimizedGcArgs", "OptimizedGcPreset", "IgnoreJavaCompatibility", "JavaSignature",
                 "JavaArchitecture", "JavaRealArchitecture", "JavaVersion", "JavaVendor", "LaunchMaximized", "MinecraftWinWidth",
                 "MinecraftWinHeight", "MinMemAlloc", "MaxMemAlloc", "LowMemWarning", "UseNativeOpenAL", "CustomOpenALPath",
                 "UseNativeGLFW", "CustomGLFWPath", "UseNativeSDL", "CustomSDLPath", "EnableFeralGamemode", "EnableMangoHud",
                 "UseDiscreteGpu", "UseZink", "OnlineFixes", "Env", "RuntimeBoost", "RuntimeTunedJava", "RuntimeLaunchTiming",
                 "RuntimeHighPerformanceGpu", "RuntimeProcessTuning", "RuntimeManagedMods", "RuntimeModTier", "RuntimeKeepReady",
                 "AutomaticJavaSwitch", "Sandbox", "SandboxHelpers"
             })
            settings->registerSetting(name, QVariant());
        const QString folder = QDir(root.path()).filePath("instances/pack");
        QDir().mkpath(folder);
        instance = std::make_unique<MinecraftInstance>(settings.get(), std::make_unique<INISettingsObject>(QDir(folder).filePath("instance.cfg")), folder);
    }
};

// The recorder that counts the time, as the launcher makes one at its start, with a clock the test moves.
struct Counting {
    Portal::Home::SessionTracker::Moment now{ 1'780'000'000'000, 0 };
    std::unique_ptr<Portal::Home::SessionRecorder> recorder;
    BaseInstance* instance;

    // `later`: how long after the first one Portal is opened
    explicit Counting(Rig& rig, qint64 later = 0) : instance(rig.instance.get())
    {
        now.wall += later;
        recorder = std::make_unique<Portal::Home::SessionRecorder>(rig.root.filePath("portal-sessions.json"));
        recorder->setClock([this] { return now; });
        recorder->watch(instance);
        recorder->recover([this](const QString& id) { return id == instance->id() ? instance : nullptr; });
    }
    void up(bool running)
    {
        instance->setRunning(running);
        instance->setMinecraftRunning(running);
    }
    void play(int minutes)
    {
        for (int i = 0; i < minutes; i++) {
            now.wall += 60'000;
            now.steady += 60'000;
            recorder->look();
        }
    }
    QList<Portal::Home::Session> sessions() const { return recorder->log().sessions(); }
    qint64 total() const { return instance->settings()->get("totalTimePlayed").toLongLong(); }
    qint64 last() const { return instance->settings()->get("lastTimePlayed").toLongLong(); }
};

// A step the test ends by hand. The way it takes a stop is the way the launcher's own steps do.
class HandStep : public LaunchStep {
   public:
    enum class Stop {
        EndsAtOnce,  // a download: over before abort() returns
        EndsLater,   // the game: its process is told, and is gone a moment after
        Refuses,
    };

    explicit HandStep(LaunchTask* parent, Stop stop = Stop::EndsLater) : LaunchStep(parent), m_stop(stop) {}

    void executeTask() override { started = true; }
    bool canAbort() const override { return true; }
    bool abort() override
    {
        if (m_stop == Stop::Refuses)
            return false;
        if (m_stop == Stop::EndsAtOnce)
            emitAborted();
        return true;
    }
    void finalize() override { finalized++; }

    void succeed() { emitSucceeded(); }
    void fail(const QString& why, const QString& fix = {})
    {
        m_failFix = fix;
        emitFailed(why);
    }

    bool started = false;
    int finalized = 0;

   private:
    Stop m_stop;
};

struct Run {
    std::unique_ptr<LaunchTask> task;
    shared_qobject_ptr<HandStep> first;
    shared_qobject_ptr<HandStep> second;

    explicit Run(MinecraftInstance* instance, HandStep::Stop stop = HandStep::Stop::EndsLater) : task(LaunchTask::create(instance))
    {
        first = makeShared<HandStep>(task.get(), stop);
        second = makeShared<HandStep>(task.get(), stop);
        task->appendStep(first);
        task->appendStep(second);
    }
};

}  // namespace

class LaunchEndingTest : public QObject {
    Q_OBJECT

   private slots:
    void aGameThatEndsWell()
    {
        Rig rig;
        Run run(rig.instance.get());
        QSignalSpy succeeded(run.task.get(), &Task::succeeded);
        run.task->start();
        QVERIFY(rig.instance->isRunning());
        run.first->succeed();
        QVERIFY(run.second->started);
        run.second->succeed();
        QCOMPARE(succeeded.count(), 1);
        QVERIFY(!rig.instance->isRunning());
        QVERIFY(!rig.instance->hasCrashed());
        QCOMPARE(run.first->finalized, 1);
        QCOMPARE(run.second->finalized, 1);
    }

    void aGameThatCrashesSaysSoBeforeItSaysItStopped()
    {
        Rig rig;
        Run run(rig.instance.get());
        bool crashedWhenItStopped = false;
        connect(rig.instance.get(), &BaseInstance::runningStatusChanged, this, [&](bool running) {
            if (!running)
                crashedWhenItStopped = rig.instance->hasCrashed();
        });
        QSignalSpy failed(run.task.get(), &Task::failed);
        run.task->start();
        run.first->fail(QStringLiteral("The game crashed"));
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("The game crashed"));
        QVERIFY(crashedWhenItStopped);
        QVERIFY(rig.instance->hasCrashed());
        QVERIFY(!rig.instance->isRunning());
        QVERIFY(!run.second->started);
        QCOMPARE(run.first->finalized, 1);
        QCOMPARE(run.second->finalized, 0);
    }

    void aStopIsNeverACrash_data()
    {
        QTest::addColumn<int>("stop");
        QTest::newRow("the step ends inside its stop") << int(HandStep::Stop::EndsAtOnce);
        QTest::newRow("the step ends a moment later") << int(HandStep::Stop::EndsLater);
    }

    void aStopIsNeverACrash()
    {
        QFETCH(int, stop);
        Rig rig;
        Run run(rig.instance.get(), HandStep::Stop(stop));
        QSignalSpy failed(run.task.get(), &Task::failed);
        QSignalSpy aborted(run.task.get(), &Task::aborted);
        QSignalSpy finished(run.task.get(), &Task::finished);
        run.task->start();
        QVERIFY(run.task->abort());
        // A killed game leaves with an exit code that reads like a crash.
        if (HandStep::Stop(stop) == HandStep::Stop::EndsLater)
            run.first->fail(QStringLiteral("Game crashed."));
        QCOMPARE(failed.count(), 0);
        QCOMPARE(aborted.count(), 1);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(run.task->getState(), Task::State::AbortedByUser);
        QVERIFY(!rig.instance->isRunning());
        QVERIFY(!rig.instance->hasCrashed());
        QVERIFY(!run.second->started);
        // What the steps changed is put back after a stop as well.
        QCOMPARE(run.first->finalized, 1);
    }

    void aStepThatCannotStopIsStillWaitedFor()
    {
        Rig rig;
        Run run(rig.instance.get(), HandStep::Stop::Refuses);
        QSignalSpy failed(run.task.get(), &Task::failed);
        run.task->start();
        QVERIFY(!run.task->abort());
        QVERIFY(rig.instance->isRunning());
        // The refused stop is forgotten: a crash after it is a crash.
        run.first->fail(QStringLiteral("The game crashed"));
        QCOMPARE(failed.count(), 1);
        QVERIFY(rig.instance->hasCrashed());
    }

    void quittingAfterTheGameEndsTheLaunchFirst()
    {
        Rig rig;
        auto task = LaunchTask::create(rig.instance.get());
        auto game = makeShared<HandStep>(task.get());
        task->appendStep(game);
        task->appendStep(makeShared<QuitAfterGameStop>(task.get()));
        QSignalSpy succeeded(task.get(), &Task::succeeded);
        task->start();
        QVERIFY(rig.instance->isRunning());
        game->succeed();
        // Whether Portal goes or stays, the steps have put back what they changed and the game is over.
        QCOMPARE(succeeded.count(), 1);
        QCOMPARE(game->finalized, 1);
        QVERIFY(!rig.instance->isRunning());
        QVERIFY(!rig.instance->hasCrashed());
        QCoreApplication::processEvents();
    }

    void aCommandIsToldTheJavaThatWasChosenMeanwhile()
    {
        Rig rig;
        rig.settings->set("JavaPath", rig.root.filePath("java-one"));
        auto task = LaunchTask::create(rig.instance.get());
        auto choosing = makeShared<HandStep>(task.get());
        task->appendStep(choosing);
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("cmd.exe /c set INST_JAVA");
#else
        const QString command = QStringLiteral("printenv INST_JAVA");
#endif
        task->appendStep(makeShared<LaunchCommand>(task.get(), command, QStringLiteral("Pre-Launch")));
        QSignalSpy finished(task.get(), &Task::finished);
        task->start();
        rig.settings->set("JavaPath", rig.root.filePath("java-two"));
        choosing->succeed();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 20000);
        QVERIFY(task->wasSuccessful());
        const QString said = task->getLogModel()->toPlainText();
        QVERIFY2(said.contains(QStringLiteral("java-two")), qPrintable(said));
        QVERIFY(!said.contains(QStringLiteral("java-one")));
    }

#ifdef Q_OS_WIN
    // The same for Linux and macOS is in UnixLaunch_test.
    void stopReachesTheGameBehindAScript()
    {
        QTemporaryDir place;
        const QString said = place.filePath("game.txt");
        LoggedProcess process;
        process.setKillsChildren();
        process.setWorkingDirectory(place.path());
        process.start("cmd.exe", { "/c", "ping -n 120 127.0.0.1 > game.txt" });
        QVERIFY(process.waitForStarted());
        // It writes, so it was let go, and what the script started is up.
        QTRY_VERIFY_WITH_TIMEOUT(
            [&] {
                QFile file(said);
                return file.open(QIODevice::ReadOnly) && !file.readAll().isEmpty();
            }(),
            20000);
        // While it runs nobody can take its file away.
        QVERIFY(!QFile::remove(said));

        process.kill();
        QVERIFY(process.waitForFinished());
        // Asked once more after it went well, so a file that is gone counts too.
        QTRY_VERIFY_WITH_TIMEOUT(QFile::remove(said) || !QFile::exists(said), 10000);
        QCOMPARE(process.state(), LoggedProcess::Aborted);
    }
#endif

    void stoppingTheServerLookupEndsTheStart()
    {
        Rig rig;
        auto task = LaunchTask::create(rig.instance.get());
        auto output = std::make_shared<MinecraftTarget>();
        output->address = QStringLiteral("play.example.invalid");
        output->port = 25570;
        auto lookup = makeShared<LookupServerAddress>(task.get());
        lookup->setLookupAddress(output->address);
        lookup->setOutputAddressPtr(output);
        auto game = makeShared<HandStep>(task.get());
        task->appendStep(lookup);
        task->appendStep(game);
        QSignalSpy finished(task.get(), &Task::finished);
        task->start();
        QVERIFY(task->abort());
        QTest::qWait(50);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(task->getState(), Task::State::AbortedByUser);
        QVERIFY(!game->started);
        // And nothing took the stopped lookup for an answer.
        QCOMPARE(output->port, quint16(25570));
        QVERIFY(!rig.instance->isRunning());
        QVERIFY(!rig.instance->hasCrashed());
    }

    void aNewStartForgetsHowTheLastOneEnded()
    {
        Rig rig;
        rig.instance->setLastExit(-1, false, true);
        Run run(rig.instance.get());
        run.task->start();
        QVERIFY(!rig.instance->lastExit().known);
        run.first->fail(QString());
    }

    void whatPutsAFailureRightComesWithIt()
    {
        Rig rig;
        Run run(rig.instance.get());
        run.task->start();
        run.first->fail(QStringLiteral("Einige Spieldateien fehlen."), QStringLiteral("files"));
        QCOMPARE(run.task->failFix(), QStringLiteral("files"));
    }

    // ---- Which Java ------------------------------------------------------------

    void whichJavaAStartUses()
    {
        Rig rig;
        auto* own = rig.instance->settings();
        // Windows goes by the name and the others by the permission.
        const QString found = rig.root.filePath("found/java.exe");
        const QString picked = rig.root.filePath("picked/java.exe");
        for (const QString& path : { found, picked }) {
            QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.setPermissions(file.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser));
        }

        // Portal picks the Java, and has not yet.
        rig.settings->set("AutomaticJavaSwitch", true);
        QVERIFY(rig.instance->startJava().path.isEmpty());
        own->set("OverrideJavaLocation", true);
        own->set("JavaPath", found);
        own->set("AutomaticJava", true);
        QCOMPARE(rig.instance->startJava().path, found);

        // The player picks one for every instance: this one never had one of its own.
        rig.settings->set("AutomaticJavaSwitch", false);
        QCOMPARE(rig.instance->startJava().path, found);
        // One that is gone takes the place of none.
        rig.settings->set("JavaPath", rig.root.filePath("gone/java.exe"));
        QCOMPARE(rig.instance->startJava().path, found);
        QVERIFY(!rig.instance->startJava().letGo);
        rig.settings->set("JavaPath", picked);
        QCOMPARE(rig.instance->startJava().path, picked);
        QVERIFY(rig.instance->startJava().letGo);
        own->set("AutomaticJava", false);
        QCOMPARE(rig.instance->startJava().path, found);
        QVERIFY(!rig.instance->startJava().letGo);

        // Only the Java check is the instance's own, and Portal picks again: the path in the settings is left over.
        own->reset("JavaPath");
        own->set("IgnoreJavaCompatibility", true);
        own->set("AutomaticJava", true);
        rig.settings->set("AutomaticJavaSwitch", true);
        QVERIFY(rig.instance->startJava().path.isEmpty());
    }

    // ---- Time played -----------------------------------------------------------

    void onlyTheGameItselfCountsAsPlayed()
    {
        Rig rig;
        rig.instance->settings()->set("totalTimePlayed", 3600);
        rig.instance->settings()->set("lastTimePlayed", 600);
        // Starting, and nothing up yet.
        rig.instance->setRunning(true);
        QCOMPARE(qint64(rig.instance->totalTimePlayed()), qint64(3600));
        QCOMPARE(qint64(rig.instance->lastTimePlayed()), qint64(600));
        // It never came up. This used to add the time since the game before it began.
        rig.instance->setMinecraftRunning(false);
        rig.instance->setRunning(false);
        QCOMPARE(qint64(rig.instance->totalTimePlayed()), qint64(3600));
        QCOMPARE(qint64(rig.instance->lastTimePlayed()), qint64(600));
    }

    void aGameIsCountedOnce()
    {
        Rig rig;
        Portal::Home::SessionRecorder recorder(rig.root.filePath("portal-sessions.json"));
        recorder.watch(rig.instance.get());
        rig.instance->setRunning(true);
        rig.instance->setMinecraftRunning(true);
        QTest::qWait(1100);
        QVERIFY(rig.instance->totalTimePlayed() >= 1);
        rig.instance->setMinecraftRunning(false);
        const qint64 counted = rig.instance->totalTimePlayed();
        QVERIFY(counted >= 1 && counted <= 5);
        // Still winding down: the time is in the total already.
        QCOMPARE(qint64(rig.instance->totalTimePlayed()), counted);
        rig.instance->setMinecraftRunning(false);
        rig.instance->setRunning(false);
        QCOMPARE(qint64(rig.instance->totalTimePlayed()), counted);
    }

    void theLastTimePlayedIsKeptWithoutCountingHours()
    {
        Rig rig;
        rig.settings->set("RecordGameTime", false);
        Counting count(rig);
        QCOMPARE(rig.instance->lastLaunch(), qint64(0));
        count.up(true);
        QVERIFY(rig.instance->lastLaunch() > 0);
        count.play(5);
        count.up(false);
        QCOMPARE(count.total(), qint64(0));
        QCOMPARE(count.last(), qint64(0));
    }

    void aGameTheLauncherWentDownWithIsKept()
    {
        Rig rig;
        rig.instance->settings()->set("totalTimePlayed", 100);
        qint64 start = 0;
        {
            Counting first(rig);
            start = first.now.wall;
            first.up(true);
            first.play(10);
            first.recorder->closing();
            // Gone here, without an end of the game.
        }
        QCOMPARE(rig.instance->settings()->get("totalTimePlayed").toLongLong(), qint64(100));
        QFile marks(rig.root.filePath("portal-sessions-open.json"));
        QVERIFY(marks.open(QIODevice::ReadOnly));
        const QByteArray left = marks.readAll();
        marks.close();
        {
            Counting second(rig, 20 * 60'000);
            QCOMPARE(second.total(), qint64(700));
            QCOMPARE(second.last(), qint64(600));
            QCOMPARE(second.sessions().size(), 1);
            QCOMPARE(second.sessions().first().start, start);
            QCOMPARE(second.sessions().first().seconds, qint64(600));
            second.recorder->closing();
        }
        // The marks were not cleared in time: nothing is added again.
        QVERIFY(marks.open(QIODevice::WriteOnly));
        marks.write(left);
        marks.close();
        Counting third(rig, 30 * 60'000);
        QCOMPARE(third.total(), qint64(700));
        QCOMPARE(third.sessions().size(), 1);
    }

    void aPcThatSleepsWithTheGameOpenCountsOnlyThePlay()
    {
        Rig rig;
        Counting count(rig);
        count.up(true);
        count.play(20);
        count.now.wall += 8 * 3600'000;
        count.now.steady += 8 * 3600'000;
        count.play(5);
        count.up(false);
        QCOMPARE(count.sessions().size(), 2);
        QCOMPARE(count.sessions().at(0).seconds, qint64(1200));
        // Four: the first look after waking up is where the new one begins.
        QCOMPARE(count.sessions().at(1).seconds, qint64(240));
        QCOMPARE(count.total(), qint64(1440));
        // The last time played is the whole sitting.
        QCOMPARE(count.last(), qint64(1440));
    }

    void nothingIsWrittenDownWhenTimeIsNotRecorded()
    {
        Rig rig;
        rig.settings->set("RecordGameTime", false);
        Counting count(rig);
        count.up(true);
        count.play(3);
        count.up(false);
        count.recorder->closing();
        QCOMPARE(count.total(), qint64(0));
        QVERIFY(count.sessions().isEmpty());
        QVERIFY(!QFile::exists(rig.root.filePath("portal-sessions.json")));
        QVERIFY(!QFile::exists(rig.root.filePath("portal-sessions-open.json")));
    }
};

QTEST_GUILESS_MAIN(LaunchEndingTest)

#include "LaunchEnding_test.moc"
