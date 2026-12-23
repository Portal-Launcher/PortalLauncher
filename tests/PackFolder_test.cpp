// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include <modplatform/flame/PackManifest.h>
#include <modplatform/helpers/PackFolder.h>

class PackFolderTest : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;

    void write(const QString& path)
    {
        const QString full = m_dir->filePath(path);
        QVERIFY(QDir().mkpath(QFileInfo(full).path()));
        QFile file(full);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
    }
    bool there(const QString& path) const { return QFileInfo::exists(m_dir->filePath(path)); }

   private slots:
    void init() { m_dir = std::make_unique<QTemporaryDir>(); }

    void aModrinthPackKeepsWhatItsFormatHas()
    {
        const QStringList kept = { "modrinth.index.json", "overrides/mods/a.jar", "overrides/patches/mine.json", "client-overrides/options.txt", "icon.png" };
        const QStringList left = { "patches/net.minecraft.json", "libraries/a.jar", "jarmods/a.jar", "shared-instance.json",
                                   "mmc-pack.json", "minecraft/mods/b.jar", "mrpack/overrides.txt", ".hidden" };
        for (const QString& path : kept + left)
            write(path);
        QStringList leftOut;
        QVERIFY(PackFolder::keepOnly(m_dir->path(), PackFolder::modrinthParts(), &leftOut));
        for (const QString& path : kept)
            QVERIFY2(there(path), qPrintable(path));
        for (const QString& path : left)
            QVERIFY2(!there(path), qPrintable(path));
        QCOMPARE(leftOut.size(), left.size());
    }

    void aCurseForgePackKeepsTheFolderItNames_data()
    {
        QTest::addColumn<QString>("overrides");
        QTest::addColumn<QString>("kept");
        QTest::newRow("the usual one") << "overrides" << "overrides/config/a.cfg";
        QTest::newRow("another name") << "client files" << "client files/config/a.cfg";
        QTest::newRow("a slash at the end") << "./overrides/" << "overrides/config/a.cfg";
        QTest::newRow("one in another") << "patches/files" << "patches/files/config/a.cfg";
    }
    void aCurseForgePackKeepsTheFolderItNames()
    {
        QFETCH(QString, overrides);
        QFETCH(QString, kept);
        for (const QString& path : { QStringLiteral("manifest.json"), QStringLiteral("modlist.html"), kept })
            write(path);
        write("patches/net.minecraft.json");
        write("server files/start.bat");
        QVERIFY(PackFolder::keepOnly(m_dir->path(), PackFolder::flameParts(overrides)));
        QVERIFY(there("manifest.json"));
        QVERIFY(there("modlist.html"));
        QVERIFY(there(kept));
        QVERIFY(!there("patches/net.minecraft.json"));
        QVERIFY(!there("server files"));
    }

    void aFolderOutsideThePackIsNotOneOfItsParts()
    {
        write("manifest.json");
        write("patches/net.minecraft.json");
        for (const char* overrides : { "", ".", "..", "../..", "/" }) {
            QVERIFY(PackFolder::keepOnly(m_dir->path(), PackFolder::flameParts(overrides)));
            QVERIFY(there("manifest.json"));
            QVERIFY(!there("patches"));
        }
    }

    void aTechnicPackIsItsGameFolder()
    {
        write("minecraft/bin/modpack.jar");
        write("libraries/a.jar");
        QVERIFY(PackFolder::keepOnly(m_dir->path(), PackFolder::technicParts()));
        QVERIFY(there("minecraft/bin/modpack.jar"));
        QVERIFY(!there("libraries"));
    }

    void aCurseForgeManifestNamesVersions_data()
    {
        QTest::addColumn<QString>("minecraft");
        QTest::addColumn<QString>("loader");
        QTest::addColumn<bool>("taken");
        QTest::newRow("forge") << "1.20.1" << "forge-47.2.0" << true;
        QTest::newRow("dots at the end") << "1.7.10." << "forge-10.13.4.1614-1.7.10" << true;
        QTest::newRow("a path for the game") << "../../1" << "forge-47.2.0" << false;
        QTest::newRow("a path for the loader") << "1.20.1" << "forge-/../../1" << false;
    }
    void aCurseForgeManifestNamesVersions()
    {
        QFETCH(QString, minecraft);
        QFETCH(QString, loader);
        QFETCH(bool, taken);
        const QJsonObject game{ { "version", minecraft }, { "modLoaders", QJsonArray{ QJsonObject{ { "id", loader }, { "primary", true } } } } };
        const QJsonObject manifest{ { "manifestType", "minecraftModpack" }, { "manifestVersion", 1 }, { "minecraft", game } };
        QFile file(m_dir->filePath("manifest.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(manifest).toJson());
        file.close();
        Flame::Manifest pack;
        QCOMPARE(Flame::loadManifest(pack, file.fileName()).has_value(), taken);
    }

    void everyFileThatWouldRunIsNamed()
    {
        for (const char* path : { "minecraft/mods/a.jar", "minecraft/mods/1.7.10/b.jar", "minecraft/coremods/c.jar", "minecraft/jarmods/d.zip",
                                  "minecraft/config/e.cfg", "minecraft/resourcepacks/f.zip" })
            write(path);
        QStringList files = PackFolder::filesThatRun(m_dir->filePath("minecraft"));
        files.sort();
        QCOMPARE(files, QStringList({ "coremods/c.jar", "jarmods/d.zip", "mods/1.7.10/b.jar", "mods/a.jar" }));
        QVERIFY(PackFolder::filesThatRun(m_dir->filePath("nothing")).isEmpty());
    }
};

QTEST_GUILESS_MAIN(PackFolderTest)

#include "PackFolder_test.moc"
