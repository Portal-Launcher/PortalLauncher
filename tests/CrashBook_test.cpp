// SPDX-License-Identifier: GPL-3.0-only
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QTemporaryDir>
#include <QTest>

#include "crashfix/CrashBook.h"
#include "crashfix/CrashCase.h"
#include "crashfix/CrashLadder.h"
#include "crashfix/RunStage.h"

using namespace CrashBook;

namespace {

// Friday, 18 December 2026, eight in the evening here.
const double kFriday = static_cast<double>(QDateTime(QDate(2026, 12, 18), QTime(20, 0)).toMSecsSinceEpoch());
constexpr double kDay = 24 * 3600 * 1000.0;

Entry crash(const QString& signature, double when, int stage = RunStage::Frame)
{
    Entry out;
    out.when = when;
    out.identity = QStringLiteral("crash-%1").arg(static_cast<qint64>(when));
    out.signature = signature;
    out.kind = QStringLiteral("mixin");
    out.title = QStringLiteral("Create could not change the game.");
    out.stage = stage;
    out.modId = QStringLiteral("create");
    out.modFile = QStringLiteral("create-6.2.jar");
    out.mod = QStringLiteral("Create");
    out.modVersion = QStringLiteral("6.2");
    out.sure = true;
    return out;
}

Way way(const QString& key, const QString& what, double when)
{
    return { key, key + QLatin1Char(':') + what, what, when };
}

RunStage::Facts factsOf(QByteArray log)
{
    QBuffer buffer(&log);
    buffer.open(QIODevice::ReadOnly);
    return RunStage::read(buffer);
}

void write(const QString& path, const QByteArray& text, double when)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(text);
    file.close();
    QVERIFY(file.open(QIODevice::ReadWrite));
    QVERIFY(file.setFileTime(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(when)), QFileDevice::FileModificationTime));
}

}  // namespace

class CrashBookTest : public QObject {
    Q_OBJECT

   private slots:
    void theSameCrashSaysWhatDidNotHelp()
    {
        Book book;
        crashed(book, crash(QStringLiteral("a"), kFriday));
        tried(book, way(QStringLiteral("memory"), QStringLiteral("More memory"), kFriday + 1000));
        crashed(book, crash(QStringLiteral("a"), kFriday + kDay));
        QCOMPARE(book.entries.size(), 2);
        QCOMPARE(book.entries.at(1).ways.first().answer, Answer::No);
        const Entry& now = *newest(book);
        QVERIFY(inVain(book, now, QStringLiteral("memory"), QStringLiteral("memory:8192")));
        QVERIFY(!inVain(book, now, QStringLiteral("update"), QStringLiteral("update:create:6.3")));
        const QString story = storyOf(book, now, kFriday + kDay);
        QVERIFY2(story.contains(QStringLiteral("The same crash as yesterday")), qPrintable(story));
        QVERIFY2(story.contains(QStringLiteral("More memory did not help")), qPrintable(story));
    }

    void readTwiceIsOneCrash()
    {
        Book book;
        crashed(book, crash(QStringLiteral("a"), kFriday));
        tried(book, way(QStringLiteral("update"), QStringLiteral("Create 6.3"), kFriday + 1000));
        crashed(book, crash(QStringLiteral("a"), kFriday));
        QCOMPARE(book.entries.size(), 1);
        QCOMPARE(book.entries.first().ways.first().answer, Answer::Waiting);
    }

    void aGoodGameSolvesIt()
    {
        Book book;
        crashed(book, crash(QStringLiteral("a"), kFriday));
        tried(book, way(QStringLiteral("update"), QStringLiteral("Flywheel 1.0.2"), kFriday + 1000));
        // Closed on the loading screen, which is where it crashed: that says nothing yet.
        QVERIFY(!wentWell(book, { kFriday + 2000, RunStage::Started, 0 }));
        QVERIFY(wentWell(book, { kFriday + 3000, RunStage::Title, 0 }));
        QVERIFY(newest(book)->solved);
        QCOMPARE(newest(book)->solvedBy, QStringLiteral("update"));
        QVERIFY(storyOf(book, *newest(book), kFriday + kDay).startsWith(QStringLiteral("Flywheel 1.0.2 solved it")));
        // And in another instance with the same crash it is the first thing to try.
        const auto known = cure({ Book(), book }, QStringLiteral("a"));
        QVERIFY(known.has_value());
        QCOMPARE(known->key, QStringLiteral("update"));
        QVERIFY(!cure({ book }, QStringLiteral("b")).has_value());
        QVERIFY(!cure({ book }, QString()).has_value());
    }

    void aCrashInAWorldNeedsTimeInAWorld()
    {
        Book book;
        Entry late = crash(QStringLiteral("a"), kFriday, RunStage::World);
        late.worldSeconds = 15 * 60;
        crashed(book, late);
        QVERIFY(!wentWell(book, { kFriday + 1000, RunStage::Title, 0 }));
        QVERIFY(!wentWell(book, { kFriday + 2000, RunStage::World, 6 * 60 }));
        QVERIFY(wentWell(book, { kFriday + 3000, RunStage::World, 31 * 60 }));
    }

    void whatComesBackWasNotSolved()
    {
        Book book;
        crashed(book, crash(QStringLiteral("a"), kFriday));
        tried(book, way(QStringLiteral("update"), QStringLiteral("Create 6.3"), kFriday + 1000));
        QVERIFY(wentWell(book, { kFriday + 3000, RunStage::World, 600 }));
        crashed(book, crash(QStringLiteral("a"), kFriday + 3 * kDay));
        QVERIFY(newest(book)->back);
        QCOMPARE(book.entries.at(1).ways.first().answer, Answer::No);
        QVERIFY(!cure({ book }, QStringLiteral("a")).has_value());
        QVERIFY(storyOf(book, *newest(book), kFriday + 3 * kDay).contains(QStringLiteral("This crash is back")));
    }

    void anotherCrashFurtherOnMeansTheFirstIsGone()
    {
        Book book;
        crashed(book, crash(QStringLiteral("a"), kFriday));
        tried(book, way(QStringLiteral("fix"), QStringLiteral("Turning off Create"), kFriday + 1000));
        crashed(book, crash(QStringLiteral("b"), kFriday + 2000, RunStage::World));
        QVERIFY(book.entries.at(1).solved);
        QVERIFY(newest(book)->another);
        // One that is no further along leaves it open.
        Book early;
        crashed(early, crash(QStringLiteral("a"), kFriday));
        tried(early, way(QStringLiteral("fix"), QStringLiteral("Turning off Create"), kFriday + 1000));
        crashed(early, crash(QStringLiteral("b"), kFriday + 2000, RunStage::Started));
        QVERIFY(!early.entries.at(1).solved);
        QCOMPARE(early.entries.at(1).ways.first().answer, Answer::Unknown);
    }

    void takenBackBeforeAGameIsForgotten()
    {
        Book book;
        crashed(book, crash(QStringLiteral("a"), kFriday));
        const Way one = way(QStringLiteral("memory"), QStringLiteral("More memory"), kFriday + 1000);
        tried(book, one);
        QVERIFY(untried(book, one.mark));
        QVERIFY(newest(book)->ways.isEmpty());
        QVERIFY(!untried(book, one.mark));
    }

    void theModsRowSaysWhenAndWithWhat()
    {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        Book book;
        crashed(book, crash(QStringLiteral("a"), kFriday));
        const Entry* found = ofMod(book, QStringLiteral("create-6.2.jar"), QStringLiteral("create"), QStringLiteral("6.2"));
        QVERIFY(found);
        QCOMPARE(rowLine(*found, kFriday + 3 * kDay), QStringLiteral("Stopped the game on Friday with 6.2"));
        QCOMPARE(rowLine(*found, kFriday + kDay), QStringLiteral("Stopped the game yesterday with 6.2"));
        // Where the crash only happened inside it, the row does not say it was the cause.
        Entry inside = *found;
        inside.sure = false;
        QVERIFY(!rowLine(inside, kFriday).contains(QStringLiteral("Stopped")));
        QVERIFY(!ofMod(book, QStringLiteral("sodium.jar"), QStringLiteral("sodium"), QStringLiteral("0.6")));
        // Updated since, and the game ran: the new version has done nothing.
        tried(book, way(QStringLiteral("update"), QStringLiteral("Create 6.3"), kFriday + 1000));
        QVERIFY(wentWell(book, { kFriday + 3000, RunStage::World, 600 }));
        QVERIFY(!ofMod(book, QStringLiteral("create-6.3.jar"), QStringLiteral("create"), QStringLiteral("6.3")));
        QVERIFY(ofMod(book, QStringLiteral("create-6.2.jar"), QStringLiteral("create"), QStringLiteral("6.2")));
    }

    void theFileKeepsEverythingAndNoMoreThanThirty()
    {
        Book book;
        for (int i = 0; i < 40; i++)
            crashed(book, crash(QStringLiteral("a%1").arg(i), kFriday + i * 1000));
        QCOMPARE(book.entries.size(), 30);
        QCOMPARE(newest(book)->signature, QStringLiteral("a39"));
        tried(book, way(QStringLiteral("memory"), QStringLiteral("More memory"), kFriday + 50000));
        book.entries.first().link = QStringLiteral("https://mclo.gs/abc1234");
        book.entries.first().changed = QStringList{ QStringLiteral("Sodium 0.6.1 to 0.6.2") };
        const auto read = fromJson(toJson(book));
        QVERIFY(read.has_value());
        QCOMPARE(*read, book);
    }

    void aNewerFileIsLeftAlone()
    {
        QTemporaryDir dir;
        const QByteArray newer = "{ \"formatVersion\": 2, \"crashes\": \"something else\" }";
        write(fileOf(dir.path()), newer, kFriday);
        change(dir.path(), [](Book& book) { crashed(book, crash(QStringLiteral("a"), kFriday)); });
        QFile file(fileOf(dir.path()));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), newer);
    }

    void aBrokenFileStartsAnewAndNothingIsWrittenForNothing()
    {
        QTemporaryDir dir;
        change(dir.path(), [](Book&) {});
        QVERIFY(!QFile::exists(fileOf(dir.path())));
        write(fileOf(dir.path()), "{ half a fi", kFriday);
        change(dir.path(), [](Book& book) { crashed(book, crash(QStringLiteral("a"), kFriday)); });
        QCOMPARE(load(dir.path()).entries.size(), 1);
        // A link that is none of a site never becomes one to press.
        QVERIFY(fromJson("{\"formatVersion\":1,\"crashes\":[{\"when\":1766000000000,\"identity\":\"x\",\"link\":\"file:///c:/x.exe\"}]}")->entries.first().link.isEmpty());
        forget(dir.path());
        QVERIFY(!QFile::exists(fileOf(dir.path())));
    }

    // ---- The ways out, after what is known ------------------------------------

    void whatFailedGoesLastAndWhatHelpedGoesFirst()
    {
        const QStringList order{ QStringLiteral("memory"), QStringLiteral("goBack"), QStringLiteral("hunt") };
        QCOMPARE(CrashLadder::arrange(order, {}, {}), order);
        QCOMPARE(CrashLadder::arrange(order, { QStringLiteral("memory") }, {}), QStringList({ "goBack", "hunt", "memory" }));
        QCOMPARE(CrashLadder::arrange(order, {}, QStringLiteral("goBack")), QStringList({ "goBack", "memory", "hunt" }));
        QCOMPARE(CrashLadder::arrange({ "resume", "memory", "goBack" }, {}, QStringLiteral("goBack")), QStringList({ "resume", "goBack", "memory" }));
        // Something that helped once and then did not is no cure.
        QCOMPARE(CrashLadder::arrange(order, { QStringLiteral("goBack") }, QStringLiteral("goBack")), QStringList({ "memory", "hunt", "goBack" }));
    }

    void theBoostIsRuledOutFirstOnlyWhenItIsNew()
    {
        CrashLadder::Facts f;
        f.modsOn = 40;
        f.boostOn = true;
        f.boostIsNew = true;
        f.canGoBack = true;
        QCOMPARE(CrashLadder::order(f), QStringList({ "noBoost", "goBack", "hunt" }));
        f.boostIsNew = false;
        QCOMPARE(CrashLadder::order(f), QStringList({ "goBack", "hunt", "noBoost" }));
        f.boostOn = false;
        f.kind = QStringLiteral("dependency");
        f.dependencyMissing = true;
        f.canMendAll = true;
        QCOMPARE(CrashLadder::order(f).first(), QStringLiteral("getAll"));
        QVERIFY(!CrashLadder::order(f).contains(QStringLiteral("getDependency")));
    }

    // ---- How long a game was in a world ---------------------------------------

    void theLogSaysHowLongAWorldWasOpen()
    {
        const auto fabric = factsOf(
            "[20:14:03] [main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.9\n"
            "[20:14:31] [Render thread/INFO]: OpenAL initialized on device Speakers\n"
            "[20:15:00] [Server thread/INFO]: Preparing spawn area: 0%\n"
            "[20:27:00] [Server thread/INFO]: Stopping server\n"
            "[20:27:05] [Render thread/INFO]: Stopping!\n");
        QCOMPARE(fabric.stage, static_cast<int>(RunStage::World));
        QCOMPARE(fabric.worldSeconds, 12 * 60);
        QVERIFY(fabric.stopping);

        // NeoForge writes the day into it, and midnight passes.
        const auto neo = factsOf(
            "[19Dec2026 23:58:00.120] [Render thread/INFO] [net.minecraft.client.gui.screens.ConnectScreen/]: Connecting to play.example.net, 25565\n"
            "[20Dec2026 00:08:00.500] [Render thread/INFO] [net.minecraft.client.Minecraft/]: Stopping!\n");
        QCOMPARE(neo.worldSeconds, 10 * 60);

        // Two worlds, one after the other.
        const auto two = factsOf(
            "[10:00:00] [Server thread/INFO]: Preparing spawn area: 0%\n[10:05:00] [Server thread/INFO]: Stopping server\n"
            "[11:00:00] [Server thread/INFO]: Preparing spawn area: 0%\n[11:02:00] [Server thread/INFO]: Stopping server\n");
        QCOMPARE(two.worldSeconds, 7 * 60);

        const auto title = factsOf("[10:00:00] [main/INFO]: Loading\n[10:20:00] [Render thread/INFO]: Stopping!\n");
        QCOMPARE(title.worldSeconds, 0);
        QCOMPARE(factsOf({}).stage, static_cast<int>(RunStage::Started));
    }

    // ---- Reading the last run -------------------------------------------------

    void aReportIsACrashAndAClosedWindowIsNot()
    {
        QTemporaryDir dir;
        const QString game = dir.path();
        write(game + QStringLiteral("/logs/latest.log"), "[20:00:01] [main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.9\n[20:00:09] [Render thread/INFO]: Backend library: LWJGL\n", kFriday + 9000);
        // Ended from the task manager: the log breaks off.
        CrashCase::Read read = CrashCase::read(CrashCase::lastRun(game, kFriday, 0, 0), {});
        QVERIFY(!read.crashed);

        write(game + QStringLiteral("/crash-reports/crash-2026-12-18_20.00.40-client.txt"),
              "---- Minecraft Crash Report ----\n\nTime: 2026-12-18 20:00:40\nDescription: Ticking entity\n\njava.lang.IllegalStateException: Nope\n"
              "\tat net.minecraft.class_1297.method_5773(class_1297.java:480)\n",
              kFriday + 40000);
        read = CrashCase::read(CrashCase::lastRun(game, kFriday, 0, 0), {});
        QVERIFY(read.crashed);
        QCOMPARE(read.description, QStringLiteral("Ticking entity"));
        QCOMPARE(read.seconds, 40);
        QVERIFY(!read.signature.isEmpty());
        QVERIFY(read.mod.isEmpty());
        // Read again it is the same crash.
        QCOMPARE(CrashCase::read(CrashCase::lastRun(game, kFriday, 0, 0), {}).identity, read.identity);
        // One that a search's test left behind is not the player's.
        QVERIFY(!CrashCase::lastRun(game, kFriday, kFriday + 30000, kFriday + 60000).found);
        // And an old report is not this run's.
        QVERIFY(!CrashCase::lastRun(game, kFriday + kDay, 0, 0).found);
    }
};

QTEST_GUILESS_MAIN(CrashBookTest)

#include "CrashBook_test.moc"
