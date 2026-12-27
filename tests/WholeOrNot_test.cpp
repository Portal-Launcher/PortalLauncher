// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Archives and what is made of them: a zip that is cut off or damaged anywhere never looks like a
 *  finished one, a world that is restored is the old one or the new one, and an export never costs
 *  the export that was there before.
 */
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "FileSystem.h"
#include "GZip.h"
#include "MMCZip.h"
#include "archive/ArchiveReader.h"
#include "archive/ExportToZipTask.h"
#include "minecraft/World.h"
#include "minecraft/WorldBackup.h"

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
        const auto kept = [this] { return WorldBackup::backupChangedWorlds(m_root, m_saves, 9).skipped == 1; };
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
        // Without the notes, or with ones that are no use, one backup more is made and written down.
        for (const char* broken : { "", "{", "[]" }) {
            put(notes, broken);
            QVERIFY(!kept());
            QVERIFY(kept());
        }
        QVERIFY(QFile::remove(notes));
        QVERIFY(!kept());
        QVERIFY(kept());
        put(onlyBackup(), "cut off");
        QVERIFY(!kept());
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
