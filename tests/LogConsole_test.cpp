// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "java/ThreadDump.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "ui/shell/InstanceLog.h"
#include "ui/shell/InstanceLogText.h"
#include "ui/shell/InstanceLogUpload.h"

using namespace Portal;

namespace {

bool put(const QString& path, const QByteArray& bytes = "x")
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

// A run of the game, as far as a link has to know it.
class BareRun : public LaunchTask {
   public:
    BareRun() : LaunchTask(nullptr) { m_logModel.reset(new LogModel()); }
};

#ifdef Q_OS_WIN
const QString kExe = QStringLiteral(".exe");
#else
const QString kExe;
#endif

}  // namespace

// The limits of the console, what it reads from disk, and asking a game for its threads.
class LogConsoleTest : public QObject {
    Q_OBJECT

    static QString line(const LogModel& model, int row) { return model.data(model.index(row), Qt::DisplayRole).toString(); }

   private slots:
    void theReasonIsOnItsLine()
    {
        const QStringList log{ QStringLiteral("[20:14:03] [main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.9"),
                               QStringLiteral("[20:14:04] [main/ERROR]: Incompatible mods found!"),
                               QStringLiteral("net.fabricmc.loader.impl.FormattedException: Some of your mods are incompatible with the game or each other!"),
                               QStringLiteral("\t - Mod 'Zoomify' (zoomify) 2.14.0+1.21.1 requires version 3.6.1 or later of mod 'YetAnotherConfigLib' (yet_another_config_lib_v3), which is missing!") };
        const auto causes = LogText::causesIn(log, {});
        QCOMPARE(causes.size(), 1);
        QVERIFY(causes.first().line >= 1 && causes.first().line <= 3);
        QVERIFY(!causes.first().title.isEmpty());
        // A game that was closed is not explained, whatever its log mentions on the way.
        QVERIFY(LogText::causesIn({ QStringLiteral("[20:14:04] [main/ERROR]: java.lang.OutOfMemoryError: Java heap space"), QStringLiteral("[20:20:00] [Render thread/INFO]: Stopping!") }, {}).isEmpty());
        QVERIFY(LogText::causesIn({}, {}).isEmpty());
    }

    void linesMakeRoom()
    {
        LogModel model;
        model.setMaxLines(10);
        for (int i = 0; i < 25; i++)
            model.append(MessageLevel::Info, QString::number(i));
        QCOMPARE(model.rowCount(), 10);
        QCOMPARE(model.droppedLines(), 15);
        QCOMPARE(line(model, 0), QStringLiteral("15"));
        QCOMPARE(line(model, 9), QStringLiteral("24"));
        model.clear();
        QCOMPARE(model.droppedLines(), 0);
    }

    void sizeIsLimitedToo()
    {
        LogModel model;
        model.setMaxLines(100000);
        model.setMaxChars(10000);
        for (int i = 0; i < 1000; i++)
            model.append(MessageLevel::Info, QString(100, QLatin1Char('a')));
        QCOMPARE(model.rowCount(), 100);
        QCOMPARE(model.droppedLines(), 900);
        // One line larger than everything still shows, and is cut itself.
        model.append(MessageLevel::Info, QString(5000000, QLatin1Char('b')));
        QCOMPARE(model.rowCount(), 1);
        QVERIFY(line(model, 0).size() < 40000);
        model.append(MessageLevel::Info, QStringLiteral("next"));
        QCOMPARE(line(model, model.rowCount() - 1), QStringLiteral("next"));
    }

    void stoppingSaysSo()
    {
        LogModel model;
        model.setMaxLines(1000);
        model.setMaxChars(1000);
        model.setStopOnOverflow(true);
        for (int i = 0; i < 50; i++)
            model.append(MessageLevel::Info, QString(100, QLatin1Char('a')));
        QCOMPARE(model.rowCount(), 11);
        QVERIFY(model.isOverFlow());
        QVERIFY(!line(model, 10).startsWith(QLatin1Char('a')));
        QCOMPARE(model.data(model.index(10), LogModel::LevelRole).toInt(), static_cast<int>(MessageLevel::Fatal));
    }

    void dropLeavesRoom()
    {
        const QStringList few(50, QStringLiteral("ab"));
        QCOMPARE(LogText::toDrop(few, 100, 50, 100), 0);
        QCOMPARE(LogText::toDrop(QStringList(51, QStringLiteral("ab")), 102, 50, 1000), 6);
        // 100 characters are too many for 60: down to 54 or less.
        QCOMPARE(LogText::toDrop(few, 100, 1000, 60), 23);
        // The newest line always stays.
        QCOMPARE(LogText::toDrop({ QString(500, QLatin1Char('x')) }, 500, 10, 100), 0);
    }

    void preparedLinesKeepTheirPlace()
    {
        const QStringList raw = { "[12:00:00] [main/INFO]: ok", "Authorization:", "next line", "two\nlines --accessToken abc",
                                  "[12:00:00] [main/ERROR]: bad C:\\Users\\ann\\x", "\tat a.b(C.java:1)", QString(10000, QLatin1Char('z')) };
        const LogText::Chunk chunk = LogText::prepare(raw, { 0, 0, 1 }, 0, {});
        QCOMPARE(chunk.text.size(), raw.size());
        QCOMPARE(chunk.text.at(2), raw.at(2));
        QCOMPARE(chunk.text.at(3), QStringLiteral("two\nlines --accessToken <token>"));
        QCOMPARE(chunk.text.at(4), QStringLiteral("[12:00:00] [main/ERROR]: bad C:\\Users\\<user>\\x"));
        QCOMPARE(chunk.levels, (QList<int>{ 0, 0, 1, 0, 2, 2, 0 }));
        QCOMPARE(chunk.heads, (QList<bool>{ false, false, true, false, true, false, false }));
        QVERIFY(chunk.text.last().size() < 4100);
    }

    // An exception and the lines that go on with it are one error, however the lines arrive.
    void anErrorIsCountedOnce()
    {
        const QStringList raw = { "[12:00:00] [main/ERROR]: Failed to load a",
                                  "java.lang.IllegalStateException: a",
                                  "\tat a.b(C.java:1)",
                                  "Caused by: java.io.IOException: b",
                                  "\t... 12 more",
                                  "[12:00:01] [main/ERROR]: Failed to load b",
                                  "\tat a.b(C.java:2)",
                                  // A second exception right under the first one's trace is a new one.
                                  "java.lang.RuntimeException: c",
                                  "\tat a.b(C.java:3)",
                                  "[12:00:02] [main/WARN]: Slow",
                                  "\tat a.b(C.java:4)",
                                  "[12:00:03] [main/INFO]: fine" };
        const QList<int> levels = { 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 0 };
        const QList<bool> heads = { true, false, false, false, false, true, false, true, false, true, false, false };

        // Read from disk, with no levels from the launcher.
        LogText::Chunk chunk = LogText::prepare(raw, {}, 0, {});
        QCOMPARE(chunk.levels, levels);
        QCOMPARE(chunk.heads, heads);

        // From a running game the launcher marks every frame as an error, also the one under the warning.
        chunk = LogText::prepare(raw, { 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 2, 0 }, 0, {});
        QCOMPARE(chunk.levels, levels);
        QCOMPARE(chunk.heads, heads);

        // In two batches, broken between a trace and the next exception.
        const LogText::Chunk first = LogText::prepare(raw.mid(0, 7), {}, 0, {});
        QVERIFY(first.lastFrame);
        const LogText::Chunk second = LogText::prepare(raw.mid(7), {}, first.last, {}, first.lastFrame);
        QCOMPARE(first.heads + second.heads, heads);
        QCOMPARE(first.levels + second.levels, levels);

        LogLines lines;
        lines.append(chunk.text, chunk.levels, chunk.heads);
        QCOMPARE(lines.heads(2), 3);
        QCOMPARE(lines.heads(1), 1);
        // The first line of an error leaves: what is left of it still counts, from its first line.
        lines.trimFront(1);
        QCOMPARE(lines.heads(2), 3);
        QVERIFY(lines.headAt(0));
        // The whole of it leaves.
        lines.trimFront(4);
        QCOMPARE(lines.heads(2), 2);
        QCOMPARE(lines.textAt(0), raw.at(5));
        lines.clear();
        QCOMPARE(lines.heads(2), 0);
        QCOMPARE(lines.heads(1), 0);
    }

    void longFilesKeepTheirNumbers()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("latest.log");
        QByteArray bytes;
        for (int i = 1; i <= 30000; i++)
            bytes += "line " + QByteArray::number(i) + "\r\n";
        QVERIFY(put(path, bytes));
        LogText::Chunk chunk = LogText::readTail(path, {});
        QCOMPARE(chunk.text.size(), LogText::kMaxLines);
        QCOMPARE(chunk.skipped, 10000);
        QCOMPARE(chunk.text.first(), QStringLiteral("line 10001"));

        // Past the window, where only the end is read.
        bytes.clear();
        for (int i = 1; i <= 100000; i++)
            bytes += "line " + QByteArray::number(i) + QByteArray(100, '-') + '\n';
        QVERIFY(put(path, bytes));
        chunk = LogText::readTail(path, {});
        QCOMPARE(chunk.skipped + chunk.text.size(), 100000);
        QVERIFY(chunk.text.first().startsWith(QStringLiteral("line %1-").arg(chunk.skipped + 1)));

        QCOMPARE(LogText::readTail(dir.filePath("missing.log"), {}).text.size(), 0);
    }

    void toolsAreFoundBestFirst()
    {
        QTemporaryDir dir;
        const QString root = QFileInfo(dir.path()).canonicalFilePath();
        const QString jre = root + "/jre17/bin/java" + kExe;
        const QString modular = root + "/jre21/bin/java" + kExe;
        const QString jdk = root + "/jdk/bin/java" + kExe;
        const QString old = root + "/jdk8/jre/bin/java" + kExe;
        QVERIFY(put(jre) && put(modular) && put(jdk) && put(old));
        QVERIFY(put(root + "/jre21/lib/modules"));
        QVERIFY(put(root + "/jdk/bin/jcmd" + kExe) && put(root + "/jdk/bin/jstack" + kExe));
        QVERIFY(put(root + "/jdk8/bin/jcmd" + kExe));

        QVERIFY(ThreadDump::ways(jre, {}).isEmpty());
        QVERIFY(ThreadDump::ways(root + "/nothing", { QString() }).isEmpty());

        auto ways = ThreadDump::ways(jre, { jdk, jdk });
        QCOMPARE(ways.size(), 2);
        QCOMPARE(ways.at(0).program, root + "/jdk/bin/jcmd" + kExe);
        QCOMPARE(ways.at(0).after, (QStringList{ "Thread.print", "-l" }));
        QCOMPARE(ways.at(1).program, root + "/jdk/bin/jstack" + kExe);

        ways = ThreadDump::ways(modular, {});
        QCOMPARE(ways.size(), 1);
        QCOMPARE(ways.at(0).before.first(), QStringLiteral("-m"));

        ways = ThreadDump::ways(old, {});
        QCOMPARE(ways.size(), 1);
        QCOMPARE(QFileInfo(ways.at(0).program).canonicalFilePath(), root + "/jdk8/bin/jcmd" + kExe);
    }

    void gamesAndDumpsAreRead()
    {
        QCOMPARE(ThreadDump::onlyGame("12 jdk.jcmd/sun.tools.jcmd.JCmd -l\n345 org.prismlauncher.EntryPoint\n"), 345);
        QCOMPARE(ThreadDump::onlyGame("1 org.prismlauncher.EntryPoint\n2 org.prismlauncher.EntryPoint\n"), -1);
        QCOMPARE(ThreadDump::onlyGame("12 something.Else\n"), -1);

        const QStringList lines = ThreadDump::linesOf("345:\r\n2026-01-01\r\nFull thread dump OpenJDK\r\n\r\n\"main\" #1\r\n\r\n");
        QCOMPARE(lines, (QStringList{ "Full thread dump OpenJDK", "", "\"main\" #1" }));
        QVERIFY(ThreadDump::linesOf("com.sun.tools.attach.AttachNotSupportedException").isEmpty());
    }

    // Lines that were held back as the start of an event are let go of together, each with the level it has itself.
    void linesLetGoOfKeepTheirLevels()
    {
        BareRun run;
        run.onLogLines({ "<log4j:Event logger=\"x\">", "[12:00:00] [main/ERROR]: bad", "[12:00:01] [main/INFO]: fine", "salt & pepper" }, MessageLevel::StdOut);
        const auto model = run.getLogModel();
        QCOMPARE(model->rowCount(), 4);
        const auto level = [&model](int row) { return model->data(model->index(row), LogModel::LevelRole).toInt(); };
        QCOMPARE(level(1), static_cast<int>(MessageLevel::Error));
        QCOMPARE(level(2), static_cast<int>(MessageLevel::Info));
        QCOMPARE(line(*model, 3), QStringLiteral("salt & pepper"));
    }

    // The link of an upload is for one log of one run: the next run, and another log, have none.
    void aLinkIsForItsOwnLog()
    {
        const QString console;
        const QString old = QStringLiteral("logs/2026-01-01-1.log.gz");
        auto run = std::make_unique<BareRun>();
        LogUpload::Link link;
        link.address = QStringLiteral("https://example.com/first");
        link.run = run.get();
        link.lines = 12;
        LogUpload::keep(QStringLiteral("pack"), console, link);
        QCOMPARE(LogUpload::linkOf(QStringLiteral("pack"), console, run.get()).address, link.address);
        QCOMPARE(LogUpload::linkOf(QStringLiteral("pack"), console, run.get()).lines, qint64(12));
        QVERIFY(LogUpload::linkOf(QStringLiteral("pack"), old, run.get()).address.isEmpty());
        QVERIFY(LogUpload::linkOf(QStringLiteral("other"), console, run.get()).address.isEmpty());

        // It was uploaded while the game ran, so a note about the crash has to do without it.
        QVERIFY(LogUpload::linkOfEnd(QStringLiteral("pack"), run.get()).isEmpty());
        link.over = true;
        LogUpload::keep(QStringLiteral("pack"), old, link);
        QVERIFY(LogUpload::linkOfEnd(QStringLiteral("pack"), run.get()).isEmpty());
        LogUpload::keep(QStringLiteral("pack"), QStringLiteral("logs/latest.log"), link);
        QCOMPARE(LogUpload::linkOfEnd(QStringLiteral("pack"), run.get()), link.address);

        // The next run takes the place of this one.
        auto next = std::make_unique<BareRun>();
        run.reset();
        QVERIFY(LogUpload::linkOf(QStringLiteral("pack"), console, next.get()).address.isEmpty());

        // A log from before the first run counts until there is one.
        link.run = nullptr;
        LogUpload::keep(QStringLiteral("pack"), console, link);
        QCOMPARE(LogUpload::linkOf(QStringLiteral("pack"), console, nullptr).address, link.address);
        QVERIFY(LogUpload::linkOf(QStringLiteral("pack"), console, next.get()).address.isEmpty());
    }

    // Against a real Java, where there is a JDK to be had.
    void aRunningProgramAnswers()
    {
        const QString home = qEnvironmentVariable("JAVA_HOME");
        const QString java = home + "/bin/java" + kExe;
        if (home.isEmpty() || ThreadDump::ways(java, {}).isEmpty())
            QSKIP("no JDK in JAVA_HOME");
        QTemporaryDir dir;
        QVERIFY(put(dir.filePath("Wait.java"),
                    "public class Wait { public static void main(String[] a) throws Exception {"
                    " Thread.currentThread().setName(\"waiting here\"); System.out.println(\"ready\"); Thread.sleep(120000); } }"));
        QProcess game;
        game.start(java, { dir.filePath("Wait.java") });
        if (!game.waitForStarted() || !game.waitForReadyRead(60000)) {
            game.kill();
            game.waitForFinished();
            QSKIP("this Java does not run a source file");
        }
        ThreadDump dump;
        QSignalSpy finished(&dump, &ThreadDump::finished);
        QSignalSpy failed(&dump, &ThreadDump::failed);
        ThreadDump::Game asked;
        asked.pid = game.processId();
        asked.java = java;
        dump.start(asked);
        QVERIFY(dump.busy());
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty() || !failed.isEmpty(), 90000);
        game.kill();
        game.waitForFinished();
        QCOMPARE(failed.size(), 0);
        const QStringList lines = finished.first().first().toStringList();
        QVERIFY(lines.first().startsWith(QLatin1String("Full thread dump")));
        QVERIFY(lines.join(QLatin1Char('\n')).contains(QLatin1String("\"waiting here\"")));
        QVERIFY(!dump.busy());
    }
};

QTEST_GUILESS_MAIN(LogConsoleTest)

#include "LogConsole_test.moc"
