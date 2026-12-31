// SPDX-License-Identifier: GPL-3.0-only
#include "SyncTestSupport.h"

#include <QElapsedTimer>

#include <algorithm>
#include <memory>

#include "minecraft/sync/SettingsSync.h"
#include "minecraft/sync/SyncDisplay.h"

using namespace Sync;
using Testing::Rig;
using Testing::writeFile;

namespace {

const QString kOptions = QStringLiteral("options.txt");
const QString kIris = QStringLiteral("config/iris.properties");
const QString kSodium = QStringLiteral("config/sodium-options.json");
const QString kOptiFine = QStringLiteral("optionsof.txt");
const QString kServers = QStringLiteral("servers.dat");

bool touch(const QString& path, const QDateTime& when)
{
    QFile file(path);
    return file.open(QIODevice::ReadWrite) && file.setFileTime(when, QFileDevice::FileModificationTime);
}

QStringList keysOf(const QList<Change>& changes)
{
    QStringList keys;
    for (const Change& change : changes)
        keys.append(change.key.isEmpty() ? change.file : change.key);
    keys.sort();
    return keys;
}

#ifdef Q_OS_WIN
class ExclusiveLock {
   public:
    explicit ExclusiveLock(const QString& path)
    {
        const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
        m_handle = CreateFileW(native.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    ~ExclusiveLock()
    {
        if (valid())
            CloseHandle(m_handle);
    }
    bool valid() const { return m_handle != INVALID_HANDLE_VALUE; }

   private:
    HANDLE m_handle = INVALID_HANDLE_VALUE;
};
#endif

/** The facade the way the launcher would hold it, with a hand-moved clock. */
struct Launcher {
    Rig rig;
    Testing::Clock clock;
    Testing::FakeMerger merger;
    std::unique_ptr<SettingsSync> sync;

    Launcher() { open(); }

    void open()
    {
        sync = std::make_unique<SettingsSync>(rig.storeDir(), rig.backupRoot());
        sync->setClock(clock.fn());
        sync->setMergeHook(&merger);
    }
};

/** The one instance everyone else is copied from. Its files are given, the mod files are the fixtures with a few values changed. */
bool publishMaster(Launcher& l, const QByteArray& options)
{
    Config config;
    config.policy = ConflictPolicy::FixedSource;
    config.fixedSourceId = QStringLiteral("master");
    l.sync->setConfig(config);

    const Participant master = l.rig.instance("master", "1.21.1");
    QByteArray sodium = Testing::fixture(QStringLiteral("sodium-options-0.6.json"));
    sodium.replace("\"weather_quality\": \"FANCY\"", "\"weather_quality\": \"FAST\"");
    sodium.replace("\"chunk_builder_threads\": 2", "\"chunk_builder_threads\": 8");
    const bool written =
        Rig::write(master, kOptions, options) &&
        Rig::write(master, kOptiFine, Testing::setLine(Testing::fixture(QStringLiteral("optionsof-1.12.2.txt")), "ofFogType", "3")) &&
        Rig::write(master, kSodium, sodium) &&
        Rig::write(master, kIris,
                   Testing::setLine(Testing::fixture(QStringLiteral("iris.properties")), "maxShadowRenderDistance", "24", '=')) &&
        Rig::write(master, kServers, "alpha\nbeta\ngamma\n");
    return written && l.sync->afterExit(master).outcome == Outcome::Ok;
}

/** Copies of a big modded instance, each with every file the sync looks at and some pack folders. */
bool buildFleet(Launcher& l, int count, QList<Participant>& fleet)
{
    for (int i = 0; i < count; ++i) {
        const Participant p = l.rig.instanceFrom(QStringLiteral("inst-%1").arg(i), "1.21.1", "options-1.21.1-modded.txt");
        bool ok = Rig::write(p, kOptiFine, Testing::fixture(QStringLiteral("optionsof-1.12.2.txt"))) &&
                  Rig::write(p, kSodium, Testing::fixture(QStringLiteral("sodium-options-0.6.json"))) &&
                  Rig::write(p, kIris, Testing::fixture(QStringLiteral("iris.properties"))) && Rig::write(p, kServers, "alpha\n") &&
                  Rig::write(p, QStringLiteral("optionsshaders.txt"), Testing::fixture(QStringLiteral("optionsshaders.txt"))) &&
                  Rig::write(p, QStringLiteral("shaderpacks/Shaders.zip"), "zip");
        for (int pack = 0; ok && pack < 12; ++pack)
            ok = Rig::write(p, QStringLiteral("resourcepacks/Pack %1.zip").arg(pack), "zip");
        if (!ok)
            return false;
        fleet.append(p);
    }
    return true;
}

/** CPU time this thread has used so far, in milliseconds. Waiting for a turn on the CPU does not count. */
double threadCpuMs()
{
#ifdef Q_OS_WIN
    FILETIME created, exited, kernel, user;
    GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user);
    const auto ticks = [](const FILETIME& t) { return (quint64(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    return double(ticks(kernel) + ticks(user)) / 10000.0;  // units of 100 ns
#else
    timespec now;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return double(now.tv_sec) * 1000.0 + double(now.tv_nsec) / 1e6;
#endif
}

struct Timing {
    double cpuMs = 0;  // per planning of the whole fleet, averaged over all runs
    double medianWallMs = 0;
    double minWallMs = 0;
    qsizetype changes = 0;
    bool allPlansOk = true;

    /** True when the wall clock ran far ahead of the CPU time: something else on the machine had the CPU. */
    bool starved() const { return minWallMs > 2.0 * cpuMs; }
};

/**
 * Plans the whole fleet twenty times. The CPU time per run is the engine's own cost; the wall time is
 * what a launcher would feel, and on a busy machine (another build runs here) it can be several times
 * that, so the tests only hold it to the limit when the machine was not visibly busy.
 */
Timing timePlanning(SettingsSync& sync, const QList<Participant>& fleet)
{
    constexpr int Runs = 20;
    Timing timing;
    sync.plan(fleet.first());  // what a launcher has long warmed up: static tables, the disk cache
    QList<qint64> micros;
    const double cpuBefore = threadCpuMs();
    for (int run = 0; run < Runs; ++run) {
        QElapsedTimer timer;
        timer.start();
        const QList<Plan> plans = sync.planAll(fleet);
        micros.append(timer.nsecsElapsed() / 1000);
        timing.changes = 0;
        for (const Plan& plan : plans) {
            timing.allPlansOk = timing.allPlansOk && plan.outcome == Outcome::Ok;
            timing.changes += plan.changes.size();
        }
    }
    // thread times are counted in clock ticks, which is why they are averaged over many runs
    timing.cpuMs = (threadCpuMs() - cpuBefore) / Runs;
    std::sort(micros.begin(), micros.end());
    timing.medianWallMs = double(micros.at(micros.size() / 2)) / 1000.0;
    timing.minWallMs = double(micros.first()) / 1000.0;
    return timing;
}

QString describeTiming(const Timing& timing, const char* what)
{
    return QStringLiteral("25 instances, %1 changes planned (%2): cpu %3 ms, wall median %4 ms, best %5 ms of 20 runs")
        .arg(timing.changes)
        .arg(QString::fromLatin1(what))
        .arg(timing.cpuMs, 0, 'f', 1)
        .arg(timing.medianWallMs, 0, 'f', 1)
        .arg(timing.minWallMs, 0, 'f', 1);
}

/** The limit the task sets, applied to the engine's CPU time and, unless the machine was busy, to the wall clock too. */
void requireUnderFiftyMilliseconds(const Timing& timing, const char* what)
{
    qInfo().noquote() << describeTiming(timing, what);
    QVERIFY(timing.allPlansOk);
#ifdef QT_NO_DEBUG
    QVERIFY2(timing.cpuMs < 50.0, qPrintable(describeTiming(timing, what)));
    QVERIFY2(timing.minWallMs < 50.0 || timing.starved(), qPrintable(describeTiming(timing, what)));
#else
    // An unoptimized build is several times slower than what people run: the Release builds check the budget
    qInfo("the 50 ms budget is checked in optimized builds");
#endif
}

}  // namespace

class SettingsSyncTest : public QObject {
    Q_OBJECT

   private slots:
    void thePreLaunchAndPostExitCallsKeepInstancesInStep()
    {
        Launcher l;
        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = l.rig.instanceFrom("b", "1.21.1", "options-1.21.1-modded.txt");
        const Participant c = l.rig.instanceFrom("c", "26.2", "options-26.2.txt");
        const QByteArray bBefore = Rig::read(b, kOptions);
        const QByteArray cBefore = Rig::read(c, kOptions);

        // the very first launch of A: nothing to bring in, and a baseline is taken
        const LaunchStepResult first = l.sync->beforeLaunch(a);
        QCOMPARE(first.harvest.outcome, Outcome::Ok);
        QCOMPARE(first.apply.outcome, Outcome::Ok);
        QVERIFY(first.apply.historyId.isEmpty());
        QCOMPARE(l.sync->beforeLaunch(b).apply.outcome, Outcome::Ok);
        QCOMPARE(l.sync->beforeLaunch(c).apply.outcome, Outcome::Ok);

        // the player changes three things in A and quits
        QByteArray played = Rig::read(a, kOptions);
        played = Testing::setLine(played, "fov", "0.9");
        played = Testing::setLine(played, "key_key.jump", "key.keyboard.right.control");
        played = Testing::setLine(played, "lang", "de_de");
        QVERIFY(Rig::write(a, kOptions, played));
        l.clock.advance(1800);
        const HarvestResult exited = l.sync->afterExit(a);
        QCOMPARE(exited.outcome, Outcome::Ok);
        QCOMPARE(keysOf(exited.stored), (QStringList{ "fov", "key_key.jump", "lang" }));

        // B and C, a different game version, take over exactly those three
        l.clock.advance(1800);
        const LaunchStepResult second = l.sync->beforeLaunch(b);
        QCOMPARE(second.apply.outcome, Outcome::Ok);
        QCOMPARE(keysOf(second.apply.applied), (QStringList{ "fov", "key_key.jump", "lang" }));
        QStringList changedInB = Testing::changedKeys(bBefore, Rig::read(b, kOptions));
        changedInB.sort();
        QCOMPARE(changedInB, (QStringList{ "fov", "key_key.jump", "lang" }));

        l.clock.advance(1800);
        const LaunchStepResult third = l.sync->beforeLaunch(c);
        QCOMPARE(keysOf(third.apply.applied), (QStringList{ "fov", "key_key.jump", "lang" }));
        QCOMPARE(Testing::valueOf(Rig::read(c, kOptions), QStringLiteral("fov")), QStringLiteral("0.9"));
        QCOMPARE(Testing::valueOf(Rig::read(c, kOptions), QStringLiteral("lang")), QStringLiteral("de_de"));

        // a second launch changes nothing and makes no history
        const QList<HistoryEntry> before = l.sync->history();
        QVERIFY(l.sync->beforeLaunch(c).apply.applied.isEmpty());
        QCOMPARE(l.sync->history().size(), before.size());

        // history: newest first, and it can be undone
        QCOMPARE(l.sync->history().size(), qsizetype(2));
        QCOMPARE(l.sync->history().first().instance.id, QStringLiteral("c"));
        QCOMPARE(l.sync->history().last().instance.id, QStringLiteral("b"));
        QCOMPARE(l.sync->undo(l.sync->history().first().id).outcome, Outcome::Ok);
        QCOMPARE(Rig::read(c, kOptions), cBefore);

        // quitting C afterwards neither takes its old values back nor harvests the undo
        l.clock.advance(1800);
        QVERIFY(l.sync->afterExit(c).stored.isEmpty());
        QCOMPARE(l.sync->store().find(kOptions, QStringLiteral("fov"))->sourceId, QStringLiteral("a"));
    }

    void aLaunchFirstCatchesUpOnEditsNobodyHarvestedAndNewerSharedValuesStillWin()
    {
        Launcher l;
        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = l.rig.instanceFrom("b", "1.21.1", "options-1.21.1-modded.txt");
        l.sync->beforeLaunch(a);
        l.sync->beforeLaunch(b);
        const QDateTime start = l.clock.now;

        // A is played at 12:05 and its fov changed, then the launcher is killed: no afterExit
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        QVERIFY(touch(Rig::path(a, kOptions), start.addSecs(300)));

        // B is played and exited properly at 12:30 with another value
        l.clock.advance(1800);
        QVERIFY(Rig::write(b, kOptions, Testing::setLine(Rig::read(b, kOptions), "fov", "0.1")));
        QCOMPARE(l.sync->afterExit(b).stored.size(), qsizetype(1));

        // A starts at 13:00: its own change was made before B's, so B's value is the newer word
        l.clock.advance(1800);
        const LaunchStepResult step = l.sync->beforeLaunch(a);
        QCOMPARE(step.harvest.notStored.size(), qsizetype(1));
        QCOMPARE(step.harvest.notStored.first().reason, SkipReason::StoreNewer);
        QCOMPARE(keysOf(step.apply.applied), QStringList{ "fov" });
        QCOMPARE(Testing::valueOf(Rig::read(a, kOptions), QStringLiteral("fov")), QStringLiteral("0.1"));
        QCOMPARE(l.sync->store().find(kOptions, QStringLiteral("fov"))->sourceId, QStringLiteral("b"));
    }

    void aLaunchFirstCatchesUpOnEditsThatAreNewerThanTheSharedValue()
    {
        Launcher l;
        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = l.rig.instanceFrom("b", "1.21.1", "options-1.21.1-modded.txt");
        l.sync->beforeLaunch(a);
        l.sync->beforeLaunch(b);
        const QDateTime start = l.clock.now;

        l.clock.advance(1800);
        QVERIFY(Rig::write(b, kOptions, Testing::setLine(Rig::read(b, kOptions), "fov", "0.1")));
        l.sync->afterExit(b);  // shared at 12:30

        // A was played at 12:45, after that, and nobody harvested it
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        QVERIFY(touch(Rig::path(a, kOptions), start.addSecs(2700)));
        l.clock.advance(1800);
        const LaunchStepResult step = l.sync->beforeLaunch(a);
        QCOMPARE(keysOf(step.harvest.stored), QStringList{ "fov" });
        QVERIFY(step.apply.applied.isEmpty());
        QCOMPARE(Testing::valueOf(Rig::read(a, kOptions), QStringLiteral("fov")), QStringLiteral("0.9"));
        QCOMPARE(l.sync->store().find(kOptions, QStringLiteral("fov"))->sourceId, QStringLiteral("a"));
        // the time the value was set is when it was played, not when the launcher noticed
        QCOMPARE(l.sync->store().find(kOptions, QStringLiteral("fov"))->updatedAt, start.addSecs(2700));
    }

    void anInstanceThatNeverRanIsLeftAlone()
    {
        Launcher l;
        const Participant a = l.rig.instance("a", "1.21.1");
        const LaunchStepResult step = l.sync->beforeLaunch(a);
        QCOMPARE(step.harvest.outcome, Outcome::NotStartedYet);
        QCOMPARE(step.apply.outcome, Outcome::NotStartedYet);
        QCOMPARE(l.sync->afterExit(a).outcome, Outcome::NotStartedYet);
        QCOMPARE(l.sync->plan(a).outcome, Outcome::NotStartedYet);
        QVERIFY(Testing::treeOf(l.rig.dir.path()).isEmpty());
    }

    void theSettingsTheLauncherHandsOverTakeEffectAtOnce()
    {
        Launcher l;
        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = l.rig.instanceFrom("b", "1.21.1", "options-1.21.1-modded.txt");
        l.sync->beforeLaunch(a);
        l.sync->beforeLaunch(b);
        QByteArray played = Testing::setLine(Rig::read(a, kOptions), "fov", "0.9");
        played = Testing::setLine(played, "lang", "de_de");
        QVERIFY(Rig::write(a, kOptions, played));
        l.clock.advance(60);
        l.sync->afterExit(a);

        QCOMPARE(keysOf(l.sync->plan(b).changes), (QStringList{ "fov", "lang" }));
        Config config = l.sync->config();
        config.enabled = Category::Accessibility;
        l.sync->setConfig(config);
        QCOMPARE(keysOf(l.sync->plan(b).changes), QStringList{ "lang" });
        config.optedOut.insert(QStringLiteral("b"));
        l.sync->setConfig(config);
        QCOMPARE(l.sync->plan(b).outcome, Outcome::OptedOut);
        QCOMPARE(l.sync->beforeLaunch(b).apply.outcome, Outcome::OptedOut);
        QCOMPARE(l.sync->afterExit(b).outcome, Outcome::OptedOut);
    }

    void aSettingsPageCanPlanThenApplyAndLaterUndo()
    {
        Launcher l;
        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = l.rig.instanceFrom("b", "1.21.1", "options-1.21.1-modded.txt");
        l.sync->beforeLaunch(a);
        l.sync->beforeLaunch(b);
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        l.clock.advance(60);
        l.sync->afterExit(a);

        const Plan plan = l.sync->plan(b);
        const PlanSummary summary = summarize(plan);
        QCOMPARE(summary.changeLines, QStringList{ "FOV: 80 to 106" });  // 0.25 and 0.9 on the (degrees - 70) / 40 scale
        QCOMPARE(summary.counts.size(), qsizetype(1));
        QCOMPARE(summary.counts.first().category, Category::Video);
        const ApplyResult applied = l.sync->apply(plan);
        QCOMPARE(applied.outcome, Outcome::Ok);
        QCOMPARE(Testing::valueOf(Rig::read(b, kOptions), QStringLiteral("fov")), QStringLiteral("0.9"));
        QCOMPARE(l.sync->history().size(), qsizetype(1));
        QCOMPARE(l.sync->undo(applied.historyId).outcome, Outcome::Ok);
        QCOMPARE(Testing::valueOf(Rig::read(b, kOptions), QStringLiteral("fov")), QStringLiteral("0.25"));
    }

    void planAllMatchesPlanningOneByOneAndTouchesNothing()
    {
        Launcher l;
        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = l.rig.instanceFrom("b", "1.21.1", "options-1.21.1-modded.txt");
        const Participant c = l.rig.instance("c", "1.21.1");
        l.sync->beforeLaunch(a);
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        l.clock.advance(60);
        l.sync->afterExit(a);
        const QMap<QString, QByteArray> before = Testing::treeOf(l.rig.dir.path());
        const QList<Plan> plans = l.sync->planAll({ a, b, c });
        QCOMPARE(plans.size(), qsizetype(3));
        QVERIFY(plans.at(0).isEmpty());
        QCOMPARE(keysOf(plans.at(1).changes), QStringList{ "fov" });
        QCOMPARE(plans.at(2).outcome, Outcome::NotStartedYet);
        QCOMPARE(Testing::treeOf(l.rig.dir.path()), before);
    }

    void aCorruptStoreFallsBackToEmptyKeepsACopyAndTheLauncherCarriesOn()
    {
        Launcher l;
        const QString storeFile = QDir(l.rig.storeDir()).filePath(QStringLiteral("settings-sync.json"));
        const QByteArray garbage = "{ \"formatVersion\": 1, \"values\": { \"options.txt\": { \"fov\": ";
        QVERIFY(writeFile(storeFile, garbage));
        l.open();
        QCOMPARE(l.sync->storeState(), SyncStore::LoadState::Recovered);
        QCOMPARE(Testing::readFile(storeFile + QStringLiteral(".bad")), garbage);

        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        QCOMPARE(l.sync->beforeLaunch(a).apply.outcome, Outcome::Ok);
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        l.clock.advance(60);
        QCOMPARE(l.sync->afterExit(a).stored.size(), qsizetype(1));

        // the damaged file was replaced by a good one, and the copy of the bad one is still there
        l.open();
        QCOMPARE(l.sync->storeState(), SyncStore::LoadState::Loaded);
        QCOMPARE(l.sync->store().find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.9"));
        QCOMPARE(Testing::readFile(storeFile + QStringLiteral(".bad")), garbage);
    }

    void theStoreSurvivesTheLauncherBeingRestarted()
    {
        Launcher l;
        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = l.rig.instanceFrom("b", "1.21.1", "options-1.21.1-modded.txt");
        l.sync->beforeLaunch(a);
        l.sync->beforeLaunch(b);
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        l.clock.advance(60);
        l.sync->afterExit(a);
        l.open();  // a new launcher run: new object, same folders
        QCOMPARE(l.sync->storeState(), SyncStore::LoadState::Loaded);
        QCOMPARE(keysOf(l.sync->beforeLaunch(b).apply.applied), QStringList{ "fov" });
        l.open();
        QCOMPARE(l.sync->history().size(), qsizetype(1));
        QCOMPARE(l.sync->undo(l.sync->history().first().id).outcome, Outcome::Ok);
        l.sync->reloadStore();
        QVERIFY(l.sync->history().first().undone);
    }

    void aLockedOptionsFileGivesAClearErrorFromBothCalls()
    {
#ifdef Q_OS_WIN
        Launcher l;
        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        l.sync->beforeLaunch(a);
        const QByteArray original = Rig::read(a, kOptions);
        {
            ExclusiveLock lock(Rig::path(a, kOptions));
            QVERIFY(lock.valid());
            const LaunchStepResult step = l.sync->beforeLaunch(a);
            QCOMPARE(step.harvest.outcome, Outcome::Failed);
            QCOMPARE(step.apply.outcome, Outcome::Failed);
            QVERIFY2(step.apply.error.contains(QStringLiteral("options.txt")), qPrintable(step.apply.error));
            const HarvestResult exited = l.sync->afterExit(a);
            QCOMPARE(exited.outcome, Outcome::Failed);
            QVERIFY(!exited.error.isEmpty());
        }
        QCOMPARE(Rig::read(a, kOptions), original);
        // and when the lock is gone everything works again
        QCOMPARE(l.sync->beforeLaunch(a).apply.outcome, Outcome::Ok);
#else
        QSKIP("file locks are exercised on Windows");
#endif
    }

    void twentyFiveInstancesArePlannedWellUnderFiftyMilliseconds()
    {
        Launcher l;
        // what real use looks like: big modded instances that differ from the shared values in a dozen places
        QByteArray options = Testing::fixture(QStringLiteral("options-1.21.1-modded.txt"));
        for (const char* key : { "fov", "soundCategory_master", "soundCategory_music", "chatOpacity", "gamma" })
            options = Testing::setLine(options, key, "0.7");
        options = Testing::setLine(options, "renderDistance", "20");
        options = Testing::setLine(options, "lang", "de_de");
        options = Testing::setLine(options, "key_key.jump", "key.keyboard.x");
        options = Testing::setLine(options, "guiScale", "2");
        QVERIFY(publishMaster(l, options));
        QList<Participant> fleet;
        QVERIFY(buildFleet(l, 25, fleet));

        const Timing timing = timePlanning(*l.sync, fleet);
        requireUnderFiftyMilliseconds(timing, "typical");
        QVERIFY(!QTest::currentTestFailed());
        // nine in options.txt, then OptiFine, two in Sodium, Iris and the server list
        QCOMPARE(timing.changes, qsizetype(25 * 14));
    }

    void twentyFiveInstancesWithEverythingDifferentAreStillUnderFiftyMilliseconds()
    {
        Launcher l;
        // the worst case: hundreds of changes in every instance
        QByteArray options = Testing::fixture(QStringLiteral("options-1.21.1-modded.txt"));
        options.replace("key.keyboard.unknown", "key.keyboard.f8");
        options.replace(":true\r\n", ":TMP\r\n");
        options.replace(":false\r\n", ":true\r\n");
        options.replace(":TMP\r\n", ":false\r\n");
        QVERIFY(publishMaster(l, options));
        QVERIFY2(l.sync->store().valuesFor(kOptions).size() > 400, qPrintable(QString::number(l.sync->store().valuesFor(kOptions).size())));
        QList<Participant> fleet;
        QVERIFY(buildFleet(l, 25, fleet));

        const Timing timing = timePlanning(*l.sync, fleet);
        requireUnderFiftyMilliseconds(timing, "worst case");
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY2(timing.changes > 25 * 100, qPrintable(QString::number(timing.changes)));
    }

    void anApplyOfTheSameTwentyFiveInstancesWorksToo()
    {
        Launcher l;
        Config config;
        config.policy = ConflictPolicy::FixedSource;
        config.fixedSourceId = QStringLiteral("master");
        l.sync->setConfig(config);
        const Participant master = l.rig.instanceFrom("master", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(master, kOptions, Testing::setLine(Rig::read(master, kOptions), "fov", "0.9")));
        l.sync->afterExit(master);
        QList<Participant> instances;
        for (int i = 0; i < 25; ++i)
            instances.append(l.rig.instanceFrom(QStringLiteral("inst-%1").arg(i), "1.21.1", "options-1.21.1-modded.txt"));
        for (const Participant& p : std::as_const(instances)) {
            l.clock.advance(1);
            const LaunchStepResult step = l.sync->beforeLaunch(p);
            QCOMPARE(step.apply.outcome, Outcome::Ok);
            // the two files differ in a dozen synced values
            QVERIFY2(step.apply.applied.size() >= 10, qPrintable(QString::number(step.apply.applied.size())));
        }
        QCOMPARE(l.sync->history().size(), qsizetype(20));  // the default limit, newest kept
        for (const Plan& plan : l.sync->planAll(instances))
            QVERIFY(plan.isEmpty());
    }

    // The launcher keeps backups inside each instance, so they go when the instance does.
    void eachInstanceCanKeepItsOwnBackups()
    {
        Launcher l;
        l.sync->setBackupRootFor([&l](const Participant& p) { return l.rig.dir.filePath(QStringLiteral("own/%1").arg(p.id)); });
        Config config;
        config.historyLimit = 1;
        l.sync->setConfig(config);

        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = l.rig.instanceFrom("b", "1.21.1", "options-1.21.1.txt");
        const Participant c = l.rig.instanceFrom("c", "1.21.1", "options-1.21.1.txt");
        for (const Participant& p : { a, b, c })
            QCOMPARE(l.sync->beforeLaunch(p).apply.outcome, Outcome::Ok);

        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.25")));
        QCOMPARE(l.sync->afterExit(a).outcome, Outcome::Ok);
        const ApplyResult first = l.sync->beforeLaunch(b).apply;
        QCOMPARE(first.outcome, Outcome::Ok);
        QVERIFY(first.backupDir.startsWith(l.rig.dir.filePath(QStringLiteral("own/b/"))));
        QVERIFY(QFileInfo::exists(first.backupDir + QStringLiteral("/options.txt")));

        l.clock.advance(60);
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.0")));
        QCOMPARE(l.sync->afterExit(a).outcome, Outcome::Ok);
        const ApplyResult second = l.sync->beforeLaunch(c).apply;
        QCOMPARE(second.outcome, Outcome::Ok);
        QVERIFY(second.backupDir.startsWith(l.rig.dir.filePath(QStringLiteral("own/c/"))));

        // one apply is kept: the older one, in another instance's folder, is deleted with its own root as the guard
        QCOMPARE(l.sync->history().size(), 1);
        QVERIFY(!QFileInfo::exists(first.backupDir));
        QVERIFY(QFileInfo::exists(second.backupDir));
        // nothing was put in the folder the constructor was given
        QVERIFY(!QFileInfo::exists(l.rig.backupRoot()));
    }

    // A page that finds an instance nobody harvested still lets the later session win.
    void aSessionIsHarvestedWithTheTimeItWasPlayed()
    {
        Launcher l;
        l.sync->setConfig(Config());
        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = l.rig.instanceFrom("b", "1.21.1", "options-1.21.1.txt");
        QCOMPARE(l.sync->beforeLaunch(a).apply.outcome, Outcome::Ok);
        QCOMPARE(l.sync->beforeLaunch(b).apply.outcome, Outcome::Ok);
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.25")));
        QVERIFY(Rig::write(b, kOptions, Testing::setLine(Rig::read(b, kOptions), "fov", "1.0")));

        const QDateTime earlier = l.clock.now.addSecs(-3600);
        const QDateTime later = l.clock.now.addSecs(-60);
        QCOMPARE(l.sync->harvest(b, later).stored.size(), 1);
        const HarvestResult stale = l.sync->harvest(a, earlier);
        QVERIFY(stale.stored.isEmpty());
        QCOMPARE(stale.notStored.size(), 1);
        QCOMPARE(stale.notStored.first().reason, SkipReason::StoreNewer);
        QCOMPARE(l.sync->store().find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("1.0"));
    }

    void whatAnotherPcSetComesWithTheNextStartAndCanBeUndone()
    {
        Launcher l;
        const Participant a = l.rig.instanceFrom("a", "1.21.1", "options-1.21.1.txt");
        QCOMPARE(l.sync->beforeLaunch(a).apply.outcome, Outcome::Ok);
        const QByteArray before = Rig::read(a, kOptions);

        l.clock.advance(1800);
        SharedValue jump;
        jump.file = kOptions;
        jump.key = QStringLiteral("key_key.jump");
        jump.value.value = QStringLiteral("key.keyboard.right.control");
        jump.value.sourceId = AccountSource;
        jump.value.sourceName = QStringLiteral("Laptop");
        jump.value.updatedAt = l.clock.now;
        QVERIFY(l.sync->takeFrom({ jump }, false));

        l.clock.advance(60);
        QCOMPARE(keysOf(l.sync->beforeLaunch(a).apply.applied), QStringList{ "key_key.jump" });
        QCOMPARE(Testing::valueOf(Rig::read(a, kOptions), QStringLiteral("key_key.jump")), jump.value.value);
        QCOMPARE(l.sync->undo(l.sync->history().first().id).outcome, Outcome::Ok);
        QCOMPARE(Rig::read(a, kOptions), before);
    }
};

PORTAL_TEST_MAIN(SettingsSyncTest)
#include "SettingsSync_test.moc"
