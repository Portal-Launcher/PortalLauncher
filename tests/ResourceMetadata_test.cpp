// SPDX-License-Identifier: GPL-3.0-only
#include <QTemporaryDir>
#include <QTest>
#include <QSignalSpy>

#include "archive/ArchiveWriter.h"
#include "discover/DiscoverInstall.h"
#include "discover/DiscoverMatch.h"
#include "minecraft/mod/MetadataHandler.h"
#include "minecraft/mod/ModFolderModel.h"
#include "minecraft/mod/tasks/LocalResourceUpdateTask.h"

class ResourceMetadataTest : public QObject {
    Q_OBJECT

    static void put(const QString& path, const QByteArray& bytes)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
    }

    static QByteArray read(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(not there)");
    }

    // A jar the loader would know by this id.
    static void jar(const QString& path, const QByteArray& id)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        MMCZip::ArchiveWriter zip(path);
        QVERIFY(zip.open().has_value());
        QVERIFY(zip.addFile("fabric.mod.json", R"({"schemaVersion":1,"id":")" + id + R"(","version":"1.0.0","name":"Example"})").has_value());
        QVERIFY(zip.close().has_value());
    }

    // A step whose file is on this PC already, so nothing is downloaded.
    static Discovery::InstallStep step(const QString& game, const QString& project, const QString& name, const QString& local)
    {
        Discovery::InstallStep out;
        out.pack.name = project;
        out.pack.slug = project;
        out.pack.addonId = project;
        out.pack.provider = ModPlatform::ResourceProvider::MODRINTH;
        out.version.fileId = project + "-" + name;
        out.version.fileName = name;
        out.folder = game + "/mods";
        out.indexDir = game + "/mods/.index";
        out.title = project;
        out.local = local;
        return out;
    }

    static QStringList mods(const QString& game) { return QDir(game + "/mods").entryList(QDir::Files, QDir::Name); }

   private slots:
    void anInstallGoesInAsOne()
    {
        QTemporaryDir temp;
        const QString game = temp.filePath("game");
        put(temp.filePath("got/one-2.jar"), "one two");
        put(temp.filePath("got/dep.jar"), "dep");
        put(game + "/mods/one-1.jar", "one one");

        auto main = step(game, "one", "one-2.jar", temp.filePath("got/one-2.jar"));
        main.previousFile = "one-1.jar";
        auto dep = step(game, "dep", "dep.jar", temp.filePath("got/nowhere.jar"));
        dep.dependency = true;

        // What it needs is not to be had: the old version stays, and no part of the new one does.
        Discovery::FilesTask broken({ main, dep }, "1.21.1", "fabric");
        broken.setInstance(temp.path(), game);
        broken.start();
        QVERIFY(broken.isFinished());
        QVERIFY(!broken.wasSuccessful());
        QCOMPARE(mods(game), QStringList{ "one-1.jar" });
        QVERIFY(!QFileInfo::exists(game + "/mods/.index"));
        QVERIFY(!QFileInfo::exists(game + "/.portal-swap"));

        dep.local = temp.filePath("got/dep.jar");
        Discovery::FilesTask whole({ main, dep }, "1.21.1", "fabric");
        whole.setInstance(temp.path(), game);
        whole.start();
        QTRY_VERIFY_WITH_TIMEOUT(whole.isFinished(), 10000);
        QVERIFY2(whole.wasSuccessful(), qPrintable(whole.failReason()));
        QCOMPARE(mods(game), (QStringList{ "dep.jar", "one-2.jar" }));
        QCOMPARE(read(game + "/mods/one-2.jar"), QByteArray("one two"));
        QCOMPARE(Metadata::get(QDir(main.indexDir), QString("one")).filename, QString("one-2.jar"));
        QCOMPARE(Metadata::get(QDir(main.indexDir), QString("dep")).filename, QString("dep.jar"));
        QVERIFY(!QFileInfo::exists(game + "/.portal-swap"));
        // the download belongs to the person who made it
        QVERIFY(QFileInfo::exists(temp.filePath("got/dep.jar")));
    }

    void whatIsSwitchedOffStaysOff()
    {
        QTemporaryDir temp;
        const QString game = temp.filePath("game");
        put(temp.filePath("got/one-2.jar"), "one two");
        put(game + "/mods/one-1.jar.disabled", "one one");
        auto main = step(game, "one", "one-2.jar", temp.filePath("got/one-2.jar"));
        main.previousFile = "one-1.jar";
        Discovery::FilesTask task({ main }, "1.21.1", "fabric");
        task.setInstance(temp.path(), game);
        task.start();
        QTRY_VERIFY_WITH_TIMEOUT(task.isFinished(), 10000);
        QVERIFY2(task.wasSuccessful(), qPrintable(task.failReason()));
        QCOMPARE(mods(game), QStringList{ "one-2.jar.disabled" });
        QCOMPARE(Metadata::get(QDir(main.indexDir), QString("one")).filename, QString("one-2.jar"));
    }

#ifdef Q_OS_WIN
    void aModTheGameHasOpenIsNotHalfReplaced()
    {
        QTemporaryDir temp;
        const QString game = temp.filePath("game");
        put(temp.filePath("got/one-1.jar"), "older");
        put(game + "/mods/one-2.jar", "newer");
        QFile held(game + "/mods/one-2.jar");
        QVERIFY(held.open(QIODevice::ReadOnly));
        auto main = step(game, "one", "one-1.jar", temp.filePath("got/one-1.jar"));
        main.previousFile = "one-2.jar";
        Discovery::FilesTask task({ main }, "1.21.1", "fabric");
        task.setInstance(temp.path(), game);
        task.start();
        QTRY_VERIFY_WITH_TIMEOUT(task.isFinished(), 10000);
        QVERIFY(!task.wasSuccessful());
        QVERIFY2(task.failReason().contains("one-2.jar"), qPrintable(task.failReason()));
        QCOMPARE(mods(game), QStringList{ "one-2.jar" });
        QVERIFY(!QFileInfo::exists(game + "/mods/.index/one.pw.toml"));
    }
#endif

    void aModFromTheOtherSiteIsNotPutInTwice()
    {
        QTemporaryDir temp;
        const QString game = temp.filePath("game");
        jar(game + "/mods/api-from-curseforge.jar", "example-api");
        jar(temp.filePath("got/api.jar"), "example-api");
        jar(temp.filePath("got/main.jar"), "example-main");
        auto main = step(game, "main", "main.jar", temp.filePath("got/main.jar"));
        auto dep = step(game, "api", "api.jar", temp.filePath("got/api.jar"));
        dep.dependency = true;
        Discovery::FilesTask task({ main, dep }, "1.21.1", "fabric");
        task.setInstance(temp.path(), game);
        task.start();
        QTRY_VERIFY_WITH_TIMEOUT(task.isFinished(), 10000);
        QVERIFY2(task.wasSuccessful(), qPrintable(task.failReason()));
        QCOMPARE(task.alreadyThere(), QStringList{ "api" });
        QCOMPARE(mods(game), (QStringList{ "api-from-curseforge.jar", "main.jar" }));
        QVERIFY(!QFileInfo::exists(dep.indexDir + "/api.pw.toml"));
    }

    void twoSitesWithOneShortNameKeepTheirOwnEntries()
    {
        QTemporaryDir temp;
        const QString game = temp.filePath("game");
        put(game + "/mods/there.jar", "there");
        put(temp.filePath("got/new.jar"), "new");
        ModPlatform::IndexedPack pack;
        pack.name = "Example";
        pack.slug = "example";
        pack.addonId = 1234;
        pack.provider = ModPlatform::ResourceProvider::FLAME;
        ModPlatform::IndexedVersion version;
        version.fileId = 100;
        version.fileName = "there.jar";
        auto main = step(game, "example", "new.jar", temp.filePath("got/new.jar"));
        auto entry = Metadata::create(QDir(main.indexDir), pack, version);
        Metadata::update(QDir(main.indexDir), entry);
        Discovery::FilesTask task({ main }, "1.21.1", "fabric");
        task.setInstance(temp.path(), game);
        task.start();
        QTRY_VERIFY_WITH_TIMEOUT(task.isFinished(), 10000);
        QVERIFY2(task.wasSuccessful(), qPrintable(task.failReason()));
        QCOMPARE(mods(game), (QStringList{ "new.jar", "there.jar" }));
        QCOMPARE(Metadata::get(QDir(main.indexDir), QString("example")).filename, QString("there.jar"));
        QCOMPARE(Metadata::get(QDir(main.indexDir), QString("example-modrinth")).filename, QString("new.jar"));
    }

    void aNameFromASiteIsNeverAPath()
    {
        QTemporaryDir temp;
        const QString game = temp.filePath("game");
        put(temp.filePath("got/new.jar"), "new");
        for (const QString& name : { QString("../escaped.jar"), QString("..\\escaped.jar"), QString("sub/escaped.jar") }) {
            Discovery::FilesTask task({ step(game, "one", name, temp.filePath("got/new.jar")) }, "1.21.1", "fabric");
            task.setInstance(temp.path(), game);
            task.start();
            QVERIFY(!task.wasSuccessful());
        }
        QVERIFY(!QFileInfo::exists(game + "/escaped.jar"));
        QVERIFY(mods(game).isEmpty());
    }

    void aFriendsPackIsOnlyEverAnId()
    {
        QCOMPARE(Discovery::packKey("modrinth:AABBCCDD:1.2.3"), Discovery::projectKey("modrinth", "AABBCCDD"));
        QCOMPARE(Discovery::packKey("flame:925200:5000000"), Discovery::projectKey("curseforge", "925200"));
        QCOMPARE(Discovery::packKey("modrinth:AABBCCDD"), Discovery::projectKey("modrinth", "AABBCCDD"));
        for (const QString& said : { QString(), QString("modrinth"), QString("modrinth:"), QString("modrinth:a/../../b:1"), QString("modrinth:a\"]&x=:1"), QString("flame:abc:1"),
                                     QString("elsewhere:AABBCCDD:1") })
            QVERIFY2(Discovery::packKey(said).isEmpty(), qPrintable(said));
    }

    void changingVersionKeepsSourceAndPackHistory_data()
    {
        QTest::addColumn<bool>("flame");
        QTest::newRow("Modrinth") << false;
        QTest::newRow("CurseForge") << true;
    }

    void changingVersionKeepsSourceAndPackHistory()
    {
        QFETCH(bool, flame);
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QDir index(temp.path());
        ModPlatform::IndexedPack pack;
        pack.name = "Example";
        pack.slug = "example";
        pack.provider = flame ? ModPlatform::ResourceProvider::FLAME : ModPlatform::ResourceProvider::MODRINTH;
        pack.addonId = flame ? QVariant(1234) : QVariant("project1");
        ModPlatform::IndexedVersion version;
        version.fileId = flame ? QVariant(100) : QVariant("version1");
        version.fileName = "example-1.jar";
        version.hashType = "sha1";
        version.hash = "abc";
        auto before = Metadata::create(index, pack, version);
        before.packOrigin = "pack";
        Metadata::update(index, before);

        version.fileId = flame ? QVariant(101) : QVariant("version2");
        version.fileName = "example-2.jar";
        version.hash = "def";
        LocalResourceUpdateTask update(index, pack, version);
        update.setUserUpdated(true);
        update.start();
        QVERIFY(update.wasSuccessful());
        const auto after = Metadata::get(index, pack.slug);
        QVERIFY(after.isValid());
        QCOMPARE(after.provider, pack.provider);
        QCOMPARE(after.projectId, pack.addonId);
        QCOMPARE(after.fileId, version.fileId);
        QCOMPARE(after.filename, version.fileName);
        QCOMPARE(after.packOrigin, QString("pack"));
        QVERIFY(after.userUpdated);

        // An invalid replacement must leave the source of the installed file intact.
        version.fileId = QVariant();
        LocalResourceUpdateTask invalid(index, pack, version);
        invalid.start();
        QVERIFY(!invalid.wasSuccessful());
        QCOMPARE(Metadata::get(index, pack.slug).fileId, after.fileId);
    }

    void changingProviderKeepsOriginAndDisabledState()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QDir folder(temp.path());
        QDir index(folder.filePath(".index"));
        ModPlatform::IndexedPack oldPack;
        oldPack.name = "Example";
        oldPack.slug = "old-site-name";
        oldPack.addonId = 1234;
        oldPack.provider = ModPlatform::ResourceProvider::FLAME;
        ModPlatform::IndexedVersion oldVersion;
        oldVersion.fileId = 100;
        oldVersion.fileName = "old.jar";
        auto before = Metadata::create(index, oldPack, oldVersion);
        before.packOrigin = "pack";
        Metadata::update(index, before);
        QFile oldFile(folder.filePath("old.jar.disabled"));
        QVERIFY(oldFile.open(QIODevice::WriteOnly));
        oldFile.write("old");
        oldFile.close();
        QFile newFile(folder.filePath("new.jar"));
        QVERIFY(newFile.open(QIODevice::WriteOnly));
        newFile.write("new");
        newFile.close();

        Discovery::InstallStep step;
        step.pack.name = "Example";
        step.pack.slug = "new-site-name";
        step.pack.addonId = "project1";
        step.pack.provider = ModPlatform::ResourceProvider::MODRINTH;
        step.version.fileId = "version2";
        step.version.fileName = "new.jar";
        step.folder = folder.path();
        step.indexDir = index.path();
        step.previousFile = "old.jar";
        // A source switch can no longer be matched to the pack's original
        // project id. That weaker guess must not replace its recorded origin.
        step.packOrigin = "added";
        step.userUpdated = true;
        Discovery::writeIndexEntry(step);
        const auto after = Metadata::get(index, step.pack.slug);
        QVERIFY(after.isValid());
        QCOMPARE(after.provider, ModPlatform::ResourceProvider::MODRINTH);
        QCOMPARE(after.packOrigin, QString("pack"));
        QVERIFY(after.userUpdated);
        QVERIFY(folder.exists("new.jar.disabled"));
        QVERIFY(!folder.exists("new.jar"));
        QVERIFY(!folder.exists("old.jar.disabled"));
        QCOMPARE(index.entryList({ "*.pw.toml" }, QDir::Files).size(), 1);
    }

    void folderRefreshPicksUpSourceWithoutChangingJar()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString path = QDir(temp.path()).filePath("supercoolmod.jar");
        QVERIFY(QFile::copy(QFINDTESTDATA("testdata/Resources/supercoolmod.jar"), path));
        ModFolderModel model(temp.path(), nullptr, true, true, "mods");
        QSignalSpy done(&model, &ResourceFolderModel::updateFinished);
        QVERIFY(model.update());
        QTRY_VERIFY_WITH_TIMEOUT(done.count() > 0, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!model.hasPendingParseTasks(), 10000);
        QCOMPARE(model.size(), 1);
        QVERIFY(!model.at(0).metadata());
        const auto modified = model.at(0).dateTimeChanged();

        ModPlatform::IndexedPack pack;
        pack.name = "Example";
        pack.slug = "example";
        pack.addonId = 1234;
        pack.provider = ModPlatform::ResourceProvider::FLAME;
        ModPlatform::IndexedVersion version;
        version.fileId = 101;
        version.fileName = "supercoolmod.jar";
        auto metadata = Metadata::create(model.indexDir(), pack, version);
        Metadata::update(model.indexDir(), metadata);
        done.clear();
        QVERIFY(model.update());
        QTRY_VERIFY_WITH_TIMEOUT(done.count() > 0, 10000);
        QCOMPARE(model.at(0).dateTimeChanged(), modified);
        QVERIFY(model.at(0).metadata());
        QCOMPARE(model.at(0).metadata()->projectId, pack.addonId);
        QCOMPARE(model.at(0).metadata()->fileId, version.fileId);
        QCOMPARE(model.at(0).status(), ResourceStatus::Installed);
    }
};

QTEST_GUILESS_MAIN(ResourceMetadataTest)
#include "ResourceMetadata_test.moc"
