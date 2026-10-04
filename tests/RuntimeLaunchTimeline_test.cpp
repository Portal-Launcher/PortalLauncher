// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include "minecraft/runtime/LaunchStore.h"
#include "minecraft/runtime/LaunchTimeline.h"

using namespace Runtime;

namespace {

LaunchTimeline fromText(const QString& text)
{
    LaunchTimelineParser parser;
    parser.addText(text);
    return parser.timeline();
}

const QString fullLaunch = QStringLiteral(
    "[12:00:00] [main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.5\n"
    "[portal] jvm-start 120\n"
    "[12:00:01] [main/INFO]: [FabricLoader/Mixin] Mixing something\n"
    "[portal] main-class 900\n"
    "[12:00:09] [main/INFO]: Loaded 112 mods\n"
    "[portal] loader-ready 9100\n"
    "[12:00:11] [Render thread/INFO]: Setting user: Player\n"
    "[portal] window-create 11200\n"
    "[portal] first-frame 12050\n"
    "[12:00:15] [Render thread/INFO]: Reloading ResourceManager\n"
    "[portal] title-screen 15800\n");

LaunchRecord record(qint64 totalMillis, bool complete = true, const QMap<QString, qint64>& phases = {})
{
    LaunchRecord r;
    r.when = QDateTime(QDate(2026, 10, 1), QTime(12, 0, 0), QTimeZone::UTC);
    r.totalMillis = totalMillis;
    r.complete = complete;
    r.phases = phases;
    return r;
}

}  // namespace

class LaunchTimelineTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- finding the markers

    void markersAreFoundInsideOrdinaryLogLines_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<int>("event");
        QTest::addColumn<qint64>("millis");
        QTest::newRow("bare") << "[portal] jvm-start 120" << int(LaunchEvent::JvmStart) << qint64(120);
        QTest::newRow("after a time stamp") << "[12:00:01] [main/INFO]: [portal] main-class 812" << int(LaunchEvent::MainClass)
                                            << qint64(812);
        QTest::newRow("after a logger name") << "[12:00:01] [Render thread/INFO] (Minecraft) [portal] window-create 4021"
                                             << int(LaunchEvent::WindowCreate) << qint64(4021);
        QTest::newRow("with a unit") << "[portal] first-frame 4100 ms" << int(LaunchEvent::FirstFrame) << qint64(4100);
        QTest::newRow("capitals") << "[portal] Title-Screen 9000" << int(LaunchEvent::TitleScreen) << qint64(9000);
        QTest::newRow("extra spaces") << "[portal]    loader-ready     777   " << int(LaunchEvent::LoaderReady) << qint64(777);
        QTest::newRow("trailing text") << "[portal] gate-waiting 5000 (held for the player)" << int(LaunchEvent::GateWaiting)
                                       << qint64(5000);
        QTest::newRow("gate released") << "[portal] gate-released 65000" << int(LaunchEvent::GateReleased) << qint64(65000);
        QTest::newRow("zero") << "[portal] jvm-start 0" << int(LaunchEvent::JvmStart) << qint64(0);
        QTest::newRow("a long run") << "[portal] title-screen 3600000" << int(LaunchEvent::TitleScreen) << qint64(3600000);
    }
    void markersAreFoundInsideOrdinaryLogLines()
    {
        QFETCH(QString, line);
        QFETCH(int, event);
        QFETCH(qint64, millis);
        const std::optional<LaunchMarker> marker = LaunchTimelineParser::parseMarker(line);
        QVERIFY(marker.has_value());
        QCOMPARE(int(marker->event), event);
        QCOMPARE(marker->millis, millis);
    }

    void otherLinesAreNotMarkers_data()
    {
        QTest::addColumn<QString>("line");
        QTest::newRow("empty") << "";
        QTest::newRow("game line") << "[12:00:01] [main/INFO]: Loading Minecraft";
        QTest::newRow("no number") << "[portal] jvm-start";
        QTest::newRow("negative number") << "[portal] jvm-start -5";
        QTest::newRow("a word for the number") << "[portal] jvm-start soon";
        QTest::newRow("unknown event") << "[portal] coffee-break 100";
        QTest::newRow("other tag") << "[portal-extra] jvm-start 100";
        QTest::newRow("no brackets") << "portal jvm-start 100";
        QTest::newRow("event only mentioned") << "the title-screen 100 was shown";
    }
    void otherLinesAreNotMarkers()
    {
        QFETCH(QString, line);
        QVERIFY(!LaunchTimelineParser::parseMarker(line).has_value());
        LaunchTimelineParser parser;
        QVERIFY(!parser.addLine(line));
    }

    void anUnknownPortalEventIsMentionedButIgnored()
    {
        LaunchTimelineParser parser;
        QVERIFY(!parser.addLine(QStringLiteral("[portal] coffee-break 100")));
        QVERIFY(parser.addLine(QStringLiteral("[portal] jvm-start 10")));
        const LaunchTimeline timeline = parser.timeline();
        QCOMPARE(timeline.markers.size(), qsizetype(1));
        QCOMPARE(timeline.warnings.size(), qsizetype(1));
        QVERIFY(timeline.warnings.first().contains(QLatin1String("coffee-break")));
    }

    void everyEventHasAnIdThatRoundTrips()
    {
        for (LaunchEvent event :
             { LaunchEvent::JvmStart, LaunchEvent::MainClass, LaunchEvent::LoaderReady, LaunchEvent::GateWaiting, LaunchEvent::GateReleased,
               LaunchEvent::WindowCreate, LaunchEvent::FirstFrame, LaunchEvent::TitleScreen }) {
            const std::optional<LaunchEvent> back = launchEventFromId(launchEventId(event));
            QVERIFY(back.has_value());
            QCOMPARE(*back, event);
        }
        QCOMPARE(launchEventId(LaunchEvent::GateReleased), QStringLiteral("gate-released"));
        QVERIFY(!launchEventFromId(QStringLiteral("nope")).has_value());
    }

    void textWithAnyLineEndingIsRead()
    {
        for (const QString& eol : { QStringLiteral("\n"), QStringLiteral("\r\n"), QStringLiteral("\r") }) {
            QString text = fullLaunch;
            text.replace(QLatin1Char('\n'), eol);
            LaunchTimelineParser parser;
            QCOMPARE(parser.addText(text), 6);
            QCOMPARE(parser.timeline().totalMillis, qint64(15680));
        }
    }

    // ---- durations

    void aFullLaunchBecomesPhases()
    {
        const LaunchTimeline timeline = fromText(fullLaunch);
        QVERIFY(timeline.complete);
        QVERIFY(timeline.warnings.isEmpty());
        QCOMPARE(timeline.markers.size(), qsizetype(6));
        QCOMPARE(timeline.phaseMillis(QStringLiteral("jvm-boot")), qint64(780));
        QCOMPARE(timeline.phaseMillis(QStringLiteral("loading")), qint64(8200));
        QCOMPARE(timeline.phaseMillis(QStringLiteral("setup")), qint64(2100));
        QCOMPARE(timeline.phaseMillis(QStringLiteral("window")), qint64(850));
        QCOMPARE(timeline.phaseMillis(QStringLiteral("title")), qint64(3750));
        QCOMPARE(timeline.totalMillis, qint64(15680));
        QCOMPARE(timeline.gateWaitMillis, qint64(0));
        QCOMPARE(*timeline.at(LaunchEvent::FirstFrame), qint64(12050));
        QVERIFY(!timeline.at(LaunchEvent::GateWaiting).has_value());
        QCOMPARE(timeline.phases.size(), qsizetype(5));
        QCOMPARE(timeline.phases.first().label, QStringLiteral("JVM startup"));
    }

    void phasesAddUpToTheTotal()
    {
        const LaunchTimeline timeline = fromText(fullLaunch);
        qint64 sum = 0;
        for (const LaunchPhase& phase : timeline.phases)
            sum += phase.millis;
        QCOMPARE(sum, timeline.totalMillis);
    }

    void theOrderInTheLogDoesNotMatter()
    {
        QStringList lines = fullLaunch.split(QLatin1Char('\n'));
        std::reverse(lines.begin(), lines.end());
        const LaunchTimeline timeline = fromText(lines.join(QLatin1Char('\n')));
        QCOMPARE(timeline.totalMillis, qint64(15680));
        QCOMPARE(timeline.markers.first().event, LaunchEvent::JvmStart);
        QCOMPARE(timeline.markers.last().event, LaunchEvent::TitleScreen);
        QVERIFY(timeline.warnings.isEmpty());
    }

    void missingEventsLeaveOnlyThePhasesThatCanBeMeasured()
    {
        const LaunchTimeline timeline = fromText(QStringLiteral(
            "[portal] jvm-start 100\n[portal] loader-ready 5000\n[portal] window-create 6000\n[portal] title-screen 9000\n"));
        QVERIFY(timeline.complete);
        QCOMPARE(timeline.phaseMillis(QStringLiteral("setup")), qint64(1000));
        QCOMPARE(timeline.phaseMillis(QStringLiteral("jvm-boot")), qint64(-1));
        QCOMPARE(timeline.phaseMillis(QStringLiteral("loading")), qint64(-1));
        QCOMPARE(timeline.phaseMillis(QStringLiteral("window")), qint64(-1));
        QCOMPARE(timeline.phaseMillis(QStringLiteral("title")), qint64(-1));
        QCOMPARE(timeline.totalMillis, qint64(8900));
    }

    void withoutAJvmStartMarkerTheClockStartsAtZero()
    {
        const LaunchTimeline timeline = fromText(QStringLiteral("[portal] main-class 700\n[portal] title-screen 12000\n"));
        QCOMPARE(timeline.totalMillis, qint64(12000));
    }

    void aLaunchThatNeverGotToTheTitleScreenIsIncomplete()
    {
        const LaunchTimeline timeline =
            fromText(QStringLiteral("[portal] jvm-start 100\n[portal] main-class 900\n[portal] loader-ready 9000\n"));
        QVERIFY(!timeline.complete);
        QCOMPARE(timeline.totalMillis, qint64(0));
        QCOMPARE(timeline.phaseMillis(QStringLiteral("loading")), qint64(8100));
    }

    void noMarkersAtAllIsAnEmptyIncompleteTimeline()
    {
        const LaunchTimeline timeline = fromText(QStringLiteral("just\nsome\nlog lines\n"));
        QVERIFY(timeline.markers.isEmpty());
        QVERIFY(timeline.phases.isEmpty());
        QVERIFY(!timeline.complete);
        QVERIFY(timeline.warnings.isEmpty());
        QCOMPARE(timeline.phaseMillis(QStringLiteral("loading")), qint64(-1));
    }

    // ---- the gate of a pre-launched game

    void timeHeldAtTheGateIsNotStartupTime()
    {
        const LaunchTimeline timeline = fromText(QStringLiteral(
            "[portal] jvm-start 100\n[portal] main-class 800\n[portal] loader-ready 8800\n[portal] gate-waiting 9000\n"
            "[portal] gate-released 69000\n[portal] window-create 69400\n[portal] first-frame 70200\n[portal] title-screen 73000\n"));
        QVERIFY(timeline.complete);
        QCOMPARE(timeline.gateWaitMillis, qint64(60000));
        // loader-ready to window-create is 60600 ms, 60000 of them at the gate
        QCOMPARE(timeline.phaseMillis(QStringLiteral("setup")), qint64(600));
        QCOMPARE(timeline.totalMillis, qint64(73000 - 100 - 60000));
        qint64 sum = 0;
        for (const LaunchPhase& phase : timeline.phases)
            sum += phase.millis;
        QCOMPARE(sum, timeline.totalMillis);
        QVERIFY(timeline.warnings.isEmpty());
    }

    void aGateThatWasNeverReleasedWarnsAndCountsNothing()
    {
        const LaunchTimeline timeline = fromText(QStringLiteral("[portal] jvm-start 100\n[portal] gate-waiting 9000\n"));
        QCOMPARE(timeline.gateWaitMillis, qint64(0));
        QVERIFY(timeline.warnings.join(QLatin1Char(' ')).contains(QLatin1String("never released")));
    }

    void gateEventsDoNotTriggerOrderWarnings()
    {
        const LaunchTimeline timeline = fromText(QStringLiteral(
            "[portal] loader-ready 8000\n[portal] gate-waiting 8100\n[portal] gate-released 9000\n[portal] window-create 9100\n"));
        QVERIFY(timeline.warnings.isEmpty());
    }

    // ---- logs that are not tidy

    void aRepeatedEventKeepsTheFirstAndWarns()
    {
        const LaunchTimeline timeline = fromText(
            QStringLiteral("[portal] jvm-start 100\n[portal] main-class 900\n[portal] main-class 5000\n[portal] title-screen 9000\n"));
        QCOMPARE(*timeline.at(LaunchEvent::MainClass), qint64(900));
        QCOMPARE(timeline.warnings.size(), qsizetype(1));
        QVERIFY(timeline.warnings.first().contains(QLatin1String("main-class")));
        QVERIFY(timeline.warnings.first().contains(QLatin1String("900")));
    }

    void eventsOutOfOrderWarnAndNeverGiveNegativeTimes()
    {
        const LaunchTimeline timeline = fromText(
            QStringLiteral("[portal] jvm-start 100\n[portal] main-class 9000\n[portal] loader-ready 4000\n[portal] title-screen 12000\n"));
        QVERIFY(!timeline.warnings.isEmpty());
        QVERIFY(timeline.warnings.join(QLatin1Char(' ')).contains(QLatin1String("loader-ready")));
        for (const LaunchPhase& phase : timeline.phases)
            QVERIFY2(phase.millis >= 0, qPrintable(phase.id));
        QCOMPARE(timeline.phaseMillis(QStringLiteral("loading")), qint64(0));
    }

    void parsingIsIncrementalLikeALiveLog()
    {
        LaunchTimelineParser parser;
        QVERIFY(!parser.timeline().complete);
        parser.addLine(QStringLiteral("[portal] jvm-start 100"));
        QVERIFY(!parser.timeline().complete);
        parser.addLine(QStringLiteral("[12:00] [main/INFO]: something"));
        parser.addLine(QStringLiteral("[portal] title-screen 4100"));
        QVERIFY(parser.timeline().complete);
        QCOMPARE(parser.timeline().totalMillis, qint64(4000));
    }

    void secondsAreWrittenWithoutALocale()
    {
        QCOMPARE(formatSeconds(18200), QStringLiteral("18.2 s"));
        QCOMPARE(formatSeconds(0), QStringLiteral("0.0 s"));
        QCOMPARE(formatSeconds(999), QStringLiteral("1.0 s"));
        QCOMPARE(formatSeconds(125900), QStringLiteral("125.9 s"));
    }

    // ---- the store of recent launches

    void recordsComeBackOldestFirstWithEverythingTheyHad()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        LaunchStore store(dir.filePath(QStringLiteral("launches")));
        const LaunchTimeline timeline = fromText(fullLaunch);
        const QDateTime when(QDate(2026, 10, 2), QTime(8, 30, 15, 125), QTimeZone::UTC);
        LaunchRecord first = LaunchRecord::fromTimeline(timeline, when, QStringLiteral("Fabric 1.21.1, 112 mods"));
        QString error;
        QVERIFY2(store.record(QStringLiteral("inst"), first, &error), qPrintable(error));
        LaunchRecord second = LaunchRecord::fromTimeline(timeline, when.addDays(1));
        second.totalMillis = 12345;
        QVERIFY(store.record(QStringLiteral("inst"), second, &error));
        const QList<LaunchRecord> records = store.recent(QStringLiteral("inst"));
        QCOMPARE(records.size(), qsizetype(2));
        QCOMPARE(records.at(0).when, when);
        QCOMPARE(records.at(0).totalMillis, qint64(15680));
        QVERIFY(records.at(0).complete);
        QCOMPARE(records.at(0).label, QStringLiteral("Fabric 1.21.1, 112 mods"));
        QCOMPARE(records.at(0).phases.value(QStringLiteral("loading")), qint64(8200));
        QCOMPARE(records.at(0).phases.size(), qsizetype(5));
        QCOMPARE(records.at(1).totalMillis, qint64(12345));
        QCOMPARE(records.at(1).when, when.addDays(1));
    }

    void onlyTheLastFewLaunchesAreKept()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        LaunchStore store(dir.filePath(QStringLiteral("launches")));
        for (int i = 1; i <= 14; ++i)
            QVERIFY(store.record(QStringLiteral("inst"), record(i * 1000)));
        const QList<LaunchRecord> records = store.recent(QStringLiteral("inst"));
        QCOMPARE(records.size(), qsizetype(LaunchStore::DefaultKeep));
        QCOMPARE(records.first().totalMillis, qint64(5000));
        QCOMPARE(records.last().totalMillis, qint64(14000));

        LaunchStore small(dir.filePath(QStringLiteral("small")), 3);
        for (int i = 1; i <= 5; ++i)
            QVERIFY(small.record(QStringLiteral("inst"), record(i * 1000)));
        QCOMPARE(small.recent(QStringLiteral("inst")).size(), qsizetype(3));
    }

    void instancesKeepSeparateHistoriesWhateverTheirNames()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        LaunchStore store(dir.filePath(QStringLiteral("launches")));
        const QStringList names = { QStringLiteral("Survival 1.21"), QStringLiteral("a/b:c*d?"), QStringLiteral("..\\..\\escape"),
                                    QStringLiteral("Straße ü 日本"), QString(300, QLatin1Char('x')) };
        for (qsizetype i = 0; i < names.size(); ++i)
            QVERIFY2(store.record(names.at(i), record(1000 * (i + 1))), qPrintable(names.at(i).left(20)));
        for (qsizetype i = 0; i < names.size(); ++i) {
            const QList<LaunchRecord> records = store.recent(names.at(i));
            QCOMPARE(records.size(), qsizetype(1));
            QCOMPARE(records.first().totalMillis, qint64(1000 * (i + 1)));
            // every history sits inside the store folder
            QVERIFY(QFileInfo(store.filePath(names.at(i)))
                        .absoluteFilePath()
                        .startsWith(QFileInfo(dir.filePath(QStringLiteral("launches"))).absoluteFilePath()));
            QVERIFY(QFileInfo(store.filePath(names.at(i))).fileName().size() < 160);
        }
        QVERIFY(store.recent(QStringLiteral("never launched")).isEmpty());
    }

    void aDamagedFileIsSetAsideAndReadsAsEmpty()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        LaunchStore store(dir.filePath(QStringLiteral("launches")));
        QVERIFY(Testing::writeFile(store.filePath(QStringLiteral("inst")), "{ not json"));
        QVERIFY(store.recent(QStringLiteral("inst")).isEmpty());
        QVERIFY(QFileInfo::exists(store.filePath(QStringLiteral("inst")) + QStringLiteral(".bad")));
        // and the next launch starts a fresh history
        QVERIFY(store.record(QStringLiteral("inst"), record(1000)));
        QCOMPARE(store.recent(QStringLiteral("inst")).size(), qsizetype(1));
    }

    void aFileFromANewerFormatIsNotMisread()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        LaunchStore store(dir.filePath(QStringLiteral("launches")));
        QVERIFY(Testing::writeFile(store.filePath(QStringLiteral("inst")), R"({"formatVersion":9,"launches":[{"totalMillis":5}]})"));
        QVERIFY(store.recent(QStringLiteral("inst")).isEmpty());
    }

    void aFolderThatCannotBeWrittenIsReported()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString blocker = dir.filePath(QStringLiteral("blocker"));
        QVERIFY(Testing::writeFile(blocker, "x"));
        LaunchStore store(blocker);
        QString error;
        QVERIFY(!store.record(QStringLiteral("inst"), record(1000), &error));
        QVERIFY(!error.isEmpty());
    }

    void removingAnInstanceForgetsItsLaunches()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        LaunchStore store(dir.filePath(QStringLiteral("launches")));
        QVERIFY(store.record(QStringLiteral("inst"), record(1000)));
        store.remove(QStringLiteral("inst"));
        QVERIFY(store.recent(QStringLiteral("inst")).isEmpty());
    }

    // ---- "this launch: 18.2 s, usually 24.6 s"

    void theSummaryReadsLikeThePromisedSentence()
    {
        const QList<LaunchRecord> history = { record(24000), record(24600), record(25200) };
        const LaunchSummary summary = LaunchStore::summarize(record(18200), history);
        QCOMPARE(summary.verdict, LaunchSummary::Verdict::Faster);
        QCOMPARE(summary.usualMillis, qint64(24600));
        QCOMPARE(summary.currentMillis, qint64(18200));
        QCOMPARE(summary.launchesCompared, 3);
        QCOMPARE(summary.text, QStringLiteral("This launch: 18.2 s, usually 24.6 s (26% faster)."));
        QVERIFY(summary.changePercent < -25.0 && summary.changePercent > -27.0);
    }

    void aSlowerLaunchSaysSlower()
    {
        const LaunchSummary summary = LaunchStore::summarize(record(36900), { record(24000), record(24600), record(25200) });
        QCOMPARE(summary.verdict, LaunchSummary::Verdict::Slower);
        QCOMPARE(summary.text, QStringLiteral("This launch: 36.9 s, usually 24.6 s (50% slower)."));
    }

    void anAboutEqualLaunchIsNotNews_data()
    {
        QTest::addColumn<qint64>("current");
        QTest::addColumn<bool>("similar");
        QTest::newRow("same") << qint64(24600) << true;
        QTest::newRow("4 percent faster") << qint64(23600) << true;
        QTest::newRow("4 percent slower") << qint64(25500) << true;
        QTest::newRow("6 percent faster") << qint64(23100) << false;
        QTest::newRow("6 percent slower") << qint64(26100) << false;
    }
    void anAboutEqualLaunchIsNotNews()
    {
        QFETCH(qint64, current);
        QFETCH(bool, similar);
        const LaunchSummary summary = LaunchStore::summarize(record(current), { record(24000), record(24600), record(25200) });
        QCOMPARE(summary.verdict == LaunchSummary::Verdict::Similar, similar);
        if (similar)
            QVERIFY(summary.text.contains(QLatin1String("about the same")));
    }

    void aTinyShiftInAFastLaunchIsNotNewsEither()
    {
        // 20 percent of 1.0 s is only 0.2 s
        const LaunchSummary summary = LaunchStore::summarize(record(800), { record(1000), record(1000), record(1000) });
        QCOMPARE(summary.verdict, LaunchSummary::Verdict::Similar);
    }

    void oneSlowOutlierDoesNotMoveWhatIsUsual()
    {
        const QList<LaunchRecord> history = { record(24000), record(24600), record(25200), record(90000), record(24800) };
        const LaunchSummary summary = LaunchStore::summarize(record(24700), history);
        QCOMPARE(summary.usualMillis, qint64(24800));
        QCOMPARE(summary.verdict, LaunchSummary::Verdict::Similar);
    }

    void anEvenNumberOfLaunchesAveragesTheMiddleTwo()
    {
        const LaunchSummary summary = LaunchStore::summarize(record(20000), { record(10000), record(20000), record(30000), record(60000) });
        QCOMPARE(summary.usualMillis, qint64(25000));
    }

    void fewerThanThreeEarlierLaunchesAreNotEnoughToCompare()
    {
        for (const QList<LaunchRecord>& history :
             { QList<LaunchRecord>{}, QList<LaunchRecord>{ record(24000) }, QList<LaunchRecord>{ record(24000), record(25000) } }) {
            const LaunchSummary summary = LaunchStore::summarize(record(18200), history);
            QCOMPARE(summary.verdict, LaunchSummary::Verdict::NoHistory);
            QCOMPARE(summary.usualMillis, qint64(0));
            QVERIFY(summary.text.startsWith(QLatin1String("This launch: 18.2 s.")));
            QVERIFY(!summary.text.contains(QLatin1String("usually")));
        }
    }

    void launchesThatNeverFinishedDoNotCountAsHistory()
    {
        const QList<LaunchRecord> history = { record(24000), record(5000, false), record(24600), record(1000, false), record(25200) };
        const LaunchSummary summary = LaunchStore::summarize(record(18200), history);
        QCOMPARE(summary.launchesCompared, 3);
        QCOMPARE(summary.usualMillis, qint64(24600));
        // and only two good ones is still too few
        const LaunchSummary few =
            LaunchStore::summarize(record(18200), { record(24000), record(5000, false), record(24600), record(1000, false) });
        QCOMPARE(few.verdict, LaunchSummary::Verdict::NoHistory);
    }

    void aLaunchThatDidNotFinishHasNothingToCompare()
    {
        const LaunchSummary summary = LaunchStore::summarize(record(0, false), { record(24000), record(24600), record(25200) });
        QCOMPARE(summary.verdict, LaunchSummary::Verdict::Incomplete);
        QVERIFY(summary.text.contains(QLatin1String("did not reach the title screen")));
    }

    void theSummaryNamesThePhaseThatMovedMost()
    {
        const QMap<QString, qint64> usual = { { QStringLiteral("loading"), 12000 },
                                              { QStringLiteral("setup"), 2000 },
                                              { QStringLiteral("title"), 3000 } };
        const QList<LaunchRecord> history = { record(17000, true, usual), record(17200, true, usual), record(16800, true, usual) };
        const QMap<QString, qint64> now = { { QStringLiteral("loading"), 6000 },
                                            { QStringLiteral("setup"), 2100 },
                                            { QStringLiteral("title"), 2900 } };
        const LaunchSummary summary = LaunchStore::summarize(record(11000, true, now), history);
        QCOMPARE(summary.verdict, LaunchSummary::Verdict::Faster);
        QCOMPARE(summary.biggestPhaseId, QStringLiteral("loading"));
        QCOMPARE(summary.biggestPhaseLabel, QStringLiteral("Loader and mods"));
        QCOMPARE(summary.biggestPhaseDeltaMillis, qint64(-6000));
        QVERIFY2(summary.text.contains(QLatin1String("Most of the difference is in \"Loader and mods\": 6.0 s faster.")),
                 qPrintable(summary.text));
    }

    void aPhaseThatMovedTheOtherWayIsNotBlamed()
    {
        const QMap<QString, qint64> usual = { { QStringLiteral("loading"), 10000 }, { QStringLiteral("setup"), 3000 } };
        const QList<LaunchRecord> history = { record(13000, true, usual), record(13000, true, usual), record(13000, true, usual) };
        // slower overall, but the only big move is a phase that got faster
        const QMap<QString, qint64> now = { { QStringLiteral("loading"), 7000 }, { QStringLiteral("setup"), 3300 } };
        const LaunchSummary summary = LaunchStore::summarize(record(20000, true, now), history);
        QCOMPARE(summary.verdict, LaunchSummary::Verdict::Slower);
        QVERIFY(summary.biggestPhaseId.isEmpty());
        QVERIFY(!summary.text.contains(QLatin1String("Most of the difference")));
    }

    void aSmallPhaseChangeIsNotWorthNaming()
    {
        const QMap<QString, qint64> usual = { { QStringLiteral("loading"), 10000 } };
        const QList<LaunchRecord> history = { record(20000, true, usual), record(20000, true, usual), record(20000, true, usual) };
        const QMap<QString, qint64> now = { { QStringLiteral("loading"), 9700 } };
        const LaunchSummary summary = LaunchStore::summarize(record(17000, true, now), history);
        QVERIFY(summary.biggestPhaseId.isEmpty());
    }

    void theLatestLaunchInTheStoreIsComparedWithTheOnesBefore()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        LaunchStore store(dir.filePath(QStringLiteral("launches")));
        QCOMPARE(store.summaryForLatest(QStringLiteral("inst")).verdict, LaunchSummary::Verdict::NoHistory);
        for (qint64 total : { 24000, 24600, 25200, 18200 })
            QVERIFY(store.record(QStringLiteral("inst"), record(total)));
        const LaunchSummary summary = store.summaryForLatest(QStringLiteral("inst"));
        QCOMPARE(summary.text, QStringLiteral("This launch: 18.2 s, usually 24.6 s (26% faster)."));
    }

    void noSummaryTextHasAnEmDash()
    {
        const QList<LaunchRecord> history = { record(24000), record(24600), record(25200) };
        for (qint64 total : { qint64(0), qint64(18200), qint64(24600), qint64(40000) }) {
            const LaunchSummary summary = LaunchStore::summarize(record(total, total != 0), history);
            QVERIFY(!summary.text.contains(QChar(0x2014)));
        }
    }
};

PORTAL_TEST_MAIN(LaunchTimelineTest)
#include "RuntimeLaunchTimeline_test.moc"
