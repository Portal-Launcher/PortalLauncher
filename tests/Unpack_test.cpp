// SPDX-License-Identifier: GPL-3.0-only
// Real archives, made here, on a real disk: nothing lands anywhere but in the target, a failure changes nothing, and a
// restore that is cut off ends with a whole world.
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

#include "MMCZip.h"
#include "archive/Staging.h"
#include "archive/Unpack.h"
#include "minecraft/WorldBackup.h"

// after ours, which declare a function of it themselves
#include <archive.h>
#include <archive_entry.h>

using ArchiveRules::Source;

namespace {

struct Item {
    QByteArray name;
    QByteArray data = {};
    int type = AE_IFREG;
    QByteArray target = {};
    bool hard = false;
};

Item symLink(const QByteArray& name, const QByteArray& target)
{
    return { name, {}, AE_IFLNK, target };
}

Item hardLink(const QByteArray& name, const QByteArray& target)
{
    return { name, {}, AE_IFREG, target, true };
}

// Straight through libarchive: Portal's own writer would not make most of these. A name ending in .zip makes a zip, any
// other a .tar.gz, which is what a Java comes in.
bool pack(const QString& path, const QList<Item>& items)
{
    struct archive* out = archive_write_new();
    if (path.endsWith(".zip")) {
        archive_write_set_format_zip(out);
    } else {
        archive_write_set_format_pax_restricted(out);
        archive_write_add_filter_gzip(out);
    }
    bool ok = archive_write_open_filename(out, QFile::encodeName(path).constData()) == ARCHIVE_OK;
    for (const Item& item : items) {
        archive_entry* entry = archive_entry_new();
        archive_entry_set_pathname(entry, item.name.constData());
        archive_entry_set_filetype(entry, static_cast<unsigned int>(item.type));
        archive_entry_set_perm(entry, item.type == AE_IFDIR ? 0755 : 0644);
        archive_entry_set_mtime(entry, 1'700'000'000, 0);
        archive_entry_set_size(entry, item.data.size());
        if (item.hard)
            archive_entry_set_hardlink(entry, item.target.constData());
        else if (!item.target.isEmpty())
            archive_entry_set_symlink(entry, item.target.constData());
        ok = archive_write_header(out, entry) == ARCHIVE_OK && ok;
        if (!item.data.isEmpty())
            ok = archive_write_data(out, item.data.constData(), static_cast<size_t>(item.data.size())) == item.data.size() && ok;
        archive_entry_free(entry);
    }
    ok = archive_write_close(out) == ARCHIVE_OK && ok;
    archive_write_free(out);
    return ok;
}

bool write(const QString& path, const QByteArray& data)
{
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray read(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(not there)");
}

// Contents that do not pack down to nothing, so an archive cut in half ends in the middle of them.
QByteArray noise()
{
    QByteArray out;
    quint32 state = 1;
    for (int i = 0; i < 60'000; i++) {
        state = state * 1664525u + 1013904223u;
        out.append(static_cast<char>(state >> 24));
    }
    return out;
}

// Everything under a folder, so what should not be there shows as well.
QStringList tree(const QString& folder)
{
    QStringList out;
    QDirIterator it(folder, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext())
        out.append(QDir(folder).relativeFilePath(it.next()));
    out.sort();
    return out;
}

// A temporary folder with an archive and a target that has something of the player's in it.
struct Place {
    QTemporaryDir dir;
    QString root = dir.filePath("root");
    QString target = root + "/target";

    Place() { write(target + "/mine.txt", "mine"); }
    QString archive(const QString& name = "a.zip") const { return dir.filePath(name); }
    bool untouched() const { return tree(root) == QStringList({ "target", "target/mine.txt" }) && read(target + "/mine.txt") == "mine"; }
};

// Keeps a file from being replaced for as long as this lives. Not valid where nothing can be kept (as root).
class Held {
   public:
    explicit Held(const QString& path) : m_file(path)
    {
#ifdef Q_OS_WIN
        m_valid = m_file.open(QIODevice::ReadOnly);
#else
        m_folder = QFileInfo(path).absolutePath();
        QFile::setPermissions(m_folder, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
        QFile probe(m_folder + "/probe");
        m_valid = !probe.open(QIODevice::WriteOnly);
        if (!m_valid)
            probe.remove();
#endif
    }
    ~Held()
    {
#ifndef Q_OS_WIN
        QFile::setPermissions(m_folder, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
#endif
    }
    bool isValid() const { return m_valid; }

   private:
    QFile m_file;
    QString m_folder;
    bool m_valid = false;
};

// A work folder as a crash leaves it: the lock names a program that is not running.
QString leftover(const QString& folder, const QJsonObject& plan)
{
    const QString root = folder + "/.portal-unpack-abc123";
    write(root + "/lock", "999999999\ngone\n\n\n\n");
    if (!plan.isEmpty())
        write(root + "/plan.json", QJsonDocument(plan).toJson());
    return root;
}

QJsonObject swapPlan()
{
    return { { "format", 1 }, { "from", "World" }, { "name", "World" }, { "files", QJsonArray() } };
}

}  // namespace

class UnpackTest : public QObject {
    Q_OBJECT

   private slots:
    void filesGoInAndThePlayersStay()
    {
        Place place;
        QVERIFY(write(place.target + "/config/old.txt", "old"));
        QVERIFY(write(place.target + "/config/both.txt", "mine"));
        QVERIFY(pack(place.archive(), { { "config/", {}, AE_IFDIR }, { "config/both.txt", "theirs" }, { "new/a.txt", "a" }, { "empty/", {}, AE_IFDIR } }));
        const auto files = MMCZip::extractDir(place.archive(), place.target);
        QVERIFY2(files, qPrintable(files ? QString() : files.error()));
        QCOMPARE(files->size(), 2);
        QVERIFY(files->contains(place.target + "/new/a.txt"));
        QCOMPARE(read(place.target + "/config/both.txt"), QByteArray("theirs"));
        QCOMPARE(read(place.target + "/config/old.txt"), QByteArray("old"));
        QCOMPARE(read(place.target + "/new/a.txt"), QByteArray("a"));
        QCOMPARE(read(place.target + "/mine.txt"), QByteArray("mine"));
        QVERIFY(QFileInfo(place.target + "/empty").isDir());
        QCOMPARE(QFileInfo(place.target + "/new/a.txt").lastModified().toSecsSinceEpoch(), qint64(1'700'000'000));
        // nothing is left beside it
        QCOMPARE(QDir(place.root).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{ "target" });
    }

    void aNewFolderIsMade()
    {
        QTemporaryDir dir;
        QVERIFY(pack(dir.filePath("a.zip"), { { "a.txt", "a" } }));
        QVERIFY(MMCZip::extractDir(dir.filePath("a.zip"), dir.filePath("root/x/y")));
        QCOMPARE(tree(dir.filePath("root")), QStringList({ "x", "x/y", "x/y/a.txt" }));
    }

    void hostileOnesChangeNothing_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QList<Item>>("items");
        const Item good{ "good.txt", "good" };
        QTest::newRow("up") << "a.zip" << QList<Item>{ good, { "../up.txt", "x" } };
        QTest::newRow("up later") << "a.zip" << QList<Item>{ good, { "a/../../up.txt", "x" } };
        QTest::newRow("up in a tar") << "a.tar.gz" << QList<Item>{ good, { "../up.txt", "x" } };
        QTest::newRow("a link out") << "a.zip" << QList<Item>{ good, symLink("l", "../..") };
        QTest::newRow("a link in") << "a.zip" << QList<Item>{ good, symLink("l", "good.txt") };
        QTest::newRow("a link and a file through it") << "a.tar.gz" << QList<Item>{ good, symLink("l", ".."), { "l/through.txt", "x" } };
        QTest::newRow("a hard link out") << "a.tar.gz" << QList<Item>{ good, hardLink("l", "../../a.tar.gz") };
        QTest::newRow("a hard link in") << "a.tar.gz" << QList<Item>{ good, hardLink("l", "good.txt") };
        QTest::newRow("a pipe") << "a.tar.gz" << QList<Item>{ good, { "pipe", {}, AE_IFIFO } };
        QTest::newRow("the same twice") << "a.zip" << QList<Item>{ good, { "good.txt", "other" } };
        QTest::newRow("two that become one") << "a.zip" << QList<Item>{ { "a\x07.txt", "1" }, { "a-.txt", "2" } };
        QTest::newRow("a file that is a folder") << "a.zip" << QList<Item>{ { "a", "1" }, { "a/b", "2" } };
    }
    void hostileOnesChangeNothing()
    {
        QFETCH(QString, name);
        QFETCH(QList<Item>, items);
        Place place;
        QVERIFY(pack(place.archive(name), items));
        // nobody says who made it
        const auto done = MMCZip::extractDir(place.archive(name), place.target);
        QVERIFY(!done);
        QVERIFY(!done.error().isEmpty());
        QVERIFY2(place.untouched(), qPrintable(tree(place.root).join(' ')));
    }

    void absoluteAndDriveNamesLandInside()
    {
        Place place;
        QVERIFY(pack(place.archive(), { { "/abs/a.txt", "a" }, { "C:/drive.txt", "b" }, { "x.txt:stream", "c" }, { "aux.txt", "d" } }));
        const auto files = MMCZip::extractDir(place.archive(), place.target);
        QVERIFY2(files, qPrintable(files ? QString() : files.error()));
        QCOMPARE(files->size(), 4);
        for (const QString& path : *files) {
            QVERIFY(QDir::cleanPath(path).startsWith(place.target + '/'));
            QVERIFY(QFileInfo(path).isFile());
        }
        QCOMPARE(read(place.target + "/abs/a.txt"), QByteArray("a"));
        QCOMPARE(QDir(place.root).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{ "target" });
    }

    void aSizeThatLiesIsRefused_data()
    {
        QTest::addColumn<int>("size");
        QTest::newRow("less than there is") << 10;
        QTest::newRow("more than there is") << 100'000;
    }
    void aSizeThatLiesIsRefused()
    {
        QFETCH(int, size);
        Place place;
        QVERIFY(pack(place.archive(), { { "a.txt", QByteArray(5000, 'a') } }));
        QByteArray zip = read(place.archive());
        // the stated size in the zip's own list of contents
        const qsizetype at = zip.indexOf(QByteArray("PK\x01\x02"));
        QVERIFY(at > 0);
        for (int i = 0; i < 4; i++)
            zip[at + 24 + i] = static_cast<char>((size >> (8 * i)) & 0xff);
        QVERIFY(write(place.archive(), zip));
        QVERIFY(!MMCZip::extractDir(place.archive(), place.target));
        QVERIFY(place.untouched());
    }

    void aCutOffArchiveIsNotTakenForAWholeOne_data()
    {
        QTest::addColumn<QString>("name");
        QTest::newRow("zip") << "a.zip";
        QTest::newRow("tar") << "a.tar.gz";
    }
    void aCutOffArchiveIsNotTakenForAWholeOne()
    {
        QFETCH(QString, name);
        Place place;
        QVERIFY(pack(place.archive(name), { { "a.txt", "a" }, { "b.bin", noise() }, { "c.txt", "c" } }));
        const QByteArray whole = read(place.archive(name));
        QVERIFY(write(place.archive(name), whole.left(whole.size() / 2)));
        QVERIFY(!MMCZip::extractDir(place.archive(name), place.target));
        QVERIFY(place.untouched());
        QVERIFY(write(place.archive(name), "this is no archive"));
        QVERIFY(!MMCZip::extractDir(place.archive(name), place.target));
        QVERIFY(place.untouched());
    }

    void javasLinksStillWork()
    {
        QTemporaryDir dir;
        const QString archive = dir.filePath("jdk.tar.gz");
        QVERIFY(pack(archive, { { "jdk/", {}, AE_IFDIR }, { "jdk/lib/a.so", "library" }, hardLink("jdk/lib/copy.so", "jdk/lib/a.so") }));
        QVERIFY(MMCZip::extractDir(archive, "jdk", dir.filePath("java"), Source::Java));
        QCOMPARE(read(dir.filePath("java/lib/copy.so")), QByteArray("library"));

#ifndef Q_OS_WIN  // where it takes a right to make them, and no Java has any
        const QString linked = dir.filePath("linked.tar.gz");
        QVERIFY(pack(linked, { symLink("jdk/lib/server/a.so", "../a.so"), { "jdk/lib/a.so", "library" } }));
        QVERIFY(MMCZip::extractDir(linked, "jdk", dir.filePath("linked"), Source::Java));
        const QFileInfo link(dir.filePath("linked/lib/server/a.so"));
        QVERIFY(link.isSymbolicLink());
        QCOMPARE(read(link.filePath()), QByteArray("library"));
#endif
        const QString out = dir.filePath("out.tar.gz");
        QVERIFY(pack(out, { { "jdk/a", "a" }, symLink("jdk/b", "../../out.tar.gz") }));
        QVERIFY(!MMCZip::extractDir(out, "jdk", dir.filePath("bad"), Source::Java));
        QVERIFY(!QFileInfo::exists(dir.filePath("bad")));
    }

    void oneFileGoesWhereItIsWanted()
    {
        Place place;
        QVERIFY(pack(place.archive(), { { "in/a.txt", "a" }, { "in/b.txt", "b" } }));
        QVERIFY(MMCZip::extractFile(place.archive(), "in/b.txt", place.target + "/other.txt"));
        QCOMPARE(tree(place.target), QStringList({ "mine.txt", "other.txt" }));
        QCOMPARE(read(place.target + "/other.txt"), QByteArray("b"));
        QVERIFY(!MMCZip::extractFile(place.archive(), "in/c.txt", place.target + "/c.txt"));
    }

    void entriesCanBeRenamedAndLeftOut()
    {
        Place place;
        QVERIFY(pack(place.archive(), { { "META-INF/x.SF", "s" }, { "libgl.jnilib", "n" } }));
        MMCZip::UnpackJob job;
        job.archive = place.archive();
        job.target = place.target;
        job.rename = [](const QString& path) { return path.startsWith("META-INF") ? QString() : QString(path).replace(".jnilib", ".dylib"); };
        QVERIFY(MMCZip::unpack(job));
        QCOMPARE(tree(place.target), QStringList({ "libgl.dylib", "mine.txt" }));
    }

    void stoppingChangesNothing()
    {
        Place place;
        QVERIFY(pack(place.archive(), { { "a.txt", "a" }, { "b.txt", "b" } }));
        MMCZip::UnpackJob job;
        job.archive = place.archive();
        job.target = place.target;
        job.step = [](qint64 done, qint64, const QString&) { return done < 2; };
        QVERIFY(!MMCZip::unpack(job));
        QVERIFY(place.untouched());
    }

    void oneFileThatCannotBeReplacedKeepsThemAll()
    {
        Place place;
        QVERIFY(write(place.target + "/a.txt", "mine"));
        QVERIFY(write(place.target + "/sub/b.txt", "mine"));
        QVERIFY(pack(place.archive(), { { "a.txt", "theirs" }, { "new.txt", "theirs" }, { "sub/b.txt", "theirs" } }));
        const QStringList before = tree(place.root);
        {
            const Held held(place.target + "/sub/b.txt");
            if (!held.isValid())
                QSKIP("nothing can be kept from this user");
            QVERIFY(!MMCZip::extractDir(place.archive(), place.target));
        }
        QCOMPARE(tree(place.root), before);
        QCOMPARE(read(place.target + "/a.txt"), QByteArray("mine"));
        QCOMPARE(read(place.target + "/sub/b.txt"), QByteArray("mine"));
    }

    // ---- worlds

    void aRestoreBringsTheWorldBackAndKeepsTheOther()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath("instance");
        const QString saves = root + "/minecraft/saves";
        QVERIFY(write(saves + "/World/level.dat", "first"));
        QString error;
        QVERIFY2(WorldBackup::backupOneWorld(root, saves + "/World", 3, &error), qPrintable(error));
        const QString first = WorldBackup::listBackups(root, "World").first().absoluteFilePath();
        QVERIFY(write(saves + "/World/level.dat", "second"));
        QVERIFY(write(saves + "/World/region/r.0.0.mca", "built since"));
        {
            QFile changed(saves + "/World/level.dat");
            QVERIFY(changed.open(QIODevice::ReadWrite));
            QVERIFY(changed.setFileTime(QDateTime::currentDateTime().addSecs(5), QFileDevice::FileModificationTime));
        }
        QVERIFY2(WorldBackup::restoreBackup(root, saves, "World", first, &error), qPrintable(error));
        QCOMPARE(tree(saves), QStringList({ "World", "World/level.dat" }));
        QCOMPARE(read(saves + "/World/level.dat"), QByteArray("first"));

        // and what was there before the restore is a backup of its own
        const auto backups = WorldBackup::listBackups(root, "World");
        QCOMPARE(backups.size(), 2);
        const QString second = backups.at(0).absoluteFilePath() == first ? backups.at(1).absoluteFilePath() : backups.at(0).absoluteFilePath();
        QVERIFY(MMCZip::extractDir(second, dir.filePath("look")));
        QCOMPARE(read(dir.filePath("look/World/level.dat")), QByteArray("second"));
        QCOMPARE(read(dir.filePath("look/World/region/r.0.0.mca")), QByteArray("built since"));
    }

    void aRestoredWorldGetsABackupOfItsOwn()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath("instance");
        const QString saves = root + "/minecraft/saves";
        const QString level = saves + "/World/level.dat";
        const auto played = [&level](const QByteArray& data, int secondsAgo) {
            if (!write(level, data))
                return false;
            QFile file(level);
            return file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime::currentDateTime().addSecs(-secondsAgo), QFileDevice::FileModificationTime);
        };
        const auto count = [&root] { return WorldBackup::listBackups(root, "World").size(); };
        QString error;
        QVERIFY(played("first", 3600));
        QVERIFY2(WorldBackup::backupOneWorld(root, saves + "/World", 3, &error, "manual"), qPrintable(error));
        const QString first = WorldBackup::listBackups(root, "World").first().absoluteFilePath();
        // It is older than the next backup by its dates only.
        QFile zip(first);
        QVERIFY(zip.open(QIODevice::ReadWrite) && zip.setFileTime(QDateTime::currentDateTime().addSecs(-3000), QFileDevice::FileModificationTime));
        zip.close();
        QVERIFY(played("second", 600));
        QVERIFY2(WorldBackup::restoreBackup(root, saves, "World", first, &error), qPrintable(error));
        QCOMPARE(count(), 2);
        // Again, with nothing done to it: what is there is in the first backup already.
        QVERIFY2(WorldBackup::restoreBackup(root, saves, "World", first, &error), qPrintable(error));
        QCOMPARE(count(), 2);
        // The newest backup is the world that was thrown away. The next one is of the world there is.
        QCOMPARE(WorldBackup::backupChangedWorlds(root, saves, 5).backedUp, 1);
        QCOMPARE(WorldBackup::backupChangedWorlds(root, saves, 5).skipped, 1);
        QVERIFY(MMCZip::extractDir(WorldBackup::listBackups(root, "World").first().absoluteFilePath(), dir.filePath("look")));
        QCOMPARE(read(dir.filePath("look/World/level.dat")), QByteArray("first"));
    }

    // Before a search for a broken mod: every world has a copy that the backups before each launch do not push out.
    void aSearchForABrokenModHasACopyOfEveryWorld()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath("instance");
        const QString saves = root + "/minecraft/saves";
        QVERIFY(write(saves + "/One/level.dat", "one"));
        QVERIFY(write(saves + "/Two/level.dat", "two"));
        QVERIFY(write(saves + "/no world/notes.txt", "not one"));
        // Both a moment old, so a backup made now is newer than they are.
        for (const char* world : { "/One/level.dat", "/Two/level.dat" }) {
            QFile level(saves + world);
            QVERIFY(level.open(QIODevice::ReadWrite));
            QVERIFY(level.setFileTime(QDateTime::currentDateTime().addSecs(-60), QFileDevice::FileModificationTime));
        }
        // One already has a backup from the last launch: that one is taken, under a name that stays.
        QString error;
        QVERIFY2(WorldBackup::backupOneWorld(root, saves + "/One", 1, &error), qPrintable(error));

        QList<int> steps;
        auto done = WorldBackup::backupForHunt(root, saves, [&steps](int at, int of) {
            steps << at << of;
            return true;
        });
        QCOMPARE(done.error, QString());
        QCOMPARE(done.worlds, 2);
        QCOMPARE(done.copied, 1);
        QCOMPARE(steps, QList<int>({ 1, 1 }));
        for (const QString& world : { QStringLiteral("One"), QStringLiteral("Two") }) {
            const auto backups = WorldBackup::listBackups(root, world);
            QCOMPARE(backups.size(), 1);
            QVERIFY(backups.first().fileName().endsWith("-hunt.zip"));
        }

        // Nothing changed: nothing is made twice.
        done = WorldBackup::backupForHunt(root, saves);
        QCOMPARE(done.copied, 0);
        QCOMPARE(WorldBackup::listBackups(root, "Two").size(), 1);

        // The backups before the launches of the tests leave it alone.
        for (int i = 0; i < 3; i++)
            QVERIFY(WorldBackup::backupOneWorld(root, saves + "/Two", 1));
        const auto left = WorldBackup::listBackups(root, "Two");
        QCOMPARE(std::count_if(left.begin(), left.end(), [](const QFileInfo& zip) { return zip.fileName().endsWith("-hunt.zip"); }), 1);

        // Stopped before the first one: said so, and nothing was made.
        QVERIFY(write(saves + "/Three/level.dat", "three"));
        done = WorldBackup::backupForHunt(root, saves, [](int, int) { return false; });
        QVERIFY(done.stopped);
        QCOMPARE(WorldBackup::listBackups(root, "Three").size(), 0);
    }

    void aRestoreThatFailsLeavesTheWorld_data()
    {
        QTest::addColumn<QByteArray>("backup");
        QTest::newRow("no archive") << QByteArray("this is no archive");
        QTest::newRow("cut off") << QByteArray("cut");
        QTest::newRow("no world in it") << QByteArray();
    }
    void aRestoreThatFailsLeavesTheWorld()
    {
        QFETCH(QByteArray, backup);
        QTemporaryDir dir;
        const QString saves = dir.filePath("instance/minecraft/saves");
        const QString zip = dir.filePath("backup.zip");
        QVERIFY(write(saves + "/World/level.dat", "mine"));
        if (backup.isEmpty()) {
            QVERIFY(pack(zip, { { "readme.txt", "no world" } }));
        } else if (backup == "cut") {
            QVERIFY(pack(zip, { { "World/level.dat", "theirs" }, { "World/region/r.0.0.mca", noise() } }));
            const QByteArray whole = read(zip);
            QVERIFY(write(zip, whole.left(whole.size() / 2)));
        } else {
            QVERIFY(write(zip, backup));
        }
        QString error;
        QVERIFY(!WorldBackup::restoreBackup(dir.filePath("instance"), saves, "World", zip, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(tree(saves), QStringList({ "World", "World/level.dat" }));
        QCOMPARE(read(saves + "/World/level.dat"), QByteArray("mine"));
    }

    void aWorldInUseIsNotReplaced()
    {
#ifndef Q_OS_WIN
        QSKIP("only Windows keeps a folder in place while a file in it is open");
#else
        QTemporaryDir dir;
        const QString saves = dir.filePath("instance/minecraft/saves");
        QVERIFY(write(saves + "/World/level.dat", "mine"));
        QVERIFY(pack(dir.filePath("b.zip"), { { "World/level.dat", "theirs" } }));
        const Held held(saves + "/World/level.dat");
        QVERIFY(held.isValid());
        QString error;
        QVERIFY(!WorldBackup::restoreBackup(dir.filePath("instance"), saves, "World", dir.filePath("b.zip"), &error));
        QCOMPARE(tree(saves), QStringList({ "World", "World/level.dat" }));
        QCOMPARE(read(saves + "/World/level.dat"), QByteArray("mine"));
#endif
    }

    void anOldBackupWithALinkIsStillRestored()
    {
        QTemporaryDir dir;
        const QString saves = dir.filePath("instance/minecraft/saves");
        QVERIFY(QDir().mkpath(saves));
        QVERIFY(pack(dir.filePath("b.zip"), { { "World/level.dat", "world" }, symLink("World/datapacks", "/somewhere/else") }));
        QString error;
        QVERIFY2(WorldBackup::restoreBackup(dir.filePath("instance"), saves, "World", dir.filePath("b.zip"), &error), qPrintable(error));
        QCOMPARE(tree(saves), QStringList({ "World", "World/level.dat" }));
    }

    void aBackupHoldsWhatALinkLeadsTo()
    {
#ifdef Q_OS_WIN
        QSKIP("making a link takes a right on Windows");
#else
        QTemporaryDir dir;
        const QString world = dir.filePath("instance/minecraft/saves/World");
        QVERIFY(write(world + "/level.dat", "world"));
        QVERIFY(write(dir.filePath("packs/p.zip"), "pack"));
        QVERIFY(QFile::link(dir.filePath("packs"), world + "/datapacks"));
        // a circle ends
        QVERIFY(QFile::link(world, world + "/again"));
        QVERIFY(WorldBackup::backupOneWorld(dir.filePath("instance"), world, 3));
        const QString zip = WorldBackup::listBackups(dir.filePath("instance"), "World").first().absoluteFilePath();
        QVERIFY(MMCZip::extractDir(zip, dir.filePath("look")));
        QCOMPARE(read(dir.filePath("look/World/datapacks/p.zip")), QByteArray("pack"));
        QVERIFY(!QFileInfo::exists(dir.filePath("look/World/again")));
#endif
    }

    // ---- after a crash

    void cutOffBeforeTheNewWorldWasIn()
    {
        QTemporaryDir dir;
        const QString root = leftover(dir.path(), swapPlan());
        QVERIFY(write(root + "/new/World/level.dat", "restored"));
        QVERIFY(write(root + "/old/World/level.dat", "before"));
        QVERIFY(WorldBackup::needsSettling(dir.path()));
        WorldBackup::settle(dir.path());
        QCOMPARE(tree(dir.path()), QStringList({ "World", "World/level.dat" }));
        QCOMPARE(read(dir.filePath("World/level.dat")), QByteArray("restored"));
        QVERIFY(!WorldBackup::needsSettling(dir.path()));
    }

    void cutOffWithOnlyTheOldWorldLeft()
    {
        QTemporaryDir dir;
        const QString root = leftover(dir.path(), swapPlan());
        QVERIFY(write(root + "/old/World/level.dat", "before"));
        WorldBackup::settle(dir.path());
        QCOMPARE(tree(dir.path()), QStringList({ "World", "World/level.dat" }));
        QCOMPARE(read(dir.filePath("World/level.dat")), QByteArray("before"));
    }

    void cutOffBeforeAnythingWasMoved()
    {
        for (const QJsonObject& plan : { QJsonObject(), swapPlan() }) {
            QTemporaryDir dir;
            const QString root = leftover(dir.path(), plan);
            QVERIFY(write(root + "/new/World/level.dat", "half"));
            QVERIFY(write(dir.filePath("World/level.dat"), "mine"));
            WorldBackup::settle(dir.path());
            QCOMPARE(tree(dir.path()), QStringList({ "World", "World/level.dat" }));
            QCOMPARE(read(dir.filePath("World/level.dat")), QByteArray("mine"));
        }
    }

    void theOnlyCopyIsNeverThrownAway()
    {
        QTemporaryDir dir;
        // a plan nobody can read, or one that points elsewhere
        const QString root = leftover(dir.path(), { { "format", 1 }, { "from", "World" }, { "name", "../World" } });
        QVERIFY(write(root + "/old/World/level.dat", "before"));
        WorldBackup::settle(dir.path());
        QCOMPARE(read(root + "/old/World/level.dat"), QByteArray("before"));
    }

    void whatSomebodyIsWorkingOnIsLeftAlone()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath(".portal-unpack-abc123");
        QVERIFY(write(root + "/new/World/level.dat", "half"));
        QLockFile lock(root + "/lock");
        QVERIFY(lock.tryLock(0));
        WorldBackup::settle(dir.path());
        QCOMPARE(read(root + "/new/World/level.dat"), QByteArray("half"));
    }

    void aMergeThatWasCutOffIsFinished()
    {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("target/a.txt"), "new"));
        QVERIFY(write(dir.filePath("target/b.txt"), "old"));
        const QString root = leftover(dir.path(), { { "format", 1 }, { "from", "" }, { "name", "target" }, { "files", QJsonArray{ "a.txt", "b.txt", "sub/c.txt", "d.txt" } } });
        QVERIFY(write(root + "/old/a.txt", "old"));
        QVERIFY(write(root + "/new/b.txt", "new"));
        QVERIFY(write(root + "/new/sub/c.txt", "new"));
        QVERIFY(write(root + "/new/d.txt", "new"));
        // the player worked on this one after the crash
        QVERIFY(write(dir.filePath("target/d.txt"), "mine"));
        {
            QFile later(dir.filePath("target/d.txt"));
            QVERIFY(later.open(QIODevice::ReadWrite));
            QVERIFY(later.setFileTime(QDateTime::currentDateTime().addSecs(60), QFileDevice::FileModificationTime));
        }
        MMCZip::Staging::settle(dir.path());
        QCOMPARE(tree(dir.path()), QStringList({ "target", "target/a.txt", "target/b.txt", "target/d.txt", "target/sub", "target/sub/c.txt" }));
        QCOMPARE(read(dir.filePath("target/a.txt")), QByteArray("new"));
        QCOMPARE(read(dir.filePath("target/b.txt")), QByteArray("new"));
        QCOMPARE(read(dir.filePath("target/sub/c.txt")), QByteArray("new"));
        QCOMPARE(read(dir.filePath("target/d.txt")), QByteArray("mine"));
    }

    // Minecraft made a new world of that name before Portal came back to it. Both are worlds, so both are in the list.
    void theWorldFromBeforeGoesBesideANewOne()
    {
        QTemporaryDir dir;
        const QString root = leftover(dir.path(), swapPlan());
        QVERIFY(write(root + "/new/World/level.dat", "restored"));
        QVERIFY(write(root + "/old/World/level.dat", "before"));
        QVERIFY(write(dir.filePath("World/level.dat"), "since"));
        QVERIFY(write(dir.filePath("World (2)/level.dat"), "another"));
        WorldBackup::settle(dir.path());
        QCOMPARE(read(dir.filePath("World/level.dat")), QByteArray("since"));
        QCOMPARE(read(dir.filePath("World (2)/level.dat")), QByteArray("another"));
        QCOMPARE(read(dir.filePath("World (3)/level.dat")), QByteArray("before"));
        QVERIFY(!WorldBackup::needsSettling(dir.path()));
    }
};

QTEST_GUILESS_MAIN(UnpackTest)

#include "Unpack_test.moc"
