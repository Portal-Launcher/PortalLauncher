// SPDX-License-Identifier: GPL-3.0-only
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include "ui/shell/InstanceContent.h"
#include "ui/shell/InstanceContentFacts.h"

using Portal::InstanceContentView;
namespace Facts = Portal::ContentFacts;
using Entry = InstanceContentView::Entry;

namespace {

Entry entry(const QString& name, bool enabled = true)
{
    Entry out;
    out.name = name;
    out.enabled = enabled;
    return out;
}

QStringList names(const QList<Entry>& entries, const InstanceContentView::Result& result)
{
    QStringList out;
    for (int index : result.order)
        out.append(entries.at(index).name);
    return out;
}

QString options(const QString& packs, const QString& marked = QString())
{
    QString text = QStringLiteral("version:3955\nfov:0.0\nresourcePacks:") + packs + QStringLiteral("\n");
    if (!marked.isNull())
        text += QStringLiteral("incompatibleResourcePacks:") + marked + QStringLiteral("\n");
    return text + QStringLiteral("lang:en_us\n");
}

}  // namespace

class InstanceContentPolishTest : public QObject {
    Q_OBJECT

   private slots:
    // Who needs whom

    void modsFindWhatTheyNeed()
    {
        const QList<Facts::Mod> mods = {
            { "mod:sodium.jar", "sodium", {}, true },
            { "mod:iris.jar", "iris", { "sodium", "minecraft", "fabricloader", "java" }, true },
            { "mod:extras.jar", "sodium-extra", { "Sodium" }, true },
        };
        const Facts::Links links = Facts::link(mods);
        QCOMPARE(links.needs.value("mod:iris.jar"), (QStringList{ "mod:sodium.jar" }));
        // The other way round, in the order the files come.
        QCOMPARE(links.neededBy.value("mod:sodium.jar"), (QStringList{ "mod:iris.jar", "mod:extras.jar" }));
        // The game, Java and the loader are not files, so nobody is told they are missing.
        QVERIFY(links.elsewhere.isEmpty());
        QVERIFY(links.needsOff.isEmpty());
        QVERIFY(links.sameAs.isEmpty());
    }

    void aLibraryThatIsOffIsTrouble()
    {
        QList<Facts::Mod> mods = {
            { "mod:lib.jar", "pathlib", {}, false },
            { "mod:addon.jar", "trailmarkers", { "pathlib" }, true },
        };
        Facts::Links links = Facts::link(mods);
        QCOMPARE(links.needsOff.value("mod:addon.jar"), (QStringList{ "mod:lib.jar" }));
        QCOMPARE(links.needs.value("mod:addon.jar"), (QStringList{ "mod:lib.jar" }));
        // Both off: nothing will go wrong, because nothing will load.
        mods[1].enabled = false;
        links = Facts::link(mods);
        QVERIFY(links.needsOff.isEmpty());
        // Both on: fine.
        mods[0].enabled = true;
        mods[1].enabled = true;
        QVERIFY(Facts::link(mods).needsOff.isEmpty());
    }

    void whatNoFileProvidesIsOnlyNoted()
    {
        const QList<Facts::Mod> mods = { { "mod:a.jar", "a", { "geckolib", "a", "geckolib", "forge" }, true } };
        const Facts::Links links = Facts::link(mods);
        // Once, without itself and without the loader.
        QCOMPARE(links.elsewhere.value("mod:a.jar"), (QStringList{ "geckolib" }));
        QVERIFY(links.needs.isEmpty());
        QVERIFY(links.needsOff.isEmpty());
    }

    void theSameModTwice()
    {
        QList<Facts::Mod> mods = {
            { "mod:crops-3.16.jar", "advancedcrops", {}, true },
            { "mod:crops-3.8.jar", "advancedcrops", {}, true },
            { "mod:other.jar", "other", { "advancedcrops" }, true },
            { "mod:nameless.jar", QString(), {}, true },
            { "mod:nameless2.jar", QString(), {}, true },
        };
        Facts::Links links = Facts::link(mods);
        QCOMPARE(links.sameAs.value("mod:crops-3.16.jar"), QStringLiteral("mod:crops-3.8.jar"));
        QCOMPARE(links.sameAs.value("mod:crops-3.8.jar"), QStringLiteral("mod:crops-3.16.jar"));
        // Files that do not say what they are cannot be called the same thing.
        QCOMPARE(links.sameAs.size(), 2);
        // One of the two switched off settles it, and the one that is on is the one others lean on.
        mods[0].enabled = false;
        links = Facts::link(mods);
        QVERIFY(links.sameAs.isEmpty());
        QCOMPARE(links.needs.value("mod:other.jar"), (QStringList{ "mod:crops-3.8.jar" }));
        QVERIFY(links.needsOff.isEmpty());
    }

    void platformIds()
    {
        for (const char* id : { "minecraft", "java", "forge", "neoforge", "fabricloader", "quilt_loader", "Minecraft" })
            QVERIFY2(Facts::isPlatform(QString::fromLatin1(id)), id);
        for (const char* id : { "fabric-api", "sodium", "architectury", "" })
            QVERIFY2(!Facts::isPlatform(QString::fromLatin1(id)), id);
    }

    // What a pack brought

    void modrinthPackListsPathsAndProjects()
    {
        QJsonArray files;
        files.append(QJsonObject{ { "path", "mods/sodium-fabric-0.6.0.jar" },
                                  { "downloads", QJsonArray{ "https://cdn.modrinth.com/data/AANobbMI/versions/abc123/sodium-fabric-0.6.0.jar" } } });
        files.append(QJsonObject{ { "path", "resourcepacks\\Faithful.zip" }, { "downloads", QJsonArray{ "https://example.org/Faithful.zip" } } });
        const QByteArray index = QJsonDocument(QJsonObject{ { "formatVersion", 1 }, { "files", files } }).toJson();
        const Facts::PackFiles pack = Facts::modrinthPack(index, "mods/local-tweak.jar\r\nconfig/sodium.json\n\n");
        QVERIFY(pack.known);
        QVERIFY(Facts::fromPack(pack, "mods/sodium-fabric-0.6.0.jar", QString()));
        // Switched off, or with another way of writing the path, it is still the pack's file.
        QVERIFY(Facts::fromPack(pack, "mods\\Sodium-Fabric-0.6.0.jar.disabled", QString()));
        QVERIFY(Facts::fromPack(pack, "resourcepacks/Faithful.zip", QString()));
        // Updated since: another file name, the same project.
        QVERIFY(Facts::fromPack(pack, "mods/sodium-fabric-0.6.5.jar", "AANobbMI"));
        // Files the pack shipped inside itself.
        QVERIFY(Facts::fromPack(pack, "mods/local-tweak.jar", QString()));
        // Something the person added.
        QVERIFY(!Facts::fromPack(pack, "mods/jade-15.jar", "nvQzSEkH"));
        QVERIFY(!Facts::fromPack(pack, "mods/jade-15.jar", QString()));
    }

    void flamePackListsProjects()
    {
        QJsonArray files;
        files.append(QJsonObject{ { "projectID", 238222 }, { "fileID", 5101366 }, { "required", true } });
        files.append(QJsonObject{ { "projectID", 32274 }, { "fileID", 4812200 }, { "required", true } });
        const QByteArray manifest = QJsonDocument(QJsonObject{ { "manifestVersion", 1 }, { "files", files } }).toJson();
        const Facts::PackFiles pack = Facts::flamePack(manifest, "mods/bundled.jar\n");
        QVERIFY(pack.known);
        QVERIFY(Facts::fromPack(pack, "mods/jei-1.21.1.jar", "238222"));
        QVERIFY(Facts::fromPack(pack, "mods/bundled.jar", QString()));
        QVERIFY(!Facts::fromPack(pack, "mods/jei-1.21.1.jar", "999"));
    }

    void noListMeansNothingIsKnown()
    {
        QVERIFY(!Facts::modrinthPack(QByteArray(), QByteArray()).known);
        QVERIFY(!Facts::modrinthPack("not json", "mods/a.jar").known);
        QVERIFY(!Facts::flamePack("{}", QByteArray()).known);
        // And then nothing is said to be the pack's.
        QVERIFY(!Facts::fromPack(Facts::PackFiles{}, "mods/a.jar", "abc"));
    }

    // The game's own order of resource packs

    void orderIsReadFromOptions()
    {
        QCOMPARE(Facts::resourcePackOrder(options("[\"vanilla\",\"fabric\",\"file/Faithful 32x.zip\",\"file/Fresh Animations\"]")),
                 (QStringList{ "Faithful 32x.zip", "Fresh Animations" }));
        // Before 1.13 the game wrote bare file names.
        QCOMPARE(Facts::resourcePackOrder(options("[\"Faithful.zip\"]")), (QStringList{ "Faithful.zip" }));
        QVERIFY(Facts::resourcePackOrder(options("[]")).isEmpty());
        QVERIFY(Facts::resourcePackOrder(QStringLiteral("fov:0.0\n")).isEmpty());
        QVERIFY(Facts::resourcePackOrder(options("not a list")).isEmpty());
    }

    void orderIsWrittenBackAndNothingElseMoves()
    {
        const QString before = options("[\"vanilla\",\"fabric\",\"file/A.zip\",\"file/B.zip\"]", "[\"file/B.zip\",\"file/Old.zip\"]");
        const QString after = Facts::withResourcePackOrder(before, { "B.zip", "A.zip", "C.zip" });
        QCOMPARE(Facts::resourcePackOrder(after), (QStringList{ "B.zip", "A.zip", "C.zip" }));
        // Built-in packs stay in front, in the order they had.
        QVERIFY(after.contains(QStringLiteral("resourcePacks:[\"vanilla\",\"fabric\",\"file/B.zip\",\"file/A.zip\",\"file/C.zip\"]\n")));
        // A pack that is no longer selected is no longer marked either; one that still is keeps its mark.
        QVERIFY(after.contains(QStringLiteral("incompatibleResourcePacks:[\"file/B.zip\"]\n")));
        // Every other line is as it was.
        QVERIFY(after.startsWith(QStringLiteral("version:3955\nfov:0.0\n")));
        QVERIFY(after.endsWith(QStringLiteral("lang:en_us\n")));
        QCOMPARE(after.count(QLatin1Char('\n')), before.count(QLatin1Char('\n')));
    }

    void orderKeepsTheShapeTheGameWrote()
    {
        // An old game keeps its bare names.
        const QString old = Facts::withResourcePackOrder(options("[\"A.zip\",\"B.zip\"]"), { "B.zip", "A.zip" });
        QVERIFY(old.contains(QStringLiteral("resourcePacks:[\"B.zip\",\"A.zip\"]")));
        // So does one that has nothing selected yet: 1.12.2 says so through its data version, 1.8 by having none.
        QVERIFY(Facts::withResourcePackOrder(QStringLiteral("version:1343\nresourcePacks:[]\n"), { "A.zip" }).contains(QStringLiteral("resourcePacks:[\"A.zip\"]")));
        QVERIFY(Facts::withResourcePackOrder(QStringLiteral("fov:0.0\nresourcePacks:[]\n"), { "A.zip" }).contains(QStringLiteral("resourcePacks:[\"A.zip\"]")));
        QVERIFY(Facts::withResourcePackOrder(QStringLiteral("version:3465\nresourcePacks:[]\n"), { "A.zip" }).contains(QStringLiteral("resourcePacks:[\"file/A.zip\"]")));
        // Windows line ends survive.
        const QString windows = QStringLiteral("fov:0.0\r\nresourcePacks:[\"file/A.zip\"]\r\nlang:en_us\r\n");
        QCOMPARE(Facts::withResourcePackOrder(windows, { "A.zip", "B.zip" }), QStringLiteral("fov:0.0\r\nresourcePacks:[\"file/A.zip\",\"file/B.zip\"]\r\nlang:en_us\r\n"));
        // A file that never had the line gets one.
        QCOMPARE(Facts::withResourcePackOrder(QStringLiteral("fov:0.0"), { "A.zip" }), QStringLiteral("fov:0.0\nresourcePacks:[\"file/A.zip\"]\n"));
        // Asking for what is already there changes nothing at all.
        const QString same = options("[\"vanilla\",\"file/A.zip\"]");
        QCOMPARE(Facts::withResourcePackOrder(same, { "A.zip" }), same);
    }

    // The file is the game's: what is not about the packs comes out as it went in, in whatever writing it is.
    void theGamesOptionsKeepTheirBytes()
    {
        const QByteArray old = "lastServer:caf\xe9.example\nresourcePacks:[\"A.zip\"]\n";
        const Facts::GameText latin(old);
        QVERIFY(!latin.utf8);
        const auto changed = latin.bytesOf(Facts::withResourcePackOrder(latin.text, { "B.zip" }));
        QVERIFY(changed);
        QCOMPARE(*changed, QByteArray("lastServer:caf\xe9.example\nresourcePacks:[\"B.zip\"]\n"));
        // A name this file has no letters for is refused, not written as question marks.
        QVERIFY(!latin.bytesOf(QStringLiteral("resourcePacks:[\"\u6728.zip\"]")));

        const QByteArray now = QStringLiteral("lastServer:caf\u00e9.example\nresourcePacks:[\"file/A.zip\"]\n").toUtf8();
        const Facts::GameText utf8(now);
        QVERIFY(utf8.utf8);
        QCOMPARE(*utf8.bytesOf(utf8.text), now);
    }

    void shaderInUse()
    {
        QCOMPARE(Facts::irisShader(QStringLiteral("#Thu\nshaderPack=ComplementaryReimagined_r5.3.zip\nenableShaders=true\n")), QStringLiteral("ComplementaryReimagined_r5.3.zip"));
        QVERIFY(Facts::irisShader(QStringLiteral("shaderPack=Complementary.zip\nenableShaders=false\n")).isEmpty());
        QVERIFY(Facts::irisShader(QString()).isEmpty());
        QCOMPARE(Facts::optifineShader(QStringLiteral("shaderPack=BSL_v8.zip\n")), QStringLiteral("BSL_v8.zip"));
        QVERIFY(Facts::optifineShader(QStringLiteral("shaderPack=OFF\n")).isEmpty());
        QVERIFY(Facts::optifineShader(QStringLiteral("shaderPack=(internal)\n")).isEmpty());
    }

    // Headings and the orders that came with them

    void rowsGoUnderHeadings()
    {
        QList<Entry> entries = { entry("Zoom"), entry("Jade"), entry("Sodium"), entry("Create"), entry("Appleskin") };
        entries[0].origin = "added";
        entries[1].origin = "pack";
        entries[2].origin = "pack";
        entries[3].origin = "added";
        entries[4].origin = "pack";
        InstanceContentView::Query query;
        query.groupBy = "origin";
        const auto result = InstanceContentView::arrange(entries, query);
        // What the person added first, each part by name.
        QCOMPARE(names(entries, result), (QStringList{ "Create", "Zoom", "Appleskin", "Jade", "Sodium" }));
        QCOMPARE(result.heads, (QStringList{ "added", "added", "pack", "pack", "pack" }));
        QCOMPARE(result.sections.size(), 2);
        QCOMPARE(result.sections.at(0), (QPair<QString, int>("added", 2)));
        QCOMPARE(result.sections.at(1), (QPair<QString, int>("pack", 3)));
    }

    void headingsFollowTheFilterAndTheSort()
    {
        QList<Entry> entries = { entry("A"), entry("B", false), entry("C"), entry("D", false) };
        entries[0].size = 10;
        entries[1].size = 40;
        entries[2].size = 30;
        entries[3].size = 20;
        InstanceContentView::Query query;
        query.groupBy = "enabled";
        query.sort = "size";
        auto result = InstanceContentView::arrange(entries, query);
        QCOMPARE(names(entries, result), (QStringList{ "C", "A", "B", "D" }));
        QCOMPARE(result.sections.at(0), (QPair<QString, int>("on", 2)));
        QCOMPARE(result.sections.at(1), (QPair<QString, int>("off", 2)));
        // A heading with no rows left under it is not shown.
        query.filter = "enabled";
        result = InstanceContentView::arrange(entries, query);
        QCOMPARE(result.sections.size(), 1);
        QCOMPARE(result.sections.at(0).first, QStringLiteral("on"));
        // Without headings there are none.
        query.groupBy.clear();
        result = InstanceContentView::arrange(entries, query);
        QVERIFY(result.heads.isEmpty());
        QVERIFY(result.sections.isEmpty());
    }

    void sourcesAndTagsAsHeadings()
    {
        QList<Entry> entries = { entry("Local tweak"), entry("Jade"), entry("JEI"), entry("Sodium"), entry("Loose") };
        entries[1].source = "modrinth";
        entries[2].source = "curseforge";
        entries[3].source = "modrinth";
        entries[1].group = "Utility";
        entries[3].group = "Performance";
        entries[2].group = "Utility";
        InstanceContentView::Query query;
        query.groupBy = "source";
        auto result = InstanceContentView::arrange(entries, query);
        QCOMPARE(names(entries, result), (QStringList{ "Jade", "Sodium", "JEI", "Local tweak", "Loose" }));
        QCOMPARE(result.sections.at(2), (QPair<QString, int>("local", 2)));
        // Tags by name, the files without one at the end.
        query.groupBy = "group";
        result = InstanceContentView::arrange(entries, query);
        QCOMPARE(names(entries, result), (QStringList{ "Sodium", "Jade", "JEI", "Local tweak", "Loose" }));
        QCOMPARE(result.heads, (QStringList{ "Performance", "Utility", "Utility", "", "" }));
    }

    void newOrders()
    {
        QList<Entry> entries = { entry("A"), entry("B"), entry("C"), entry("D") };
        // Game order: the pack that wins on top, the ones the game has not selected below, by name.
        entries[0].order = -1;
        entries[1].order = 0;
        entries[2].order = 2;
        entries[3].order = 1;
        InstanceContentView::Query query;
        query.sort = "order";
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "C", "D", "B", "A" }));
        // Recently updated, never updated last.
        entries[0].updated = 0;
        entries[1].updated = 300;
        entries[2].updated = 100;
        entries[3].updated = 0;
        query.sort = "updated";
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "B", "C", "A", "D" }));
        // On first.
        entries[0].enabled = false;
        entries[2].enabled = false;
        query.sort = "enabled";
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "B", "D", "A", "C" }));
    }

    void problemsAreCountedAndCanBeTheFilter()
    {
        QList<Entry> entries = { entry("Fine"), entry("Twice"), entry("Other loader") };
        entries[1].trouble = true;
        entries[2].trouble = true;
        InstanceContentView::Query query;
        QCOMPARE(InstanceContentView::arrange(entries, query).trouble, 2);
        query.filter = "trouble";
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "Other loader", "Twice" }));
    }

    void searchReadsDescriptionsAndSources()
    {
        QList<Entry> entries = { entry("Sodium"), entry("Jade") };
        entries[0].description = "A modern rendering engine";
        entries[1].description = "Shows what you are looking at";
        entries[1].source = "modrinth";
        InstanceContentView::Query query;
        query.search = "rendering";
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "Sodium" }));
        query.search = "modrinth";
        QCOMPARE(names(entries, InstanceContentView::arrange(entries, query)), (QStringList{ "Jade" }));
    }
};

QTEST_GUILESS_MAIN(InstanceContentPolishTest)

#include "InstanceContentPolish_test.moc"
