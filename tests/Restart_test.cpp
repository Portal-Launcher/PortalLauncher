// SPDX-License-Identifier: GPL-3.0-only
#include <QElapsedTimer>
#include <QProcess>
#include <QTest>

#include "Restart.h"

class RestartTest : public QObject {
    Q_OBJECT

   private slots:
    void keepsHowPortalRunsAndNotWhatItWasAskedToDo_data()
    {
        QTest::addColumn<QStringList>("given");
        QTest::addColumn<QStringList>("kept");
        QTest::newRow("nothing") << QStringList{} << QStringList{};
        QTest::newRow("its folder") << QStringList{ "-d", "." } << QStringList{ "--dir", "D:/Portal & me" };
        QTest::newRow("its folder in one word") << QStringList{ "--dir=x" } << QStringList{ "--dir", "D:/Portal & me" };
        QTest::newRow("flags") << QStringList{ "--safe-mode", "--classic" } << QStringList{ "--classic", "--safe-mode" };
        QTest::newRow("a link") << QStringList{ "portallauncher://share/x&calc" } << QStringList{};
        QTest::newRow("an import") << QStringList{ "--import", "https://example.com/a.zip", "-I", "b.zip" } << QStringList{};
        QTest::newRow("a launch") << QStringList{ "--dir", "x", "--launch", "One", "--server", "a\" & calc \"", "-a", "Me" } << QStringList{ "--dir", "D:/Portal & me" };
        QTest::newRow("a restart before") << QStringList{ "--restarted-from", "12" } << QStringList{};
    }

    void keepsHowPortalRunsAndNotWhatItWasAskedToDo()
    {
        QFETCH(QStringList, given);
        QFETCH(QStringList, kept);
        QCOMPARE(Restart::arguments(QStringList{ "portallauncher.exe" } + given, "D:/Portal & me", 4711), (kept + QStringList{ "--restarted-from", "4711" }));
    }

    void waitsForTheOneBefore()
    {
        QProcess before;
#ifdef Q_OS_WIN
        before.start("ping", { "-n", "3", "127.0.0.1" });
#else
        before.start("sleep", { "2" });
#endif
        QVERIFY(before.waitForStarted());
        const QByteArray id = QByteArray::number(before.processId());
        QByteArray name = "portallauncher", option = "--restarted-from", value = id;
        char* argv[] = { name.data(), option.data(), value.data() };
        QElapsedTimer clock;
        clock.start();
        Restart::waitForTheOneBefore(3, argv);
        QVERIFY2(clock.elapsed() > 1000, "it did not wait");
        QVERIFY2(before.waitForFinished(500), "it did not wait long enough");
        // one that is gone already, and none at all, keep nobody
        clock.restart();
        Restart::waitForTheOneBefore(1, argv);
        Restart::waitFor(0x7ffffff0, 5000);
        QVERIFY(clock.elapsed() < 1000);
    }
};

QTEST_GUILESS_MAIN(RestartTest)

#include "Restart_test.moc"
