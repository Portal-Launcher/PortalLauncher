// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Archives and what is made of them: a zip that is cut off or damaged anywhere never looks like a
 *  finished one, a world that is restored is the old one or the new one, and an export never costs
 *  the export that was there before.
 */
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <algorithm>
#include <memory>
#include <thread>
#include <utility>

#include "FileSystem.h"
#include "GZip.h"
#include "MMCZip.h"
#include "archive/ArchiveReader.h"
#include "archive/ExportToZipTask.h"
#include "minecraft/World.h"
#include "minecraft/WorldBackup.h"
#include "worldspace/PackTighter.h"

namespace {

void put(const QString& path, const QByteArray& data)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(data), data.size());
}

QByteArray bytesOf(const QString& path)
{
    return FS::read(path).value_or("(not there)");
}

// Every file under a folder with what is in it.
QMap<QString, QByteArray> tree(const QString& root)
{
    QMap<QString, QByteArray> out;
    QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        out.insert(QDir(root).relativeFilePath(path), bytesOf(path));
    }
    return out;
}

// Bytes that do not pack to nothing.
QByteArray noise(int size, int seed)
{
    QByteArray out(size, '\0');
    quint32 state = 2463534242u + seed;
    for (char& c : out) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        c = static_cast<char>(state);
    }
    return out;
}

}  // namespace

class WholeOrNotTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_root;
    QString m_saves;

    QString onlyBackup() const
    {
        const auto zips = WorldBackup::listBackups(m_root, "Home!");
        return zips.isEmpty() ? QString() : zips.first().absoluteFilePath();
    }

    static void date(const QString& path, const QDateTime& when)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.setFileTime(when, QFileDevice::FileModificationTime));
    }

    int restoreCopies() const
    {
        const auto zips = WorldBackup::listBackups(m_root, "Home!");
        return static_cast<int>(std::count_if(zips.begin(), zips.end(), [](const QFileInfo& zip) { return zip.fileName().endsWith("-restore.zip"); }));
    }

   private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        static int run = 0;
        m_root = m_dir.filePath(QString("run%1").arg(run++));
        m_saves = m_root + "/minecraft/saves";
        put(m_saves + "/Home!/level.dat", noise(500, 1));
        put(m_saves + "/Home!/region/r.0.0.mca", noise(9000, 2));
        put(m_saves + "/Home!/region/r.0.1.mca", noise(4000, 3));
        put(m_saves + "/Home!/datapacks/! first.zip", noise(300, 4));
        put(m_saves + "/Home!/session.lock", "lock");
    }

    // The end of the file is the list of what is in it. Cut anywhere, the old reader said "done" with fewer files, or with
    // all of them empty.
    void aZipCutOffAnywhereIsAnError()
    {
        QString error;
        QVERIFY2(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error), qPrintable(error));
        const QByteArray whole = bytesOf(onlyBackup());
        const QString cut = m_root + "/cut.zip";
        const auto into = [this](int n) { return m_root + QString("/out%1").arg(n); };
        QList<qsizetype> at;
        for (int i = 1; i <= 40; i++)
            at.append(whole.size() - i);
        for (int i = 1; i < 40; i++)
            at.append(whole.size() * i / 40);
        for (int n = 0; n < at.size(); n++) {
            put(cut, whole.left(at[n]));
            QVERIFY(QDir().mkpath(into(n)));
            QVERIFY2(!MMCZip::extractDir(cut, into(n)), qPrintable(QString("cut at %1 of %2").arg(at[n]).arg(whole.size())));
        }
        put(cut, whole);
        QVERIFY(QDir().mkpath(into(9999)));
        QVERIFY(MMCZip::extractDir(cut, into(9999)));
        QCOMPARE(tree(into(9999)).size(), 4);
    }

    void aRestoreBringsBackEveryNameAndByte()
    {
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error));
        auto before = tree(m_saves);
        before.remove("Home!/session.lock");
        const QString zip = onlyBackup();
        put(m_saves + "/Home!/level.dat", "played on");
        QVERIFY(QFile::remove(m_saves + "/Home!/region/r.0.1.mca"));
        QVERIFY2(WorldBackup::restoreBackup(m_root, m_saves, "Home!", zip, &error), qPrintable(error));
        // "! first.zip" and "Home!" used to come back as "- first.zip" and "Home-".
        QCOMPARE(tree(m_saves), before);
        QCOMPARE(QDir(m_saves).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{ "Home!" });
        // And the way back is there, named for what it is, where no clean-up takes it.
        const auto zips = WorldBackup::listBackups(m_root, "Home!");
        QCOMPARE(zips.size(), 2);
        QVERIFY(zips[0].fileName().endsWith("-restore.zip") || zips[1].fileName().endsWith("-restore.zip"));
    }

    // The game saved while the backup was being written: it may or may not have it, so it does not count as kept.
    void aChangeDuringTheBackupIsKeptToo()
    {
        QString error;
        const QString world = m_saves + "/Home!";
        QTest::qSleep(100);
        QVERIFY(WorldBackup::backupOneWorld(m_root, world, WorldBackup::KeepAll, &error));
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 5).skipped, 1);
        QFile level(world + "/level.dat");
        QVERIFY(level.open(QIODevice::ReadWrite));
        QVERIFY(level.setFileTime(QFileInfo(onlyBackup()).lastModified(), QFileDevice::FileModificationTime));
        level.close();
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 5).backedUp, 1);
    }

    // Only a data pack changed: level.dat does not say so, and the promised copy was not made.
    void aChangeOutsideLevelDatIsKeptToo()
    {
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error));
        const QString zip = onlyBackup();
        QTest::qSleep(1100);
        put(m_saves + "/Home!/datapacks/new.zip", "added later");
        QVERIFY(WorldBackup::restoreBackup(m_root, m_saves, "Home!", zip, &error));
        QCOMPARE(WorldBackup::listBackups(m_root, "Home!").size(), 2);
    }

    // The clock was a day ahead when it was made. What was played since is in no backup, whatever the dates say.
    void aBackupFromTomorrowSaysNothing()
    {
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error));
        const QString ahead = WorldBackup::backupsRoot(m_root) + "/Home!/" + QDateTime::currentDateTime().addDays(1).toString("yyyy-MM-dd-HHmmss") + ".zip";
        QVERIFY(QFile::rename(onlyBackup(), ahead));
        date(ahead, QDateTime::currentDateTime().addDays(1));
        put(m_saves + "/Home!/region/r.0.0.mca", "played on");
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 1).backedUp, 1);
        // The new one is the newest, and is not the one that makes room.
        QVERIFY(!onlyBackup().isEmpty());
        QVERIFY(onlyBackup() != ahead);
        QTemporaryDir look;
        QVERIFY(MMCZip::extractDir(onlyBackup(), look.path()));
        QCOMPARE(bytesOf(look.path() + "/Home!/region/r.0.0.mca"), QByteArray("played on"));
    }

    void aRestoreAlwaysHasAWayBack()
    {
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error, "deleted"));
        const QString zip = onlyBackup();
        date(zip, QDateTime::currentDateTime().addDays(1));
        put(m_saves + "/Home!/region/r.0.0.mca", "played on");
        QVERIFY2(WorldBackup::restoreBackup(m_root, m_saves, "Home!", zip, &error), qPrintable(error));
        QCOMPARE(restoreCopies(), 1);
    }

    // The newest backup is then the one of the state before the restore. A copy of what the oldest has would cost a place.
    void aRestoredWorldTakesNoPlaceFromTheOthers()
    {
        QString error;
        const QString world = m_saves + "/Home!";
        QStringList days;
        for (int day = 1; day <= 3; day++) {
            put(world + "/level.dat", noise(500 + day, day));
            QTest::qSleep(100);
            QVERIFY(WorldBackup::backupOneWorld(m_root, world, 3, &error));
            for (const QFileInfo& zip : WorldBackup::listBackups(m_root, "Home!")) {
                if (!days.contains(zip.absoluteFilePath()))
                    days.append(zip.absoluteFilePath());
            }
        }
        QCOMPARE(days.size(), 3);
        QVERIFY2(WorldBackup::restoreBackup(m_root, m_saves, "Home!", days.first(), &error), qPrintable(error));
        QCOMPARE(restoreCopies(), 1);
        const auto result = WorldBackup::backupChangedWorlds(m_root, m_saves, 3);
        QCOMPARE(result.skipped, 1);
        QCOMPARE(result.backedUp, 0);
        for (const QString& zip : std::as_const(days))
            QVERIFY(QFileInfo::exists(zip));
    }

    // Another world came in under the name of a deleted one, and its files are older than that backup.
    void anotherWorldUnderTheSameNameIsNotKeptYet()
    {
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error, "deleted"));
        const QString zip = onlyBackup();
        QVERIFY(QDir(m_saves + "/Home!").removeRecursively());
        put(m_saves + "/Home!/level.dat", "another one");
        date(m_saves + "/Home!/level.dat", QDateTime::currentDateTime().addYears(-1));
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 5).backedUp, 1);
        QVERIFY(WorldBackup::restoreBackup(m_root, m_saves, "Home!", zip, &error));
        QCOMPARE(restoreCopies(), 1);
    }

    // On Linux and macOS every file of a copied instance has the date of the copying.
    void aCopiedBackupKeepsItsDate()
    {
        const QString folder = WorldBackup::backupsRoot(m_root) + "/Home!/";
        const QDateTime copied = QDateTime::currentDateTime().addSecs(-60);
        for (const char* name : { "2026-03-02-101112.zip", "2026-03-04-101112-manual.zip", "2026-03-03-101112.zip" }) {
            put(folder + name, "zip");
            date(folder + name, copied);
        }
        const auto zips = WorldBackup::listBackups(m_root, "Home!");
        QCOMPARE(zips.size(), 3);
        QCOMPARE(zips.at(0).fileName(), QString("2026-03-04-101112-manual.zip"));
        QCOMPARE(zips.at(2).fileName(), QString("2026-03-02-101112.zip"));
        QCOMPARE(WorldBackup::madeAt(zips.at(0)), QDateTime(QDate(2026, 3, 4), QTime(10, 11, 12)));
    }

    // What a game does with session.lock is what WorldHold does with it.
    void anOpenWorldIsNeitherBackedUpNorReplaced()
    {
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error));
        const QString zip = onlyBackup();
        put(m_saves + "/Home!/level.dat", "played on");
        const auto world = tree(m_saves + "/Home!/region");
        {
            const WorldSpace::WorldHold open(m_saves + "/Home!");
            QVERIFY(open.held());
            QVERIFY(!WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error, "manual"));
            QVERIFY(!error.isEmpty());
            error.clear();
            QVERIFY(!WorldBackup::restoreBackup(m_root, m_saves, "Home!", zip, &error));
            QVERIFY(!error.isEmpty());
            QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 5).errors.size(), 1);
        }
        QVERIFY(!WorldBackup::restoring(m_saves));
        QCOMPARE(WorldBackup::listBackups(m_root, "Home!").size(), 1);
        QCOMPARE(bytesOf(m_saves + "/Home!/level.dat"), QByteArray("played on"));
        QCOMPARE(tree(m_saves + "/Home!/region"), world);
        QVERIFY2(WorldBackup::restoreBackup(m_root, m_saves, "Home!", zip, &error), qPrintable(error));
        QCOMPARE(restoreCopies(), 1);
    }

    // Play pressed while Portal packs the world: it lets go in a moment, and the backup is made after all.
    void aWorldThatIsBeingPackedIsWaitedFor()
    {
        auto packing = std::make_unique<WorldSpace::WorldHold>(m_saves + "/Home!");
        QVERIFY(packing->held());
        std::thread other([&packing] {
            QThread::msleep(300);
            packing.reset();
        });
        const auto result = WorldBackup::backupChangedWorlds(m_root, m_saves, 3);
        other.join();
        QCOMPARE(result.backedUp, 1);
        QCOMPARE(result.errors, QStringList());
    }

    void aDamagedBackupLeavesTheWorldAlone()
    {
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error));
        const QByteArray whole = bytesOf(onlyBackup());
        const auto world = tree(m_saves);
        const QString broken = m_root + "/broken.zip";
        QByteArray header = whole;
        header.replace(whole.indexOf("PK\x01\x02"), 4, "XXXX");
        for (const QByteArray& damaged : { whole.left(whole.size() / 2), whole.left(whole.size() - 1), header, QByteArray(), QByteArray("not a zip") }) {
            put(broken, damaged);
            error.clear();
            QVERIFY(!WorldBackup::restoreBackup(m_root, m_saves, "Home!", broken, &error));
            QVERIFY(!error.isEmpty());
            QCOMPARE(tree(m_saves), world);
        }
    }

    // Undo after a world broke in the game: the newest backup has the broken level.dat in it already.
    void theNewestBackupThatIsWholeIsTheOneToTake()
    {
        QString error;
        const QString level = m_saves + "/Home!/level.dat";
        QByteArray packed;
        QVERIFY(GZip::zip(QByteArray("\x0a\x00\x00", 3) + QByteArray(200, 'x'), packed));
        put(level, packed);
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error));
        const QString good = onlyBackup();
        QTest::qSleep(1100);
        put(level, QByteArray(500, '\0'));
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error));
        QVERIFY(onlyBackup() != good);
        QCOMPARE(WorldBackup::newestWhole(m_root, "Home!"), good);
        // None is whole: then the newest is what there is.
        QVERIFY(QFile::remove(good));
        QCOMPARE(WorldBackup::newestWhole(m_root, "Home!"), onlyBackup());
    }

    void aWorldDeletedWhileTheClockWasAheadComesBackAsItWas()
    {
        QString error;
        const QString world = m_saves + "/Home!";
        const QDateTime now = QDateTime::currentDateTime();
        const auto save = [&](int seconds, const char* reason) {
            QByteArray packed;
            QVERIFY(GZip::zip(QByteArray("\x0a\x00\x00", 3) + QByteArray(200 + seconds, 'x'), packed));
            put(world + "/level.dat", packed);
            date(world + "/level.dat", now.addSecs(seconds - 1000));
            QVERIFY(WorldBackup::backupOneWorld(m_root, world, WorldBackup::KeepAll, &error, reason));
        };
        save(0, "");
        save(100, "deleted");
        const QString ahead = WorldBackup::backupsRoot(m_root) + "/Home!/" + now.addDays(1).toString("yyyy-MM-dd-HHmmss") + "-deleted.zip";
        for (const QFileInfo& zip : WorldBackup::listBackups(m_root, "Home!")) {
            if (zip.fileName().endsWith("-deleted.zip"))
                QVERIFY(QFile::rename(zip.absoluteFilePath(), ahead));
        }
        date(ahead, now.addDays(1));
        QCOMPARE(QFileInfo(WorldBackup::newestWhole(m_root, "Home!")).fileName(), QFileInfo(ahead).fileName());
        // It was played since, and deleted again with the clock right.
        save(200, "deleted");
        QCOMPARE(WorldBackup::newestWhole(m_root, "Home!"), onlyBackup());
        QVERIFY(onlyBackup() != ahead);
    }

    void backupsWithAReasonAreNotCleared()
    {
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error, "manual"));
        for (int i = 0; i < 4; i++)
            QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", 2, &error));
        const auto zips = WorldBackup::listBackups(m_root, "Home!");
        QCOMPARE(zips.size(), 3);
        QCOMPARE(std::count_if(zips.begin(), zips.end(), [](const QFileInfo& zip) { return zip.fileName().endsWith("-manual.zip"); }), 1);
    }

    // Portal was closed by force while it wrote one: gigabytes nobody would ever see again.
    void whatIsLeftOfABackupGoesAfterADay()
    {
        const QString folder = WorldBackup::backupsRoot(m_root) + "/Home!";
        for (const char* name : { "old.zip.part", "new.zip.part", "old.zip" })
            put(folder + '/' + name, "half");
        for (const char* name : { "old.zip.part", "old.zip" }) {
            QFile file(folder + '/' + name);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(QDateTime::currentDateTime().addDays(-2), QFileDevice::FileModificationTime));
        }
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error));
        QVERIFY(!QFileInfo::exists(folder + "/old.zip.part"));
        QVERIFY(QFileInfo::exists(folder + "/new.zip.part"));
        QVERIFY(QFileInfo::exists(folder + "/old.zip"));
    }

    // It answered the opposite of what happened.
    void installingAZippedWorldSaysWhatHappened()
    {
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error));
        const QString to = m_root + "/other/saves";
        QVERIFY(QDir().mkpath(to));
        World world{ QFileInfo(onlyBackup()) };
        world.loadMetadata();
        if (!world.isValid())
            QSKIP("The made-up level.dat is not one that can be read here.");
        QVERIFY(world.install(to));
        QCOMPARE(QDir(to).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 1);
    }

    void anExportThatFailsKeepsTheOldOne()
    {
        const QString out = m_root + "/last week.zip";
        put(out, "last week's export");
        QFileInfoList files{ QFileInfo(m_saves + "/Home!/level.dat"), QFileInfo(m_saves + "/Home!/is-not-there") };
        MMCZip::ExportToZipTask task(out, m_saves, files);
        QSignalSpy failed(&task, &Task::failed);
        task.start();
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(bytesOf(out), QByteArray("last week's export"));
        QVERIFY(!QFileInfo::exists(out + ".part"));

        files.removeLast();
        MMCZip::ExportToZipTask good(out, m_saves, files);
        QSignalSpy done(&good, &Task::succeeded);
        good.start();
        QTRY_COMPARE(done.size(), 1);
        MMCZip::ArchiveReader zip(out);
        QCOMPARE(zip.readFile("Home!/level.dat").value_or("?"), noise(500, 1));
        QVERIFY(!QFileInfo::exists(out + ".part"));
    }

    // The worker is sometimes at its first file before the task has hold of it. That once left an empty archive, called done.
    void everyExportHoldsItsFiles()
    {
        const QFileInfoList files{ QFileInfo(m_saves + "/Home!/level.dat") };
        for (int i = 0; i < 300; i++) {
            const QString out = m_root + QString("/export %1.zip").arg(i);
            MMCZip::ExportToZipTask task(out, m_saves, files);
            task.addExtraFile("index.json", "{}");
            QSignalSpy done(&task, &Task::succeeded);
            task.start();
            QTRY_COMPARE(done.size(), 1);
            MMCZip::ArchiveReader zip(out);
            QCOMPARE(zip.readFile("index.json").value_or("?"), QByteArray("{}"));
            QCOMPARE(zip.readFile("Home!/level.dat").value_or("?"), noise(500, 1));
        }
    }
};

QTEST_GUILESS_MAIN(WholeOrNotTest)

#include "WholeOrNot_test.moc"
