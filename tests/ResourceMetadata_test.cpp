// SPDX-License-Identifier: GPL-3.0-only
#include <QTemporaryDir>
#include <QTest>
#include <QSignalSpy>

#include "discover/DiscoverInstall.h"
#include "minecraft/mod/MetadataHandler.h"
#include "minecraft/mod/ModFolderModel.h"
#include "minecraft/mod/tasks/LocalResourceUpdateTask.h"

class ResourceMetadataTest : public QObject {
    Q_OBJECT
   private slots:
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
