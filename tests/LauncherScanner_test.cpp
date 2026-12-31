// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QDir>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#ifdef LAUNCHER_HAS_QTSQL
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#endif

#include "FileSystem.h"
#include "archive/ArchiveWriter.h"
#include "minecraft/PlayersFiles.h"
#include "modplatform/PackRecord.h"
#include "modplatform/helpers/OverrideUtils.h"
#include "modplatform/import_launchers/LauncherScanner.h"
#include "ui/shell/PackLinks.h"

using namespace LauncherImport;

class LauncherScannerTest : public QObject {
    Q_OBJECT

    static bool writeFile(const QString& path, const QByteArray& bytes)
    {
        if (!FS::ensureFilePathExists(path))
            return false;
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        f.write(bytes);
        return true;
    }

   private slots:
    void test_vanillaVersionIds_data()
    {
        QTest::addColumn<QString>("id");
        QTest::addColumn<QString>("uid");
        QTest::addColumn<QString>("version");

        QTest::newRow("modern forge") << "1.20.1-forge-47.2.0" << "net.minecraftforge" << "47.2.0";
        QTest::newRow("old forge") << "1.12.2-forge-14.23.5.2860" << "net.minecraftforge" << "14.23.5.2860";
        QTest::newRow("forge 1.7.10") << "1.7.10-Forge10.13.4.1614-1.7.10" << "net.minecraftforge" << "10.13.4.1614";
        QTest::newRow("forge 1.8.9") << "1.8.9-forge1.8.9-11.15.1.2318-1.8.9" << "net.minecraftforge" << "11.15.1.2318";
        QTest::newRow("forge 1.10") << "1.10-forge1.10-12.18.0.2000-1.10.0" << "net.minecraftforge" << "12.18.0.2000";
        QTest::newRow("forge 1.12.2") << "1.12.2-forge1.12.2-14.23.5.2847" << "net.minecraftforge" << "14.23.5.2847";
        QTest::newRow("neoforge") << "neoforge-21.1.65" << "net.neoforged" << "21.1.65";
        QTest::newRow("fabric") << "fabric-loader-0.15.3-1.20.1" << "net.fabricmc.fabric-loader" << "0.15.3";
        QTest::newRow("quilt") << "quilt-loader-0.21.0-1.20.1" << "org.quiltmc.quilt-loader" << "0.21.0";
        QTest::newRow("vanilla") << "1.20.1" << "" << "";
        QTest::newRow("snapshot") << "24w33a" << "" << "";
    }

    void test_vanillaVersionIds()
    {
        QFETCH(QString, id);
        QFETCH(QString, uid);
        QFETCH(QString, version);
        QString gotUid, gotVersion;
        const bool hasLoader = parseVanillaVersionId(id, gotUid, gotVersion);
        QCOMPARE(hasLoader, !uid.isEmpty());
        QCOMPARE(gotUid, uid);
        QCOMPARE(gotVersion, version);
    }

    void test_loaderUids()
    {
        QCOMPARE(loaderUidFor("Forge"), QString("net.minecraftforge"));
        QCOMPARE(loaderUidFor("neoforge"), QString("net.neoforged"));
        QCOMPARE(loaderUidFor("fabric"), QString("net.fabricmc.fabric-loader"));
        QCOMPARE(loaderUidFor("quilt"), QString("org.quiltmc.quilt-loader"));
        QCOMPARE(loaderUidFor("vanilla"), QString());
        QCOMPARE(loaderUidFor(""), QString());
    }

    void test_curseforge()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "minecraftinstance.json"),
                          R"({"name":"All the Mods 9","gameVersion":"1.20.1","baseModLoader":{"name":"forge-47.2.20","minecraftVersion":"1.20.1"}})"));
        const auto inst = parseCurseForgeInstance(dir.path());
        QVERIFY(inst.isValid());
        QCOMPARE(inst.source, Source::CurseForge);
        QCOMPARE(inst.name, QString("All the Mods 9"));
        QCOMPARE(inst.mcVersion, QString("1.20.1"));
        QCOMPARE(inst.loaderUid, QString("net.minecraftforge"));
        QCOMPARE(inst.loaderVersion, QString("47.2.20"));
        QCOMPARE(inst.gameDir, dir.path());
        QVERIFY(inst.excludes.contains("minecraftinstance.json"));
    }

    void test_curseforgeLoaderVersion_data()
    {
        QTest::addColumn<QByteArray>("loader");
        QTest::addColumn<QString>("mcVersion");
        QTest::addColumn<QString>("uid");
        QTest::addColumn<QString>("version");

        QTest::newRow("fabric") << QByteArray(R"({"name":"fabric-0.16.0-1.20.1","forgeVersion":"0.16.0","minecraftVersion":"1.20.1"})") << "1.20.1"
                                << "net.fabricmc.fabric-loader" << "0.16.0";
        QTest::newRow("fabric, name only") << QByteArray(R"({"name":"fabric-0.14.25-1.19.2"})") << "1.19.2" << "net.fabricmc.fabric-loader" << "0.14.25";
        QTest::newRow("neoforge") << QByteArray(R"({"name":"neoforge-21.1.252","forgeVersion":"21.1.252"})") << "1.21.1" << "net.neoforged"
                                  << "21.1.252";
        QTest::newRow("forge 1.12.2") << QByteArray(R"({"name":"forge-14.23.5.2860"})") << "1.12.2" << "net.minecraftforge" << "14.23.5.2860";
        QTest::newRow("twitch") << QByteArray(R"({"Name":"forge-10.13.4.1614"})") << "1.7.10" << "net.minecraftforge" << "10.13.4.1614";
    }

    void test_curseforgeLoaderVersion()
    {
        QFETCH(QByteArray, loader);
        QFETCH(QString, mcVersion);
        QFETCH(QString, uid);
        QFETCH(QString, version);
        QTemporaryDir dir;
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "minecraftinstance.json"),
                          R"({"name":"Pack","gameVersion":")" + mcVersion.toUtf8() + R"(","baseModLoader":)" + loader + "}"));
        const auto inst = parseCurseForgeInstance(dir.path());
        QCOMPARE(inst.mcVersion, mcVersion);
        QCOMPARE(inst.loaderUid, uid);
        QCOMPARE(inst.loaderVersion, version);
    }

    void test_curseforgePack()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "minecraftinstance.json"),
                          R"({"name":"My ATM9","projectID":715572,"fileID":5142600,"gameVersion":"1.20.1","lastPlayed":"2026-03-04T18:22:10.1234567Z"})"));
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "manifest.json"),
                          R"({"manifestType":"minecraftModpack","manifestVersion":1,"name":"All the Mods 9","version":"0.2.34","files":[]})"));
        const auto inst = parseCurseForgeInstance(dir.path());
        QVERIFY(inst.hasPack());
        QCOMPARE(inst.packType, QString("flame"));
        QCOMPARE(inst.packId, QString("715572"));
        QCOMPARE(inst.packVersionId, QString("5142600"));
        QCOMPARE(inst.packName, QString("All the Mods 9"));
        QCOMPARE(inst.packVersion, QString("0.2.34"));
        QCOMPARE(inst.name, QString("My ATM9"));
        QVERIFY(inst.excludes.contains("manifest.json"));
        QCOMPARE(QDateTime::fromMSecsSinceEpoch(inst.lastPlayed, QTimeZone::UTC).date(), QDate(2026, 3, 4));

        // One the player put together there: the app writes 0 for no pack, and year 1 for never.
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "minecraftinstance.json"),
                          R"({"name":"Own","projectID":0,"fileID":0,"gameVersion":"1.20.1","lastPlayed":"0001-01-01T00:00:00"})"));
        const auto own = parseCurseForgeInstance(dir.path());
        QVERIFY(own.isValid());
        QVERIFY(!own.hasPack());
        QCOMPARE(own.lastPlayed, 0);
        QVERIFY(!own.excludes.contains("manifest.json"));
    }

    void test_packsOfOtherLaunchers()
    {
        QTemporaryDir at;
        QVERIFY(writeFile(FS::PathCombine(at.path(), "instance.json"),
                          R"({"id":"1.20.1","launcher":{"name":"Mine","pack":"Fabulously Optimized","modrinthVersion":{"id":"abcd1234","project_id":"1KVo5zza","version_number":"5.4.1"}}})"));
        const auto modrinth = parseATLauncherInstance(at.path());
        QCOMPARE(modrinth.packType, QString("modrinth"));
        QCOMPARE(modrinth.packId, QString("1KVo5zza"));
        QCOMPARE(modrinth.packVersionId, QString("abcd1234"));
        QCOMPARE(modrinth.packVersion, QString("5.4.1"));
        QVERIFY(writeFile(FS::PathCombine(at.path(), "instance.json"),
                          R"({"id":"1.20.1","launcher":{"name":"Mine","pack":"RLCraft","curseForgeProject":{"id":285109},"curseForgeFile":{"id":4612979},"curseForgeManifest":{"version":"2.9.3"}}})"));
        const auto curse = parseATLauncherInstance(at.path());
        QCOMPARE(curse.packType, QString("flame"));
        QCOMPARE(curse.packId, QString("285109"));
        QCOMPARE(curse.packVersionId, QString("4612979"));
        QCOMPARE(curse.packVersion, QString("2.9.3"));

        QTemporaryDir gd;
        QVERIFY(QDir(gd.path()).mkpath("instance"));
        QVERIFY(writeFile(FS::PathCombine(gd.path(), "instance.json"),
                          R"({"name":"Cobblemon","seconds_played":7300,"last_played":"2026-05-01T10:00:00Z",
                              "modpack":{"platform":"Modrinth","project_id":"5FFgwNNP","version_id":"v1","locked":true},
                              "game_configuration":{"version":{"release":"1.21.1","modloaders":[]}}})"));
        const auto gdl = parseGDLauncherInstance(gd.path());
        QCOMPARE(gdl.packType, QString("modrinth"));
        QCOMPARE(gdl.packId, QString("5FFgwNNP"));
        QCOMPARE(gdl.playedSeconds, 7300);
        QVERIFY(gdl.lastPlayed > 0);
    }

#ifdef LAUNCHER_HAS_QTSQL
    // The three ways the Modrinth App has kept its instances, by its own published tables.
    void test_modrinthAppPacks()
    {
        const auto make = [](const QString& root, const QStringList& statements) {
            QDir().mkpath(root + "/profiles/fo");
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "make");
                db.setDatabaseName(root + "/app.db");
                if (!db.open())
                    return false;
                QSqlQuery query(db);
                for (const QString& one : statements) {
                    if (!query.exec(one)) {
                        qWarning() << query.lastError().text();
                        return false;
                    }
                }
                db.close();
            }
            QSqlDatabase::removeDatabase("make");
            return true;
        };
        const QStringList now{ "CREATE TABLE instances (id TEXT, path TEXT, applied_content_set_id TEXT, name TEXT, icon_path TEXT, last_played INTEGER, "
                               "submitted_time_played INTEGER, recent_time_played INTEGER)",
                               "CREATE TABLE instance_content_sets (id TEXT, game_version TEXT, loader TEXT, loader_version TEXT)",
                               "INSERT INTO instances VALUES ('i', 'fo', 's', 'FO', NULL, 1780000000, 3000, 600)",
                               "INSERT INTO instance_content_sets VALUES ('s', '1.21.1', 'fabric', '0.16.10')" };
        const QStringList links{ "CREATE TABLE instance_links (instance_id TEXT, link_kind TEXT, modrinth_project_id TEXT, modrinth_version_id TEXT)",
                                 "INSERT INTO instance_links VALUES ('i', 'modrinth_modpack', '1KVo5zza', 'abcd1234')" };
        QTemporaryDir linked;
        QVERIFY(make(linked.path(), now + links));
        auto found = parseModrinthAppRoot(linked.path());
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().packId, QString("1KVo5zza"));
        QCOMPARE(found.first().packVersionId, QString("abcd1234"));
        QCOMPARE(found.first().playedSeconds, 3600);
        QCOMPARE(found.first().lastPlayed, Q_INT64_C(1780000000000));
        QCOMPARE(found.first().loaderVersion, QString("0.16.10"));

        // Without the table the pack is in, the instance is still found.
        QTemporaryDir bare;
        QVERIFY(make(bare.path(), now));
        found = parseModrinthAppRoot(bare.path());
        QCOMPARE(found.size(), 1);
        QVERIFY(!found.first().hasPack());

        QTemporaryDir old;
        QVERIFY(make(old.path(), { "CREATE TABLE profiles (path TEXT, name TEXT, icon_path TEXT, game_version TEXT, mod_loader TEXT, mod_loader_version TEXT, "
                                   "linked_project_id TEXT, linked_version_id TEXT, last_played INTEGER, submitted_time_played INTEGER, recent_time_played INTEGER)",
                                   "INSERT INTO profiles VALUES ('fo', 'FO', NULL, '1.20.1', 'vanilla', NULL, NULL, NULL, NULL, 0, 0)" }));
        found = parseModrinthAppRoot(old.path());
        QCOMPARE(found.size(), 1);
        QVERIFY(!found.first().hasPack());
        QCOMPARE(found.first().lastPlayed, 0);
    }
#endif

    // Brought over before Portal took the pack along: connected only where there is no doubt which one it was.
    void test_earlierImportsFindTheirPack()
    {
        QTemporaryDir dir;
        const auto mods = [&](const QString& at, int count, int from = 0) {
            for (int i = from; i < from + count; i++)
                writeFile(dir.filePath(at + "/mods/mod" + QString::number(i) + ".jar"), "x");
        };
        const auto other = [&](const QString& name, const QString& at) {
            FoundInstance one;
            one.source = Source::CurseForge;
            one.name = name;
            one.gameDir = dir.filePath(at);
            one.mcVersion = "1.20.1";
            one.packType = "flame";
            one.packId = "1";
            one.packVersionId = "2";
            return one;
        };
        mods("theirs", 20);
        mods("moved on", 20, 10);
        mods("ours", 19);
        QVERIFY(writeFile(dir.filePath("ours/mods/mod19.jar.disabled"), "x"));
        QVERIFY(writeFile(dir.filePath("ours/mods/added.jar"), "x"));
        const QList<Portal::PackLinks::Mine> mine{ { "a", "atm9", "1.20.1", dir.filePath("ours/mods") }, { "b", "ATM9", "1.19.2", dir.filePath("ours/mods") } };

        QCOMPARE(Portal::PackLinks::match(mine, { other("ATM9", "theirs") }).keys(), QStringList{ "a" });
        // It has another version of the pack by now, there are two of them, or it has no mods to go by.
        QVERIFY(Portal::PackLinks::match(mine, { other("ATM9", "moved on") }).isEmpty());
        QVERIFY(Portal::PackLinks::match(mine, { other("ATM9", "theirs"), other("ATM9", "theirs") }).isEmpty());
        QVERIFY(Portal::PackLinks::match(mine, { other("ATM9", "nowhere") }).isEmpty());
    }

    // What an update goes by, for a pack that did not come in through Portal.
    void test_theListOfAPackIsReadFromItsFile()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath("instance");
        QVERIFY(!PackRecord::whole(root, "modrinth"));
        QVERIFY(PackRecord::whole(root, "atlauncher"));
        const QString pack = dir.filePath("pack.mrpack");
        {
            MMCZip::ArchiveWriter zip(pack);
            QVERIFY(zip.open().has_value());
            QVERIFY(zip.addFile("modrinth.index.json", QByteArray(R"({"formatVersion":1,"files":[]})")).has_value());
            QVERIFY(zip.addFile("overrides/config/a.toml", QByteArray("a = 1")).has_value());
            QVERIFY(zip.addFile("client-overrides/config/a.toml", QByteArray("a = 2")).has_value());
            QVERIFY(zip.addFile("client-overrides/mods/own.jar", QByteArray("jar")).has_value());
            QVERIFY(zip.close().has_value());
        }
        QVERIFY(PackRecord::takeArchive(pack, root, "modrinth"));
        QVERIFY(PackRecord::whole(root, "modrinth"));
        QCOMPARE(Override::readOverrides("overrides", root + "/mrpack").first(), QString("config/a.toml"));
        QVERIFY(Override::readOverrides("client-overrides", root + "/mrpack").contains("mods/own.jar"));

        // The player's own change is told from what the pack brought, which is what the game's own files had on top.
        QVERIFY(writeFile(root + "/minecraft/config/a.toml", "a = 2"));
        QVERIFY(writeFile(dir.filePath("staged/minecraft/config/a.toml"), "a = 3"));
        QVERIFY(PlayersFiles::decide(root, dir.filePath("staged"), "minecraft", {}).keepOld.isEmpty());
        QVERIFY(writeFile(root + "/minecraft/config/a.toml", "a = 7"));
        QCOMPARE(PlayersFiles::decide(root, dir.filePath("staged"), "minecraft", {}).keepOld, QStringList{ "minecraft/config/a.toml" });

        // CurseForge's own manifest is half of it, until the file has been read or an update has gone in.
        const QString curse = dir.filePath("curse");
        QVERIFY(writeFile(dir.filePath("manifest.json"), R"({"manifestType":"minecraftModpack","files":[]})"));
        QVERIFY(PackRecord::takeManifest(dir.filePath("manifest.json"), curse));
        QVERIFY(QFileInfo::exists(curse + "/flame/manifest.json"));
        QVERIFY(!PackRecord::whole(curse, "flame"));
        PackRecord::settled(curse, "flame");
        QVERIFY(PackRecord::whole(curse, "flame"));
        // Something else by that name is not one.
        QVERIFY(writeFile(dir.filePath("manifest.json"), R"({"name":"app"})"));
        QVERIFY(!PackRecord::takeManifest(dir.filePath("manifest.json"), dir.filePath("other")));
    }

    void test_curseforgeVanilla()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "minecraftinstance.json"), R"({"name":"Plain","gameVersion":"1.21"})"));
        const auto inst = parseCurseForgeInstance(dir.path());
        QVERIFY(inst.isValid());
        QVERIFY(inst.loaderUid.isEmpty());
        QVERIFY(inst.loaderDescription().isEmpty());
    }

    void test_atlauncher()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "instance.json"),
                          R"({"id":"1.20.1","launcher":{"name":"Vault Hunters","loaderVersion":{"type":"Forge","version":"47.1.3","minecraft":"1.20.1"}}})"));
        const auto inst = parseATLauncherInstance(dir.path());
        QVERIFY(inst.isValid());
        QCOMPARE(inst.source, Source::ATLauncher);
        QCOMPARE(inst.name, QString("Vault Hunters"));
        QCOMPARE(inst.loaderUid, QString("net.minecraftforge"));
        QCOMPARE(inst.loaderVersion, QString("47.1.3"));
        // an ATLauncher file must not be mistaken for an XMCL or GDLauncher one
        QVERIFY(!parseXMCLInstance(dir.path()).isValid());
        QVERIFY(!parseGDLauncherInstance(dir.path()).isValid());
    }

    void test_xmcl()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "instance.json"),
                          R"({"name":"Create Pack","runtime":{"minecraft":"1.20.1","forge":"","fabricLoader":"0.15.11","quiltLoader":""}})"));
        const auto inst = parseXMCLInstance(dir.path());
        QVERIFY(inst.isValid());
        QCOMPARE(inst.source, Source::XMCL);
        QCOMPARE(inst.loaderUid, QString("net.fabricmc.fabric-loader"));
        QCOMPARE(inst.loaderVersion, QString("0.15.11"));
        QVERIFY(!parseATLauncherInstance(dir.path()).isValid());
    }

    void test_gdlauncher()
    {
        QTemporaryDir dir;
        QVERIFY(FS::ensureFolderPathExists(FS::PathCombine(dir.path(), "instance")));
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "instance.json"),
                          R"({"name":"Carbon Pack","game_configuration":{"version":{"Standard":{"release":"1.20.4","modloaders":[{"type_":"neoforge","version":"20.4.80"}]}}}})"));
        const auto inst = parseGDLauncherInstance(dir.path());
        QVERIFY(inst.isValid());
        QCOMPARE(inst.source, Source::GDLauncher);
        QCOMPARE(inst.mcVersion, QString("1.20.4"));
        QCOMPARE(inst.loaderUid, QString("net.neoforged"));
        QCOMPARE(inst.loaderVersion, QString("20.4.80"));
        QCOMPARE(inst.gameDir, FS::PathCombine(dir.path(), "instance"));
    }

    void test_gdlauncherLegacy()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "config.json"),
                          R"({"loader":{"loaderType":"forge","mcVersion":"1.16.5","loaderVersion":"1.16.5-36.2.39"}})"));
        const auto inst = parseGDLauncherLegacyInstance(dir.path());
        QVERIFY(inst.isValid());
        QCOMPARE(inst.loaderUid, QString("net.minecraftforge"));
        // the game version prefix old GDLauncher kept on forge versions is dropped
        QCOMPARE(inst.loaderVersion, QString("36.2.39"));
    }

    void test_technic()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "bin/version.json"), R"({"id":"1.12.2-forge","inheritsFrom":"1.12.2"})"));
        QVERIFY(writeFile(FS::PathCombine(dir.path(), "mods/something.jar"), "jar"));
        const auto inst = parseTechnicInstance(dir.path());
        QVERIFY(inst.isValid());
        QCOMPARE(inst.source, Source::Technic);
        QCOMPARE(inst.gameDir, dir.path());
        // a plain mods folder without bin/ is not a Technic pack
        QTemporaryDir plain;
        QVERIFY(writeFile(FS::PathCombine(plain.path(), "mods/something.jar"), "jar"));
        QVERIFY(!parseTechnicInstance(plain.path()).isValid());
    }

    void test_multimc()
    {
        QTemporaryDir root;
        const QString inst = FS::PathCombine(root.path(), "instances", "MyPack");
        QVERIFY(writeFile(FS::PathCombine(inst, "instance.cfg"), "[General]\nInstanceType=OneSix\nname=My Pack\niconKey=creeper\n"));
        QVERIFY(writeFile(FS::PathCombine(inst, "mmc-pack.json"),
                          R"({"components":[{"uid":"net.minecraft","version":"1.20.1"},{"uid":"org.quiltmc.quilt-loader","version":"0.21.0"}],"formatVersion":1})"));
        const auto found = parseMultiMCInstance(inst, Source::PolyMC);
        QVERIFY(found.isValid());
        QVERIFY(found.isMultiMCFormat());
        QCOMPARE(found.source, Source::PolyMC);
        QCOMPARE(found.name, QString("My Pack"));
        QCOMPARE(found.mcVersion, QString("1.20.1"));
        QCOMPARE(found.loaderUid, QString("org.quiltmc.quilt-loader"));
        QCOMPARE(found.instanceDir, inst);
    }

    // Written by Prism with quotes and backslashes; the name used to arrive with them.
    void test_multimcNamesWithMarks()
    {
        QTemporaryDir dir;
        const auto nameOf = [&dir](const QString& folder, const QByteArray& line) {
            const auto inst = FS::PathCombine(dir.path(), "instances", folder);
            writeFile(FS::PathCombine(inst, "instance.cfg"), "[General]\nConfigVersion=1.3\nInstanceType=OneSix\n" + line + "\n");
            return parseMultiMCInstance(inst, Source::Prism).name;
        };
        // Raw strings inside the macros are more than moc can read.
        const QByteArray quoted = "name=\"Cobblemon, with friends\"";
        const QByteArray escaped = "name=\"The \\\"best\\\" pack; ever=1\"";
        QCOMPARE(nameOf("a", quoted), QStringLiteral("Cobblemon, with friends"));
        QCOMPARE(nameOf("b", escaped), QStringLiteral("The \"best\" pack; ever=1"));
        QCOMPARE(nameOf("c", "name=Plain"), QStringLiteral("Plain"));
        QCOMPARE(nameOf("d", "iconKey=x"), QStringLiteral("d"));
        QCOMPARE(QDir(FS::PathCombine(dir.path(), "instances", "a")).entryList(QDir::Files), QStringList{ "instance.cfg" });
    }

    void test_vanillaRoot()
    {
        QTemporaryDir root;
        const QString dot = root.path();
        QVERIFY(writeFile(FS::PathCombine(dot, "launcher_profiles.json"),
                          R"({"profiles":{
                                "a":{"name":"Fabric 1.20","lastVersionId":"fabric-loader-0.15.3-1.20.1","type":"custom"},
                                "b":{"name":"","lastVersionId":"latest-release","type":"latest-release"},
                                "c":{"name":"Plain","lastVersionId":"1.19.4","type":"custom"}
                              }})"));
        QVERIFY(writeFile(FS::PathCombine(dot, "versions/fabric-loader-0.15.3-1.20.1/fabric-loader-0.15.3-1.20.1.json"),
                          R"({"id":"fabric-loader-0.15.3-1.20.1","inheritsFrom":"1.20.1"})"));
        // without the launcher's manifest there is no way to say what "latest" is
        QCOMPARE(parseVanillaRoot(dot).size(), 2);

        QVERIFY(writeFile(FS::PathCombine(dot, "versions/version_manifest_v2.json"), R"({"latest":{"release":"1.21.8","snapshot":"25w31a"}})"));
        const auto found = parseVanillaRoot(dot);
        QCOMPARE(found.size(), 3);

        const FoundInstance* fabric = nullptr;
        const FoundInstance* plain = nullptr;
        const FoundInstance* latest = nullptr;
        for (const auto& f : found) {
            if (f.name == "Fabric 1.20")
                fabric = &f;
            if (f.name == "Plain")
                plain = &f;
            if (f.name == "Minecraft (latest release)")
                latest = &f;
        }
        QVERIFY(fabric && plain && latest);
        QCOMPARE(latest->mcVersion, QString("1.21.8"));
        QVERIFY(latest->loaderUid.isEmpty());
        QCOMPARE(fabric->mcVersion, QString("1.20.1"));
        QCOMPARE(fabric->loaderUid, QString("net.fabricmc.fabric-loader"));
        QCOMPARE(fabric->loaderVersion, QString("0.15.3"));
        QCOMPARE(plain->mcVersion, QString("1.19.4"));
        QVERIFY(plain->loaderUid.isEmpty());
        // the vanilla launcher's own folders never get copied into an instance
        QVERIFY(plain->excludes.contains("versions"));
        QVERIFY(plain->excludes.contains("libraries"));
        QVERIFY(plain->excludes.contains("assets"));
    }

    void test_scanPathDetectsInstancesFolder()
    {
        QTemporaryDir root;
        QVERIFY(writeFile(FS::PathCombine(root.path(), "Instances/One/minecraftinstance.json"), R"({"name":"One","gameVersion":"1.20.1"})"));
        QVERIFY(writeFile(FS::PathCombine(root.path(), "Instances/Two/minecraftinstance.json"), R"({"name":"Two","gameVersion":"1.18.2"})"));
        QVERIFY(writeFile(FS::PathCombine(root.path(), "Instances/Junk/readme.txt"), "not an instance"));

        // pointing at the launcher root, the instances folder, or one instance all work
        QCOMPARE(scanPath(root.path()).size(), 2);
        QCOMPARE(scanPath(FS::PathCombine(root.path(), "Instances")).size(), 2);
        QCOMPARE(scanPath(FS::PathCombine(root.path(), "Instances", "One")).size(), 1);
        QVERIFY(scanPath(FS::PathCombine(root.path(), "Instances", "Junk")).isEmpty());
        QVERIFY(scanPath(FS::PathCombine(root.path(), "does-not-exist")).isEmpty());
    }

#ifndef Q_OS_WIN
    // Where the other launchers keep their instances on Linux and macOS, each found once.
    void test_defaultLocations()
    {
        QTemporaryDir home;
        const QByteArray was = qgetenv("HOME");
        const QByteArray wasConfig = qgetenv("XDG_CONFIG_HOME");
        const QByteArray wasData = qgetenv("XDG_DATA_HOME");
        const auto back = qScopeGuard([&] {
            qputenv("HOME", was);
            wasConfig.isNull() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", wasConfig);
            wasData.isNull() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", wasData);
        });
        qputenv("HOME", home.path().toUtf8());
        qunsetenv("XDG_CONFIG_HOME");
        qunsetenv("XDG_DATA_HOME");
        const auto curse = [&](const QString& at, const QByteArray& name) {
            return writeFile(home.filePath(at) + "/minecraftinstance.json", "{\"gameVersion\":\"1.20.1\",\"name\":\"" + name + "\"}");
        };
        QStringList want{ "Curse" };
        QVERIFY(curse("Documents/curseforge/minecraft/Instances/One", "Curse"));
#ifdef Q_OS_LINUX
        // A German desktop
        QVERIFY(writeFile(home.filePath(".config/user-dirs.dirs"), "XDG_DOCUMENTS_DIR=\"$HOME/Dokumente\"\n"));
        QVERIFY(QDir().mkpath(home.filePath("Dokumente")));
        QVERIFY(curse("Dokumente/curseforge/minecraft/Instances/Two", "Curse, Dokumente"));
        want << "Curse, Dokumente";
#endif
        QStringList got;
        for (const auto& inst : scanDefaultLocations()) {
            if (inst.gameDir.startsWith(home.path()))
                got << inst.name;
        }
        got.sort();
        QCOMPARE(got, want);
    }
#endif
};

QTEST_GUILESS_MAIN(LauncherScannerTest)

#include "LauncherScanner_test.moc"
