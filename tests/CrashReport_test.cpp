// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "crashfix/LogScrub.h"
#include "diag/CrashReport.h"

// Portal's own crash reports: read back as CrashGuard writes them, said in plain words, kept for a while
// and not forever; and the cheap pass that keeps tokens out of Portal's own log.
class CrashReportTest : public QObject {
    Q_OBJECT

    static QString windowsReport(const char* where, const char* stackTop, const char* what = "EXCEPTION_ACCESS_VIOLATION (0xc0000005)")
    {
        return QStringLiteral("Portal Launcher crash report\n"
                              "format: 1\n"
                              "when: 2026-12-19T21:04:33\n"
                              "uptime: 3720\n"
                              "what: %1\n"
                              "thread: main\n"
                              "where: %2\n"
                              "access: reading 0x10\n"
                              "version: 2.1.1\n"
                              "commit: 973fc397b0123456789\n"
                              "symbols: portallauncher.pdb 3F2A9C4E1B7D4F0A8E6C5B4A39281706B\n"
                              "platform: win-x64\n"
                              "os: Windows 11 (10.0.26300, x86_64)\n"
                              "\n"
                              "stack:\n"
                              "  %3\n"
                              "  Qt6Gui.dll+0x5000  QWindow::event+0x20\n"
                              "  portallauncher.exe+0x1200\n"
                              "\n"
                              "modules:\n"
                              "  portallauncher.exe  0x7ff600000000  1234\n"
                              "  Qt6Core.dll  0x7ff700000000  5678\n"
                              "\n"
                              "log:\n"
                              "  21:04:30.100 INFO  Loading instances...\n"
                              "  21:04:33.000 WARN  something odd\n")
            .arg(QLatin1String(what), QLatin1String(where), QLatin1String(stackTop));
    }

   private slots:
    void readsWhatCrashGuardWrites()
    {
        const CrashReport::Report report = CrashReport::parse(windowsReport("Qt6Quick.dll+0x1a2b3c  QQuickItem::update+0x12", "Qt6Quick.dll+0x1a2b3c  QQuickItem::update+0x12"));
        QCOMPARE(report.what, QStringLiteral("EXCEPTION_ACCESS_VIOLATION"));
        QCOMPARE(report.code, QStringLiteral("0xc0000005"));
        QCOMPARE(report.module, QStringLiteral("Qt6Quick.dll"));
        QCOMPARE(report.access, QStringLiteral("reading 0x10"));
        QCOMPARE(report.version, QStringLiteral("2.1.1"));
        QCOMPARE(report.symbols, QStringLiteral("portallauncher.pdb 3F2A9C4E1B7D4F0A8E6C5B4A39281706B"));
        QCOMPARE(report.uptimeSeconds, qint64(3720));
        QVERIFY(report.mainThread);
        QCOMPARE(report.when, QDateTime(QDate(2026, 12, 19), QTime(21, 4, 33)));
        QCOMPARE(report.stack.size(), 3);
        QCOMPARE(report.modules, (QStringList{ "portallauncher.exe", "Qt6Core.dll" }));
        QCOMPARE(report.log.size(), 2);
        QCOMPARE(report.kind, QStringLiteral("portal"));
    }

    void saysWhoseFaultItWas_data()
    {
        QTest::addColumn<QString>("where");
        QTest::addColumn<QString>("top");
        QTest::addColumn<QString>("what");
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("maker");

        QTest::newRow("nvidia") << QStringLiteral("nvoglv64.dll+0x9") << QStringLiteral("nvoglv64.dll+0x9") << QStringLiteral("EXCEPTION_ACCESS_VIOLATION (0xc0000005)") << QStringLiteral("driver") << QStringLiteral("NVIDIA");
        QTest::newRow("amd") << QStringLiteral("atio6axx.dll+0x9") << QStringLiteral("atio6axx.dll+0x9") << QStringLiteral("EXCEPTION_ACCESS_VIOLATION (0xc0000005)") << QStringLiteral("driver") << QStringLiteral("AMD");
        QTest::newRow("intel") << QStringLiteral("igd10iumd64.dll+0x9") << QStringLiteral("igd10iumd64.dll+0x9") << QStringLiteral("EXCEPTION_ACCESS_VIOLATION (0xc0000005)") << QStringLiteral("driver") << QStringLiteral("Intel");
        // Windows at the top, the driver right under it: the driver's.
        QTest::newRow("driver under ntdll") << QStringLiteral("ntdll.dll+0x9") << QStringLiteral("nvwgf2umx.dll+0x9") << QStringLiteral("EXCEPTION_ACCESS_VIOLATION (0xc0000005)") << QStringLiteral("driver") << QStringLiteral("NVIDIA");
        QTest::newRow("rivatuner") << QStringLiteral("RTSSHooks64.dll+0x9") << QStringLiteral("RTSSHooks64.dll+0x9") << QStringLiteral("EXCEPTION_ACCESS_VIOLATION (0xc0000005)") << QStringLiteral("overlay") << QStringLiteral("RivaTuner");
        QTest::newRow("overlay lower down") << QStringLiteral("Qt6Gui.dll+0x9") << QStringLiteral("GameOverlayRenderer64.dll+0x9") << QStringLiteral("EXCEPTION_ACCESS_VIOLATION (0xc0000005)") << QStringLiteral("overlay") << QStringLiteral("Steam");
        QTest::newRow("someone else") << QStringLiteral("sketchy.dll+0x9") << QStringLiteral("sketchy.dll+0x9") << QStringLiteral("EXCEPTION_ACCESS_VIOLATION (0xc0000005)") << QStringLiteral("outside") << QStringLiteral("sketchy.dll");
        QTest::newRow("memory") << QStringLiteral("ucrtbase.dll+0x9") << QStringLiteral("ucrtbase.dll+0x9") << QStringLiteral("STATUS_NO_MEMORY (0xc0000017)") << QStringLiteral("memory") << QStringLiteral("");
        QTest::newRow("portal") << QStringLiteral("portallauncher.exe+0x9") << QStringLiteral("portallauncher.exe+0x9") << QStringLiteral("EXCEPTION_ACCESS_VIOLATION (0xc0000005)") << QStringLiteral("portal") << QStringLiteral("");
        QTest::newRow("qt") << QStringLiteral("Qt6Qml.dll+0x9") << QStringLiteral("Qt6Qml.dll+0x9") << QStringLiteral("EXCEPTION_STACK_OVERFLOW (0xc00000fd)") << QStringLiteral("portal") << QStringLiteral("");
        QTest::newRow("windows itself") << QStringLiteral("ntdll.dll+0x9") << QStringLiteral("ntdll.dll+0x9") << QStringLiteral("STATUS_HEAP_CORRUPTION (0xc0000374)") << QStringLiteral("portal") << QStringLiteral("");
    }

    void saysWhoseFaultItWas()
    {
        QFETCH(QString, where);
        QFETCH(QString, top);
        QFETCH(QString, what);
        const QByteArray w = where.toLatin1(), t = top.toLatin1(), c = what.toLatin1();
        const CrashReport::Report report = CrashReport::parse(windowsReport(w.constData(), t.constData(), c.constData()));
        QTEST(report.kind, "kind");
        QTEST(report.maker, "maker");
        QVERIFY(!report.cause.isEmpty());
        QVERIFY(!report.advice.isEmpty());
    }

    void aFatalMessageSaysWhy()
    {
        QString text = windowsReport("Qt6Core.dll+0x9", "Qt6Core.dll+0x9", "FATAL_ERROR (0xe0000009)");
        text.replace(QStringLiteral("thread: main\n"), QStringLiteral("thread: main\nreason: Failed to read lock file\n"));
        const CrashReport::Report report = CrashReport::parse(text);
        QCOMPARE(report.kind, QStringLiteral("fatal"));
        QCOMPARE(report.reason, QStringLiteral("Failed to read lock file"));
        QVERIFY(report.cause.contains(QStringLiteral("Failed to read lock file")));
    }

    // Linux and macOS write no "where"; the first frame outside the handler and the C library is it.
    void posixFramesFindTheirModule()
    {
        const QString text = QStringLiteral(
            "Portal Launcher crash report\nformat: 1\nwhen: 2026-12-19T21:04:33\nwhat: SIGSEGV (0xe0000005)\n\nstack:\n"
            "/opt/portal/bin/portallauncher(_ZN10CrashGuard8onSignalEv+0x40) [0x55d0]\n"
            "/lib/x86_64-linux-gnu/libc.so.6(+0x42520) [0x7f00]\n"
            "/usr/lib/libnvidia-glcore.so.550.54(+0x1234) [0x7f01]\n");
        const CrashReport::Report report = CrashReport::parse(text);
        QCOMPARE(report.module, QStringLiteral("libnvidia-glcore.so.550.54"));
        QCOMPARE(report.what, QStringLiteral("SIGSEGV"));
    }

    void readsFromAFolderNewestFirstAndPrunes()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto write = [&dir](const QString& name, const QString& when) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QString text = windowsReport("portallauncher.exe+0x9", "portallauncher.exe+0x9");
            text.replace(QStringLiteral("2026-12-19T21:04:33"), when);
            file.write(text.toUtf8());
        };
        const QString today = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd"));
        for (int i = 0; i < 4; i++) {
            write(QStringLiteral("portal-%1_10-0%2-00.txt").arg(today).arg(i), QStringLiteral("%1T10:0%2:00").arg(today).arg(i));
            QFile dump(dir.filePath(QStringLiteral("portal-%1_10-0%2-00.dmp").arg(today).arg(i)));
            QVERIFY(dump.open(QIODevice::WriteOnly));
        }
        QFile unrelated(dir.filePath(QStringLiteral("unrelated.txt")));
        QVERIFY(unrelated.open(QIODevice::WriteOnly));
        unrelated.close();

        QList<CrashReport::Report> reports = CrashReport::list(dir.path());
        QCOMPARE(reports.size(), 4);
        QVERIFY(reports.first().when > reports.last().when);
        QVERIFY(!reports.first().dumpPath.isEmpty());

        CrashReport::prune(dir.path(), 3, 90, 1);
        reports = CrashReport::list(dir.path());
        QCOMPARE(reports.size(), 3);
        // Only the newest keeps its dump.
        QVERIFY(!reports[0].dumpPath.isEmpty());
        QVERIFY(reports[1].dumpPath.isEmpty());
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("unrelated.txt"))));
    }

    void collectsWhatAnEarlyCrashLeft()
    {
        QTemporaryDir early;
        QTemporaryDir data;
        QFile file(QDir(early.path()).filePath(QStringLiteral("portal-2026-12-19_10-00-00.txt")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(windowsReport("portallauncher.exe+0x9", "portallauncher.exe+0x9").toUtf8());
        file.close();
        QCOMPARE(CrashReport::collect(early.path(), data.path()), 1);
        QVERIFY(QFile::exists(QDir(data.path()).filePath(QStringLiteral("portal-2026-12-19_10-00-00.txt"))));
        QVERIFY(!QFile::exists(file.fileName()));
        QCOMPARE(CrashReport::collect(data.path(), data.path()), 0);
    }

    void aSessionLeavesItsMarkUntilItEnds()
    {
        QTemporaryDir dir;
        QVERIFY(!CrashReport::unfinished(dir.path()).has_value());
        CrashReport::begin(dir.path(), QStringLiteral("2.1.1"));
        const auto session = CrashReport::unfinished(dir.path());
        QVERIFY(session.has_value());
        QCOMPARE(session->version, QStringLiteral("2.1.1"));
        QVERIFY(session->started.isValid());
        CrashReport::end(dir.path());
        QVERIFY(!CrashReport::unfinished(dir.path()).has_value());
    }

    void theSummaryNamesNobody()
    {
        const CrashReport::Report report = CrashReport::parse(windowsReport("portallauncher.exe+0x9", "portallauncher.exe+0x9"));
        const QString summary = CrashReport::summaryText(report);
        QVERIFY(summary.contains(QStringLiteral("EXCEPTION_ACCESS_VIOLATION")));
        QVERIFY(summary.contains(QStringLiteral("2.1.1 (973fc397b012)")));
        QVERIFY(!summary.contains(QStringLiteral("C:\\Users")));
    }

    // What is shared must still name its symbols, or nobody can read the addresses in it.
    void aSharedReportKeepsItsSymbols()
    {
        const CrashReport::Report report = CrashReport::parse(windowsReport("portallauncher.exe+0x9", "portallauncher.exe+0x9"));
        LogScrub::Known known;
        known.people << QStringLiteral("Ann");
        const QString shared = LogScrub::scrub(CrashReport::summaryText(report), known);
        QVERIFY(shared.contains(QStringLiteral("Symbols:  portallauncher.pdb 3F2A9C4E1B7D4F0A8E6C5B4A39281706B")));
        QVERIFY(shared.contains(QStringLiteral("portallauncher.exe+0x1200")));
    }

    // ---- Portal's own log: tokens out at write time

    void secretsGoBeforeTheDisk_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("written");
        QTest::newRow("bearer") << QStringLiteral("Authorization: Bearer abcdefghijklmnop") << QStringLiteral("Authorization: <token>");
        QTest::newRow("jwt") << QStringLiteral("got eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0NTYifQ.abcdefgh") << QStringLiteral("got <token>");
        QTest::newRow("json") << QString(R"({"access_token":"abc123"})") << QString(R"({"access_token":"<token>"})");
        QTest::newRow("password in address") << QStringLiteral("proxy http://ann:hunter2@10.0.0.1:8080") << QStringLiteral("proxy http://ann:<token>@10.0.0.1:8080");
        QTest::newRow("plain line") << QStringLiteral("Loading instances...") << QStringLiteral("Loading instances...");
        // Names and folders stay in the log on this PC; only what leaves it loses them.
        QTest::newRow("a folder") << QString(R"(Instance path : C:\Users\Ann\AppData\Roaming\PortalLauncher\instances)")
                                  << QString(R"(Instance path : C:\Users\Ann\AppData\Roaming\PortalLauncher\instances)");
    }

    void secretsGoBeforeTheDisk()
    {
        QFETCH(QString, line);
        QTEST(LogScrub::secrets(line), "written");
    }

    // Run over every line Portal logs, so a line with nothing in it costs next to nothing.
    void secretsAreCheapOnPlainLines()
    {
        const QString line = QStringLiteral("21:04:33.481 INFO  [launcher.instance] Loading 42 instances from the library, 3 groups, sorted by name");
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 20000; i++)
            QCOMPARE(LogScrub::secrets(line), line);
        QVERIFY2(timer.elapsed() < 2000, qPrintable(QStringLiteral("%1 ms for 20000 lines").arg(timer.elapsed())));
    }
};

QTEST_GUILESS_MAIN(CrashReportTest)

#include "CrashReport_test.moc"
