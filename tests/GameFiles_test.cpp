// SPDX-License-Identifier: GPL-3.0-only
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <minecraft/AssetsUtils.h>
#include <minecraft/update/FileCheckTask.h>
#include <minecraft/update/GameFiles.h>
#include <minecraft/update/LibrariesTask.h>

using namespace GameFiles;

namespace {

QString sum(const QByteArray& bytes, QCryptographicHash::Algorithm algorithm = QCryptographicHash::Sha1)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, algorithm).toHex());
}

}  // namespace

class GameFilesTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;

    // A file on the disk with `bytes` in it, described as one that should hold `wanted`.
    Wanted file(const QString& name, const QByteArray& bytes, const QByteArray& wanted, Kind kind = Kind::Library)
    {
        Wanted out;
        out.kind = kind;
        out.name = name;
        out.path = m_dir.filePath(name);
        out.size = wanted.size();
        out.sha1 = sum(wanted);
        QFile f(out.path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(bytes);
        return out;
    }

    static Finding missing(const QString& name, Kind kind = Kind::Library)
    {
        Wanted wanted;
        wanted.kind = kind;
        wanted.name = name;
        return { wanted, Trouble::Missing };
    }

   private slots:
    void wholeFilesAreLeftAlone()
    {
        const QList<Wanted> files = { file("whole.jar", "abcdef", "abcdef") };
        QVERIFY(check(files, Depth::Quick).isEmpty());
        QVERIFY(check(files, Depth::Full).isEmpty());
    }

    void missingAndCutOffFilesAreFoundWithoutReading()
    {
        Wanted gone;
        gone.name = "gone.jar";
        gone.path = m_dir.filePath("gone.jar");
        const QList<Wanted> files = { file("cut.jar", "abc", "abcdef"), gone, file("empty.jar", "", "abcdef") };
        const QList<Finding> found = check(files, Depth::Quick);
        QCOMPARE(found.size(), 3);
        QCOMPARE(found[0].trouble, Trouble::Damaged);
        QCOMPARE(found[1].trouble, Trouble::Missing);
        QCOMPARE(found[2].trouble, Trouble::Damaged);
    }

    // What a power cut leaves: the right size, and nothing but zeros.
    void sameSizeDamageNeedsTheFullCheck()
    {
        const QList<Wanted> files = { file("zeros.jar", QByteArray(6, '\0'), "abcdef") };
        QVERIFY(check(files, Depth::Quick).isEmpty());
        const QList<Finding> found = check(files, Depth::Full);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().trouble, Trouble::Damaged);
    }

    void aWrongSizeInTheMetadataDoesNotCondemnAGoodFile()
    {
        Wanted wanted = file("fine.jar", "abcdef", "abcdef");
        wanted.size = 99;
        QVERIFY(check({ wanted }, Depth::Quick).isEmpty());
    }

    void filesWithoutAPublishedSumUseTheRecordedOne()
    {
        Wanted wanted = file("maven.jar", "abcdeX", "abcdef");
        wanted.sha1.clear();
        wanted.size = -1;
        QVERIFY(check({ wanted }, Depth::Full).isEmpty());
        wanted.md5 = sum("abcdef", QCryptographicHash::Md5);
        QVERIFY(check({ wanted }, Depth::Quick).isEmpty());
        QCOMPARE(check({ wanted }, Depth::Full).size(), 1);
        wanted.md5 = sum("abcdeX", QCryptographicHash::Md5).toUpper();
        QVERIFY(check({ wanted }, Depth::Full).isEmpty());
    }

    void progressReachesTheEndAndCanStopTheCheck()
    {
        const QList<Wanted> files = { file("a.jar", "aaaa", "aaaa"), file("b.jar", "bb", "bb"), file("c.jar", "zzz", "ccc") };
        qint64 last = -1;
        qint64 end = 0;
        check(files, Depth::Full, [&](qint64 done, qint64 total) {
            [&] { QVERIFY(done >= last); }();
            last = done;
            end = total;
            return true;
        });
        QCOMPARE(end, qint64(9));
        QCOMPARE(last, end);

        int calls = 0;
        const QList<Finding> found = check(files, Depth::Full, [&](qint64, qint64) { return ++calls < 2; });
        QVERIFY(found.isEmpty());
        QCOMPARE(calls, 2);
    }

    void onlyDamagedFilesAreTakenAway()
    {
        const Wanted bad = file("bad.jar", "x", "abcdef");
        const Wanted good = file("good.jar", "abcdef", "abcdef");
        QVERIFY(removeDamaged(check({ bad, good }, Depth::Quick), m_dir.path()).isEmpty());
        QVERIFY(!QFile::exists(bad.path));
        QVERIFY(QFile::exists(good.path));
        QVERIFY(removeDamaged({ missing("never.jar") }, m_dir.path()).isEmpty());
    }

    void onlyFilesInTheFolderAreTakenAway()
    {
        QVERIFY(QDir(m_dir.path()).mkpath("libraries/a"));
        const Wanted within = file("libraries/a/within.jar", "x", "abcdef");
        const Wanted beside = file("beside.txt", "x", "abcdef");
        Wanted around = beside;
        around.path = m_dir.filePath("libraries/a/../../beside.txt");
        const QStringList stuck = removeDamaged(check({ within, beside, around }, Depth::Quick), m_dir.filePath("libraries"));
        QCOMPARE(stuck, QStringList({ beside.path, around.path }));
        QVERIFY(!QFile::exists(within.path));
        QVERIFY(QFile::exists(beside.path));
    }

    void aListOfSoundsNamesSumsAndPlainPaths_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("hash");
        QTest::addColumn<bool>("taken");
        const QString whole = QStringLiteral("bdf48ef6b5d0d23bbb02e17d04865216179f510a");
        QTest::newRow("as published") << "minecraft/sounds/records/C418 - 13.ogg" << whole << true;
        QTest::newRow("no sum") << "icons/icon_16x16.png" << "" << false;
        QTest::newRow("a path for a sum") << "icons/icon_16x16.png" << "../../../../accounts.json" << false;
        QTest::newRow("a sum and more") << "icons/icon_16x16.png" << whole + "\n" << false;
        QTest::newRow("a name that leads out") << "../../icon_16x16.png" << whole << false;
        QTest::newRow("a name from the top of the disk") << "/icon_16x16.png" << whole << false;
    }
    void aListOfSoundsNamesSumsAndPlainPaths()
    {
        QFETCH(QString, name);
        QFETCH(QString, hash);
        QFETCH(bool, taken);
        const QJsonObject objects{ { name, QJsonObject{ { "hash", hash }, { "size", 5 } } } };
        const QByteArray list = QJsonDocument(QJsonObject{ { "objects", objects } }).toJson();
        AssetsIndex index;
        QCOMPARE(AssetsUtils::loadAssetsIndexJson("5", file("5.json", list, list).path, index), taken);
        QCOMPARE(index.objects.size(), taken ? 1 : 0);
    }

#ifdef Q_OS_WIN
    // What another program has open cannot be taken away on Windows.
    void aDamagedFileInUseIsNotCalledReplaced()
    {
        const Wanted bad = file("held.jar", "x", "abcdef");
        const Wanted loose = file("loose.jar", "x", "abcdef");
        QFile held(bad.path);
        QVERIFY(held.open(QIODevice::ReadOnly));
        const QStringList stuck = removeDamaged(check({ bad, loose }, Depth::Quick), m_dir.path());
        held.close();
        QCOMPARE(stuck, QStringList(bad.path));
        QVERIFY(QFile::exists(bad.path));
        QVERIFY(!QFile::exists(loose.path));
        QVERIFY(LibrariesTask::stuckReason(stuck).contains(QDir::toNativeSeparators(bad.path)));
    }
#endif

    void whatWouldNotGoIsNamedWithWhatToDo()
    {
        QCOMPARE(LibrariesTask::stuckReason({}), QString());

        const QString jar = m_dir.filePath("libraries/org/lwjgl/lwjgl.jar");
        const QString one = LibrariesTask::stuckReason({ jar });
        QVERIFY(one.startsWith(QStringLiteral("A damaged game file could not be replaced: ") + QDir::toNativeSeparators(jar)));
        QVERIFY(one.contains(QStringLiteral("another program has it open")));
        QVERIFY(one.endsWith(QStringLiteral("then try again.")));

        // Where it is, in full, also when the launcher knows it from its own folder.
        const QString sound = QStringLiteral("assets/objects/ab/abcdef");
        QVERIFY(LibrariesTask::stuckReason({ sound }).contains(QDir::toNativeSeparators(QDir::current().absoluteFilePath(sound))));

        // Three are named and the rest counted. A percent sign in a name is not taken for a place to fill in.
        const QStringList five = { m_dir.filePath("100%1.jar"), m_dir.filePath("b%2.jar"), m_dir.filePath("c.jar"), m_dir.filePath("d.jar"),
                                   m_dir.filePath("e.jar") };
        const QString many = LibrariesTask::stuckReason(five);
        QVERIFY(many.startsWith(QStringLiteral("5 damaged game files could not be replaced: ")));
        QVERIFY(many.contains(QDir::toNativeSeparators(five.at(0)) + QStringLiteral(", ") + QDir::toNativeSeparators(five.at(1)) +
                              QStringLiteral(", ") + QDir::toNativeSeparators(five.at(2)) + QStringLiteral(" and 2 more.")));
        QVERIFY(!many.contains(QDir::toNativeSeparators(five.at(3))));
        QVERIFY(many.contains(QStringLiteral("another program has them open")));

        const QString two = LibrariesTask::stuckReason(five.mid(0, 2));
        QVERIFY(two.startsWith(QStringLiteral("2 damaged game files could not be replaced: ")));
        QVERIFY(!two.contains(QStringLiteral(" more.")));
    }

    void readingEverythingNeedsAReason_data()
    {
        QTest::addColumn<bool>("asked");
        QTest::addColumn<bool>("bad");
        QTest::addColumn<qint64>("last");
        QTest::addColumn<bool>("full");
        const qint64 now = 1'000'000;
        QTest::newRow("an ordinary start") << false << false << qint64(0) << false;
        QTest::newRow("the person asked") << true << false << now - 60 << true;
        QTest::newRow("after a crash") << false << true << qint64(0) << true;
        QTest::newRow("crashing again the same day") << false << true << now - 3600 << false;
        QTest::newRow("crashing two days later") << false << true << now - 2 * 24 * 3600 << true;
        QTest::newRow("a check from the future") << false << true << now + 3600 << true;
    }
    void readingEverythingNeedsAReason()
    {
        QFETCH(bool, asked);
        QFETCH(bool, bad);
        QFETCH(qint64, last);
        QFETCH(bool, full);
        QCOMPARE(depthFor(asked, bad, last, 1'000'000) == Depth::Full, full);
    }

    void shortRunsCountAsBadOnes()
    {
        QVERIFY(endedBadly(true, 0, 3'600'000));
        QVERIFY(endedBadly(false, 1, 3'600'000));
        QVERIFY(endedBadly(false, 0, 4'000));
        QVERIFY(!endedBadly(false, 0, 60'000));
        QVERIFY(!endedBadly(false, 0, -1));
    }

    void aFewMissingSoundsDoNotStopAnOfflineStart()
    {
        QVERIFY(!keepsFromStarting({ missing("a.ogg", Kind::Asset) }, 100));
        QVERIFY(keepsFromStarting(QList<Finding>(10, missing("a.ogg", Kind::Asset)), 100));
        QVERIFY(keepsFromStarting({ missing("lwjgl.jar") }, 100));
        QVERIFY(!keepsFromStarting({}, 0));
    }

    void theReasonNamesTheFiles()
    {
        QCOMPARE(listed({ missing("a.jar") }), QStringLiteral("a.jar"));
        QList<Finding> found = { missing("Minecraft 1.21.4", Kind::Game), missing("a.jar"), missing("a.jar"), missing("b.jar"), missing("c.jar"),
                                 missing("d.jar") };
        found += QList<Finding>(214, missing("x.ogg", Kind::Asset));
        QCOMPARE(listed(found), QStringLiteral("Minecraft 1.21.4, a.jar, b.jar, 2 more files and 214 sound and language files"));
        QVERIFY(offlineReason(found).startsWith(QStringLiteral("Some game files are not on this PC: Minecraft 1.21.4")));
        QVERIFY(offlineReason({ { found.first().file, Trouble::Damaged } }).startsWith(QStringLiteral("Some game files are damaged")));
    }

    void theTaskReportsWhatTheWorkerFound()
    {
        const QList<Wanted> files = { file("task.jar", "x", "abcdef") };
        FileCheckTask task([files](const Step& step) { return check(files, Depth::Quick, step); });
        QSignalSpy finished(&task, &Task::finished);
        task.start();
        QVERIFY(finished.wait());
        QVERIFY(task.wasSuccessful());
        QCOMPARE(task.findings().size(), 1);
    }

    void aStoppedTaskEndsAtOnceAndSaysSoOnce()
    {
        FileCheckTask task([](const Step& step) {
            while (step(0, 1))
                QThread::msleep(1);
            return QList<Finding>();
        });
        QSignalSpy finished(&task, &Task::finished);
        task.start();
        QVERIFY(task.abort());
        QCOMPARE(finished.size(), 1);
        QVERIFY(!task.wasSuccessful());
        QTest::qWait(50);
        QCOMPARE(finished.size(), 1);
    }
};

QTEST_GUILESS_MAIN(GameFilesTest)

#include "GameFiles_test.moc"
