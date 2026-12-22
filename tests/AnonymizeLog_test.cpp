// SPDX-License-Identifier: GPL-3.0-only
#include <QSignalSpy>
#include <QTest>

#include "logs/AnonymizeLog.h"
#include "logs/AnonymizeLogTask.h"

namespace {

// Made up, and put together here from pieces.
QString madeUp(const char* start, int length)
{
    return QString::fromLatin1(start) + QStringLiteral("Zq7") + QString(length, QLatin1Char('x'));
}

LogScrub::Known ann()
{
    LogScrub::Known known;
    known.names = { QStringLiteral("AnnPlays") };
    known.people = { QStringLiteral("ann") };
    known.servers = { QStringLiteral("home.example.com") };
    return known;
}

QString cleaned(QString log)
{
    anonymizeLog(log, ann());
    return log;
}

}  // namespace

class AnonymizeLogTest : public QObject {
    Q_OBJECT

   private slots:
    void nothingPrivateIsLeft_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("left");
        const auto row = [](const char* name, const QString& line, const QString& left) { QTest::newRow(name) << line << left; };
        const QString value = madeUp("", 20);
        row("windows", "at C:\\Users\\Ann Lee\\mods", "at C:\\Users\\<user>\\mods");
        row("windows, forward slashes", "at c:/Users/ann/mods", "at c:/Users/<user>/mods");
        row("a name with a mark in it", "at C:\\Users\\Ann O'Brien\\mods", "at C:\\Users\\<user>\\mods");
        row("a name of many words", "at C:\\Users\\Ann van den Berg de Vries\\mods", "at C:\\Users\\<user>\\mods");
        row("linux", "at /home/ann/mods", "at /home/<user>/mods");
        row("mac", "at /Users/ann/mods", "at /Users/<user>/mods");
        row("session", "(Session ID is " + value + ")", "(Session ID is <token>)");
        row("session as a setting", "session=" + value, "session=<token>");
        row("refresh token", "new refresh token: \"" + value + "\"", "new refresh token: \"<token>\"");
        row("sign-in code", "\"device_code\" :  \"" + value + "\"", "\"device_code\" :  \"<token>\"");
        row("a sign-in in an answer", "{\"access_token\":\"" + value + "\"}", "{\"access_token\":\"<token>\"}");
        row("private server", "Connecting to home.example.com, 25565", "Connecting to <server>, 25565");
        row("player", "Setting user: AnnPlays", "Setting user: <player>");
        row("address", "Connecting to 203.0.113.7, 25565", "Connecting to <ip>, 25565");
        row("nothing in it", "[12:00:00] [main/INFO]: Loading 42 mods", "[12:00:00] [main/INFO]: Loading 42 mods");
    }

    void nothingPrivateIsLeft()
    {
        QFETCH(QString, line);
        QFETCH(QString, left);
        QCOMPARE(cleaned(line), left);
        // A log that was copied once is cleaned again when it is uploaded.
        QCOMPARE(cleaned(left), left);
    }

    // A folder's name ends on its own line, so nothing between two paths goes missing.
    void linesStay()
    {
        const QString log = "missing: C:\\Users\\ann\nreason: none\nnext: /home/ann\nand mods/a.jar";
        const QString out = cleaned(log);
        QCOMPARE(out.count('\n'), 3);
        QVERIFY(out.contains("reason: none"));
        QVERIFY(out.contains("mods/a.jar"));
        QVERIFY(!out.contains("ann"));
    }

    void aLongLogIsDoneOnAWorker()
    {
        QString log;
        while (log.size() < AnonymizeLogTask::WorthAWorker)
            log += "Connecting to home.example.com, 25565\n";
        AnonymizeLogTask task(log, ann(), [](const QString& text) { return text.left(text.indexOf('\n')); });
        QSignalSpy done(&task, &Task::succeeded);
        task.start();
        // The window goes on at once.
        QVERIFY(task.isRunning());
        QVERIFY(done.wait(30000));
        QCOMPARE(task.result(), QString("Connecting to <server>, 25565"));
    }

    void stoppedItGivesNothing()
    {
        AnonymizeLogTask task(QString("line\n").repeated(60000), ann());
        QSignalSpy done(&task, &Task::succeeded);
        QSignalSpy stopped(&task, &Task::aborted);
        task.start();
        QVERIFY(task.abort());
        QCOMPARE(stopped.count(), 1);
        QTest::qWait(500);
        QCOMPARE(done.count(), 0);
        QVERIFY(task.result().isEmpty());
    }
};

QTEST_GUILESS_MAIN(AnonymizeLogTest)

#include "AnonymizeLog_test.moc"
