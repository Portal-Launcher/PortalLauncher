// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include <cmath>

#include "minecraft/runtime/Benchmark.h"

using namespace Runtime;

namespace {

QList<double> frames(int count, double ms)
{
    return QList<double>(count, ms);
}

/** A run with exact numbers instead of frame times, so a test can say 100 and mean 100. */
BenchmarkRun run(double averageFps, double lowFps, qint64 startupMillis = 20000, qint64 peakHeapMiB = 4000, double seconds = 60.0)
{
    BenchmarkRun r;
    r.id = QStringLiteral("run");
    r.frames.frames = static_cast<qint64>(averageFps * seconds);
    r.frames.durationSeconds = seconds;
    r.frames.averageFps = averageFps;
    r.frames.onePercentLowFps = lowFps;
    r.startupMillis = startupMillis;
    r.memory.peakHeapMiB = peakHeapMiB;
    return r;
}

}  // namespace

class BenchmarkTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- the histogram

    void theDefaultBucketsAreSortedAndHaveARoomForTheSlowest()
    {
        const FrameHistogram histogram = FrameHistogram::empty();
        QVERIFY(histogram.isValid());
        QCOMPARE(histogram.counts.size(), histogram.edgesMs.size() + 1);
        for (qsizetype i = 1; i < histogram.edgesMs.size(); ++i)
            QVERIFY(histogram.edgesMs.at(i) > histogram.edgesMs.at(i - 1));
        QCOMPARE(histogram.frames(), qint64(0));
        QVERIFY(histogram.edgesMs.contains(16.7));
        QVERIFY(histogram.edgesMs.contains(33.3));
    }

    void framesLandInTheBucketTheirTimeBelongsTo()
    {
        FrameHistogram histogram = FrameHistogram::empty();
        histogram.add(0.5);   // below the first edge
        histogram.add(2.0);   // exactly on an edge belongs to the bucket above it
        histogram.add(15.0);  // between 14 and 16.7
        histogram.add(16.7);
        histogram.add(600.0);  // slower than the last edge
        QCOMPARE(histogram.counts.at(0), qint64(1));
        QCOMPARE(histogram.counts.at(1), qint64(1));
        QCOMPARE(histogram.counts.at(7), qint64(1));
        QCOMPARE(histogram.counts.at(8), qint64(1));
        QCOMPARE(histogram.counts.last(), qint64(1));
        QCOMPARE(histogram.frames(), qint64(5));
    }

    void nonsenseFrameTimesAreIgnored()
    {
        FrameHistogram histogram = FrameHistogram::empty();
        histogram.add(0.0);
        histogram.add(-3.0);
        histogram.add(std::nan(""));
        histogram.add(std::numeric_limits<double>::infinity());
        QCOMPARE(histogram.frames(), qint64(0));
        FrameHistogram broken;
        broken.add(10.0);
        QCOMPARE(broken.frames(), qint64(0));
    }

    // ---- frame statistics

    void steadyFramesGiveTheObviousNumbers()
    {
        const FrameStats stats = computeFrameStats(frames(100, 10.0));
        QCOMPARE(stats.frames, qint64(100));
        QVERIFY(qFuzzyCompare(stats.durationSeconds, 1.0));
        QVERIFY(qFuzzyCompare(stats.averageFps, 100.0));
        QVERIFY(qFuzzyCompare(stats.onePercentLowFps, 100.0));
        QVERIFY(qFuzzyCompare(stats.p99FrameMs, 10.0));
        QVERIFY(qFuzzyCompare(stats.worstFrameMs, 10.0));
    }

    void oneBadFrameInAHundredIsTheOnePercentLow()
    {
        QList<double> times = frames(99, 10.0);
        times.append(100.0);
        const FrameStats stats = computeFrameStats(times);
        // 100 frames in 1.09 s
        QVERIFY(std::abs(stats.averageFps - 100.0 / 1.09) < 1e-9);
        // the slowest frame alone is the slowest 1 percent
        QVERIFY(qFuzzyCompare(stats.onePercentLowFps, 10.0));
        QVERIFY(qFuzzyCompare(stats.worstFrameMs, 100.0));
    }

    void theOnePercentLowAveragesTheWorstOnePercent()
    {
        // 990 frames of 8 ms and 10 frames of 50 ms
        QList<double> times = frames(990, 8.0);
        times += frames(10, 50.0);
        const FrameStats stats = computeFrameStats(times);
        QVERIFY(qFuzzyCompare(stats.onePercentLowFps, 20.0));
        QVERIFY(qFuzzyCompare(stats.p99FrameMs, 8.0));
        // 990 * 8 + 10 * 50 = 8420 ms for 1000 frames
        QVERIFY(std::abs(stats.averageFps - 1000.0 * 1000.0 / 8420.0) < 1e-9);
    }

    void aOneInTwoHundredStutterStillShowsInTheLow()
    {
        // 1% of 200 frames is 2 frames: both 80 ms, so the low is 12.5 fps
        QList<double> times = frames(198, 5.0);
        times += frames(2, 80.0);
        QVERIFY(qFuzzyCompare(computeFrameStats(times).onePercentLowFps, 12.5));
    }

    void theOrderOfTheFramesDoesNotChangeTheNumbers()
    {
        QList<double> times;
        for (int i = 0; i < 500; ++i)
            times.append(6.0 + (i * 37 % 11));
        QList<double> shuffled = times;
        std::reverse(shuffled.begin(), shuffled.end());
        const FrameStats a = computeFrameStats(times);
        const FrameStats b = computeFrameStats(shuffled);
        QCOMPARE(a.averageFps, b.averageFps);
        QCOMPARE(a.onePercentLowFps, b.onePercentLowFps);
        QCOMPARE(a.p99FrameMs, b.p99FrameMs);
    }

    void aSingleFrameIsItsOwnLow()
    {
        const FrameStats stats = computeFrameStats({ 20.0 });
        QVERIFY(qFuzzyCompare(stats.averageFps, 50.0));
        QVERIFY(qFuzzyCompare(stats.onePercentLowFps, 50.0));
    }

    void nothingMeasuredIsAllZeros()
    {
        const FrameStats stats = computeFrameStats({});
        QCOMPARE(stats.frames, qint64(0));
        QCOMPARE(stats.averageFps, 0.0);
        QCOMPARE(stats.onePercentLowFps, 0.0);
        const FrameStats junk = computeFrameStats({ 0.0, -1.0, std::nan("") });
        QCOMPARE(junk.frames, qint64(0));
    }

    void junkInsideRealFramesIsDropped()
    {
        QList<double> times = frames(100, 10.0);
        times.append({ 0.0, -5.0, std::nan("") });
        const FrameStats stats = computeFrameStats(times);
        QCOMPARE(stats.frames, qint64(100));
        QVERIFY(qFuzzyCompare(stats.averageFps, 100.0));
    }

    // ---- a stored run

    void aRunKeepsTheHistogramAndTheNumbersTogether()
    {
        BenchmarkRun r;
        QList<double> times = frames(300, 8.0);
        times += frames(30, 25.0);
        r.setFrameTimes(times);
        QCOMPARE(r.frames.frames, qint64(330));
        QCOMPARE(r.histogram.frames(), qint64(330));
        QCOMPARE(r.histogram.counts.at(4), qint64(300));  // 8 ms: from 8 up to 10
        QCOMPARE(r.histogram.counts.at(10), qint64(30));  // 25 ms: from 25 up to 33.3
    }

    void aRunSurvivesItsOwnJson()
    {
        BenchmarkRun r;
        r.id = QStringLiteral("2026-10-03-a");
        r.when = QDateTime(QDate(2026, 10, 3), QTime(9, 15, 30, 250), QTimeZone::UTC);
        r.label = QStringLiteral("With Portal's mods");
        r.startupMillis = 18234;
        r.startupPhases = { { QStringLiteral("loading"), 8000 }, { QStringLiteral("setup"), 2100 } };
        r.setFrameTimes(frames(600, 7.5));
        r.memory = { 5120, 3900, 412, 37 };
        r.settingsFingerprint = QStringLiteral("abc123");
        r.modSetHash = QStringLiteral("def456");

        const std::optional<BenchmarkRun> back = BenchmarkRun::fromJsonBytes(r.toJsonBytes());
        QVERIFY(back.has_value());
        QCOMPARE(back->id, r.id);
        QCOMPARE(back->when, r.when);
        QCOMPARE(back->label, r.label);
        QCOMPARE(back->startupMillis, r.startupMillis);
        QCOMPARE(back->startupPhases, r.startupPhases);
        QCOMPARE(back->histogram.edgesMs, r.histogram.edgesMs);
        QCOMPARE(back->histogram.counts, r.histogram.counts);
        QCOMPARE(back->frames.frames, r.frames.frames);
        QCOMPARE(back->frames.averageFps, r.frames.averageFps);
        QCOMPARE(back->frames.onePercentLowFps, r.frames.onePercentLowFps);
        QCOMPARE(back->frames.p99FrameMs, r.frames.p99FrameMs);
        QCOMPARE(back->frames.worstFrameMs, r.frames.worstFrameMs);
        QCOMPARE(back->frames.durationSeconds, r.frames.durationSeconds);
        QCOMPARE(back->memory.peakHeapMiB, qint64(5120));
        QCOMPARE(back->memory.averageHeapMiB, qint64(3900));
        QCOMPARE(back->memory.gcPauseMillis, qint64(412));
        QCOMPARE(back->memory.gcCount, 37);
        QCOMPARE(back->settingsFingerprint, r.settingsFingerprint);
        QCOMPARE(back->modSetHash, r.modSetHash);
    }

    void theJsonIsPlainAndNamedForPeople()
    {
        BenchmarkRun r;
        r.setFrameTimes(frames(10, 10.0));
        const QJsonObject json = r.toJson();
        QCOMPARE(json.value(QLatin1String("formatVersion")).toInt(), 1);
        QVERIFY(json.contains(QLatin1String("startup")));
        QVERIFY(json.value(QLatin1String("frames")).toObject().contains(QLatin1String("histogram")));
        QVERIFY(json.value(QLatin1String("frames")).toObject().contains(QLatin1String("onePercentLowFps")));
        QVERIFY(json.contains(QLatin1String("memory")));
        QVERIFY(json.contains(QLatin1String("settingsFingerprint")));
        QVERIFY(json.contains(QLatin1String("modSetHash")));
    }

    void damagedOrForeignJsonIsRefused()
    {
        QVERIFY(!BenchmarkRun::fromJsonBytes("not json").has_value());
        QVERIFY(!BenchmarkRun::fromJsonBytes("[]").has_value());
        QVERIFY(!BenchmarkRun::fromJsonBytes("{}").has_value());
        BenchmarkRun r;
        r.setFrameTimes(frames(10, 10.0));
        QJsonObject newer = r.toJson();
        newer.insert(QLatin1String("formatVersion"), 2);
        QVERIFY(!BenchmarkRun::fromJson(newer).has_value());
        // a histogram whose counts do not fit its edges
        QJsonObject frames = r.toJson().value(QLatin1String("frames")).toObject();
        QJsonObject histogram = frames.value(QLatin1String("histogram")).toObject();
        histogram.insert(QLatin1String("counts"), QJsonArray{ 1, 2, 3 });
        frames.insert(QLatin1String("histogram"), histogram);
        QJsonObject broken = r.toJson();
        broken.insert(QLatin1String("frames"), frames);
        QVERIFY(!BenchmarkRun::fromJson(broken).has_value());
    }

    // ---- hashes

    void aModSetHasOneHashWhateverTheOrder()
    {
        const QList<ModRef> a = { { QStringLiteral("sodium"), QStringLiteral("0.6.0") },
                                  { QStringLiteral("lithium"), QStringLiteral("0.15.4") },
                                  { QStringLiteral("ferritecore"), QStringLiteral("7.0.3") } };
        QList<ModRef> b = a;
        std::reverse(b.begin(), b.end());
        QCOMPARE(modSetHash(a), modSetHash(b));
        QCOMPARE(modSetHash(a).size(), qsizetype(40));
    }

    void anyChangeToTheModSetChangesTheHash()
    {
        const QList<ModRef> base = { { QStringLiteral("sodium"), QStringLiteral("0.6.0") },
                                     { QStringLiteral("lithium"), QStringLiteral("0.15.4") } };
        QList<ModRef> updated = base;
        updated[0].version = QStringLiteral("0.6.1");
        QList<ModRef> added = base;
        added.append({ QStringLiteral("krypton"), QStringLiteral("0.2.8") });
        QList<ModRef> removed = { base.first() };
        const QSet<QString> hashes = { modSetHash(base), modSetHash(updated), modSetHash(added), modSetHash(removed) };
        QCOMPARE(hashes.size(), 4);
    }

    void modIdsAreComparedWithoutCaseOrPadding()
    {
        QCOMPARE(modSetHash({ { QStringLiteral("Sodium"), QStringLiteral("0.6.0") } }),
                 modSetHash({ { QStringLiteral(" sodium "), QStringLiteral(" 0.6.0") } }));
        QVERIFY(!modSetHash({}).isEmpty());
        QCOMPARE(modSetHash({}), modSetHash({}));
    }

    void settingsFingerprintsFollowTheSettings()
    {
        const QMap<QString, QString> settings = { { QStringLiteral("renderDistance"), QStringLiteral("16") },
                                                  { QStringLiteral("graphics"), QStringLiteral("fancy") } };
        QMap<QString, QString> same = settings;
        QCOMPARE(settingsFingerprint(settings), settingsFingerprint(same));
        same[QStringLiteral("renderDistance")] = QStringLiteral("12");
        QVERIFY(settingsFingerprint(settings) != settingsFingerprint(same));
        QMap<QString, QString> more = settings;
        more.insert(QStringLiteral("fov"), QStringLiteral("70"));
        QVERIFY(settingsFingerprint(settings) != settingsFingerprint(more));
        // a value moving to another key is a different setting
        const QMap<QString, QString> swapped = { { QStringLiteral("renderDistance"), QStringLiteral("fancy") },
                                                 { QStringLiteral("graphics"), QStringLiteral("16") } };
        QVERIFY(settingsFingerprint(settings) != settingsFingerprint(swapped));
    }

    // ---- comparing two runs

    void identicalRunsAreTheSame()
    {
        const Comparison result = compareRuns(run(100, 60), run(100, 60));
        QCOMPARE(result.verdict, Comparison::Verdict::Same);
        QCOMPARE(result.changes.size(), qsizetype(4));
        for (const MetricChange& change : result.changes)
            QCOMPARE(change.direction, MetricChange::Direction::Same);
        QVERIFY(result.summary.startsWith(QLatin1String("No real difference")));
        QVERIFY(result.caveats.isEmpty());
    }

    void aClearImprovementIsSaidInPlainWords()
    {
        const Comparison result = compareRuns(run(100, 50), run(112, 59));
        QCOMPARE(result.verdict, Comparison::Verdict::Better);
        const MetricChange* average = result.find(QStringLiteral("average-fps"));
        const MetricChange* lows = result.find(QStringLiteral("one-percent-low"));
        QVERIFY(average && lows);
        QCOMPARE(average->direction, MetricChange::Direction::Better);
        QCOMPARE(lows->direction, MetricChange::Direction::Better);
        QVERIFY(std::abs(average->percent - 12.0) < 1e-9);
        QVERIFY(std::abs(lows->percent - 18.0) < 1e-9);
        QCOMPARE(average->text, QStringLiteral("Average frame rate is 12% higher (100 to 112 FPS)."));
        QCOMPARE(lows->text, QStringLiteral("The 1% lows are 18% better (50 to 59 FPS)."));
        QVERIFY(result.summary.startsWith(QLatin1String("Better overall.")));
        QVERIFY(result.summary.contains(average->text));
        QVERIFY(result.summary.contains(QLatin1String("Startup is about the same")));
    }

    void aClearLossIsSaidToo()
    {
        const Comparison result = compareRuns(run(100, 60), run(80, 40));
        QCOMPARE(result.verdict, Comparison::Verdict::Worse);
        QCOMPARE(result.find(QStringLiteral("average-fps"))->text, QStringLiteral("Average frame rate is 20% lower (100 to 80 FPS)."));
        QCOMPARE(result.find(QStringLiteral("one-percent-low"))->text, QStringLiteral("The 1% lows are 33% worse (60 to 40 FPS)."));
        QVERIFY(result.summary.startsWith(QLatin1String("Worse overall.")));
    }

    void betterFramesButSlowerStartupIsMixed()
    {
        const Comparison result = compareRuns(run(100, 60, 20000), run(130, 75, 30000));
        QCOMPARE(result.verdict, Comparison::Verdict::Mixed);
        QCOMPARE(result.find(QStringLiteral("startup"))->direction, MetricChange::Direction::Worse);
        QCOMPARE(result.find(QStringLiteral("startup"))->text, QStringLiteral("Startup is 50% slower (20.0 s to 30.0 s)."));
        QVERIFY(result.summary.startsWith(QLatin1String("Mixed result")));
    }

    void startupAndMemoryCountToo()
    {
        const Comparison faster = compareRuns(run(100, 60, 30000, 8000), run(100, 60, 21000, 5600));
        QCOMPARE(faster.verdict, Comparison::Verdict::Better);
        QCOMPARE(faster.find(QStringLiteral("average-fps"))->direction, MetricChange::Direction::Same);
        QCOMPARE(faster.find(QStringLiteral("startup"))->text, QStringLiteral("Startup is 30% faster (30.0 s to 21.0 s)."));
        QCOMPARE(faster.find(QStringLiteral("peak-heap"))->text, QStringLiteral("Peak heap use is 30% lower (7.8 GB to 5.5 GB)."));
        const Comparison hungrier = compareRuns(run(100, 60, 20000, 4000), run(100, 60, 20000, 6000));
        QCOMPARE(hungrier.verdict, Comparison::Verdict::Worse);
        QCOMPARE(hungrier.find(QStringLiteral("peak-heap"))->text, QStringLiteral("Peak heap use is 50% higher (3.9 GB to 5.9 GB)."));
    }

    void differencesInsideTheNoiseAreCalledTheSame()
    {
        const Comparison result = compareRuns(run(100, 60), run(102.9, 60 * 1.059));
        QCOMPARE(result.verdict, Comparison::Verdict::Same);
        QVERIFY(result.find(QStringLiteral("average-fps"))->text.contains(QLatin1String("within the 3% noise")));
        QVERIFY(result.find(QStringLiteral("one-percent-low"))->text.contains(QLatin1String("within the 6% noise")));
        // just past the threshold counts
        const Comparison past = compareRuns(run(100, 60), run(103.1, 60));
        QCOMPARE(past.find(QStringLiteral("average-fps"))->direction, MetricChange::Direction::Better);
        QCOMPARE(past.verdict, Comparison::Verdict::Better);
    }

    void smallChangesAreWrittenWithADecimal()
    {
        const Comparison result = compareRuns(run(100, 60), run(104.2, 60));
        QCOMPARE(result.find(QStringLiteral("average-fps"))->text, QStringLiteral("Average frame rate is 4.2% higher (100 to 104 FPS)."));
    }

    void theNoiseThresholdsAreTheCallers()
    {
        CompareOptions strict;
        strict.averageFpsNoisePercent = 0.5;
        QCOMPARE(compareRuns(run(100, 60), run(101, 60), strict).verdict, Comparison::Verdict::Better);
        CompareOptions loose;
        loose.averageFpsNoisePercent = 15.0;
        loose.lowsNoisePercent = 25.0;
        QCOMPARE(compareRuns(run(100, 60), run(112, 72), loose).verdict, Comparison::Verdict::Same);
        CompareOptions memory;
        memory.memoryNoisePercent = 50.0;
        QCOMPARE(compareRuns(run(100, 60, 20000, 4000), run(100, 60, 20000, 5000), memory).verdict, Comparison::Verdict::Same);
    }

    void aNumberOneRunDoesNotHaveIsLeftOut()
    {
        BenchmarkRun baseline = run(100, 60);
        baseline.memory.peakHeapMiB = 0;
        const Comparison result = compareRuns(baseline, run(120, 70));
        QVERIFY(result.find(QStringLiteral("peak-heap")) == nullptr);
        QVERIFY(result.find(QStringLiteral("average-fps")) != nullptr);
        QCOMPARE(result.verdict, Comparison::Verdict::Better);
    }

    void runsWithNothingInCommonCannotBeCompared()
    {
        BenchmarkRun a;
        a.startupMillis = 20000;
        BenchmarkRun b;
        b.memory.peakHeapMiB = 4000;
        const Comparison result = compareRuns(a, b);
        QCOMPARE(result.verdict, Comparison::Verdict::NotComparable);
        QVERIFY(result.changes.isEmpty());
        QVERIFY(result.summary.contains(QLatin1String("cannot be compared")));
        QCOMPARE(compareRuns(BenchmarkRun(), BenchmarkRun()).verdict, Comparison::Verdict::NotComparable);
    }

    void unfairComparisonsAreFlagged()
    {
        BenchmarkRun a = run(100, 60);
        BenchmarkRun b = run(120, 70);
        a.settingsFingerprint = QStringLiteral("one");
        b.settingsFingerprint = QStringLiteral("two");
        a.modSetHash = QStringLiteral("x");
        b.modSetHash = QStringLiteral("y");
        const Comparison result = compareRuns(a, b);
        QCOMPARE(result.caveats.size(), qsizetype(2));
        QVERIFY(result.caveats.at(0).contains(QLatin1String("different settings")));
        QVERIFY(result.caveats.at(1).contains(QLatin1String("mod sets differ")));
        // equal fingerprints say nothing, and a missing one cannot be held against anyone
        b.settingsFingerprint = a.settingsFingerprint;
        b.modSetHash = a.modSetHash;
        QVERIFY(compareRuns(a, b).caveats.isEmpty());
        b.settingsFingerprint.clear();
        QVERIFY(compareRuns(a, b).caveats.isEmpty());
    }

    void shortRunsAreFlaggedAsNoisy()
    {
        const Comparison result = compareRuns(run(100, 60, 20000, 4000, 12.0), run(120, 70, 20000, 4000, 60.0));
        QCOMPARE(result.caveats.size(), qsizetype(1));
        QVERIFY(result.caveats.first().contains(QLatin1String("shorter than 30 seconds")));
        CompareOptions options;
        options.minTrustedSeconds = 10.0;
        QVERIFY(compareRuns(run(100, 60, 20000, 4000, 12.0), run(120, 70), options).caveats.isEmpty());
    }

    void comparingRealFrameTimesEndToEnd()
    {
        BenchmarkRun slow;
        QList<double> slowTimes = frames(3000, 12.0);
        slowTimes += frames(30, 60.0);
        slow.setFrameTimes(slowTimes);
        BenchmarkRun fast;
        QList<double> fastTimes = frames(3000, 6.0);
        fastTimes += frames(30, 25.0);
        fast.setFrameTimes(fastTimes);
        const Comparison result = compareRuns(slow, fast);
        QCOMPARE(result.verdict, Comparison::Verdict::Better);
        QVERIFY(result.find(QStringLiteral("average-fps"))->percent > 80.0);
        QVERIFY(result.find(QStringLiteral("one-percent-low"))->percent > 100.0);
        // and the other way round
        QCOMPARE(compareRuns(fast, slow).verdict, Comparison::Verdict::Worse);
    }

    void noComparisonTextHasAnEmDash()
    {
        BenchmarkRun a = run(100, 60);
        BenchmarkRun b = run(130, 40, 30000, 6000, 10.0);
        a.settingsFingerprint = QStringLiteral("a");
        b.settingsFingerprint = QStringLiteral("b");
        const Comparison result = compareRuns(a, b);
        QVERIFY(!result.summary.contains(QChar(0x2014)));
        for (const QString& caveat : result.caveats)
            QVERIFY(!caveat.contains(QChar(0x2014)));
    }
};

PORTAL_TEST_MAIN(BenchmarkTest)
#include "RuntimeBenchmark_test.moc"
