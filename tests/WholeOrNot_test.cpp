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
#include <QTimeZone>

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

    QStringList names() const
    {
        QStringList out;
        for (const QFileInfo& zip : WorldBackup::listBackups(m_root, "Home!"))
            out.append(zip.fileName());
        return out;
    }

    // Three backups from three starts, and the world as it is in the last one.
    bool threeStates() const
    {
        for (int i = 0; i < 3; i++) {
            put(m_saves + "/Home!/level.dat", noise(500 + i, 40 + i));
            QTest::qSleep(20);
            if (WorldBackup::backupChangedWorlds(m_root, m_saves, 3).backedUp != 1)
                return false;
            QTest::qSleep(20);
        }
        return names().size() == 3;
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

    // Before data packs go in: trying again makes no second one, and playing on does.
    void oneBackupForOneState()
    {
        const auto count = [this] { return WorldBackup::listBackups(m_root, "Home!").size(); };
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error));
        // One from before a launch may be thrown away for newer ones, so it does not count.
        QTest::qWait(50);
        QVERIFY2(WorldBackup::backupOnce(m_root, m_saves + "/Home!", "datapack", &error), qPrintable(error));
        QCOMPARE(count(), 2);
        QVERIFY(WorldBackup::backupOnce(m_root, m_saves + "/Home!", "datapack", &error));
        QCOMPARE(count(), 2);
        QTest::qWait(50);
        put(m_saves + "/Home!/level.dat", "played on");
        QVERIFY(WorldBackup::backupOnce(m_root, m_saves + "/Home!", "datapack", &error));
        QCOMPARE(count(), 3);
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

    // Home was deleted and an older Home brought in, which keeps the dates it had. The backups of the first one are newer than
    // all of it, and say nothing about it.
    void aWorldInThePlaceOfAnotherIsKeptToo()
    {
        const QString world = m_saves + "/Home!";
        const auto count = [this] { return WorldBackup::listBackups(m_root, "Home!").size(); };
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, world, WorldBackup::KeepAll, &error, "deleted"));
        const QString first = onlyBackup();
        const auto bringIn = [&world] {
            if (!QDir(world).removeRecursively())
                return false;
            put(world + "/level.dat", noise(500, 9));
            QFile level(world + "/level.dat");
            return level.open(QIODevice::ReadWrite) && level.setFileTime(QDateTime::currentDateTime().addYears(-1), QFileDevice::FileModificationTime);
        };
        QVERIFY(bringIn());
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 5).backedUp, 1);
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 5).skipped, 1);
        QCOMPARE(count(), 2);

        // Without a start in between, the first one comes back over it: the one that was brought in is not gone.
        QVERIFY(bringIn());
        QVERIFY2(WorldBackup::restoreBackup(m_root, m_saves, "Home!", first, &error), qPrintable(error));
        QCOMPARE(bytesOf(world + "/level.dat"), noise(500, 1));
        QCOMPARE(count(), 3);
    }

    // Same dates, another size; one file more; and a zip that is not the one that was written down.
    void onlyTheSameWorldCountsAsKept()
    {
        const QString world = m_saves + "/Home!";
        const QString notes = WorldBackup::backupsRoot(m_root) + "/Home!/contents.json";
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, world, WorldBackup::KeepAll, &error));
        // Windows dates files in steps of up to 16 ms: two backups in one step have no newest.
        const auto kept = [this] {
            QTest::qSleep(20);
            return WorldBackup::backupChangedWorlds(m_root, m_saves, 9).skipped == 1;
        };
        QVERIFY(kept());
        // The last file keeps being the newest, so only the size or the number says it.
        const auto putOld = [](const QString& path, const QByteArray& data) {
            put(path, data);
            QFile file(path);
            return file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime::currentDateTime().addYears(-1), QFileDevice::FileModificationTime);
        };
        QVERIFY(putOld(world + "/region/r.0.0.mca", noise(9001, 2)));
        QVERIFY(!kept());
        QVERIFY(kept());
        QVERIFY(putOld(world + "/empty", QByteArray()));
        QVERIFY(!kept());
        QVERIFY(kept());
        // Two files of the same size change places: the number, the size and the newest date stay as they are.
        const auto dated = [&world](const char* name, int years) {
            QFile file(world + "/region/" + name);
            return file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime(QDate(2020 + years, 7, 1), QTime(12, 0)), QFileDevice::FileModificationTime);
        };
        put(world + "/region/r.0.1.mca", noise(9001, 7));
        QVERIFY(dated("r.0.0.mca", 1) && dated("r.0.1.mca", 2));
        QVERIFY(!kept());
        QVERIFY(kept());
        QVERIFY(dated("r.0.0.mca", 2) && dated("r.0.1.mca", 1));
        QVERIFY(!kept());
        QVERIFY(kept());
        // Without the notes, or with ones that are no use, the zip says it itself.
        for (const char* broken : { "", "{", "[]" }) {
            put(notes, broken);
            QVERIFY(kept());
        }
        put(onlyBackup(), "cut off");
        QVERIFY(!kept());
    }

    // Backups from before there were notes: an update of Portal makes no copy of the same world, which would push out the
    // oldest one.
    void oldBackupsWithoutNotesAllStay()
    {
        const QString notes = WorldBackup::backupsRoot(m_root) + "/Home!/contents.json";
        QVERIFY(threeStates());
        const QStringList before = names();
        QCOMPARE(before.size(), 3);
        QVERIFY(QFile::remove(notes));
        const auto start = WorldBackup::backupChangedWorlds(m_root, m_saves, 3);
        QCOMPARE(start.backedUp, 0);
        QCOMPARE(start.skipped, 1);
        QCOMPARE(names(), before);
        QVERIFY(QFile::exists(notes));
        // Played on: now one is made, and the oldest makes room as always.
        QTest::qSleep(20);
        put(m_saves + "/Home!/level.dat", noise(600, 50));
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 3).backedUp, 1);
        QCOMPARE(names().size(), 3);
        QVERIFY(!names().contains(before.last()));
    }

    // An empty file has no size in the list of a zip, and is still the same file.
    void anOldBackupWithAnEmptyFileIsRead()
    {
        put(m_saves + "/Home!/data/empty.dat", "");
        QTest::qSleep(20);
        QVERIFY(threeStates());
        const QStringList before = names();
        QVERIFY(QFile::remove(WorldBackup::backupsRoot(m_root) + "/Home!/contents.json"));
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 3).skipped, 1);
        QCOMPARE(names(), before);
    }

    // Two of the same state: when room is needed, one of those goes, and not an older one that is different.
    void theSecondOfTheSameGoesFirst()
    {
        QVERIFY(threeStates());
        const QStringList before = names();
        QTest::qSleep(20);
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", 3, &error));
        QCOMPARE(names().size(), 3);
        QVERIFY(!names().contains(before.at(0)));
        QVERIFY(names().contains(before.at(1)) && names().contains(before.at(2)));
    }

    void notesThatCannotBeWrittenCostNoBackup()
    {
        QVERIFY(threeStates());
        const QStringList before = names();
        const QString notes = WorldBackup::backupsRoot(m_root) + "/Home!/contents.json";
        QVERIFY(QFile::remove(notes));
        // No file can take the place of a folder with something in it.
        put(notes + "/in the way", "x");
        for (int start = 0; start < 4; start++) {
            QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 3).skipped, 1);
            QCOMPARE(names(), before);
        }
    }

    // The newest one is damaged, so nobody knows whether the world is in it. One more is made, and none goes for it.
    void nothingIsClearedAwayForACopyNobodyIsSureOf()
    {
        QVERIFY(threeStates());
        const QStringList before = names();
        const QString newest = onlyBackup();
        const QDateTime when = QFileInfo(newest).lastModified();
        put(newest, "cut off");
        {
            QFile file(newest);
            QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(when, QFileDevice::FileModificationTime));
        }
        QTest::qSleep(20);
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 3).backedUp, 1);
        QCOMPARE(names().size(), 4);
        for (const QString& one : before)
            QVERIFY(names().contains(one));
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 3).skipped, 1);
    }

    // A zip has the local time in it too, which is another one in summer.
    void summerAndWinterAreTheSameInAZip()
    {
        const auto dated = [this](const char* name, int month) {
            QFile file(m_saves + "/Home!/" + name);
            return file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime(QDate(2025, month, 3), QTime(4, 5, 7, 891), QTimeZone::utc()), QFileDevice::FileModificationTime);
        };
        QVERIFY(dated("level.dat", 1) && dated("region/r.0.0.mca", 7) && dated("region/r.0.1.mca", 11));
        QTest::qSleep(20);
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", 3, &error));
        QVERIFY(QFile::remove(WorldBackup::backupsRoot(m_root) + "/Home!/contents.json"));
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 3).skipped, 1);
    }

    // The clock was wrong once. That backup is not the newest for years, and does not push out the new ones either.
    void aBackupFromLaterIsNotTheNewest()
    {
        QString error;
        QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", 1, &error));
        // A clock that is wrong is wrong in the name as well as in the date.
        const QDateTime wrong = QDateTime::currentDateTime().addYears(5);
        const QString later = QFileInfo(onlyBackup()).dir().filePath(wrong.toString("yyyy-MM-dd-HHmmss") + ".zip");
        QVERIFY(QFile::rename(onlyBackup(), later));
        {
            QFile file(later);
            QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(wrong, QFileDevice::FileModificationTime));
        }
        QTest::qSleep(20);
        put(m_saves + "/Home!/level.dat", noise(700, 60));
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 1).backedUp, 1);
        QCOMPARE(names().size(), 2);
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 1).skipped, 1);
        QVERIFY(WorldBackup::newestWhole(m_root, "Home!") != later);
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
        // The newest one is what was there before the restore, so the first day is packed again. That takes the place of
        // its own older copy and of no other day.
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 3).backedUp, 1);
        QVERIFY(QFileInfo::exists(days.at(1)));
        QVERIFY(QFileInfo::exists(days.at(2)));
        QCOMPARE(WorldBackup::backupChangedWorlds(m_root, m_saves, 3).skipped, 1);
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
        for (const char* reason : { "manual", "deleted", "restore", "update", "datapack" })
            QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", WorldBackup::KeepAll, &error, reason));
        for (int i = 0; i < 4; i++)
            QVERIFY(WorldBackup::backupOneWorld(m_root, m_saves + "/Home!", 2, &error));
        const auto zips = WorldBackup::listBackups(m_root, "Home!");
        QCOMPARE(zips.size(), 7);
        for (const char* reason : { "-manual.zip", "-deleted.zip", "-restore.zip", "-update.zip", "-datapack.zip" })
            QCOMPARE(std::count_if(zips.begin(), zips.end(), [reason](const QFileInfo& zip) { return zip.fileName().endsWith(QLatin1String(reason)); }), 1);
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
