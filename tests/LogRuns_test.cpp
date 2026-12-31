// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QTest>

#include "crashfix/LogRuns.h"

namespace {

double at(int year, int month, int day, int hour, int minute, int second = 0)
{
    return static_cast<double>(QDateTime(QDate(year, month, day), QTime(hour, minute, second)).toMSecsSinceEpoch());
}

const QByteArray kGood =
    "[20:14:03] [main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.9\n"
    "[20:14:31] [Render thread/WARN]: Missing sound for event: minecraft:item.goat_horn.play\n"
    "[21:54:03] [Render thread/INFO]: Stopping!\n";
const QByteArray kBad =
    "[20:14:03] [main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.9\r\n"
    "[20:26:08] [Render thread/ERROR]: Reported exception thrown!\r\n"
    "net.minecraft.class_148: Ticking entity\r\n"
    "\tat net.minecraft.class_1937.method_18472(class_1937.java:492) ~[client-intermediary.jar:?]\r\n";

LogRuns::Run run(const QByteArray& log, const QString& name, double changed, int piece = 7)
{
    LogRuns::Reader reader;
    for (qsizetype i = 0; i < log.size(); i += piece)
        reader.feed(log.mid(i, piece));
    return reader.finish(name, changed);
}

}  // namespace

// The log files as the games they are from.
class LogRunsTest : public QObject {
    Q_OBJECT

   private slots:
    void aLogSaysWhenAndHowLong()
    {
        const LogRuns::Run good = run(kGood, QStringLiteral("2026-12-18-1.log.gz"), at(2026, 12, 19, 9, 0));
        QCOMPARE(good.start, at(2026, 12, 18, 20, 14, 3));
        QCOMPARE(good.seconds, 100 * 60);
        QCOMPARE(good.end, LogRuns::End::Fine);

        // latest.log was written until its last line.
        const LogRuns::Run bad = run(kBad, QStringLiteral("latest.log"), at(2026, 12, 19, 20, 26, 9));
        QCOMPARE(bad.seconds, 12 * 60 + 5);
        QVERIFY(qAbs(bad.start - at(2026, 12, 19, 20, 14, 3)) < 2000);
        QCOMPARE(bad.end, LogRuns::End::Crashed);

        const QDateTime now(QDate(2026, 12, 19), QTime(21, 0));
        QVERIFY(LogRuns::nameOf(bad, now).startsWith(QStringLiteral("Today ")));
        QVERIFY(LogRuns::nameOf(bad, now).endsWith(QStringLiteral(", crashed after 12 min")));
        QVERIFY(LogRuns::nameOf(good, now).startsWith(QStringLiteral("Yesterday ")));
        QVERIFY(LogRuns::nameOf(good, now).endsWith(QStringLiteral(", 1 h 40 min, fine")));
    }

    void nothingIsClaimedWhenTheTimesDoNotFit()
    {
        const QDateTime now(QDate(2026, 12, 19), QTime(21, 0));
        // Copied from another PC a day later.
        QVERIFY(LogRuns::nameOf(run(kGood, QStringLiteral("latest.log"), at(2026, 12, 19, 13, 5)), now).isEmpty());
        // Past midnight: the name has one day and the game had two.
        const QByteArray late = "[23:50:00] [main/INFO]: Loading\n[00:30:00] [Render thread/INFO]: Stopping!\n";
        QVERIFY(LogRuns::nameOf(run(late, QStringLiteral("2026-12-18-3.log.gz"), 0), now).isEmpty());
        // The file's own time settles it for the last one.
        QCOMPARE(run(late, QStringLiteral("latest.log"), at(2026, 12, 19, 0, 30)).seconds, 40 * 60);
        // No times at all, and nothing at all.
        QVERIFY(LogRuns::nameOf(run("Setting user: Player\nStopping!\n", QStringLiteral("latest.log"), at(2026, 12, 19, 13, 5)), now).isEmpty());
        QVERIFY(LogRuns::nameOf(run({}, QStringLiteral("latest.log"), at(2026, 12, 19, 13, 5)), now).isEmpty());
    }

    void aReportBelongsToItsGame()
    {
        const LogRuns::Run bad = run(kBad, QStringLiteral("latest.log"), at(2026, 12, 19, 20, 26, 9));
        QVERIFY(LogRuns::within(bad, LogRuns::timeOfReport(QStringLiteral("crash-2026-12-19_20.26.11-client.txt"), 0)));
        QVERIFY(!LogRuns::within(bad, LogRuns::timeOfReport(QStringLiteral("crash-2026-12-18_20.26.11-client.txt"), 0)));
        QCOMPARE(LogRuns::timeOfReport(QStringLiteral("notes.txt"), 42), 42.0);
        QVERIFY(LogRuns::isGameLog(QStringLiteral("2026-12-18-1.log.gz")));
        QVERIFY(!LogRuns::isGameLog(QStringLiteral("debug.log")));
    }

    void onlyWhatIsNewIsShown()
    {
        const QStringList lines{ QStringLiteral("[20:14:31] [Render thread/WARN]: Missing sound for event: minecraft:item.goat_horn.play"),
                                 QStringLiteral("[20:14:33] [Worker-Main-4/WARN]: Took 312 ms to load chunk 12, -4"), QStringLiteral("[20:15:02] [Worker-Main-9/WARN]: Took 90 ms to load chunk 3, 8"),
                                 QStringLiteral("[20:26:08] [Render thread/ERROR] [FML/]: Reported exception thrown!") };
        const QSet<QString> before{ LogRuns::kindOf(QStringLiteral("[18:01:00] [Render thread/WARN]: Missing sound for event: minecraft:item.goat_horn.play")) };
        QCOMPARE(LogRuns::newKinds(lines, { 0, 1, 2, 3 }, before), QList<int>({ 1, 3 }));
        QVERIFY(LogRuns::newKinds(lines, {}, before).isEmpty());
        QVERIFY(LogRuns::newKinds(lines, { 9, -1 }, before).isEmpty());
    }
};

QTEST_GUILESS_MAIN(LogRunsTest)

#include "LogRuns_test.moc"
