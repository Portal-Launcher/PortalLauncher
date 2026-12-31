// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "palette/ExportRules.h"
#include "palette/PaletteIndex.h"

using namespace Portal;

namespace {

void touch(const QString& path, const QByteArray& text = QByteArray())
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(text);
}

Palette::Item made(Palette::Item::Kind kind, const QString& name, const QString& key = QString())
{
    Palette::Item item;
    item.kind = kind;
    item.name = name;
    item.key = key.isEmpty() ? name : key;
    item.hay = (name + QLatin1Char(' ') + key).toLower().simplified();
    return item;
}

}  // namespace

class ShellPaletteTest : public QObject {
    Q_OBJECT

   private slots:
    void wordsAreLowerCaseAndSplit()
    {
        QCOMPARE(Palette::words(QStringLiteral("  Sodium   EXTRA ")), QStringList({ "sodium", "extra" }));
        QVERIFY(Palette::words(QStringLiteral("   ")).isEmpty());
    }

    void everyWordHasToBeThere()
    {
        QCOMPARE(Palette::score(QStringLiteral("sodium extra"), { "sodium", "zinc" }), -1);
        // At the very start beats the start of a later word, which beats the middle of one.
        QCOMPARE(Palette::score(QStringLiteral("sodium extra"), { "sod" }), 3);
        QCOMPARE(Palette::score(QStringLiteral("sodium extra"), { "ext" }), 2);
        QCOMPARE(Palette::score(QStringLiteral("sodium extra"), { "dium" }), 1);
        QCOMPARE(Palette::score(QStringLiteral("sodium extra"), { "sod", "ext" }), 5);
    }

    void modFileNames()
    {
        bool off = false;
        QCOMPARE(Palette::modFileTitle(QStringLiteral("sodium-fabric-0.6.0+mc1.21.jar"), &off), QStringLiteral("sodium-fabric-0.6.0+mc1.21"));
        QVERIFY(!off);
        QCOMPARE(Palette::modFileTitle(QStringLiteral("Create-1.21.1-6.0.4.jar.disabled"), &off), QStringLiteral("Create-1.21.1-6.0.4"));
        QVERIFY(off);
    }

    void indexFileGivesTheName()
    {
        const QString text = QStringLiteral("name = \"Farmer's \\\"Delight\\\"\"\nfilename = 'FarmersDelight-1.21.1.jar'\nside = \"both\"\n\n[download]\nurl = \"x\"\n"
                                            "\n[update]\nname = \"not this one\"\n");
        const Palette::IndexEntry entry = Palette::parseIndexFile(text);
        QCOMPARE(entry.name, QStringLiteral("Farmer's \"Delight\""));
        QCOMPARE(entry.fileName, QStringLiteral("FarmersDelight-1.21.1.jar"));
        QVERIFY(Palette::parseIndexFile(QStringLiteral("[download]\nname = \"late\"\n")).name.isEmpty());
    }

    void scanReadsModsAndUsesTheIndex()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        touch(root + "/mods/sodium-fabric-0.6.0.jar");
        touch(root + "/mods/FarmersDelight-1.21.1.jar.disabled");
        touch(root + "/mods/notes.txt");
        touch(root + "/mods/.index/farmers-delight.pw.toml", "name = \"Farmer's Delight\"\nfilename = \"FarmersDelight-1.21.1.jar\"\n");

        const Palette::InstanceScan scan = Palette::scanInstance(root);
        QCOMPARE(scan.items.size(), 2);
        // Sorted by file name, upper and lower case together.
        QCOMPARE(scan.items.at(0).name, QStringLiteral("Farmer's Delight"));
        QCOMPARE(scan.items.at(0).key, QStringLiteral("FarmersDelight-1.21.1.jar.disabled"));
        QVERIFY(scan.items.at(0).off);
        // The file name can be typed as well as the mod's own name.
        QVERIFY(Palette::score(scan.items.at(0).hay, { "farmersdelight" }) > 0);
        QVERIFY(Palette::score(scan.items.at(0).hay, { "farmer's" }) > 0);
        QCOMPARE(scan.items.at(1).name, QStringLiteral("sodium-fabric-0.6.0"));
        QVERIFY(!scan.items.at(1).off);

        // Nothing changed: the same result comes back without reading again.
        Palette::InstanceScan marked = scan;
        marked.items[1].name = QStringLiteral("kept");
        QCOMPARE(Palette::scanInstance(root, &marked).items.at(1).name, QStringLiteral("kept"));
    }

    void packsAreFoundToo()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        touch(root + "/resourcepacks/Faithful 32x - 1.21.zip");
        touch(root + "/resourcepacks/My own/pack.mcmeta");
        touch(root + "/resourcepacks/.index/faithful.pw.toml", "name = \"Faithful\"\nfilename = \"Faithful 32x - 1.21.zip\"\n");
        touch(root + "/shaderpacks/ComplementaryReimagined_r5.4.zip");
        const Palette::InstanceScan scan = Palette::scanInstance(root);
        QCOMPARE(scan.items.size(), 3);
        QCOMPARE(scan.items.at(0).kind, Palette::Item::ResourcePack);
        QCOMPARE(scan.items.at(0).name, QStringLiteral("Faithful"));
        QCOMPARE(scan.items.at(1).name, QStringLiteral("My own"));
        QCOMPARE(scan.items.at(2).kind, Palette::Item::ShaderPack);
    }

    void theSameModIsOneAnswer()
    {
        QCOMPARE(Palette::withoutVersion(QStringLiteral("sodium-fabric-0.6.0+mc1.21")), QStringLiteral("sodium fabric"));
        QCOMPARE(Palette::withoutVersion(QStringLiteral("BSL_v8.4")), QStringLiteral("bsl"));
        QCOMPARE(Palette::withoutVersion(QStringLiteral("3dskinlayers-fabric-1.7")), QStringLiteral("3dskinlayers fabric"));
        const auto mod = [](const QString& name, const QString& file) {
            Palette::Item item = made(Palette::Item::Mod, name, file);
            item.same = Palette::withoutVersion(name);
            return item;
        };
        QHash<QString, Palette::InstanceScan> scans;
        scans["new"].items = { mod("Sodium", "sodium-0.7.jar"), mod("Sodium", "sodium-0.6.jar"), mod("Sodium Extra", "extra.jar") };
        scans["old"].items = { mod("Sodium", "sodium-0.5.jar") };
        scans["older"].items = { mod("Sodium", "sodium-0.4.jar") };
        const QList<Palette::Hit> found = Palette::find({ "new", "old", "older" }, scans, Palette::Item::Mod, { "sodium" }, 5);
        QCOMPARE(found.size(), 2);
        QCOMPARE(found.at(0).instanceId, QStringLiteral("new"));
        QCOMPARE(found.at(0).index, 0);
        // Two files of it in one instance are one instance.
        QCOMPARE(found.at(0).instances, 3);
        QCOMPARE(found.at(1).instances, 1);
    }

    void anEmptyInstanceHasNothing()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(Palette::scanInstance(dir.path()).items.isEmpty());
        QVERIFY(Palette::scanInstance(dir.path() + "/missing").items.isEmpty());
    }

    void findRanksAndKeepsKindsApart()
    {
        QHash<QString, Palette::InstanceScan> scans;
        scans["old"].items = { made(Palette::Item::Mod, "Sodium"), made(Palette::Item::World, "Sodium mines", "sodium-mines") };
        scans["new"].items = { made(Palette::Item::Mod, "Reese's Sodium Options"), made(Palette::Item::Mod, "Sodium Extra"),
                               made(Palette::Item::Server, "Sodium SMP", "play.sodium.example") };
        const QStringList order{ "new", "old" };

        const QList<Palette::Hit> mods = Palette::find(order, scans, Palette::Item::Mod, { "sodium" }, 5);
        QCOMPARE(mods.size(), 3);
        // The two that start with the word come first, the instance played last ahead of the other.
        QCOMPARE(mods.at(0).instanceId, QStringLiteral("new"));
        QCOMPARE(mods.at(0).index, 1);
        QCOMPARE(mods.at(1).instanceId, QStringLiteral("old"));
        QCOMPARE(mods.at(2).instanceId, QStringLiteral("new"));
        QCOMPARE(mods.at(2).index, 0);

        QCOMPARE(Palette::find(order, scans, Palette::Item::Mod, { "sodium" }, 2).size(), 2);
        QCOMPARE(Palette::find(order, scans, Palette::Item::World, { "sodium" }, 5).size(), 1);
        // A server is found by its address too.
        QCOMPARE(Palette::find(order, scans, Palette::Item::Server, { "play.sodium" }, 5).size(), 1);
        QVERIFY(Palette::find(order, scans, Palette::Item::Mod, {}, 5).isEmpty());
        QVERIFY(Palette::find({ "gone" }, scans, Palette::Item::Mod, { "sodium" }, 5).isEmpty());
    }

    void exportLeavesOutWhatNobodyWants()
    {
        Export::Rules zip;
        QVERIFY(Export::excluded("minecraft/logs/latest.log", "minecraft", zip));
        QVERIFY(Export::excluded("minecraft/crash-reports", "minecraft", zip));
        QVERIFY(Export::excluded(".minecraft/.fabric/remapped.jar", ".minecraft", zip));
        QVERIFY(Export::excluded("minecraft/mods/Thumbs.db", "minecraft", zip));
        for (const char* notes : { "shared-instance.json", ".portal-hunt.json", ".portal-swap", ".portal-swap/kept/minecraft/mods/a.jar" })
            QVERIFY(Export::excluded(notes, "minecraft", zip));
        QVERIFY(Export::excluded("minecraft/.portal/stats/server-a1b2c3.json", "minecraft", zip));
        QVERIFY(Export::excluded("backups/worlds/a/1.zip", "minecraft", zip));
        QVERIFY(Export::excluded("minecraft/screenshots/a.png", "minecraft", zip));
        QVERIFY(!Export::excluded("minecraft/saves/World/level.dat", "minecraft", zip));
        QVERIFY(!Export::excluded("minecraft/mods/.index/sodium.pw.toml", "minecraft", zip));
        QVERIFY(!Export::excluded("instance.cfg", "minecraft", zip));
        // A folder that only starts with the same letters is not the folder.
        QVERIFY(!Export::excluded("minecraft/logs-kept/a.txt", "minecraft", zip));

        zip.worlds = false;
        zip.backups = true;
        zip.screenshots = true;
        QVERIFY(Export::excluded("minecraft/saves/World/level.dat", "minecraft", zip));
        QVERIFY(!Export::excluded("backups/worlds/a/1.zip", "minecraft", zip));
        QVERIFY(Export::excluded("backups/servers/servers-1.dat", "minecraft", zip));
        QVERIFY(!Export::excluded("minecraft/screenshots/a.png", "minecraft", zip));

        Export::Rules pack;
        pack.format = QStringLiteral("mrpack");
        pack.worlds = false;
        QVERIFY(Export::excluded("minecraft/mods/.index/sodium.pw.toml", "minecraft", pack));
        QVERIFY(Export::excluded("minecraft/mods/.index", "minecraft", pack));
        QVERIFY(!Export::excluded("minecraft/mods/sodium.jar", "minecraft", pack));
        QVERIFY(!Export::excluded("minecraft/config/sodium-options.json", "minecraft", pack));

        // What is the player's own, by choice.
        QVERIFY(!Export::excluded("minecraft/options.txt", "minecraft", pack));
        pack.settings = false;
        for (const char* own : { "options.txt", "optionsof.txt", "servers.dat", "servers.dat_old" })
            QVERIFY(Export::excluded(QStringLiteral("minecraft/") + own, "minecraft", pack));
        QVERIFY(!Export::excluded("minecraft/config/options.txt", "minecraft", pack));
        QVERIFY(Export::excluded("minecraft/backups/World.zip", "minecraft", pack));
    }

    void exportFileNames()
    {
        QCOMPARE(Export::fileName("My pack", "mrpack"), QStringLiteral("My pack.mrpack"));
        QCOMPARE(Export::fileName("  ", "zip"), QStringLiteral("instance.zip"));
        QVERIFY(!Export::fileName("a/b:c", "curseforge").contains(QLatin1Char('/')));
        QCOMPARE(Export::withExtension("C:/x/pack", "mrpack"), QStringLiteral("C:/x/pack.mrpack"));
        QCOMPARE(Export::withExtension("C:/x/pack.zip", "mrpack"), QStringLiteral("C:/x/pack.zip"));
        QCOMPARE(Export::withExtension("C:/x/pack", "curseforge"), QStringLiteral("C:/x/pack.zip"));
        QVERIFY(Export::withExtension(QString(), "zip").isEmpty());
    }
};

QTEST_GUILESS_MAIN(ShellPaletteTest)

#include "ShellPalette_test.moc"
