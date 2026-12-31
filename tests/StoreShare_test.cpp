// SPDX-License-Identifier: GPL-3.0-only
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>
#include <filesystem>

#include "FileSystem.h"
#include "net/ContentCache.h"
#include "store/StoreFiles.h"
#include "store/StoreGuard.h"
#include "store/StoreTakeIn.h"

// The shared mod store end to end on real files: every way a file arrives ends as one copy on
// disk (proved by file id), what nothing uses is let go, and a take-in that is stopped midway
// leaves every instance whole and finishes the next time.
class StoreShareTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_case = 0;
    QString m_root;  // a fresh data folder per test

    static QString write(const QString& path, const QByteArray& bytes)
    {
        if (!FS::ensureFilePathExists(path))
            return {};
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return {};
        f.write(bytes);
        return path;
    }
    static QByteArray read(const QString& path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static QString sha1(const QByteArray& bytes) { return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex()); }
    static PortalSettings::FileKey key(const QString& path)
    {
        const auto id = PortalSettings::identityOf(path);
        return id ? id->key : PortalSettings::FileKey{};
    }
    static quint32 links(const QString& path)
    {
        const auto id = PortalSettings::identityOf(path);
        return id ? id->links : 0;
    }
    QString at(const QString& relative) const { return QDir(m_root).filePath(relative); }
    QString mods(const QString& instance) const { return at("instances/" + instance + "/minecraft/mods"); }
    StoreTakeIn::Instance instance(const QString& name) const { return { name, at("instances/" + name) }; }
    QStringList entries() const { return QDir(ContentCache::folder()).entryList({ "sha1-*" }, QDir::Files); }

    // Everything under the instances as relative path -> bytes, for "byte for byte what it was".
    QHash<QString, QByteArray> snapshot() const
    {
        QHash<QString, QByteArray> out;
        QDirIterator it(at("instances"), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            out.insert(QDir(at("instances")).relativeFilePath(path), read(path));
        }
        return out;
    }

   private slots:
    void initTestCase() { QVERIFY(m_dir.isValid()); }

    void init()
    {
        m_root = QDir(m_dir.path()).filePath(QString::number(++m_case));
        QVERIFY(QDir().mkpath(m_root));
        ContentCache::setFolder(QDir(m_root).filePath("cache/content"));
        ContentCache::setInstanceFolders({ at("instances") });
    }
    void cleanupTestCase() { ContentCache::setFolder({}); }

    // ---- Arrivals

    // Discover installs, mod updates, pack installs and shared sync all go find, deploy, store.
    void installsLinkFromTheStore()
    {
        const QByteArray bytes = QByteArrayLiteral("sodium build 1");
        const QString hash = sha1(bytes);
        // The first instance downloads it.
        const QString first = write(mods("A") + "/sodium.jar", bytes);
        QVERIFY(ContentCache::find("sha1", hash).isEmpty());
        ContentCache::store("sha1", hash, first);
        // The second finds it and gets a name of the same copy.
        const QString entry = ContentCache::find("sha1", hash);
        QVERIFY(!entry.isEmpty());
        QVERIFY(ContentCache::deploy(entry, mods("B") + "/sodium.jar", "sha1", hash));
        QVERIFY(key(mods("A") + "/sodium.jar") == key(mods("B") + "/sodium.jar"));
        QVERIFY(key(entry) == key(first));
        QCOMPARE(links(entry), 3u);
        QCOMPARE(entries().size(), 1);
    }

    // Packs hand over SHA-512 (Modrinth) or MD5 (CurseForge); the store keeps one entry per file.
    void otherHashesFindTheSameEntry()
    {
        const QByteArray bytes = QByteArrayLiteral("a mod from a modrinth pack");
        const QString sha512 = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha512).toHex());
        const QString md5 = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Md5).toHex());
        ContentCache::store("sha512", sha512, write(mods("Pack") + "/m.jar", bytes));
        ContentCache::store("md5", md5, write(mods("Flame") + "/m.jar", bytes));
        QCOMPARE(entries().size(), 1);
        QVERIFY(key(mods("Pack") + "/m.jar") == key(mods("Flame") + "/m.jar"));
        QCOMPARE(ContentCache::find("md5", md5), ContentCache::find("sha1", sha1(bytes)));
        // A file handed over under a hash it does not have is never handed out under that hash.
        const QString wrong(128, 'a');
        ContentCache::store("sha512", wrong, write(mods("Bad") + "/x.jar", QByteArrayLiteral("not what it says")));
        const QString found = ContentCache::find("sha512", wrong);
        QVERIFY(!ContentCache::deploy(found, mods("C") + "/x.jar", "sha512", wrong));
        QVERIFY(!QFile::exists(mods("C") + "/x.jar"));
        QVERIFY(ContentCache::find("sha512", wrong).isEmpty());
        // The file itself is fine under its own name.
        QVERIFY(QFile::exists(found));
    }

    // A file dropped on the window, copied in by hand, an import from a zip or another launcher, a
    // whole instance duplicated: bytes of their own at first, one copy after the take-in.
    void handCopiesImportsAndDuplicatesAreTakenIn()
    {
        const QByteArray jei = QByteArrayLiteral("jei, as it came in a zip");
        const QByteArray pack = QByteArrayLiteral("faithful resource pack zip bytes");
        write(mods("Imported") + "/jei.jar", jei);
        write(at("instances/Imported/minecraft/resourcepacks/faithful.zip"), pack);
        write(at("instances/Imported/minecraft/config/jei.toml"), QByteArrayLiteral("never stored"));
        // The duplicate, made by copying bytes as Explorer or the copy dialog would.
        QVERIFY(FS::copy(at("instances/Imported"), at("instances/Copy"))());
        // And a hand copy into a third.
        QVERIFY(FS::ensureFolderPathExists(mods("Hand")));
        QVERIFY(QFile::copy(mods("Imported") + "/jei.jar", mods("Hand") + "/jei.jar"));
        const auto before = snapshot();

        const auto report = StoreTakeIn::takeIn({ instance("Imported"), instance("Copy"), instance("Hand") }, {});
        QCOMPARE(report.added, 2);
        QCOMPARE(report.linked, 3);
        QCOMPARE(report.bytesFreed, qint64(jei.size() * 2 + pack.size()));
        QVERIFY(key(mods("Imported") + "/jei.jar") == key(mods("Copy") + "/jei.jar"));
        QVERIFY(key(mods("Imported") + "/jei.jar") == key(mods("Hand") + "/jei.jar"));
        QVERIFY(key(at("instances/Imported/minecraft/resourcepacks/faithful.zip")) == key(at("instances/Copy/minecraft/resourcepacks/faithful.zip")));
        // Configs stay their own.
        QVERIFY(!(key(at("instances/Imported/minecraft/config/jei.toml")) == key(at("instances/Copy/minecraft/config/jei.toml"))));
        QCOMPARE(snapshot(), before);

        // A second pass finds nothing to do and reads nothing.
        const auto again = StoreTakeIn::takeIn({ instance("Imported"), instance("Copy"), instance("Hand") }, {});
        QCOMPARE(again.linked + again.added, 0);
        QCOMPARE(again.hashed, 0);
        QCOMPARE(again.shared, 5);
    }

    // A server made from an instance and a copy put aside before a repair hold the same jars again.
    void whatLiesBesideTheGameSharesToo()
    {
        const QByteArray jei = QByteArrayLiteral("jei, in the game, on the server and in a copy");
        const QString game = write(mods("A") + "/jei.jar", jei);
        const QStringList copies = { write(at("instances/A/server-pack/mods/jei.jar"), jei), write(at("instances/A/server-pack/upload/mods/jei.jar"), jei),
                                     write(at("instances/A/backups/before-repair/minecraft/mods/jei.jar"), jei) };
        // None of these is a mods folder of the player's.
        const QStringList others = { write(at("instances/A/server-pack/libraries/cpw/mods/jei.jar"), jei), write(at("instances/A/server-pack/kubejs/mods/jei.jar"), jei),
                                     write(at("instances/A/.hidden/x/mods/jei.jar"), jei), write(at("instances/A/server-pack/jei.jar"), jei) };
        const auto before = snapshot();
        const auto report = StoreTakeIn::takeIn({ instance("A") }, {});
        QCOMPARE(report.added, 1);
        QCOMPARE(report.linked, 3);
        for (const QString& copy : copies)
            QVERIFY2(key(copy) == key(game), qPrintable(copy));
        for (const QString& other : others)
            QVERIFY2(!(key(other) == key(game)), qPrintable(other));
        QCOMPARE(snapshot(), before);

        // The copy put aside holds the file, and is not somebody using it.
        QVERIFY(QFile::remove(game) && QFile::remove(copies.at(0)) && QFile::remove(copies.at(1)));
        const auto usage = StoreTakeIn::usage({ instance("A") });
        QCOMPARE(usage.heldByBackups, qint64(jei.size()));
        QVERIFY(!usage.instances.contains("A"));
    }

    // A pack update applies the new files over the instance: the stored copy behind the old one
    // is never written into, and the new file arrives as a name, never as an in-place write.
    void packUpdateReplacesNeverWritesThrough()
    {
        const QByteArray v1 = QByteArrayLiteral("library 1.0");
        const QString a = write(mods("A") + "/lib.jar", v1);
        ContentCache::store("sha1", sha1(v1), a);
        QVERIFY(ContentCache::deploy(ContentCache::find("sha1", sha1(v1)), mods("B") + "/lib.jar", "sha1", sha1(v1)));
        write(at("staging/minecraft/mods/lib.jar"), QByteArrayLiteral("library 2.0, same name"));
        QVERIFY(FS::overrideFolder(at("instances/A"), at("staging")));
        QCOMPARE(read(mods("A") + "/lib.jar"), QByteArrayLiteral("library 2.0, same name"));
        QCOMPARE(read(mods("B") + "/lib.jar"), v1);
        QCOMPARE(read(ContentCache::find("sha1", sha1(v1))), v1);
    }

    // Restoring from the recycle bin or an undo moves the file back: it is still a name of the stored copy.
    void undoKeepsTheLink()
    {
        const QByteArray bytes = QByteArrayLiteral("a mod that was removed and brought back");
        const QString a = write(mods("A") + "/m.jar", bytes);
        ContentCache::store("sha1", sha1(bytes), a);
        const QString entry = ContentCache::find("sha1", sha1(bytes));
        QVERIFY(FS::move(a, at("bin/m.jar")));
        // In the bin it still holds the entry: an undo may bring it back.
        StoreTakeIn::sweep(nullptr, 0);
        QVERIFY(QFile::exists(entry));
        QVERIFY(FS::move(at("bin/m.jar"), a));
        QVERIFY(key(a) == key(entry));
    }

    // ---- Updates and letting go

    // One instance updates while another stays on the old version: both versions are stored. When the
    // last instance lets go of the old one, it leaves the store.
    void updateKeepsOldVersionUntilTheLastUserGoes()
    {
        const QByteArray v1 = QByteArrayLiteral("create 0.5");
        const QByteArray v2 = QByteArrayLiteral("create 6.0");
        ContentCache::store("sha1", sha1(v1), write(mods("A") + "/create-0.5.jar", v1));
        QVERIFY(ContentCache::deploy(ContentCache::find("sha1", sha1(v1)), mods("B") + "/create-0.5.jar", "sha1", sha1(v1)));

        // A updates: the new file arrives, the old one goes to the bin (where an undo can find it).
        ContentCache::store("sha1", sha1(v2), write(mods("A") + "/create-6.0.jar", v2));
        QVERIFY(FS::move(mods("A") + "/create-0.5.jar", at("bin/create-0.5.jar")));
        StoreTakeIn::sweep(nullptr, 0);
        QCOMPARE(entries().size(), 2);

        // The bin is emptied: B still uses 0.5.
        QVERIFY(QFile::remove(at("bin/create-0.5.jar")));
        StoreTakeIn::sweep(nullptr, 0);
        QCOMPARE(entries().size(), 2);

        // B updates too, and the update is past undoing: 0.5 has no user left.
        QVERIFY(ContentCache::deploy(ContentCache::find("sha1", sha1(v2)), mods("B") + "/create-6.0.jar", "sha1", sha1(v2)));
        QVERIFY(QFile::remove(mods("B") + "/create-0.5.jar"));
        const auto swept = StoreTakeIn::sweep(nullptr, 0);
        QCOMPARE(swept.removed, 1);
        QCOMPARE(swept.bytes, qint64(v1.size()));
        QCOMPARE(entries(), QStringList{ "sha1-" + sha1(v2) });
        QVERIFY(key(mods("A") + "/create-6.0.jar") == key(mods("B") + "/create-6.0.jar"));
    }

    // An update followed at once by an undo: the old file is back from the bin, still shared.
    void updateThenUndo()
    {
        const QByteArray v1 = QByteArrayLiteral("iris 1.6");
        const QByteArray v2 = QByteArrayLiteral("iris 1.7");
        ContentCache::store("sha1", sha1(v1), write(mods("A") + "/iris-1.6.jar", v1));
        ContentCache::store("sha1", sha1(v2), write(mods("A") + "/iris-1.7.jar", v2));
        QVERIFY(FS::move(mods("A") + "/iris-1.6.jar", at("bin/iris-1.6.jar")));
        StoreTakeIn::sweep(nullptr, 0);
        // Undo: the new one goes to the bin, the old comes back.
        QVERIFY(FS::move(mods("A") + "/iris-1.7.jar", at("bin/iris-1.7.jar")));
        QVERIFY(FS::move(at("bin/iris-1.6.jar"), mods("A") + "/iris-1.6.jar"));
        StoreTakeIn::sweep(nullptr, 0);
        QCOMPARE(entries().size(), 2);
        QVERIFY(key(mods("A") + "/iris-1.6.jar") == key(ContentCache::find("sha1", sha1(v1))));
        // The bin is emptied: only 1.6 is left.
        QVERIFY(QFile::remove(at("bin/iris-1.7.jar")));
        StoreTakeIn::sweep(nullptr, 0);
        QCOMPARE(entries(), QStringList{ "sha1-" + sha1(v1) });
    }

    // Deleting an instance: what only it had leaves the store at the moment the delete can no
    // longer be undone; what others use stays.
    void deletingAnInstanceTakesItsOwnFiles()
    {
        const QByteArray shared = QByteArrayLiteral("fabric api");
        const QByteArray mine = QByteArrayLiteral("a mod only Old has");
        ContentCache::store("sha1", sha1(shared), write(mods("Old") + "/fabric-api.jar", shared));
        ContentCache::store("sha1", sha1(mine), write(mods("Old") + "/only.jar", mine));
        QVERIFY(ContentCache::deploy(ContentCache::find("sha1", sha1(shared)), mods("Keep") + "/fabric-api.jar", "sha1", sha1(shared)));

        const auto cost = StoreTakeIn::deleteCost(instance("Old"), { instance("Old"), instance("Keep") });
        QCOMPARE(cost.frees, qint64(mine.size()));
        QCOMPARE(cost.sharedBytes, qint64(shared.size()));
        QCOMPARE(cost.sharedFiles, 1);
        QCOMPARE(cost.otherInstances, 1);

        // To the recycle bin: nothing goes yet, it may come back.
        QVERIFY(FS::move(at("instances/Old"), at("bin/Old")));
        StoreTakeIn::sweep(nullptr, 0);
        QCOMPARE(entries().size(), 2);
        // Emptied: its own file goes, the shared one stays.
        QVERIFY(FS::deletePath(at("bin/Old")));
        const auto swept = StoreTakeIn::sweep(nullptr, 0);
        QCOMPARE(swept.removed, 1);
        QCOMPARE(entries(), QStringList{ "sha1-" + sha1(shared) });
        QCOMPARE(read(mods("Keep") + "/fabric-api.jar"), shared);
    }

    // The sweep leaves an entry just handed out alone: an install may be about to link it.
    void sweepWaitsForAnEntryJustFound()
    {
        const QByteArray bytes = QByteArrayLiteral("found a moment ago");
        const QString a = write(mods("A") + "/m.jar", bytes);
        ContentCache::store("sha1", sha1(bytes), a);
        QVERIFY(QFile::remove(a));
        const QString entry = ContentCache::find("sha1", sha1(bytes));
        StoreTakeIn::sweep(nullptr, 60 * 1000);
        QVERIFY(QFile::exists(entry));
        StoreTakeIn::sweep(nullptr, 0);
        QVERIFY(!QFile::exists(entry));
    }

    // ---- Who uses what

    void usageAddsUp()
    {
        const QByteArray common = QByteArray(1000, 'c');
        const QByteArray onlyA = QByteArray(300, 'a');
        const QByteArray held = QByteArray(70, 'h');
        for (const QString& name : { "A", "B", "C" })
            write(mods(name) + "/common.jar", common);
        write(mods("A") + "/only.jar", onlyA);
        // A good set of A keeps an old version no instance runs any more.
        write(at("instances/A/backups/good-sets/1/files/old.jar"), held);
        StoreTakeIn::takeIn({ instance("A"), instance("B"), instance("C") }, {});
        const auto usage = StoreTakeIn::usage({ instance("A"), instance("B"), instance("C") });
        QCOMPARE(usage.entries, 3);
        QCOMPARE(usage.storeBytes, qint64(1000 + 300 + 70));
        QCOMPARE(usage.sharedEntries, 1);
        QCOMPARE(usage.sharedBytes, qint64(1000));
        QCOMPARE(usage.savedBytes, qint64(2000));
        QCOMPARE(usage.instances.value("A").own, qint64(300));
        QCOMPARE(usage.instances.value("A").shared, qint64(1000));
        QCOMPARE(usage.instances.value("A").partners, 2);
        QCOMPARE(usage.heldByBackups, qint64(70));
        QCOMPARE(usage.unusedBytes, qint64(0));
        QCOMPARE(usage.alsoIn.value(QDir::cleanPath(mods("B") + "/common.jar").toLower()), 2);
        QCOMPARE(usage.alsoIn.value(QDir::cleanPath(mods("A") + "/only.jar").toLower()), 0);
    }

    // ---- Taking in a library, stopped midway

    void takeInStoppedMidwayResumesAndLosesNothing()
    {
        // Twenty instances of twenty mods each, drawn from a pool of sixty, so most files repeat.
        QList<QByteArray> pool;
        for (int i = 0; i < 60; i++) {
            QByteArray bytes(2000 + i * 37, Qt::Uninitialized);
            for (qsizetype b = 0; b < bytes.size(); b++)
                bytes[b] = static_cast<char>((b * 31 + i * 7) & 0xff);
            pool.append(bytes);
        }
        QList<StoreTakeIn::Instance> all;
        for (int n = 0; n < 20; n++) {
            const QString name = QStringLiteral("I%1").arg(n);
            for (int m = 0; m < 25; m++) {
                const int pick = (n * 7 + m * 3) % 60;
                write(mods(name) + QStringLiteral("/mod%1.jar").arg(pick), pool.at(pick));
            }
            all.append(instance(name));
        }
        // Leftovers of a run killed in the middle of a swap: one the journal knows, one it does not.
        write(mods("I0") + "/mod0.jar.store-swap", pool.at(0));
        write(mods("I1") + "/mod7.jar.store-swap", pool.at(7));
        write(QDir(ContentCache::folder()).filePath("store.journal"), ("S\t" + mods("I1") + "/mod7.jar.store-swap\n").toUtf8());
        const auto before = snapshot();

        // Stopped after the fifth instance, as a kill would.
        std::atomic_bool stop = false;
        StoreTakeIn::Options options;
        options.stop = &stop;
        options.progress = [&stop](const StoreTakeIn::Progress& p) {
            if (p.done >= 5)
                stop = true;
        };
        const auto first = StoreTakeIn::takeIn(all, options);
        QVERIFY(first.stopped);
        QVERIFY(first.leftovers >= 1);
        auto now = snapshot();
        // Every instance is byte for byte what it was, the leftover swaps aside.
        for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
            if (!it.key().endsWith(".store-swap"))
                QCOMPARE(now.value(it.key()), it.value());
        }

        const auto second = StoreTakeIn::takeIn(all, {});
        QVERIFY(!second.stopped);
        // What the first pass read is not read again.
        const int files = static_cast<int>(before.size()) - 2;
        QVERIFY(first.hashed > 0);
        QVERIFY(second.hashed <= files - first.hashed);
        now = snapshot();
        int compared = 0;
        for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
            if (it.key().endsWith(".store-swap")) {
                QVERIFY(!now.contains(it.key()));
                continue;
            }
            QCOMPARE(now.value(it.key()), it.value());
            compared++;
        }
        QCOMPARE(compared, files);
        // One copy per distinct mod, every instance file a name of it.
        QSet<PortalSettings::FileKey> keys;
        for (const auto& inst : all) {
            for (const QString& path : StoreTakeIn::contentFiles(inst.root))
                keys.insert(key(path));
        }
        QCOMPARE(keys.size(), entries().size());
        QVERIFY(entries().size() <= 60);
    }

    // An instance whose game is running is left alone: its jars are open.
    void runningInstanceIsLeftAlone()
    {
        const QByteArray bytes = QByteArrayLiteral("open in the game");
        write(mods("Playing") + "/m.jar", bytes);
        write(mods("Idle") + "/m.jar", bytes);
        StoreTakeIn::Options options;
        options.running = [](const QString& id) { return id == QLatin1String("Playing"); };
        const auto report = StoreTakeIn::takeIn({ instance("Playing"), instance("Idle") }, options);
        QCOMPARE(report.running, QStringList{ "Playing" });
        QCOMPARE(links(mods("Playing") + "/m.jar"), 1u);
        QCOMPARE(links(mods("Idle") + "/m.jar"), 2u);
    }

    // A game starting while a pass is under way: the pass stops at the next file and leaves the
    // disk to the game, and the next one carries on where it stopped.
    void aGameStartingPausesThePass()
    {
        for (int i = 0; i < 6; i++) {
            write(mods("A") + QStringLiteral("/m%1.jar").arg(i), QByteArray(500 + i, 'a' + i));
            write(mods("B") + QStringLiteral("/m%1.jar").arg(i), QByteArray(500 + i, 'a' + i));
        }
        int asked = 0;
        StoreTakeIn::Options options;
        options.yield = [&asked] { return ++asked > 4; };
        const auto first = StoreTakeIn::takeIn({ instance("A"), instance("B") }, options);
        QVERIFY(first.yielded);
        QCOMPARE(first.added, 4);
        const auto second = StoreTakeIn::takeIn({ instance("A"), instance("B") }, {});
        QVERIFY(!second.stopped);
        QCOMPARE(second.shared, 4);
        QCOMPARE(second.added + second.linked, 8);
        QVERIFY(key(mods("A") + "/m5.jar") == key(mods("B") + "/m5.jar"));
    }

    // A file held open the way a running game or a virus scanner holds it: left as it is, no swap
    // name left behind, and taken in once it is let go.
    void aFileHeldOpenWaitsItsTurn()
    {
        const QByteArray bytes = QByteArrayLiteral("held open by something");
        ContentCache::store("sha1", sha1(bytes), write(mods("A") + "/m.jar", bytes));
        const QString held = write(mods("B") + "/m.jar", bytes);
        {
            QFile open(held);
            QVERIFY(open.open(QIODevice::ReadOnly));
            const auto result = ContentCache::adopt(held, sha1(bytes));
#ifdef Q_OS_WIN
            // Windows will not rename over a file something has open.
            QCOMPARE(result.what, ContentCache::Adoption::Busy);
#else
            // Elsewhere a name can be swapped under an open file: whoever has it open keeps
            // reading the bytes it opened, so there is nothing to wait for.
            QCOMPARE(result.what, ContentCache::Adoption::Linked);
            QCOMPARE(open.readAll(), bytes);
#endif
            QVERIFY(!QFile::exists(StoreFiles::swapName(held)));
            QCOMPARE(read(held), bytes);
        }
        const auto after = ContentCache::adopt(held, sha1(bytes)).what;
#ifdef Q_OS_WIN
        QCOMPARE(after, ContentCache::Adoption::Linked);
#else
        QCOMPARE(after, ContentCache::Adoption::Shared);
#endif
    }

    // A read-only file cannot be renamed over: it stays its own copy and the take-in says so.
    void aReadOnlyFileIsLeftAlone()
    {
        const QByteArray bytes = QByteArrayLiteral("someone set this read-only");
        ContentCache::store("sha1", sha1(bytes), write(mods("A") + "/m.jar", bytes));
        const QString locked = write(mods("B") + "/m.jar", bytes);
        QVERIFY(QFile::setPermissions(locked, QFileDevice::ReadOwner | QFileDevice::ReadUser));
        QCOMPARE(ContentCache::adopt(locked, sha1(bytes)).what, ContentCache::Adoption::Kept);
        QCOMPARE(read(locked), bytes);
        QVERIFY(!QFileInfo(locked).isWritable());
        QFile::setPermissions(locked, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser);
    }

    // ---- Damage

    // Two files that claim the same hash: nothing is replaced unless the bytes are the same.
    void bytesAreComparedBeforeAnythingIsReplaced()
    {
        const QByteArray real = QByteArrayLiteral("the real file");
        ContentCache::store("sha1", sha1(real), write(mods("A") + "/m.jar", real));
        const QString other = write(mods("B") + "/m.jar", QByteArrayLiteral("something else entirely"));
        const auto result = ContentCache::adopt(other, sha1(real));
        QCOMPARE(result.what, ContentCache::Adoption::Skipped);
        QCOMPARE(read(other), QByteArrayLiteral("something else entirely"));
    }

    // "Check files" finds a stored copy that went bad, fetches it again, and every instance gets it back.
    void checkFindsAndRepairsDamage()
    {
        const QByteArray good = QByteArrayLiteral("bytes as downloaded");
        ContentCache::store("sha1", sha1(good), write(mods("A") + "/m.jar", good));
        const QString entry = ContentCache::find("sha1", sha1(good));
        QVERIFY(ContentCache::deploy(entry, mods("B") + "/m.jar", "sha1", sha1(good)));
        // The disk flips a byte: every name sees it.
        {
            QVERIFY(StoreGuard::open(entry));
            QFile f(entry);
            QVERIFY(f.open(QIODevice::ReadWrite));
            f.seek(3);
            f.write("X");
        }
        QVERIFY(read(mods("B") + "/m.jar") != good);
        const auto result = StoreTakeIn::check({ instance("A"), instance("B") }, nullptr, {},
                                               [&good](const QString&, const QStringList& names, const QString& into) {
                                                   return names.size() == 2 && !write(into, good).isEmpty();
                                               },
                                               at("kept"));
        QCOMPARE(result.damaged.size(), 1);
        QCOMPARE(result.repaired.size(), 1);
        // Nobody can be sure that it went bad by itself, so it is kept.
        QCOMPARE(result.spoilt.size(), 1);
        QVERIFY(read(result.spoilt.first().second) != good);
        QCOMPARE(read(mods("A") + "/m.jar"), good);
        QCOMPARE(read(mods("B") + "/m.jar"), good);
        QVERIFY(key(mods("A") + "/m.jar") == key(ContentCache::find("sha1", sha1(good))));

        // Without a source to fetch from, it says so and changes nothing more.
        {
            QVERIFY(StoreGuard::open(ContentCache::find("sha1", sha1(good))));
            QFile f(ContentCache::find("sha1", sha1(good)));
            QVERIFY(f.open(QIODevice::ReadWrite));
            f.write("Y");
        }
        const auto lost = StoreTakeIn::check({ instance("A"), instance("B") }, nullptr, {}, {});
        QCOMPARE(lost.lost.size(), 1);
        QCOMPARE(lost.where.value(sha1(good)).size(), 2);
    }

    // ---- One instance never changes another

    static bool writes(const QString& path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadWrite | QIODevice::ExistingOnly) && f.write("X") == 1;
    }

    // Two instances share a file: nothing can write into it through either, and everything else still works.
    void aSharedFileCannotBeWrittenInto()
    {
        const QByteArray bytes = QByteArrayLiteral("a mod two packs have");
        ContentCache::store("sha1", sha1(bytes), write(mods("A") + "/m.jar", bytes));
        const QString entry = ContentCache::find("sha1", sha1(bytes));
        // Alone, an instance may do with its file what it likes.
        QVERIFY(!StoreGuard::isClosed(entry));
        QVERIFY(ContentCache::deploy(entry, mods("B") + "/m.jar", "sha1", sha1(bytes)));
        QVERIFY(StoreGuard::isClosed(mods("A") + "/m.jar"));
        QVERIFY(!writes(mods("A") + "/m.jar"));
        QVERIFY(!writes(mods("B") + "/m.jar"));
        QCOMPARE(read(mods("A") + "/m.jar"), bytes);
        // Switched off, copied, given another name, replaced, deleted.
        QVERIFY(QFile::rename(mods("B") + "/m.jar", mods("B") + "/m.jar.disabled"));
        QVERIFY(QFile::copy(mods("B") + "/m.jar.disabled", mods("B") + "/copy.jar"));
#ifdef Q_OS_WIN
        // Elsewhere a copy takes the write bits along, and taking it in puts them back.
        QVERIFY(writes(mods("B") + "/copy.jar"));
#endif
        const QString fresh = write(mods("A") + "/new.tmp", "a new version");
        QVERIFY(StoreFiles::replace(fresh, mods("A") + "/m.jar"));
        QCOMPARE(read(mods("A") + "/m.jar"), QByteArray("a new version"));
        QCOMPARE(read(mods("B") + "/m.jar.disabled"), bytes);
        QVERIFY(QFile::remove(mods("B") + "/m.jar.disabled"));
        QCOMPARE(read(entry), bytes);
    }

    // Down to one user again, the file is that instance's own.
    void theLastUserMayWriteAgain()
    {
        const QByteArray bytes = QByteArrayLiteral("shared for a while");
        ContentCache::store("sha1", sha1(bytes), write(mods("A") + "/m.jar", bytes));
        QVERIFY(ContentCache::deploy(ContentCache::find("sha1", sha1(bytes)), mods("B") + "/m.jar", "sha1", sha1(bytes)));
        QVERIFY(StoreGuard::isClosed(mods("B") + "/m.jar"));
        QVERIFY(QFile::remove(mods("A") + "/m.jar"));
        StoreTakeIn::sweep(nullptr, 0);
        QVERIFY(!StoreGuard::isClosed(mods("B") + "/m.jar"));
        QVERIFY(writes(mods("B") + "/m.jar"));
    }

    // Portal's own writer gets a file of its own under that name.
    void lettingGoLeavesTheOthers()
    {
        const QByteArray bytes = QByteArrayLiteral("shared, and about to be written");
        ContentCache::store("sha1", sha1(bytes), write(mods("A") + "/m.jar", bytes));
        QVERIFY(ContentCache::deploy(ContentCache::find("sha1", sha1(bytes)), mods("B") + "/m.jar", "sha1", sha1(bytes)));
        QVERIFY(StoreGuard::letGo(mods("B") + "/m.jar"));
        QCOMPARE(links(mods("B") + "/m.jar"), 1u);
        QVERIFY(writes(mods("B") + "/m.jar"));
        QCOMPARE(read(mods("A") + "/m.jar"), bytes);
    }

    // Where writing cannot be refused, nothing is shared, and it says so.
    void withoutAGuardNothingIsShared()
    {
        const QByteArray bytes = QByteArrayLiteral("on a drive without rights");
        write(mods("A") + "/m.jar", bytes);
        write(mods("B") + "/m.jar", bytes);
        StoreGuard::setRefusing(true);
        const auto report = StoreTakeIn::takeIn({ instance("A"), instance("B") }, {});
        StoreGuard::setRefusing(false);
        QVERIFY(key(mods("A") + "/m.jar") != key(mods("B") + "/m.jar"));
        QCOMPARE(report.linked, 0);
        QCOMPARE(report.apart.value(QDir::cleanPath(at("instances/B"))), QStringLiteral("unguarded"));
        QVERIFY(writes(mods("B") + "/m.jar"));
        QCOMPARE(read(mods("A") + "/m.jar"), bytes);
    }

    // A zip with one stored part, small and whole.
    static QByteArray zip(const QByteArray& inside)
    {
        const quint32 crc = [&inside] {
            quint32 c = 0xffffffffu;
            for (const char byte : inside) {
                c ^= static_cast<uchar>(byte);
                for (int i = 0; i < 8; i++)
                    c = (c >> 1) ^ ((c & 1u) != 0 ? 0xedb88320u : 0u);
            }
            return ~c;
        }();
        QByteArray out;
        const auto two = [&out](int v) { out.append(static_cast<char>(v & 255)).append(static_cast<char>((v >> 8) & 255)); };
        const auto four = [&two](quint32 v) { two(static_cast<int>(v & 0xffff)); two(static_cast<int>(v >> 16)); };
        const auto size = static_cast<quint32>(inside.size());
        out.append("PK\x03\x04", 4);
        two(20); two(0); two(0); two(0); two(33); four(crc); four(size); four(size); two(1); two(0);
        out.append("a").append(inside);
        const auto list = static_cast<quint32>(out.size());
        out.append("PK\x01\x02", 4);
        two(20); two(20); two(0); two(0); two(0); two(33); four(crc); four(size); four(size); two(1); two(0); two(0); two(0); two(0); four(0); four(0);
        out.append("a");
        const auto listed = static_cast<quint32>(out.size()) - list;
        out.append("PK\x05\x06", 4);
        two(0); two(0); two(1); two(1); four(listed); four(list); two(0);
        return out;
    }

    // Somebody had written into a shared mod before that was refused: what they made is kept, the others get the original.
    void aChangedSharedFileIsKept()
    {
        const QByteArray good = zip("as downloaded");
        const QByteArray mine = zip("as I changed!");
        QCOMPARE(good.size(), mine.size());
        ContentCache::store("sha1", sha1(good), write(mods("A") + "/m.jar", good));
        const QString entry = ContentCache::find("sha1", sha1(good));
        QVERIFY(ContentCache::deploy(entry, mods("B") + "/m.jar", "sha1", sha1(good)));
        StoreTakeIn::takeIn({ instance("A"), instance("B") }, {});
        QVERIFY(StoreGuard::open(entry));
        QTest::qWait(20);
        write(mods("A") + "/m.jar", mine);
        const auto report = StoreTakeIn::takeIn({ instance("A"), instance("B") }, {});
        QCOMPARE(report.edited, QSet<QString>{ sha1(good) });
        const auto fetch = [&good](const QString&, const QStringList&, const QString& into) { return !write(into, good).isEmpty(); };
        // Nowhere to keep it: then nothing is replaced.
        auto result = StoreTakeIn::check({ instance("A"), instance("B") }, nullptr, {}, fetch, {}, report.edited);
        QCOMPARE(result.lost.size(), 1);
        QCOMPARE(read(mods("A") + "/m.jar"), mine);
        result = StoreTakeIn::check({ instance("A"), instance("B") }, nullptr, {}, fetch, at("kept"), report.edited);
        QCOMPARE(result.kept.size(), 1);
        QCOMPARE(read(result.kept.first().second), mine);
        QCOMPARE(read(mods("A") + "/m.jar"), good);
        QCOMPARE(read(mods("B") + "/m.jar"), good);
        QVERIFY(StoreTakeIn::takeIn({ instance("A"), instance("B") }, {}).edited.isEmpty());
    }

    // While the original is fetched, the player deletes the file in one instance and puts another in its place in the next.
    void whatAPlayerDoesMeanwhileStays()
    {
        const QByteArray good = zip("as downloaded");
        const QByteArray own = zip("my own, brought just now");
        ContentCache::store("sha1", sha1(good), write(mods("A") + "/m.jar", good));
        const QString entry = ContentCache::find("sha1", sha1(good));
        for (const char* name : { "B", "C" })
            QVERIFY(ContentCache::deploy(entry, mods(name) + "/m.jar", "sha1", sha1(good)));
        QVERIFY(StoreGuard::open(entry));
        write(mods("A") + "/m.jar", zip("as I changed!"));
        const auto fetch = [&](const QString&, const QStringList&, const QString& into) {
            QFile::remove(mods("B") + "/m.jar");
            QFile::remove(mods("C") + "/m.jar");
            write(mods("C") + "/m.jar", own);
            return !write(into, good).isEmpty();
        };
        const auto result = StoreTakeIn::check({ instance("A"), instance("B"), instance("C") }, nullptr, {}, fetch, at("kept"));
        QCOMPARE(result.kept.size(), 1);
        QCOMPARE(read(mods("A") + "/m.jar"), good);
        QVERIFY(!QFileInfo::exists(mods("B") + "/m.jar"));
        QCOMPARE(read(mods("C") + "/m.jar"), own);
    }

    // Written into again while the original is fetched: nothing is replaced.
    void aFileStillWrittenIsLeftAlone()
    {
        const QByteArray good = zip("as downloaded");
        const QByteArray later = zip("the second half of it came later");
        ContentCache::store("sha1", sha1(good), write(mods("A") + "/m.jar", good));
        const QString entry = ContentCache::find("sha1", sha1(good));
        QVERIFY(ContentCache::deploy(entry, mods("B") + "/m.jar", "sha1", sha1(good)));
        QVERIFY(StoreGuard::open(entry));
        write(mods("A") + "/m.jar", QByteArrayLiteral("half"));
        const auto fetch = [&](const QString&, const QStringList&, const QString& into) {
            write(mods("A") + "/m.jar", later);
            return !write(into, good).isEmpty();
        };
        const auto result = StoreTakeIn::check({ instance("A"), instance("B") }, nullptr, {}, fetch, at("kept"), { sha1(good) });
        QCOMPARE(result.busy.size(), 1);
        QCOMPARE(read(mods("A") + "/m.jar"), later);
    }

    // Changed by the only instance that has it: it is theirs, and stays as it is.
    void aChangedFileOfOneInstanceStays()
    {
        const QByteArray good = zip("as downloaded");
        const QByteArray mine = zip("as I changed!");
        ContentCache::store("sha1", sha1(good), write(mods("A") + "/m.jar", good));
        write(mods("A") + "/m.jar", mine);
        const auto result = StoreTakeIn::check({ instance("A") }, nullptr, {}, {}, at("kept"));
        QCOMPARE(result.released.size(), 1);
        QVERIFY(result.lost.isEmpty());
        QCOMPARE(read(mods("A") + "/m.jar"), mine);
        QVERIFY(ContentCache::find("sha1", sha1(good)).isEmpty());
    }

    // What the last look freed is what the drive gave back.
    void freedCountsOnlyTheLastName()
    {
        const QByteArray bytes = QByteArrayLiteral("three times, twice under one roof");
        write(mods("A") + "/m.jar", bytes);
        write(mods("B") + "/m.jar", bytes);
        QCOMPARE(StoreFiles::link(mods("B") + "/m.jar", at("elsewhere.jar")), StoreFiles::Link::Made);
        const auto report = StoreTakeIn::takeIn({ instance("A"), instance("B") }, {});
        QCOMPARE(report.linked, 1);
        QCOMPARE(report.bytesFreed, 0);
        QCOMPARE(read(at("elsewhere.jar")), bytes);
    }

    // ---- Where links cannot be made

    // A folder a cloud client keeps in step: the store keeps out, installs get plain copies.
    void cloudFolderGetsCopies()
    {
        const QByteArray old = qgetenv("OneDrive");
        qputenv("OneDrive", QDir::toNativeSeparators(at("instances/Cloud")).toLocal8Bit());
        const QByteArray bytes = QByteArrayLiteral("a mod in a synced folder");
        ContentCache::store("sha1", sha1(bytes), write(mods("A") + "/m.jar", bytes));
        const QString cloud = mods("Cloud") + "/m.jar";
        QVERIFY(ContentCache::deploy(ContentCache::find("sha1", sha1(bytes)), cloud, "sha1", sha1(bytes)));
        QCOMPARE(read(cloud), bytes);
        QCOMPARE(links(cloud), 1u);
        const auto report = StoreTakeIn::takeIn({ instance("Cloud") }, {});
        QVERIFY(report.apart.contains(QDir::cleanPath(at("instances/Cloud"))));
        QCOMPARE(links(cloud), 1u);
        qputenv("OneDrive", old);
    }

    // NTFS gives a file 1023 names at most. The next instance gets a twin, not a failure.
    void aFullEntryGetsATwin()
    {
        const QByteArray bytes = QByteArrayLiteral("a very popular library");
        ContentCache::store("sha1", sha1(bytes), write(mods("A") + "/lib.jar", bytes));
        const QString entry = ContentCache::find("sha1", sha1(bytes));
        QVERIFY(FS::ensureFolderPathExists(at("names")));
        int made = 0;
        for (int i = 0; i < 1100; i++) {
            std::error_code error;
            std::filesystem::create_hard_link(entry.toStdWString(), QDir(at("names")).filePath(QString::number(i)).toStdWString(), error);
            if (error)
                break;
            made++;
        }
        if (made >= 1100)
            QSKIP("This drive allows more names per file than the test makes");
        QVERIFY(ContentCache::deploy(entry, mods("B") + "/lib.jar", "sha1", sha1(bytes)));
        QCOMPARE(read(mods("B") + "/lib.jar"), bytes);
        QVERIFY(QFile::exists(entry + "~2"));
        QVERIFY(key(mods("B") + "/lib.jar") == key(entry + "~2"));
        FS::deletePath(at("names"));
    }

    // Entries from before every file had one name are renamed, or moved over when the SHA-1 one exists.
    void oldEntriesUnderOtherHashesJoin()
    {
        const QByteArray bytes = QByteArrayLiteral("named by sha512 in an old pool");
        const QString sha512 = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha512).toHex());
        const QString legacy = QDir(ContentCache::folder()).filePath("sha512-" + sha512);
        write(legacy, bytes);
        std::error_code error;
        FS::ensureFolderPathExists(mods("Old"));
        std::filesystem::create_hard_link(legacy.toStdWString(), (mods("Old") + "/m.jar").toStdWString(), error);
        QVERIFY(!error);
        // An instance file of the same bytes that is a sha1 entry already.
        ContentCache::store("sha1", sha1(bytes), write(mods("New") + "/m.jar", bytes));
        StoreTakeIn::takeIn({ instance("Old"), instance("New") }, {});
        StoreTakeIn::sweep(nullptr, 0);
        QCOMPARE(QDir(ContentCache::folder()).entryList(QDir::Files).filter("sha512-").size(), 0);
        QCOMPARE(entries().size(), 1);
        QVERIFY(key(mods("Old") + "/m.jar") == key(mods("New") + "/m.jar"));
        QCOMPARE(ContentCache::find("sha512", sha512), ContentCache::find("sha1", sha1(bytes)));
    }
};

QTEST_GUILESS_MAIN(StoreShareTest)

#include "StoreShare_test.moc"
