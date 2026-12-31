// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include "home/HomeSessions.h"

using namespace Portal::Home;

namespace {

constexpr qint64 minuteMs = 60 * 1000;
constexpr qint64 hourMs = 3600 * 1000;
constexpr qint64 dayMs = 24 * hourMs;

qint64 at(const QTimeZone& zone, int year, int month, int day, int hour = 0, int minute = 0)
{
    return QDateTime(QDate(year, month, day), QTime(hour, minute), zone).toMSecsSinceEpoch();
}

// Both clocks at the same time, as on a PC that was never asleep.
SessionTracker::Moment both(qint64 ms)
{
    return { ms, ms };
}

void writeFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

}  // namespace

class HomeSessionsTest : public QObject {
    Q_OBJECT

   private slots:
    void rejectsImpossibleOrReplayedRecords()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sessions.json");
        writeFile(path, R"({"sessions":[
            {"id":"a","start":1700000000000,"seconds":60},
            {"id":"a","start":1700000000000,"seconds":60},
            {"id":"a","start":1700000001000,"seconds":600},
            {"id":"a","start":1700000060000,"seconds":60},
            {"id":"b","start":9999999999999,"seconds":60},
            {"id":"b","start":1700000000000,"seconds":1e30}
        ]})");
        SessionLog log(path);
        QVERIFY(log.load());
        QCOMPARE(log.sessions().size(), 2);
        QCOMPARE(log.sessions().last().start, 1700000060000LL);
    }

    void whatDoesNotCountNowStaysInTheFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sessions.json");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        // Played with the clock a day ahead, and once more after it was set right.
        const qint64 ahead = now + dayMs;
        writeFile(path, QStringLiteral(R"({"sessions":[{"id":"a","start":%1,"seconds":600},{"id":"a","start":%2,"seconds":600},{"id":"a","start":%3,"seconds":600}]})")
                            .arg(now - 3 * hourMs).arg(now - 3 * hourMs + 60000).arg(ahead).toUtf8());
        SessionLog log(path);
        QVERIFY(log.load());
        QCOMPARE(log.sessions().size(), 1);
        QVERIFY(log.contains({ "a", ahead, 600 }));
        QVERIFY(log.append({ "a", now - hourMs, 600 }, now));
        QCOMPARE(log.sessions().size(), 2);
        // Written over, it is all still there.
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray kept = file.readAll();
        file.close();
        QVERIFY(kept.contains(QByteArray::number(ahead)));
        QVERIFY(kept.contains(QByteArray::number(now - 3 * hourMs + 60000)));
        SessionLog again(path);
        QVERIFY(again.load());
        QCOMPARE(again.sessions().size(), 2);
    }

    void trackerPairsAStartWithItsEnd()
    {
        SessionTracker tracker;
        tracker.started("a", both(1000), "1.21.1", "fabric");
        QVERIFY(tracker.tracking("a"));
        const auto over = tracker.ended("a", both(61000));
        QVERIFY(over.has_value());
        QCOMPARE(over->session, (Session{ "a", 1000, 60, "", "1.21.1", "fabric" }));
        QCOMPARE(over->before, qint64(0));
        QVERIFY(!tracker.tracking("a"));
        // The end of a session that was never seen start gives nothing.
        QVERIFY(!tracker.ended("a", both(99000)).has_value());
        QVERIFY(!tracker.ended("never", both(99000)).has_value());
    }

    void trackerDropsSessionsThatMakeNoSense()
    {
        SessionTracker tracker;
        // Under a second.
        tracker.started("a", both(1000));
        QVERIFY(!tracker.ended("a", both(1400)).has_value());
        // A month and a day without a look in between is a PC that slept.
        tracker.started("a", both(1000));
        QVERIFY(!tracker.ended("a", both(31 * dayMs)).has_value());
        // Half a second rounds up to the second.
        tracker.started("a", both(1000));
        QCOMPARE(tracker.ended("a", both(1600))->session.seconds, qint64(1));
    }

    void sleepIsNotPlayed_data()
    {
        QTest::addColumn<bool>("steadySleeps");
        // The clock that only goes forward stands still while the PC sleeps on some systems, and goes on elsewhere.
        QTest::newRow("the steady clock goes on") << false;
        QTest::newRow("the steady clock stands still") << true;
    }

    void sleepIsNotPlayed()
    {
        QFETCH(bool, steadySleeps);
        SessionTracker tracker;
        SessionTracker::Moment now{ 20 * dayMs, 5000 };
        const qint64 start = now.wall;
        const auto pass = [&now](qint64 ms) {
            now.wall += ms;
            now.steady += ms;
        };
        tracker.started("a", now, "1.20.1");
        for (int i = 0; i < 30; i++) {
            pass(minuteMs);
            QVERIFY(!tracker.looked("a", now).has_value());
        }
        // The lid is closed for the night.
        now.wall += 8 * hourMs;
        now.steady += steadySleeps ? 20 : 8 * hourMs;
        const qint64 woke = now.wall;
        const auto evening = tracker.looked("a", now);
        QVERIFY(evening.has_value());
        QCOMPARE(evening->session, (Session{ "a", start, 1800, "", "1.20.1", "" }));
        // The game is still up, and goes on as a session of its own.
        pass(minuteMs);
        QVERIFY(!tracker.looked("a", now).has_value());
        pass(30 * 1000);
        const auto morning = tracker.ended("a", now);
        QVERIFY(morning.has_value());
        QCOMPARE(morning->session, (Session{ "a", woke, 90, "", "1.20.1", "" }));
        QCOMPARE(morning->before, qint64(1800));
    }

    void aGameThatIsGoneWhenThePcWakesUpEndsBeforeIt()
    {
        SessionTracker tracker;
        tracker.started("a", both(1000));
        QVERIFY(!tracker.looked("a", both(1000 + minuteMs)).has_value());
        const auto over = tracker.ended("a", both(1000 + 9 * hourMs));
        QVERIFY(over.has_value());
        QCOMPARE(over->session.start, qint64(1000));
        QCOMPARE(over->session.seconds, qint64(60));
    }

    void aClockThatIsSetTakesNoTimeAway()
    {
        SessionTracker tracker;
        tracker.started("a", { 100 * dayMs, 0 });
        QVERIFY(!tracker.looked("a", { 100 * dayMs + minuteMs, minuteMs }).has_value());
        // Set back by three days while the game is up.
        const auto before = tracker.looked("a", { 97 * dayMs, 2 * minuteMs });
        QVERIFY(before.has_value());
        QCOMPARE(before->session.seconds, qint64(60));
        const auto after = tracker.ended("a", { 97 * dayMs + minuteMs, 3 * minuteMs });
        QVERIFY(after.has_value());
        QCOMPARE(after->session.start, 97 * dayMs);
        QCOMPARE(after->session.seconds, qint64(60));
    }

    void marksRoundTrip()
    {
        const QList<Stretch> open{ { { "a", 1'700'000'000'000, 600, "", "1.21.1", "neoforge" }, 90, false },
                                   { { "b", 1'700'000'100'000, 30, "crashed", "", "" }, 0, true } };
        QCOMPARE(stretchesOf(marksOf(open)).value_or(QList<Stretch>()), open);
        QVERIFY(stretchesOf(marksOf({})).has_value());
        QVERIFY(!stretchesOf("{ half").has_value());
        QVERIFY(!stretchesOf(R"({"formatVersion": 99, "open": []})").has_value());
    }

    void trackerKeepsTheNewerStart()
    {
        SessionTracker tracker;
        tracker.started("a", both(1000));
        tracker.started("a", both(500000));
        QCOMPARE(tracker.ended("a", both(560000))->session.seconds, qint64(60));
    }

    void trackerKeepsInstancesApart()
    {
        SessionTracker tracker;
        tracker.started("a", both(1000));
        tracker.started("b", both(11000));
        QCOMPARE(tracker.running().size(), 2);
        QCOMPARE(tracker.ended("b", both(71000))->session.seconds, qint64(60));
        QCOMPARE(tracker.ended("a", both(101000))->session.seconds, qint64(100));
    }

    void logRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sub/portal-sessions.json");
        const qint64 now = at(QTimeZone::utc(), 2026, 3, 10, 12);
        {
            SessionLog log(path);
            QVERIFY(log.load());
            QVERIFY(log.sessions().isEmpty());
            QVERIFY(log.append({ "one", now - 5 * hourMs, 3600 }, now));
            QVERIFY(log.append({ "two", now - 2 * hourMs, 1800 }, now));
        }
        SessionLog again(path);
        QVERIFY(again.load());
        QCOMPARE(again.sessions().size(), 2);
        QCOMPARE(again.sessions()[0].instanceId, QString("one"));
        QCOMPARE(again.sessions()[0].start, now - 5 * hourMs);
        QCOMPARE(again.sessions()[1].seconds, qint64(1800));
    }

    void logDropsWhatIsOlderThanFourHundredDays()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-sessions.json");
        const qint64 now = at(QTimeZone::utc(), 2026, 6, 1, 12);
        SessionLog log(path);
        QVERIFY(log.load());
        // Over a year old, gone at the next write.
        QVERIFY(log.append({ "old", now - 401 * dayMs, 3600 }, now - 401 * dayMs + 2 * hourMs));
        QCOMPARE(log.sessions().size(), 1);
        // Started before the cut but still running into it: kept.
        QVERIFY(log.append({ "edge", now - 400 * dayMs + hourMs, 2 * 3600 }, now));
        for (int i = sureOfTheDate; i > 0; i--)
            QVERIFY(log.append({ "new", now - i * 60 * 1000, 60 }, now));
        QCOMPARE(log.sessions().size(), sureOfTheDate + 1);
        QCOMPARE(log.sessions()[0].instanceId, QString("edge"));
        QCOMPARE(log.sessions()[1].instanceId, QString("new"));

        // And the pruning is the same function the file goes through.
        const QList<Session> kept = SessionLog::pruned({ { "a", now - 500 * dayMs, 60 }, { "b", now - 399 * dayMs, 60 } }, now);
        QCOMPARE(kept.size(), 1);
        QCOMPARE(kept[0].instanceId, QString("b"));
    }

    void aClockYearsAheadKeepsHistoryButEarnsNoFutureTime()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-sessions.json");
        const qint64 now = at(QTimeZone::utc(), 2026, 6, 1, 12);
        SessionLog log(path);
        QVERIFY(log.load());
        for (int i = 60; i > 0; i--)
            QVERIFY(log.append({ "a", now - i * dayMs, 600 }, now));
        const qint64 wrong = QDateTime::currentMSecsSinceEpoch() + 3650 * dayMs;
        QVERIFY(log.append({ "a", wrong - hourMs, 600 }, wrong));
        QCOMPARE(log.sessions().size(), 61);
        SessionLog again(path);
        QVERIFY(again.load());
        QCOMPARE(again.sessions().size(), 60);
        QCOMPARE(again.sessions().last().start, now - dayMs);
    }

    void aSessionIsInTheFileOnce()
    {
        QTemporaryDir dir;
        SessionLog log(dir.filePath("portal-sessions.json"));
        QVERIFY(log.load());
        const Session one{ "a", 1'700'000'000'000, 60 };
        QVERIFY(log.append(one, 1'700'000'100'000));
        QVERIFY(log.append(one, 1'700'000'100'000));
        QVERIFY(log.append({ "b", one.start, 60 }, 1'700'000'100'000));
        QCOMPARE(log.sessions().size(), 2);
    }

    void aSecondDamagedFileLeavesTheFirstOneThere()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-sessions.json");
        for (const char* damage : { "{ first", "{ second" }) {
            writeFile(path, damage);
            SessionLog log(path);
            QVERIFY(!log.load());
        }
        QFile first(path + ".bad");
        QVERIFY(first.open(QIODevice::ReadOnly));
        QCOMPARE(first.readAll(), QByteArray("{ first"));
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 2);
    }

    void aHistoryThatCannotBeReadJustNowIsNotLost()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-sessions.json");
        const QByteArray before = R"({"formatVersion": 1, "sessions": [{"id": "old", "start": 1700000000000, "seconds": 60}]})";
        // A folder of that name cannot be read, whoever asks.
        QVERIFY(QDir(dir.path()).mkdir("portal-sessions.json"));
        SessionLog log(path);
        QVERIFY(!log.load());
        QVERIFY(log.blocked());
        QVERIFY(log.setAsidePath().isEmpty());
        QVERIFY(!log.append({ "new", 1'700'000'200'000, 60 }, 1'700'000'300'000));
        QVERIFY(!log.tryAgain());
        QCOMPARE(log.sessions().size(), 1);

        QVERIFY(QDir(dir.path()).rmdir("portal-sessions.json"));
        writeFile(path, before);
        QVERIFY(log.tryAgain());
        QVERIFY(!log.blocked());
        QVERIFY(log.append({ "new", 1'700'000'200'000, 60 }, 1'700'000'300'000));
        SessionLog again(path);
        QVERIFY(again.load());
        QCOMPARE(again.sessions().size(), 2);
        QCOMPARE(again.sessions()[0].instanceId, QString("old"));
        QCOMPARE(again.sessions()[1].instanceId, QString("new"));
    }

    void logSetsAsideAFileItCannotRead()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-sessions.json");
        writeFile(path, "{ this is not json");
        SessionLog log(path);
        QVERIFY(!log.load());
        QVERIFY(log.sessions().isEmpty());
        QVERIFY(QFile::exists(path + ".bad"));
        QCOMPARE(log.setAsidePath(), path + ".bad");
        QVERIFY(!QFile::exists(path));

        // Recording goes on from nothing, and the next start reads it.
        QVERIFY(log.append({ "a", 1'700'000'000'000, 60 }, 1'700'000'100'000));
        SessionLog next(path);
        QVERIFY(next.load());
        QCOMPARE(next.sessions().size(), 1);
    }

    void logLeavesAFileFromANewerLauncherAlone()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-sessions.json");
        writeFile(path, R"({"formatVersion": 99, "sessions": [{"id": "a", "start": 1700000000000, "seconds": 60}]})");
        SessionLog log(path);
        QVERIFY(!log.load());
        QVERIFY(QFile::exists(path + ".bad"));
    }

    void logSkipsEntriesThatAreDamaged()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-sessions.json");
        writeFile(path, R"({"formatVersion": 1, "sessions": [
            {"id": "ok", "start": 1700000000000, "seconds": 60},
            {"start": 1700000000000, "seconds": 60},
            {"id": "noSeconds", "start": 1700000000000},
            {"id": "text", "start": "x", "seconds": 60},
            {"id": "zero", "start": 1700000000000, "seconds": 0},
            "nonsense",
            {"id": "early", "start": 1600000000000, "seconds": 30}
        ]})");
        SessionLog log(path);
        QVERIFY(log.load());
        QCOMPARE(log.sessions().size(), 2);
        // Oldest first, whatever order the file had.
        QCOMPARE(log.sessions()[0].instanceId, QString("early"));
        QCOMPARE(log.sessions()[1].instanceId, QString("ok"));
    }

    void emptyHistoryGivesSevenQuietDays()
    {
        const QTimeZone zone = QTimeZone::fromSecondsAheadOfUtc(2 * 3600);
        const qint64 now = at(zone, 2026, 3, 10, 15);
        const Week week = summarize({}, now, zone);
        QCOMPARE(week.days.size(), 7);
        QCOMPARE(week.total, qint64(0));
        QCOMPARE(week.previous, qint64(0));
        QVERIFY(week.topId.isEmpty());
        for (const Day& day : week.days) {
            QCOMPARE(day.seconds, qint64(0));
            QVERIFY(day.top.isEmpty());
            QVERIFY(day.played.isEmpty());
        }
        // Oldest first; the last day starts at today's midnight.
        QCOMPARE(week.days.last().day, at(zone, 2026, 3, 10));
        QCOMPARE(week.days.first().day, at(zone, 2026, 3, 4));
    }

    void aSessionAcrossMidnightIsSplit()
    {
        const QTimeZone zone = QTimeZone::fromSecondsAheadOfUtc(2 * 3600);
        const qint64 now = at(zone, 2026, 3, 10, 15);
        // 23:30 to 00:30 local.
        const QList<Session> sessions{ { "a", at(zone, 2026, 3, 9, 23, 30), 3600 } };
        const Week week = summarize(sessions, now, zone);
        QCOMPARE(week.days[5].seconds, qint64(1800));
        QCOMPARE(week.days[6].seconds, qint64(1800));
        QCOMPARE(week.total, qint64(3600));
        QCOMPARE(week.days[5].top, QString("a"));
        QCOMPARE(week.days[6].played.size(), 1);
        QCOMPARE(week.days[6].played[0].seconds, qint64(1800));
    }

    void theDayFollowsTheLocalClockNotUtc()
    {
        // One instant, 23:30 UTC on the 9th. In UTC it is the 9th; at UTC+13 it is already
        // 12:30 on the 10th; at UTC-8 it is 15:30 on the 9th.
        const qint64 start = at(QTimeZone::utc(), 2026, 3, 9, 23, 30);
        const QList<Session> sessions{ { "a", start, 600 } };

        const QTimeZone east = QTimeZone::fromSecondsAheadOfUtc(13 * 3600);
        const Week inEast = summarize(sessions, at(east, 2026, 3, 10, 20), east);
        QCOMPARE(inEast.days[6].seconds, qint64(600));
        QCOMPARE(inEast.days[5].seconds, qint64(0));

        const QTimeZone west = QTimeZone::fromSecondsAheadOfUtc(-8 * 3600);
        const Week inWest = summarize(sessions, at(west, 2026, 3, 10, 9), west);
        QCOMPARE(inWest.days[5].seconds, qint64(600));
        QCOMPARE(inWest.days[6].seconds, qint64(0));
    }

    void midnightBelongsToTheNewDay()
    {
        const QTimeZone zone = QTimeZone::utc();
        const qint64 now = at(zone, 2026, 3, 10, 12);
        const qint64 midnight = at(zone, 2026, 3, 10);
        // Ends exactly at midnight: all in yesterday. Starts exactly at midnight: all in today.
        const QList<Session> sessions{ { "a", midnight - 1800 * 1000, 1800 }, { "b", midnight, 900 } };
        const Week week = summarize(sessions, now, zone);
        QCOMPARE(week.days[5].seconds, qint64(1800));
        QCOMPARE(week.days[5].top, QString("a"));
        QCOMPARE(week.days[6].seconds, qint64(900));
        QCOMPARE(week.days[6].top, QString("b"));
    }

    void thisWeekAndTheOneBefore()
    {
        const QTimeZone zone = QTimeZone::utc();
        const qint64 now = at(zone, 2026, 3, 10, 12);
        QList<Session> sessions;
        // Today and six days back count this week; seven to thirteen days back are the week before.
        sessions.append({ "a", at(zone, 2026, 3, 10, 1), 100 });
        sessions.append({ "a", at(zone, 2026, 3, 4, 1), 200 });
        sessions.append({ "a", at(zone, 2026, 3, 3, 1), 400 });
        sessions.append({ "a", at(zone, 2026, 2, 25, 1), 800 });
        // Fourteen days back is outside both.
        sessions.append({ "a", at(zone, 2026, 2, 24, 1), 1600 });
        // Tomorrow, from a clock that ran ahead: not counted.
        sessions.append({ "a", at(zone, 2026, 3, 11, 1), 3200 });
        const Week week = summarize(sessions, now, zone);
        QCOMPARE(week.total, qint64(300));
        QCOMPARE(week.previous, qint64(1200));
        QCOMPARE(week.days.first().seconds, qint64(200));
        QCOMPARE(week.days.last().seconds, qint64(100));
    }

    void theTopInstanceAndTheOrderWithinADay()
    {
        const QTimeZone zone = QTimeZone::utc();
        const qint64 now = at(zone, 2026, 3, 10, 12);
        const QList<Session> sessions{
            { "small", at(zone, 2026, 3, 10, 1), 600 },     { "big", at(zone, 2026, 3, 10, 2), 3600 },
            { "big", at(zone, 2026, 3, 9, 2), 1800 },       { "gone", at(zone, 2026, 3, 8, 2), 20000 },
            { "tie-b", at(zone, 2026, 3, 7, 2), 60 },       { "tie-a", at(zone, 2026, 3, 7, 3), 60 },
        };
        const Week week = summarize(sessions, now, zone);
        QCOMPARE(week.days[6].played.size(), 2);
        QCOMPARE(week.days[6].played[0].instanceId, QString("big"));
        QCOMPARE(week.days[6].top, QString("big"));
        QCOMPARE(week.topId, QString("gone"));
        QCOMPARE(week.topSeconds, qint64(20000));

        // An instance that was deleted cannot be the one shown, but its time still counts.
        const Week kept = summarize(sessions, now, zone, [](const QString& id) { return id != "gone"; });
        QCOMPARE(kept.topId, QString("big"));
        QCOMPARE(kept.topSeconds, qint64(5400));
        QCOMPARE(kept.total, week.total);

        // Equal times: the same answer every run.
        QCOMPARE(week.days[3].played[0].instanceId, QString("tie-a"));
    }

    void aDayThatLosesAnHourIsTwentyThreeHoursLong()
    {
        const QTimeZone zone("America/New_York");
        if (!zone.isValid())
            QSKIP("The time zone database has no America/New_York");
        // Clocks went forward at 02:00 on 8 March 2026.
        const qint64 now = at(zone, 2026, 3, 9, 12);
        const qint64 sunday = at(zone, 2026, 3, 8);
        const qint64 monday = at(zone, 2026, 3, 9);
        QCOMPARE(monday - sunday, 23 * hourMs);

        // A session that fills the whole of Sunday is 23 hours, not 24.
        const Week whole = summarize({ { "a", sunday, 23 * 3600 } }, now, zone);
        QCOMPARE(whole.days[5].day, sunday);
        QCOMPARE(whole.days[5].seconds, qint64(23 * 3600));
        QCOMPARE(whole.days[6].seconds, qint64(0));

        // Twenty-four hours from Sunday midnight spills one hour into Monday.
        const Week spill = summarize({ { "a", sunday, 24 * 3600 } }, now, zone);
        QCOMPARE(spill.days[5].seconds, qint64(23 * 3600));
        QCOMPARE(spill.days[6].seconds, qint64(3600));
        QCOMPARE(spill.total, qint64(24 * 3600));
    }

    void aDayThatGainsAnHourIsTwentyFiveHoursLong()
    {
        const QTimeZone zone("America/New_York");
        if (!zone.isValid())
            QSKIP("The time zone database has no America/New_York");
        // Clocks went back at 02:00 on 1 November 2026.
        const qint64 now = at(zone, 2026, 11, 2, 12);
        const qint64 sunday = at(zone, 2026, 11, 1);
        const qint64 monday = at(zone, 2026, 11, 2);
        QCOMPARE(monday - sunday, 25 * hourMs);

        const Week whole = summarize({ { "a", sunday, 25 * 3600 } }, now, zone);
        QCOMPARE(whole.days[5].seconds, qint64(25 * 3600));
        QCOMPARE(whole.days[6].seconds, qint64(0));
        QCOMPARE(whole.days.size(), 7);
        // Every day starts at a local midnight, so the one after the long day is a long day away.
        QCOMPARE(whole.days[6].day - whole.days[5].day, 25 * hourMs);
        QCOMPARE(whole.days[5].day - whole.days[4].day, 24 * hourMs);
    }

    void aSessionAcrossTheClockChangeKeepsItsLength()
    {
        const QTimeZone zone("America/New_York");
        if (!zone.isValid())
            QSKIP("The time zone database has no America/New_York");
        const qint64 now = at(zone, 2026, 3, 9, 12);
        // Saturday 22:00 to Sunday 05:00 on the wall clock, six real hours over the missing one.
        const qint64 start = at(zone, 2026, 3, 7, 22);
        const Week week = summarize({ { "a", start, 6 * 3600 } }, now, zone);
        QCOMPARE(week.total, qint64(6 * 3600));
        QCOMPARE(week.days[4].seconds, qint64(2 * 3600));
        QCOMPARE(week.days[5].seconds, qint64(4 * 3600));
    }

    void theLastVisitIsOneEvening()
    {
        QVERIFY(!lastVisit({}, "a").has_value());
        QVERIFY(!lastVisit({ { "b", 0, 60 } }, "a").has_value());

        const qint64 evening = 10 * dayMs;
        // An hour, ten minutes away, half an hour more. The day before and another instance do not count.
        const QList<Session> sessions{ { "a", evening + 70 * minuteMs, 1800 }, { "a", evening - dayMs, 7200 }, { "b", evening + 2 * hourMs, 600 }, { "a", evening, 3600 } };
        const auto visit = lastVisit(sessions, "a");
        QVERIFY(visit.has_value());
        QCOMPARE(*visit, (Visit{ evening, evening + 100 * minuteMs, 5400 }));

        // Longer away than that is another visit.
        const auto later = lastVisit({ { "a", evening, 3600 }, { "a", evening + hourMs + sameVisitMs + 1, 60 } }, "a");
        QCOMPARE(later->seconds, qint64(60));
        QCOMPARE(later->start, evening + hourMs + sameVisitMs + 1);
        const auto justNot = lastVisit({ { "a", evening, 3600 }, { "a", evening + hourMs + sameVisitMs, 60 } }, "a");
        QCOMPARE(justNot->seconds, qint64(3660));
    }
};

QTEST_GUILESS_MAIN(HomeSessionsTest)

#include "HomeSessions_test.moc"
