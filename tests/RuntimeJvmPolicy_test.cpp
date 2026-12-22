// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include "minecraft/runtime/JvmPolicy.h"

using namespace Runtime;

namespace {

constexpr qint64 GiB = 1024;

JvmFacts facts(const QString& mc, int java, qint64 ramMiB, int mods, Loader loader = Loader::Fabric)
{
    JvmFacts f;
    f.minecraftVersion = mc;
    f.loader = mods > 0 ? loader : Loader::Vanilla;
    f.javaMajor = java;
    f.javaVendor = QStringLiteral("Eclipse Adoptium");
    f.physicalRamMiB = ramMiB;
    f.logicalCores = 16;
    f.performanceCores = 8;
    f.gpuVendor = GpuVendor::Nvidia;
    f.modCount = mods;
    return f;
}

bool has(const JvmPlan& plan, const QString& arg)
{
    return plan.arguments().contains(arg);
}

bool hasKey(const JvmPlan& plan, const QString& key)
{
    for (const JvmPlan::Arg& arg : plan.args) {
        if (arg.key == key)
            return true;
    }
    return false;
}

QString valueOf(const JvmPlan& plan, const QString& key)
{
    for (const JvmPlan::Arg& arg : plan.args) {
        if (arg.key == key)
            return parseJvmArg(arg.text).value;
    }
    return {};
}

bool anyCollectorKey(const JvmPlan& plan)
{
    for (const JvmPlan::Arg& arg : plan.args) {
        if (isCollectorKey(arg.key))
            return true;
    }
    return false;
}

// the launcher's own preset, copied from JavaCommon::optimizedGcArgs for a Java before 20
QStringList launcherPreset()
{
    return { "-XX:+UseG1GC",
             "-XX:+UnlockExperimentalVMOptions",
             "-XX:+ParallelRefProcEnabled",
             "-XX:MaxGCPauseMillis=200",
             "-XX:+DisableExplicitGC",
             "-XX:G1NewSizePercent=30",
             "-XX:G1MaxNewSizePercent=40",
             "-XX:G1HeapRegionSize=8M",
             "-XX:G1ReservePercent=20",
             "-XX:G1HeapWastePercent=5",
             "-XX:G1MixedGCCountTarget=4",
             "-XX:InitiatingHeapOccupancyPercent=15",
             "-XX:G1MixedGCLiveThresholdPercent=90",
             "-XX:G1RSetUpdatingPauseTimePercent=5",
             "-XX:SurvivorRatio=32",
             "-XX:MaxTenuringThreshold=1",
             "-XX:+PerfDisableSharedMem" };
}

}  // namespace

class JvmPolicyTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- the user's own choices

    void collectorChosenByTheUserIsNeverOverruled_data()
    {
        QTest::addColumn<QString>("arg");
        QTest::addColumn<int>("java");
        for (const char* arg :
             { "-XX:+UseZGC", "-XX:+UseG1GC", "-XX:+UseParallelGC", "-XX:+UseSerialGC", "-XX:+UseShenandoahGC", "-XX:-UseG1GC" }) {
            for (int java : { 8, 11, 17, 21, 25 })
                QTest::addRow("%s java %d", arg, java) << QString::fromLatin1(arg) << java;
        }
    }
    void collectorChosenByTheUserIsNeverOverruled()
    {
        QFETCH(QString, arg);
        QFETCH(int, java);
        // 64 GB and a big pack: everything that would make Portal choose a collector itself
        JvmFacts f = facts(QStringLiteral("1.21.1"), java, 64 * GiB, 200);
        f.userArgs = { arg };
        const JvmPlan plan = JvmPolicy::plan(f);
        QCOMPARE(plan.gc, GcChoice::UserChosen);
        QVERIFY2(!anyCollectorKey(plan), qPrintable(plan.arguments().join(QLatin1Char(' '))));
        QVERIFY(!hasKey(plan, QStringLiteral("ZGenerational")));
        // the rest still gets done
        QVERIFY(hasKey(plan, QStringLiteral("Xmx")));
    }

    void openJ9SelectionCountsAsAChoice()
    {
        JvmFacts f = facts(QStringLiteral("1.21.1"), 21, 32 * GiB, 100);
        f.userArgs = { QStringLiteral("-Xgcpolicy:balanced") };
        QCOMPARE(JvmPolicy::plan(f).gc, GcChoice::UserChosen);
    }

    void aSingleFlagTheUserSetIsLeftAlone()
    {
        JvmFacts f = facts(QStringLiteral("1.21.1"), 17, 16 * GiB, 80);
        f.userArgs = { QStringLiteral("-XX:MaxGCPauseMillis=50"), QStringLiteral("-XX:G1HeapRegionSize=16M") };
        const JvmPlan plan = JvmPolicy::plan(f);
        QCOMPARE(plan.gc, GcChoice::G1);
        QVERIFY(!hasKey(plan, QStringLiteral("MaxGCPauseMillis")));
        QVERIFY(!hasKey(plan, QStringLiteral("G1HeapRegionSize")));
        QVERIFY(hasKey(plan, QStringLiteral("G1NewSizePercent")));
        // and says so
        bool told = false;
        for (const JvmDecision& decision : plan.decisions)
            told = told || (decision.topic == QLatin1String("user") && decision.text.contains(QLatin1String("MaxGCPauseMillis=50")));
        QVERIFY(told);
    }

    void aHeapTheUserSetIsLeftAloneAndStillCounts()
    {
        JvmFacts f = facts(QStringLiteral("1.21.1"), 21, 32 * GiB, 200);
        f.userArgs = { QStringLiteral("-Xmx3G") };
        const JvmPlan plan = JvmPolicy::plan(f);
        QVERIFY(!hasKey(plan, QStringLiteral("Xmx")));
        QVERIFY(!hasKey(plan, QStringLiteral("Xms")));
        QCOMPARE(plan.heapMaxMiB, qint64(0));
        // 3 GB is below the 4 GB generational ZGC wants, whatever Portal itself would have picked
        QCOMPARE(plan.gc, GcChoice::G1);
    }

    void theMostThePlayerAllowsIsTheMostItTakes()
    {
        const JvmFacts f = facts(QStringLiteral("1.21.1"), 21, 32 * GiB, 300);
        Runtime::JvmOptions options;
        options.maxHeapCapMiB = 3072;
        QVERIFY(JvmPolicy::expectedHeapMiB(f) > 3072);
        QCOMPARE(JvmPolicy::expectedHeapMiB(f, options), qint64(3072));
    }

    // ---- collector by Java version

    void java8UsesTunedG1AndNeverZgc()
    {
        for (qint64 ram : { 8 * GiB, 16 * GiB, 64 * GiB }) {
            const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.16.5"), 8, ram, 120, Loader::Forge));
            QCOMPARE(plan.gc, GcChoice::G1);
            QVERIFY(has(plan, QStringLiteral("-XX:+UseG1GC")));
            QVERIFY(!hasKey(plan, QStringLiteral("UseZGC")));
            QVERIFY(has(plan, QStringLiteral("-XX:MaxGCPauseMillis=200")));
            QVERIFY(has(plan, QStringLiteral("-XX:G1HeapRegionSize=8M")));
            QVERIFY(has(plan, QStringLiteral("-XX:G1RSetUpdatingPauseTimePercent=5")));
        }
    }

    void zgcRequestedOnJava8FallsBackToG1WithAWarning()
    {
        JvmOptions options;
        options.gc = GcPreference::Zgc;
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.12.2"), 8, 32 * GiB, 120, Loader::Forge), options);
        QCOMPARE(plan.gc, GcChoice::G1);
        QVERIFY(!hasKey(plan, QStringLiteral("UseZGC")));
        QVERIFY(!plan.warnings.isEmpty());
    }

    void java9To16UseG1EvenWithPlentyOfRam()
    {
        for (int java = 9; java <= 16; ++java) {
            const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.17.1"), java, 64 * GiB, 150));
            QCOMPARE(plan.gc, GcChoice::G1);
            QVERIFY(!hasKey(plan, QStringLiteral("UseZGC")));
        }
    }

    void java17IsG1UnlessZgcWasAsked()
    {
        const JvmFacts f = facts(QStringLiteral("1.20.1"), 17, 64 * GiB, 200);
        const JvmPlan byDefault = JvmPolicy::plan(f);
        QCOMPARE(byDefault.gc, GcChoice::G1);
        QVERIFY(!hasKey(byDefault, QStringLiteral("UseZGC")));

        JvmOptions options;
        options.gc = GcPreference::Zgc;
        const JvmPlan asked = JvmPolicy::plan(f, options);
        QCOMPARE(asked.gc, GcChoice::Zgc);
        QVERIFY(has(asked, QStringLiteral("-XX:+UseZGC")));
        // Java 17's ZGC has no generational mode and no flag for it
        QVERIFY(!hasKey(asked, QStringLiteral("ZGenerational")));
        QVERIFY(!hasKey(asked, QStringLiteral("G1NewSizePercent")));
    }

    void java18To20StayOnG1ByDefault()
    {
        for (int java : { 18, 19, 20 })
            QCOMPARE(JvmPolicy::plan(facts(QStringLiteral("1.20.1"), java, 64 * GiB, 200)).gc, GcChoice::G1);
    }

    void java21UsesGenerationalZgcWhenRamAndHeapAreEnough()
    {
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 100));
        QCOMPARE(plan.heapMaxMiB, qint64(5120));
        QCOMPARE(plan.gc, GcChoice::Zgc);
        QVERIFY(has(plan, QStringLiteral("-XX:+UseZGC")));
        QVERIFY(has(plan, QStringLiteral("-XX:+ZGenerational")));
        QVERIFY(!hasKey(plan, QStringLiteral("G1NewSizePercent")));
        QVERIFY(!hasKey(plan, QStringLiteral("UseG1GC")));
    }

    void zgcNeedsTwelveGigabytesOfRam()
    {
        // 100 mods give a 5 GB heap, so only the RAM decides here
        QCOMPARE(JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 12 * GiB, 100)).gc, GcChoice::Zgc);
        QCOMPARE(JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 12 * GiB - 1, 100)).gc, GcChoice::G1);
        QCOMPARE(JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 8 * GiB, 100)).gc, GcChoice::G1);
    }

    void zgcNeedsAFourGigabyteHeap()
    {
        // 50 mods is exactly 4 GB, 20 mods is under it
        const JvmPlan enough = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 32 * GiB, 50));
        QCOMPARE(enough.heapMaxMiB, qint64(4096));
        QCOMPARE(enough.gc, GcChoice::Zgc);
        const JvmPlan small = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 32 * GiB, 20));
        QVERIFY(small.heapMaxMiB < 4096);
        QCOMPARE(small.gc, GcChoice::G1);
    }

    void zgcGenerationalFlagIsOnlyForJava21And22()
    {
        for (int java = 21; java <= 30; ++java) {
            const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), java, 32 * GiB, 100));
            QCOMPARE(plan.gc, GcChoice::Zgc);
            QCOMPARE(hasKey(plan, QStringLiteral("ZGenerational")), java <= 22);
        }
    }

    void java25AddsCompactHeadersAndNotTheRemovedFlag()
    {
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("26.1"), 25, 16 * GiB, 0));
        QCOMPARE(plan.gc, GcChoice::Zgc);
        QVERIFY(has(plan, QStringLiteral("-XX:+UseZGC")));
        QVERIFY(has(plan, QStringLiteral("-XX:+UseCompactObjectHeaders")));
        QVERIFY(!hasKey(plan, QStringLiteral("ZGenerational")));
        for (int java : { 8, 11, 17, 21, 22, 23, 24 })
            QVERIFY2(
                !hasKey(JvmPolicy::plan(facts(QStringLiteral("1.21.1"), java, 32 * GiB, 100)), QStringLiteral("UseCompactObjectHeaders")),
                qPrintable(QString::number(java)));
        // later Javas keep it
        QVERIFY(hasKey(JvmPolicy::plan(facts(QStringLiteral("26.3"), 27, 32 * GiB, 100)), QStringLiteral("UseCompactObjectHeaders")));
    }

    void vanilla26OnJava25LooksLikeMojangsOwnFlags()
    {
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("26.1"), 25, 16 * GiB, 0));
        QCOMPARE(plan.heapMaxMiB, qint64(4096));
        QVERIFY(has(plan, QStringLiteral("-XX:+UseZGC")));
        QVERIFY(has(plan, QStringLiteral("-XX:+UseCompactObjectHeaders")));
        QVERIFY(has(plan, QStringLiteral("-XX:+AlwaysPreTouch")));
        QVERIFY(has(plan, QStringLiteral("-Xmx4096m")));
    }

    void graalFallsBackToG1ButZgcCanBeAsked()
    {
        JvmFacts f = facts(QStringLiteral("1.21.1"), 21, 32 * GiB, 100);
        f.javaVendor = QStringLiteral("GraalVM Community");
        QCOMPARE(JvmPolicy::plan(f).gc, GcChoice::G1);
        JvmOptions options;
        options.gc = GcPreference::Zgc;
        const JvmPlan asked = JvmPolicy::plan(f, options);
        QCOMPARE(asked.gc, GcChoice::Zgc);
        QVERIFY(!asked.warnings.isEmpty());
    }

    void g1CanBeAskedForOnJava21()
    {
        JvmOptions options;
        options.gc = GcPreference::G1;
        QCOMPARE(JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 32 * GiB, 100), options).gc, GcChoice::G1);
    }

    void openJ9OnlyGetsAHeap()
    {
        for (const char* vendor : { "IBM Corporation", "Eclipse OpenJ9", "IBM Semeru Runtime" }) {
            JvmFacts f = facts(QStringLiteral("1.20.1"), 17, 32 * GiB, 100);
            f.javaVendor = QString::fromLatin1(vendor);
            const JvmPlan plan = JvmPolicy::plan(f);
            QCOMPARE(plan.gc, GcChoice::None);
            QCOMPARE(plan.args.size(), qsizetype(2));
            QVERIFY(hasKey(plan, QStringLiteral("Xms")));
            QVERIFY(hasKey(plan, QStringLiteral("Xmx")));
        }
    }

    void unknownOrAncientJavaOnlyGetsAHeap()
    {
        for (int java : { 0, 6, 7 }) {
            const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.7.10"), java, 16 * GiB, 60, Loader::Forge));
            QCOMPARE(plan.gc, GcChoice::None);
            for (const JvmPlan::Arg& arg : plan.args)
                QVERIFY2(arg.key == QLatin1String("Xms") || arg.key == QLatin1String("Xmx"), qPrintable(arg.text));
            QVERIFY(!plan.warnings.isEmpty());
        }
    }

    // ---- every flag stays inside its Java range

    void nothingOutsideItsRangeIsEverEmitted()
    {
        const QList<int> javas = { 0, 6, 7, 8, 9, 11, 15, 16, 17, 18, 20, 21, 22, 23, 24, 25, 26, 30 };
        const QList<qint64> rams = { 0, 4 * GiB, 8 * GiB, 16 * GiB, 128 * GiB };
        const QStringList versions = { QStringLiteral("1.16.5"), QStringLiteral("1.21.1"), QStringLiteral("26.3"),
                                       QStringLiteral("not a version") };
        const QList<QStringList> userArgSets = { {},
                                                 { QStringLiteral("-XX:+UseZGC") },
                                                 { QStringLiteral("-Xmx2G"), QStringLiteral("-XX:MaxGCPauseMillis=30") } };
        const QStringList vendors = { QStringLiteral("Eclipse Adoptium"), QStringLiteral("GraalVM Community"),
                                      QStringLiteral("IBM Semeru") };
        int plans = 0;
        // failures are reported with a plain if, so the passing path builds no strings
        auto fail = [](const QString& text) { QFAIL(qPrintable(text)); };
        for (int java : javas) {
            for (qint64 ram : rams) {
                for (const QString& version : versions) {
                    for (int mods : { 0, 40, 120, 450 }) {
                        for (const QStringList& userArgs : userArgSets) {
                            for (const QString& vendor : vendors) {
                                for (GcPreference gc : { GcPreference::Auto, GcPreference::G1, GcPreference::Zgc }) {
                                    for (bool pages : { false, true }) {
                                        JvmFacts f = facts(version, java, ram, mods);
                                        f.userArgs = userArgs;
                                        f.shaderPacks = mods == 120;
                                        f.javaVendor = vendor;
                                        f.gpuVendor = mods == 40 ? GpuVendor::Intel : GpuVendor::Amd;
                                        JvmOptions options;
                                        options.gc = gc;
                                        options.largePages = pages;
                                        const JvmPlan plan = JvmPolicy::plan(f, options);
                                        ++plans;
                                        QSet<QString> seen;
                                        bool unlocked = false;
                                        for (const JvmPlan::Arg& arg : plan.args) {
                                            const FlagSpec* spec = findJvmFlag(arg.key);
                                            if (!spec) {
                                                fail(QStringLiteral("%1 on Java %2 is not in the table").arg(arg.text).arg(java));
                                                continue;
                                            }
                                            if (!flagAllowedOn(*spec, java))
                                                fail(QStringLiteral("%1 on Java %2 is outside its range").arg(arg.text).arg(java));
                                            if (!spec->automatic && !options.largePages)
                                                fail(QStringLiteral("%1 must never be added automatically").arg(arg.text));
                                            if (!arg.text.startsWith(QLatin1String("-XX:")) && !arg.text.startsWith(QLatin1String("-Xm")))
                                                fail(QStringLiteral("%1 is not a flag Portal knows how to spell").arg(arg.text));
                                            if (seen.contains(arg.key))
                                                fail(QStringLiteral("%1 appears twice").arg(arg.text));
                                            seen.insert(arg.key);
                                            // an experimental flag always has its unlock in front of it
                                            if (arg.key == QLatin1String("UnlockExperimentalVMOptions"))
                                                unlocked = true;
                                            if (spec->experimental && !unlocked)
                                                fail(QStringLiteral("%1 comes before the experimental unlock").arg(arg.text));
                                        }
                                        // the user's collector is never joined by one of ours
                                        if (JvmPolicy::userChoseCollector(userArgs) && anyCollectorKey(plan))
                                            fail(QStringLiteral("a collector flag was added next to the user's own choice on Java %1")
                                                     .arg(java));
                                        // unknown or ancient Java gets nothing but a heap
                                        if (java < 8) {
                                            for (const JvmPlan::Arg& arg : plan.args) {
                                                if (arg.key != QLatin1String("Xms") && arg.key != QLatin1String("Xmx"))
                                                    fail(QStringLiteral("%1 on Java %2").arg(arg.text).arg(java));
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        QVERIFY(plans > 50000);
    }
    void theTableCoversEveryFlagTheLauncherPresetUses()
    {
        // the launcher's own G1 preset is Portal's G1 set; every key in it has to be known and Java 20 drops the obsolete one
        for (const QString& text : launcherPreset()) {
            const JvmArg arg = parseJvmArg(text);
            QVERIFY2(findJvmFlag(arg.key) != nullptr, qPrintable(text));
        }
        const FlagSpec* rset = findJvmFlag(QStringLiteral("G1RSetUpdatingPauseTimePercent"));
        QVERIFY(rset);
        QVERIFY(flagAllowedOn(*rset, 19));
        QVERIFY(!flagAllowedOn(*rset, 20));
        QVERIFY(
            !hasKey(JvmPolicy::plan(facts(QStringLiteral("1.20.1"), 21, 8 * GiB, 100)), QStringLiteral("G1RSetUpdatingPauseTimePercent")));
    }

    void experimentalUnlockComesBeforeTheFlagsItUnlocks()
    {
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.16.5"), 8, 16 * GiB, 100, Loader::Forge));
        const QStringList args = plan.arguments();
        const qsizetype unlock = args.indexOf(QStringLiteral("-XX:+UnlockExperimentalVMOptions"));
        QVERIFY(unlock >= 0);
        QVERIFY(unlock < args.indexOf(QStringLiteral("-XX:G1NewSizePercent=30")));
        QVERIFY(unlock < args.indexOf(QStringLiteral("-XX:G1MixedGCLiveThresholdPercent=90")));
        QCOMPARE(args.count(QStringLiteral("-XX:+UnlockExperimentalVMOptions")), 1);
    }

    void unlockIsKeptEvenWhenTheUserPassedTheirOwn()
    {
        // their copy comes after ours in the launcher, and Java 8 wants the unlock in front
        JvmFacts f = facts(QStringLiteral("1.16.5"), 8, 16 * GiB, 100, Loader::Forge);
        f.userArgs = { QStringLiteral("-XX:+UnlockExperimentalVMOptions") };
        QVERIFY(has(JvmPolicy::plan(f), QStringLiteral("-XX:+UnlockExperimentalVMOptions")));
    }

    void heapFlagsComeLast()
    {
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 100));
        QVERIFY(plan.args.size() > 3);
        QCOMPARE(plan.args.at(plan.args.size() - 2).key, QStringLiteral("Xms"));
        QCOMPARE(plan.args.last().key, QStringLiteral("Xmx"));
    }

    // ---- pre touch

    void preTouchOnlyWhenTheHeapIsAtMostAQuarterOfRam()
    {
        // vanilla 1.21.1 gets 2048 MB
        const JvmPlan exactly = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 17, 8192, 0));
        QCOMPARE(exactly.heapMaxMiB, qint64(2048));
        QVERIFY(has(exactly, QStringLiteral("-XX:+AlwaysPreTouch")));
        const JvmPlan justUnder = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 17, 8191, 0));
        QCOMPARE(justUnder.heapMaxMiB, qint64(2048));
        QVERIFY(!has(justUnder, QStringLiteral("-XX:+AlwaysPreTouch")));
        // 100 mods: 5 GB of 16 GB is more than a quarter
        const JvmPlan big = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 17, 16 * GiB, 100));
        QVERIFY(!has(big, QStringLiteral("-XX:+AlwaysPreTouch")));
        // and a roomy PC gets it
        QVERIFY(has(JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 17, 32 * GiB, 100)), QStringLiteral("-XX:+AlwaysPreTouch")));
    }

    void preTouchHoldsAcrossTheWholeRange()
    {
        for (int java : { 8, 17, 21, 25 }) {
            for (qint64 ram = 4 * GiB; ram <= 64 * GiB; ram += 1000) {
                for (int mods : { 0, 30, 100, 300 }) {
                    const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), java, ram, mods));
                    QCOMPARE(hasKey(plan, QStringLiteral("AlwaysPreTouch")), plan.heapMaxMiB * 4 <= ram);
                }
            }
        }
    }

    void startAndMaxHeapMatchWhenTheyAreTouchedOrZgcManagesThem()
    {
        const JvmPlan touched = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 17, 32 * GiB, 100));
        QCOMPARE(touched.heapMinMiB, touched.heapMaxMiB);
        const JvmPlan zgc = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 100));
        QCOMPARE(zgc.heapMinMiB, zgc.heapMaxMiB);
        // a big heap on a small PC is not touched, so it may start smaller and grow
        const JvmPlan grows = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 17, 16 * GiB, 100));
        QVERIFY(grows.heapMinMiB < grows.heapMaxMiB);
        QVERIFY(grows.heapMinMiB >= 1024);
    }

    // ---- heap size

    void heapGrowsWithModsAndNeverShrinks()
    {
        qint64 previous = 0;
        for (int mods = 1; mods <= 700; ++mods) {
            const qint64 heap = JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 128 * GiB, mods));
            QVERIFY2(heap >= previous, qPrintable(QStringLiteral("mods %1").arg(mods)));
            QCOMPARE(heap % 256, qint64(0));
            previous = heap;
        }
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 128 * GiB, 5)), qint64(3072));
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 128 * GiB, 50)), qint64(4096));
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 128 * GiB, 150)), qint64(5888));
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 128 * GiB, 300)), qint64(8192));
    }

    void heapIsCapped()
    {
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 128 * GiB, 600)), qint64(10240));
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 128 * GiB, 5000)), qint64(10240));
        JvmOptions options;
        options.maxHeapCapMiB = 6144;
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 128 * GiB, 600), options), qint64(6144));
    }

    void heapAlwaysLeavesTheSystemFourGigabytesOrThirtyFivePercent()
    {
        for (qint64 ram = 8 * GiB; ram <= 128 * GiB; ram += 512) {
            for (int mods : { 0, 40, 120, 250, 600 }) {
                for (const char* mc : { "1.20.1", "26.1" }) {
                    const qint64 heap = JvmPolicy::recommendedHeapMiB(facts(QString::fromLatin1(mc), 21, ram, mods));
                    const qint64 reserve = std::max<qint64>(4 * GiB, ram * 35 / 100);
                    // Intel graphics reserve more, so the generic bound is the weakest one
                    QVERIFY2(heap + reserve <= ram, qPrintable(QStringLiteral("ram %1 mods %2 heap %3").arg(ram).arg(mods).arg(heap)));
                }
            }
        }
    }

    void smallPcsGetAHeapTheGameCanStartWith()
    {
        // 6 GB: the system keeps 4, the game gets 2
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 6 * GiB, 100)), qint64(2048));
        // 4 GB: nothing is left after the reserve, so the floor applies
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 4 * GiB, 100)), qint64(1536));
        // never more than half of a tiny PC
        QVERIFY(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 2 * GiB, 100)) <= 1024);
    }

    void vanillaDefaultsMatchMojangsLauncher()
    {
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 0)), qint64(2048));
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.16.5"), 8, 16 * GiB, 0)), qint64(2048));
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("26.1"), 25, 16 * GiB, 0)), qint64(4096));
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("26.3"), 25, 32 * GiB, 0)), qint64(4096));
    }

    void modded26NeverStartsBelowFourGigabytes()
    {
        QCOMPARE(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("26.3"), 25, 32 * GiB, 5)), qint64(4096));
        QVERIFY(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("26.3"), 25, 32 * GiB, 200)) > 4096);
    }

    void shaderPacksAskForAnotherGigabyte()
    {
        JvmFacts f = facts(QStringLiteral("1.21.1"), 21, 32 * GiB, 100);
        const qint64 plain = JvmPolicy::recommendedHeapMiB(f);
        f.shaderPacks = true;
        QCOMPARE(JvmPolicy::recommendedHeapMiB(f), plain + 1024);
    }

    void intelGraphicsShareMemoryOnSmallPcs()
    {
        JvmFacts nvidia = facts(QStringLiteral("1.21.1"), 21, 8 * GiB, 100);
        JvmFacts intel = nvidia;
        intel.gpuVendor = GpuVendor::Intel;
        QCOMPARE(JvmPolicy::recommendedHeapMiB(nvidia), qint64(4096));
        QCOMPARE(JvmPolicy::recommendedHeapMiB(intel), qint64(3072));
        // with lots of RAM the shared part does not matter
        nvidia.physicalRamMiB = intel.physicalRamMiB = 64 * GiB;
        QCOMPARE(JvmPolicy::recommendedHeapMiB(intel), JvmPolicy::recommendedHeapMiB(nvidia));
    }

    void unknownRamStaysAtMojangsSize()
    {
        QVERIFY(JvmPolicy::recommendedHeapMiB(facts(QStringLiteral("1.20.1"), 17, 0, 300)) <= 4096);
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.20.1"), 17, 0, 300));
        QVERIFY(!hasKey(plan, QStringLiteral("AlwaysPreTouch")));
    }

    // ---- other rules

    void largePagesAreNeverTurnedOnByThemselves()
    {
        for (int java : { 8, 17, 21, 25 }) {
            for (qint64 ram : { 8 * GiB, 32 * GiB, 128 * GiB }) {
                for (int mods : { 0, 100, 400 })
                    QVERIFY(!hasKey(JvmPolicy::plan(facts(QStringLiteral("1.21.1"), java, ram, mods)), QStringLiteral("UseLargePages")));
            }
        }
        JvmOptions options;
        options.largePages = true;
        QVERIFY(has(JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 32 * GiB, 100), options), QStringLiteral("-XX:+UseLargePages")));
    }

    void hybridCpusLimitCollectorThreadsToTheFastCores()
    {
        JvmFacts f = facts(QStringLiteral("1.20.1"), 17, 16 * GiB, 100);
        f.logicalCores = 20;
        f.performanceCores = 6;
        QVERIFY(JvmPolicy::hybridCpu(f));
        const JvmPlan plan = JvmPolicy::plan(f);
        QCOMPARE(valueOf(plan, QStringLiteral("ParallelGCThreads")), QStringLiteral("6"));
        QCOMPARE(valueOf(plan, QStringLiteral("ConcGCThreads")), QStringLiteral("2"));

        // many fast cores are capped at 8
        f.logicalCores = 32;
        f.performanceCores = 12;
        QCOMPARE(valueOf(JvmPolicy::plan(f), QStringLiteral("ParallelGCThreads")), QStringLiteral("8"));
    }

    void ordinaryCpusAndUnknownOnesKeepTheJvmDefaults()
    {
        JvmFacts f = facts(QStringLiteral("1.20.1"), 17, 16 * GiB, 100);
        f.logicalCores = 16;  // 8 cores with SMT is not hybrid
        f.performanceCores = 8;
        QVERIFY(!JvmPolicy::hybridCpu(f));
        QVERIFY(!hasKey(JvmPolicy::plan(f), QStringLiteral("ParallelGCThreads")));
        f.performanceCores = 0;
        QVERIFY(!JvmPolicy::hybridCpu(f));
        QVERIFY(!hasKey(JvmPolicy::plan(f), QStringLiteral("ParallelGCThreads")));
        // ZGC sizes its own threads
        f.logicalCores = 32;
        f.performanceCores = 8;
        f.javaMajor = 21;
        const JvmPlan zgc = JvmPolicy::plan(f);
        QCOMPARE(zgc.gc, GcChoice::Zgc);
        QVERIFY(!hasKey(zgc, QStringLiteral("ParallelGCThreads")));
    }

    void stringDeduplicationIsForBigPacksOnJava18Plus()
    {
        QVERIFY(has(JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 32 * GiB, 150)), QStringLiteral("-XX:+UseStringDeduplication")));
        QVERIFY(!hasKey(JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 32 * GiB, 60)), QStringLiteral("UseStringDeduplication")));
        QVERIFY(!hasKey(JvmPolicy::plan(facts(QStringLiteral("1.20.1"), 17, 32 * GiB, 300)), QStringLiteral("UseStringDeduplication")));
    }

    void warnsWhenTheJavaIsTooOldForTheGame()
    {
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("26.1"), 21, 16 * GiB, 0));
        QVERIFY(!plan.warnings.isEmpty());
        QVERIFY(plan.warnings.first().contains(QLatin1String("Java 25")));
        QVERIFY(JvmPolicy::plan(facts(QStringLiteral("26.1"), 25, 16 * GiB, 0)).warnings.isEmpty());
    }

    void oldForgeOnANewerJavaIsWarnedAbout()
    {
        const JvmPlan bad = JvmPolicy::plan(facts(QStringLiteral("1.16.5"), 17, 16 * GiB, 100, Loader::Forge));
        QVERIFY(bad.warnings.join(QLatin1Char(' ')).contains(QLatin1String("Forge for Minecraft 1.16.5 was made for Java 8")));
        QVERIFY(JvmPolicy::plan(facts(QStringLiteral("1.16.5"), 8, 16 * GiB, 100, Loader::Forge)).warnings.isEmpty());
        // newer Forge, and every other loader, are fine on a newer Java
        QVERIFY(JvmPolicy::plan(facts(QStringLiteral("1.20.1"), 17, 16 * GiB, 100, Loader::Forge)).warnings.isEmpty());
        QVERIFY(JvmPolicy::plan(facts(QStringLiteral("1.16.5"), 17, 16 * GiB, 100, Loader::Fabric))
                    .warnings.join(QLatin1Char(' '))
                    .contains(QLatin1String("Forge")) == false);
    }
    void aVersionThatIsNotAReleaseGetsCautiousDefaults()
    {
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("24w14a"), 21, 16 * GiB, 0));
        QCOMPARE(plan.heapMaxMiB, qint64(2048));
        QVERIFY(!plan.warnings.isEmpty());
    }

    void sameFactsGiveTheSamePlan()
    {
        JvmFacts f = facts(QStringLiteral("1.21.1"), 21, 24 * GiB, 137);
        f.shaderPacks = true;
        f.logicalCores = 20;
        f.performanceCores = 6;
        const JvmPlan a = JvmPolicy::plan(f);
        const JvmPlan b = JvmPolicy::plan(f);
        QCOMPARE(a.arguments(), b.arguments());
        QCOMPARE(a.decisions.size(), b.decisions.size());
        for (qsizetype i = 0; i < a.decisions.size(); ++i) {
            QCOMPARE(a.decisions.at(i).text, b.decisions.at(i).text);
            QCOMPARE(a.decisions.at(i).args, b.decisions.at(i).args);
        }
    }

    // ---- explanations

    void everyArgumentHasAnExplanation()
    {
        for (int java : { 8, 17, 21, 25 }) {
            const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), java, 32 * GiB, 150));
            for (const JvmPlan::Arg& arg : plan.args)
                QVERIFY2(!plan.reasonFor(arg.key).isEmpty(), qPrintable(arg.text));
            for (const JvmDecision& decision : plan.decisions) {
                QVERIFY(!decision.text.isEmpty());
                QVERIFY(!decision.text.contains(QChar(0x2014)));
            }
        }
    }

    void explanationsSayWhy()
    {
        const JvmPlan zgc = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 100));
        QVERIFY(zgc.reasonFor(QStringLiteral("UseZGC")).contains(QLatin1String("Generational ZGC")));
        QVERIFY(zgc.reasonFor(QStringLiteral("Xmx")).contains(QLatin1String("100 mods")));
        const JvmPlan g1 = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 8 * GiB, 100));
        QVERIFY(g1.reasonFor(QStringLiteral("UseG1GC")).contains(QLatin1String("12 GB")));
        const JvmPlan old = JvmPolicy::plan(facts(QStringLiteral("1.16.5"), 8, 16 * GiB, 100, Loader::Forge));
        QVERIFY(old.reasonFor(QStringLiteral("UseG1GC")).contains(QLatin1String("Java 8")));
        const JvmPlan j25 = JvmPolicy::plan(facts(QStringLiteral("26.1"), 25, 16 * GiB, 0));
        QVERIFY(j25.reasonFor(QStringLiteral("UseZGC")).contains(QLatin1String("Java 25 only has the generational mode")));
    }

    void userCollectorChoiceIsExplained()
    {
        JvmFacts f = facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 100);
        f.userArgs = { QStringLiteral("-XX:+UseParallelGC") };
        const JvmPlan plan = JvmPolicy::plan(f);
        bool told = false;
        for (const JvmDecision& decision : plan.decisions)
            told = told || (decision.topic == QLatin1String("gc") && decision.text.contains(QLatin1String("Your own arguments")));
        QVERIFY(told);
    }

    // ---- merging with the launcher's arguments

    void mergeReplacesTheLaunchersPresetAndHeap()
    {
        QStringList launcher = { "-Duser.language=en" };
        launcher += launcherPreset();
        launcher += { "-XX:HeapDumpPath=MojangTricksIntelDriversForPerformance_javaw.exe_minecraft.exe.heapdump", "-Xms512m", "-Xmx2048m" };

        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 100));
        QCOMPARE(plan.gc, GcChoice::Zgc);
        const QStringList merged = plan.mergeInto(launcher);

        // no G1 left next to ZGC: two collectors abort the JVM
        for (const QString& arg : merged) {
            const JvmArg parsed = parseJvmArg(arg);
            QVERIFY2(!parsed.key.startsWith(QLatin1String("G1")), qPrintable(arg));
        }
        QVERIFY(!merged.contains(QStringLiteral("-XX:+UseG1GC")));
        QVERIFY(merged.contains(QStringLiteral("-XX:+UseZGC")));
        // the launcher's own unrelated arguments stay
        QVERIFY(merged.contains(QStringLiteral("-Duser.language=en")));
        QVERIFY(
            merged.contains(QStringLiteral("-XX:HeapDumpPath=MojangTricksIntelDriversForPerformance_javaw.exe_minecraft.exe.heapdump")));
        // one heap, ours, last
        QCOMPARE(merged.count(QStringLiteral("-Xmx5120m")), 1);
        QVERIFY(!merged.contains(QStringLiteral("-Xmx2048m")));
        QVERIFY(!merged.contains(QStringLiteral("-Xms512m")));
        QCOMPARE(merged.last(), QStringLiteral("-Xmx5120m"));
        QCOMPARE(merged.at(merged.size() - 2), QStringLiteral("-Xms5120m"));
    }

    void mergeNeverTouchesTheUsersOwnArguments()
    {
        const QStringList user = { "-XX:MaxGCPauseMillis=50", "-Dsome.mod.flag=1", "-XX:+UseStringDeduplication" };
        QStringList launcher = { "-Duser.language=en" };
        launcher += launcherPreset();
        launcher += user;
        launcher += { "-Xms512m", "-Xmx2048m" };

        JvmFacts f = facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 150);
        f.userArgs = user;
        const JvmPlan plan = JvmPolicy::plan(f);
        const QStringList merged = plan.mergeInto(launcher);
        for (const QString& arg : user)
            QCOMPARE(merged.count(arg), 1);
        // the preset's own pause goal is gone with the rest of the preset, the user's stays
        QVERIFY(!merged.contains(QStringLiteral("-XX:MaxGCPauseMillis=200")));
    }

    void whenTheUserChoseTheCollectorTheLauncherPresetIsLeftAlone()
    {
        // the launcher itself skips its preset in that case; Portal must not start removing things
        const QStringList user = { "-XX:+UseParallelGC", "-XX:ParallelGCThreads=4" };
        QStringList launcher = { "-Duser.language=en" };
        launcher += user;
        launcher += { "-Xms512m", "-Xmx2048m" };
        JvmFacts f = facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 150);
        f.userArgs = user;
        const QStringList merged = JvmPolicy::plan(f).mergeInto(launcher);
        QVERIFY(merged.contains(QStringLiteral("-XX:+UseParallelGC")));
        QVERIFY(merged.contains(QStringLiteral("-XX:ParallelGCThreads=4")));
    }

    void diffListsWhatPortalChanged()
    {
        QStringList launcher = { "-Duser.language=en" };
        launcher += launcherPreset();
        launcher += { "-Xms512m", "-Xmx2048m" };
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 100));
        const QList<ArgChange> changes = plan.diffAgainst(launcher);

        auto find = [&](const QString& key) -> const ArgChange* {
            for (const ArgChange& change : changes) {
                if (change.key == key)
                    return &change;
            }
            return nullptr;
        };
        const ArgChange* xmx = find(QStringLiteral("Xmx"));
        QVERIFY(xmx);
        QCOMPARE(xmx->kind, ArgChange::Kind::Changed);
        QCOMPARE(xmx->before, QStringLiteral("-Xmx2048m"));
        QCOMPARE(xmx->after, QStringLiteral("-Xmx5120m"));
        QVERIFY(xmx->reason.contains(QLatin1String("100 mods")));

        const ArgChange* zgc = find(QStringLiteral("UseZGC"));
        QVERIFY(zgc);
        QCOMPARE(zgc->kind, ArgChange::Kind::Added);
        QVERIFY(zgc->before.isEmpty());

        const ArgChange* g1 = find(QStringLiteral("UseG1GC"));
        QVERIFY(g1);
        QCOMPARE(g1->kind, ArgChange::Kind::Removed);
        QVERIFY(g1->after.isEmpty());
        QVERIFY(g1->reason.contains(QLatin1String("Replaced")));

        // the launcher's own flags that Portal did not touch are not in the list
        QVERIFY(!find(QStringLiteral("D:user.language")));
        // PerfDisableSharedMem was in the preset and is still wanted, so it is no change at all
        QVERIFY(!find(QStringLiteral("PerfDisableSharedMem")));
    }

    void diffComparesHeapSizesNotSpellings()
    {
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 100));
        const QList<ArgChange> same = plan.diffAgainst({ "-Xms5G", "-Xmx5120m" });
        for (const ArgChange& change : same)
            QVERIFY2(change.key != QLatin1String("Xmx") && change.key != QLatin1String("Xms"), qPrintable(change.key));
    }

    void anUntouchedLauncherChangesNothingWhenPortalDoesNothing()
    {
        // OpenJ9: only a heap, and the launcher already had exactly that
        JvmFacts f = facts(QStringLiteral("1.20.1"), 17, 16 * GiB, 100);
        f.javaVendor = QStringLiteral("IBM Semeru");
        const JvmPlan plan = JvmPolicy::plan(f);
        const QStringList launcher = { "-Duser.language=en", QStringLiteral("-Xms%1m").arg(plan.heapMinMiB),
                                       QStringLiteral("-Xmx%1m").arg(plan.heapMaxMiB) };
        QVERIFY(plan.diffAgainst(launcher).isEmpty());
        QCOMPARE(plan.mergeInto(launcher).size(), launcher.size());
    }

    void mergeIsStableWhenAppliedTwice()
    {
        QStringList launcher = { "-Duser.language=en" };
        launcher += launcherPreset();
        launcher += { "-Xms512m", "-Xmx2048m" };
        const JvmPlan plan = JvmPolicy::plan(facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 100));
        const QStringList once = plan.mergeInto(launcher);
        const QStringList twice = plan.mergeInto(once);
        QCOMPARE(QSet<QString>(twice.cbegin(), twice.cend()), QSet<QString>(once.cbegin(), once.cend()));
        QCOMPARE(twice.size(), once.size());
    }

    // What a low memory warning compares with: never the launcher's setting while Portal picks the heap.
    void expectedHeapIsWhatTheLaunchPasses()
    {
        JvmFacts f = facts(QStringLiteral("1.21.1"), 21, 16 * GiB, 100);
        const JvmPlan plan = JvmPolicy::plan(f);
        QVERIFY(plan.heapMaxMiB > 0);
        QCOMPARE(JvmPolicy::expectedHeapMiB(f), plan.heapMaxMiB);
        QCOMPARE(heapLimitMiB(plan.mergeInto({ "-Xms512m", "-Xmx12288m" })), plan.heapMaxMiB);

        f.userArgs = QStringList{ "-Xms1G", "-Xmx3G" };
        QCOMPARE(JvmPolicy::expectedHeapMiB(f), qint64(3072));
    }

    void flagRenderingMatchesTheJvmSpelling()
    {
        const FlagSpec* g1 = findJvmFlag(QStringLiteral("UseG1GC"));
        const FlagSpec* pause = findJvmFlag(QStringLiteral("MaxGCPauseMillis"));
        const FlagSpec* xmx = findJvmFlag(QStringLiteral("Xmx"));
        QVERIFY(g1 && pause && xmx);
        QCOMPARE(renderBooleanFlag(*g1, true), QStringLiteral("-XX:+UseG1GC"));
        QCOMPARE(renderBooleanFlag(*g1, false), QStringLiteral("-XX:-UseG1GC"));
        QCOMPARE(renderValueFlag(*pause, QStringLiteral("200")), QStringLiteral("-XX:MaxGCPauseMillis=200"));
        QCOMPARE(renderHeapFlag(*xmx, 6144), QStringLiteral("-Xmx6144m"));
    }
};

PORTAL_TEST_MAIN(JvmPolicyTest)
#include "RuntimeJvmPolicy_test.moc"
