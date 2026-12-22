// SPDX-License-Identifier: GPL-3.0-only
#include "SyncTestSupport.h"

#include "minecraft/sync/SyncStore.h"

using namespace Sync;

namespace {

StoredValue valueFrom(const QString& value, const QString& source, int seconds)
{
    StoredValue v;
    v.value = value;
    v.sourceId = source;
    v.sourceName = source + QStringLiteral(" name");
    v.sourceVersion = QStringLiteral("1.21.1");
    v.updatedAt = QDateTime(QDate(2026, 3, 1), QTime(12, 0, 0, 250), QTimeZone::UTC).addSecs(seconds);
    return v;
}

HistoryEntry historyEntry(const QString& id)
{
    HistoryEntry entry;
    entry.id = id;
    entry.when = QDateTime(QDate(2026, 3, 2), QTime(8, 30, 15, 125), QTimeZone::UTC);
    entry.instance.id = QStringLiteral("a");
    entry.instance.name = QStringLiteral("Instance A");
    entry.instance.gameDir = QStringLiteral("C:/games/a");
    entry.instance.minecraftVersion = QStringLiteral("1.21.1");
    entry.backupDir = QStringLiteral("C:/backups/") + id;
    Change change;
    change.file = QStringLiteral("options.txt");
    change.key = QStringLiteral("fov");
    change.category = Category::Video;
    change.from = QStringLiteral("0.25");
    change.to = QStringLiteral("0.5");
    entry.changes.append(change);
    Change servers;
    servers.file = QStringLiteral("servers.dat");
    servers.category = Category::ServerList;
    servers.from = QStringLiteral("abc");
    servers.to = QStringLiteral("def");
    servers.additions = 3;
    entry.changes.append(servers);
    BackedUpFile file;
    file.file = QStringLiteral("options.txt");
    file.hashAfter = QByteArray::fromHex("00ff10");
    entry.files.append(file);
    BackedUpFile created;
    created.file = QStringLiteral("servers.dat");
    created.existedBefore = false;
    entry.files.append(created);
    entry.undone = true;
    return entry;
}

}  // namespace

class SyncStoreTest : public QObject {
    Q_OBJECT

   private slots:
    void aFolderWithoutAStoreIsEmpty()
    {
        Testing::Rig rig;
        QVERIFY(rig.isValid());
        SyncStore store(rig.storeDir());
        QCOMPARE(store.load(), SyncStore::LoadState::Empty);
        QVERIFY(store.valuesFor(QStringLiteral("options.txt")).isEmpty());
        QVERIFY(store.find(QStringLiteral("options.txt"), QStringLiteral("fov")) == nullptr);
        QVERIFY(store.history().isEmpty());
        QVERIFY(store.loadSnapshot(QStringLiteral("a")).isEmpty());
    }

    void valuesAndHistorySurviveASaveAndLoad()
    {
        Testing::Rig rig;
        QVERIFY(rig.isValid());
        SyncStore store(rig.storeDir());
        store.load();
        store.put(QStringLiteral("options.txt"), QStringLiteral("fov"), valueFrom(QStringLiteral("0.5"), QStringLiteral("a"), 0));
        store.put(QStringLiteral("options.txt"), QStringLiteral("key_key.jump"),
                  valueFrom(QStringLiteral("key.keyboard.x"), QStringLiteral("b"), 30));
        store.put(QStringLiteral("config/iris.properties"), QStringLiteral("shaderPack"),
                  valueFrom(QStringLiteral("Pack With Spaces.zip"), QStringLiteral("a"), 60));
        store.put(QStringLiteral("servers.dat"), QStringLiteral("*"), valueFrom(QStringLiteral("deadbeef"), QStringLiteral("a"), 90));
        store.history().append(historyEntry(QStringLiteral("one")));
        QString error;
        QVERIFY2(store.save(&error), qPrintable(error));
        QVERIFY(QFileInfo::exists(store.filePath()));

        SyncStore again(rig.storeDir());
        QCOMPARE(again.load(), SyncStore::LoadState::Loaded);
        const StoredValue* fov = again.find(QStringLiteral("options.txt"), QStringLiteral("fov"));
        QVERIFY(fov);
        QCOMPARE(fov->value, QStringLiteral("0.5"));
        QCOMPARE(fov->sourceId, QStringLiteral("a"));
        QCOMPARE(fov->sourceName, QStringLiteral("a name"));
        QCOMPARE(fov->sourceVersion, QStringLiteral("1.21.1"));
        // where it came from and when, down to the millisecond
        QCOMPARE(fov->updatedAt, valueFrom(QString(), QString(), 0).updatedAt);
        QCOMPARE(again.find(QStringLiteral("options.txt"), QStringLiteral("key_key.jump"))->sourceId, QStringLiteral("b"));
        QCOMPARE(again.find(QStringLiteral("config/iris.properties"), QStringLiteral("shaderPack"))->value,
                 QStringLiteral("Pack With Spaces.zip"));
        QCOMPARE(again.valuesFor(QStringLiteral("options.txt")).size(), qsizetype(2));
        QVERIFY(again.find(QStringLiteral("options.txt"), QStringLiteral("missing")) == nullptr);

        QCOMPARE(again.history().size(), qsizetype(1));
        const HistoryEntry& entry = again.history().first();
        const HistoryEntry expected = historyEntry(QStringLiteral("one"));
        QCOMPARE(entry.id, expected.id);
        QCOMPARE(entry.when, expected.when);
        QCOMPARE(entry.instance.gameDir, expected.instance.gameDir);
        QCOMPARE(entry.backupDir, expected.backupDir);
        QVERIFY(entry.undone);
        QCOMPARE(entry.changes, expected.changes);
        QCOMPARE(entry.changes.at(1).additions, 3);
        QCOMPARE(entry.files.size(), qsizetype(2));
        QCOMPARE(entry.files.at(0).hashAfter, expected.files.at(0).hashAfter);
        QVERIFY(entry.files.at(0).existedBefore);
        QVERIFY(!entry.files.at(1).existedBefore);
    }

    void aNewValueReplacesTheOldOneForTheSameKey()
    {
        Testing::Rig rig;
        SyncStore store(rig.storeDir());
        store.put(QStringLiteral("options.txt"), QStringLiteral("fov"), valueFrom(QStringLiteral("0.5"), QStringLiteral("a"), 0));
        store.put(QStringLiteral("options.txt"), QStringLiteral("fov"), valueFrom(QStringLiteral("0.75"), QStringLiteral("b"), 5));
        QCOMPARE(store.valuesFor(QStringLiteral("options.txt")).size(), qsizetype(1));
        QCOMPARE(store.find(QStringLiteral("options.txt"), QStringLiteral("fov"))->sourceId, QStringLiteral("b"));
    }

    void saveCreatesTheFolderAndLeavesNoTempFilesBehind()
    {
        Testing::Rig rig;
        SyncStore store(rig.dir.filePath(QStringLiteral("deep/er/store")));
        store.put(QStringLiteral("options.txt"), QStringLiteral("fov"), valueFrom(QStringLiteral("0.5"), QStringLiteral("a"), 0));
        QVERIFY(store.save());
        const QMap<QString, QByteArray> tree = Testing::treeOf(rig.dir.filePath(QStringLiteral("deep")));
        QCOMPARE(tree.keys(), QStringList{ "er/store/settings-sync.json" });
    }

    void aCorruptStoreFallsBackToEmptyAndKeepsACopy_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("garbage") << QByteArray("this is not json at all \x01\x02");
        QTest::newRow("cut off") << QByteArray("{ \"formatVersion\": 1, \"values\": { \"options.txt\": { \"fov\": { \"val");
        QTest::newRow("a list") << QByteArray("[1, 2, 3]");
        QTest::newRow("a number") << QByteArray("42");
        QTest::newRow("empty file") << QByteArray();
        QTest::newRow("no format version") << QByteArray("{ \"values\": {} }");
        QTest::newRow("version of the wrong type") << QByteArray("{ \"formatVersion\": \"1\", \"values\": {} }");
    }
    void aCorruptStoreFallsBackToEmptyAndKeepsACopy()
    {
        QFETCH(QByteArray, bytes);
        Testing::Rig rig;
        SyncStore store(rig.storeDir());
        QVERIFY(Testing::writeFile(store.filePath(), bytes));

        QCOMPARE(store.load(), SyncStore::LoadState::Recovered);
        QCOMPARE(store.loadState(), SyncStore::LoadState::Recovered);
        QVERIFY(store.valuesFor(QStringLiteral("options.txt")).isEmpty());
        QVERIFY(store.history().isEmpty());
        // the damaged bytes are kept, untouched, where somebody can look at them
        QCOMPARE(Testing::readFile(store.filePath() + QStringLiteral(".bad")), bytes);

        // and the store is usable straight away
        store.put(QStringLiteral("options.txt"), QStringLiteral("fov"), valueFrom(QStringLiteral("0.5"), QStringLiteral("a"), 0));
        QVERIFY(store.save());
        SyncStore again(rig.storeDir());
        QCOMPARE(again.load(), SyncStore::LoadState::Loaded);
        QCOMPARE(again.find(QStringLiteral("options.txt"), QStringLiteral("fov"))->value, QStringLiteral("0.5"));
        // the saved store did not eat the evidence
        QCOMPARE(Testing::readFile(store.filePath() + QStringLiteral(".bad")), bytes);
    }

    // Going back to an older Portal must not cost what the newer one has written.
    void aStoreFromANewerPortalIsLeftAloneAndSaysSo()
    {
        const QByteArray bytes = "{ \"formatVersion\": 99, \"values\": { \"options.txt\": {} } }";
        Testing::Rig rig;
        SyncStore store(rig.storeDir());
        QVERIFY(Testing::writeFile(store.filePath(), bytes));
        QCOMPARE(store.load(), SyncStore::LoadState::Unreadable);
        QString error;
        QVERIFY(!store.ready(&error));
        QVERIFY2(error.contains(QStringLiteral("newer version")), qPrintable(error));
        store.put(QStringLiteral("options.txt"), QStringLiteral("fov"), valueFrom(QStringLiteral("0.5"), QStringLiteral("a"), 0));
        QVERIFY(!store.save());
        QCOMPARE(Testing::treeOf(rig.storeDir()).size(), 1);
        QCOMPARE(Testing::readFile(store.filePath()), bytes);
    }

    void aStoreThatCouldNotBeReadIsReadWithTheNextUse()
    {
        Testing::Rig rig;
        SyncStore first(rig.storeDir());
        first.put(QStringLiteral("options.txt"), QStringLiteral("fov"), valueFrom(QStringLiteral("0.5"), QStringLiteral("a"), 0));
        QVERIFY(first.save());
        const QByteArray good = Testing::readFile(first.filePath());

        // stands in for a file another program holds: there, and not to be read
        QVERIFY(Testing::writeFile(first.filePath(), "{ \"formatVersion\": 99 }"));
        SyncStore store(rig.storeDir());
        QCOMPARE(store.load(), SyncStore::LoadState::Unreadable);
        QVERIFY(Testing::writeFile(first.filePath(), good));
        QVERIFY(store.ready());
        QCOMPARE(store.loadState(), SyncStore::LoadState::Loaded);
        QVERIFY(store.find(QStringLiteral("options.txt"), QStringLiteral("fov")));
    }

    void aRenamedInstanceKeepsItsValuesHistoryAndBaseline()
    {
        Testing::Rig rig;
        SyncStore store(rig.storeDir());
        store.put(QStringLiteral("options.txt"), QStringLiteral("fov"), valueFrom(QStringLiteral("0.5"), QStringLiteral("a"), 0));
        store.put(QStringLiteral("options.txt"), QStringLiteral("gamma"), valueFrom(QStringLiteral("1.0"), QStringLiteral("other"), 0));
        store.history().append(historyEntry(QStringLiteral("one")));
        QVERIFY(store.save());
        Snapshot mine;
        mine[QStringLiteral("options.txt")].insert(QStringLiteral("fov"), QStringLiteral("0.5"));
        Snapshot stale;
        stale[QStringLiteral("options.txt")].insert(QStringLiteral("fov"), QStringLiteral("0.1"));
        QVERIFY(store.saveSnapshot(QStringLiteral("a"), mine));
        QVERIFY(store.saveSnapshot(QStringLiteral("b"), stale));

        QString error;
        const auto moved = [](const QString& path) { return path == QStringLiteral("C:/games/a") ? QStringLiteral("C:/games/b") : path; };
        QVERIFY2(store.renameInstance(QStringLiteral("a"), QStringLiteral("b"), moved, &error), qPrintable(error));

        SyncStore again(rig.storeDir());
        again.load();
        QCOMPARE(again.find(QStringLiteral("options.txt"), QStringLiteral("fov"))->sourceId, QStringLiteral("b"));
        QCOMPARE(again.find(QStringLiteral("options.txt"), QStringLiteral("gamma"))->sourceId, QStringLiteral("other"));
        QCOMPARE(again.history().first().instance.id, QStringLiteral("b"));
        QCOMPARE(again.history().first().instance.gameDir, QStringLiteral("C:/games/b"));
        QCOMPARE(again.loadSnapshot(QStringLiteral("b")), mine);
        QVERIFY(again.loadSnapshot(QStringLiteral("a")).isEmpty());

        // only the case of the name: one and the same file on Windows
        QVERIFY(again.renameInstance(QStringLiteral("b"), QStringLiteral("B"), moved));
        QCOMPARE(again.loadSnapshot(QStringLiteral("B")), mine);
    }

    void loadingAgainForgetsWhatWasInMemory()
    {
        Testing::Rig rig;
        SyncStore store(rig.storeDir());
        store.put(QStringLiteral("options.txt"), QStringLiteral("fov"), valueFrom(QStringLiteral("0.5"), QStringLiteral("a"), 0));
        store.history().append(historyEntry(QStringLiteral("x")));
        QCOMPARE(store.load(), SyncStore::LoadState::Empty);
        QVERIFY(store.valuesFor(QStringLiteral("options.txt")).isEmpty());
        QVERIFY(store.history().isEmpty());
    }

    void savingToAPlaceThatCannotBeWrittenSaysWhy()
    {
        Testing::Rig rig;
        // a file where the folder should be
        QVERIFY(Testing::writeFile(rig.dir.filePath(QStringLiteral("blocked")), "x"));
        SyncStore store(rig.dir.filePath(QStringLiteral("blocked/store")));
        QString error;
        QVERIFY(!store.save(&error));
        QVERIFY(!error.isEmpty());
        QVERIFY2(error.contains(QStringLiteral("settings-sync.json")), qPrintable(error));
    }

    void snapshotsAreOnePerInstance()
    {
        Testing::Rig rig;
        SyncStore store(rig.storeDir());
        Snapshot a;
        a[QStringLiteral("options.txt")].insert(QStringLiteral("fov"), QStringLiteral("0.5"));
        a[QStringLiteral("options.txt")].insert(QStringLiteral("key_key.jump"), QStringLiteral("key.keyboard.space"));
        a[QStringLiteral("servers.dat")].insert(QStringLiteral("*"), QStringLiteral("abcd"));
        Snapshot b;
        b[QStringLiteral("options.txt")].insert(QStringLiteral("fov"), QStringLiteral("0.25"));
        QString error;
        QVERIFY2(store.saveSnapshot(QStringLiteral("a"), a, &error), qPrintable(error));
        QVERIFY2(store.saveSnapshot(QStringLiteral("b"), b, &error), qPrintable(error));
        QCOMPARE(store.loadSnapshot(QStringLiteral("a")), a);
        QCOMPARE(store.loadSnapshot(QStringLiteral("b")), b);
        QVERIFY(store.loadSnapshot(QStringLiteral("c")).isEmpty());

        store.removeSnapshot(QStringLiteral("a"));
        QVERIFY(store.loadSnapshot(QStringLiteral("a")).isEmpty());
        QCOMPARE(store.loadSnapshot(QStringLiteral("b")), b);
    }

    void snapshotsOfHostileInstanceIdsStayInsideTheStore_data()
    {
        QTest::addColumn<QString>("id");
        QTest::newRow("parent folder") << "..\\..\\evil";
        QTest::newRow("slashes") << "a/b/../../c";
        QTest::newRow("drive") << "C:\\Windows\\x";
        QTest::newRow("reserved name") << "CON";
        QTest::newRow("empty") << "";
        QTest::newRow("dots") << "...";
        QTest::newRow("unicode") << QString::fromUtf8("\xC3\xA9\xE2\x9C\x93 \xF0\x9F\x8E\xAE");
        QTest::newRow("very long") << QString(500, QLatin1Char('x'));
        QTest::newRow("trailing space and dot") << "name. ";
    }
    void snapshotsOfHostileInstanceIdsStayInsideTheStore()
    {
        QFETCH(QString, id);
        Testing::Rig rig;
        SyncStore store(rig.dir.filePath(QStringLiteral("inner/store")));
        Snapshot snapshot;
        snapshot[QStringLiteral("options.txt")].insert(QStringLiteral("fov"), QStringLiteral("0.5"));
        QString error;
        QVERIFY2(store.saveSnapshot(id, snapshot, &error), qPrintable(error));
        QCOMPARE(store.loadSnapshot(id), snapshot);
        // everything that was written is under the store folder, and nothing sits beside it
        const QMap<QString, QByteArray> all = Testing::treeOf(rig.dir.path());
        for (auto it = all.cbegin(); it != all.cend(); ++it)
            QVERIFY2(it.key().startsWith(QStringLiteral("inner/store/")), qPrintable(it.key()));
        QCOMPARE(all.size(), 1);
        store.removeSnapshot(id);
        QVERIFY(Testing::treeOf(rig.dir.path()).isEmpty());
    }

    void twoDifferentIdsNeverShareASnapshot()
    {
        Testing::Rig rig;
        SyncStore store(rig.storeDir());
        Snapshot one;
        one[QStringLiteral("options.txt")].insert(QStringLiteral("fov"), QStringLiteral("1"));
        Snapshot two;
        two[QStringLiteral("options.txt")].insert(QStringLiteral("fov"), QStringLiteral("2"));
        QVERIFY(store.saveSnapshot(QStringLiteral("a/b"), one));
        QVERIFY(store.saveSnapshot(QStringLiteral("a_b"), two));
        QVERIFY(store.saveSnapshot(QStringLiteral("a%2Fb"), Snapshot()));
        QCOMPARE(store.loadSnapshot(QStringLiteral("a/b")), one);
        QCOMPARE(store.loadSnapshot(QStringLiteral("a_b")), two);
    }

    void aDamagedSnapshotCountsAsNoSnapshotAndIsKept()
    {
        Testing::Rig rig;
        SyncStore store(rig.storeDir());
        Snapshot snapshot;
        snapshot[QStringLiteral("options.txt")].insert(QStringLiteral("fov"), QStringLiteral("0.5"));
        QVERIFY(store.saveSnapshot(QStringLiteral("a"), snapshot));
        const QMap<QString, QByteArray> written = Testing::treeOf(rig.storeDir());
        QCOMPARE(written.size(), 1);
        const QString snapshotFile = QDir(rig.storeDir()).filePath(written.firstKey());
        QVERIFY(Testing::writeFile(snapshotFile, "{ broken"));
        QVERIFY(store.loadSnapshot(QStringLiteral("a")).isEmpty());
        QCOMPARE(Testing::readFile(snapshotFile + QStringLiteral(".bad")), QByteArray("{ broken"));
    }

    void wholeFileCopiesLiveInsideTheStoreFolder()
    {
        Testing::Rig rig;
        SyncStore store(rig.storeDir());
        const QString blob = store.blobPath(QStringLiteral("servers.dat"));
        QVERIFY(QDir::fromNativeSeparators(blob).startsWith(QDir::fromNativeSeparators(rig.storeDir()) + QLatin1Char('/')));
        QVERIFY(blob.endsWith(QStringLiteral("servers.dat")));
        QVERIFY(blob != store.filePath());
    }
};

PORTAL_TEST_MAIN(SyncStoreTest)
#include "SyncStore_test.moc"
