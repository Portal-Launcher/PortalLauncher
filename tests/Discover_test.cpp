// SPDX-License-Identifier: GPL-3.0-only
#include <QJsonDocument>
#include <QTest>
#include <QUrlQuery>

#include "discover/DiscoverInstall.h"
#include "discover/DiscoverMatch.h"
#include "discover/DiscoverParse.h"
#include "discover/DiscoverQuery.h"

using namespace Discovery;

class DiscoverTest : public QObject {
    Q_OBJECT

    static QVariantMap row(const QString& id, const QString& title, const QString& author, const QString& source, const QString& slug = QString(), double downloads = 0)
    {
        return { { "id", id }, { "title", title }, { "author", author }, { "source", source }, { "slug", slug }, { "type", "mod" }, { "downloads", downloads }, { "alsoOn", QString() } };
    }

    static QVariantMap version(const QString& id, const QString& channel, const QStringList& games, const QStringList& loaders)
    {
        return { { "id", id }, { "channel", channel }, { "gameVersions", games }, { "loaders", loaders } };
    }

   private slots:
    void facetsHoldEveryFilter()
    {
        Filters f;
        f.type = "mod";
        f.gameVersions = { "1.21.1", "1.20.1" };
        f.loaders = { "fabric" };
        f.categories = { "optimization", "utility" };
        f.environment = "client";
        f.openSource = true;
        const QJsonDocument doc = QJsonDocument::fromJson(modrinthFacets(f).toUtf8());
        QVERIFY(doc.isArray());
        const QJsonArray groups = doc.array();
        QCOMPARE(groups.at(0).toArray().at(0).toString(), QString("project_type:mod"));
        // Versions are one "any of" group.
        QCOMPARE(groups.at(1).toArray().size(), 2);
        QCOMPARE(groups.at(1).toArray().at(1).toString(), QString("versions:1.20.1"));
        QCOMPARE(groups.at(2).toArray().at(0).toString(), QString("categories:fabric"));
        // Each category is its own group, so a result needs both.
        QCOMPARE(groups.at(3).toArray().at(0).toString(), QString("categories:optimization"));
        QCOMPARE(groups.at(4).toArray().at(0).toString(), QString("categories:utility"));
        QCOMPARE(groups.at(5).toArray().at(1).toString(), QString("client_side:optional"));
        QCOMPARE(groups.at(6).toArray().at(0).toString(), QString("open_source:true"));
    }

    void searchUrlIsEncoded()
    {
        Filters f;
        f.sort = "downloads";
        const QUrl url = modrinthSearchUrl("https://api.modrinth.com/v2", "create & more", f, 30, 30);
        const QUrlQuery query(url);
        QCOMPARE(query.queryItemValue("query", QUrl::FullyDecoded), QString("create & more"));
        QCOMPARE(query.queryItemValue("index"), QString("downloads"));
        QCOMPARE(query.queryItemValue("offset"), QString("30"));
        QVERIFY(!url.toString(QUrl::FullyEncoded).contains(' '));
    }

    void quiltAlsoRunsFabricMods()
    {
        Filters f = Filters::fromVariant({ { "type", "mod" }, { "loaders", QStringList{ "quilt" } } });
        QCOMPARE(f.loadersWanted(), QStringList({ "quilt", "fabric" }));
        // Shaders have no loader of their own to widen.
        Filters s = Filters::fromVariant({ { "type", "shader" }, { "loaders", QStringList{ "iris" } } });
        QCOMPARE(s.loadersWanted(), QStringList({ "iris" }));
    }

    void instanceNeedsReplaceWhatWasTicked()
    {
        Filters f = Filters::fromVariant({ { "type", "mod" }, { "gameVersions", QStringList{ "1.16.5" } }, { "loaders", QStringList{ "forge" } } });
        f.fitVersion = "1.21.1";
        f.fitLoader = "neoforge";
        QCOMPARE(f.versionsWanted(), QStringList({ "1.21.1" }));
        QCOMPARE(f.loadersWanted(), QStringList({ "neoforge" }));
    }

    void curseforgeIsLeftOutWhenItCannotAnswer()
    {
        QVERIFY(Filters::fromVariant({ { "type", "mod" } }).curseforgeCanAnswer());
        QVERIFY(!Filters::fromVariant({ { "type", "mod" }, { "environment", "client" } }).curseforgeCanAnswer());
        QVERIFY(!Filters::fromVariant({ { "type", "mod" }, { "openSource", true } }).curseforgeCanAnswer());
        QVERIFY(!Filters::fromVariant({ { "type", "mod" }, { "sort", "follows" } }).curseforgeCanAnswer());
        // A category with no counterpart, and several categories, cannot be asked.
        QVERIFY(!Filters::fromVariant({ { "type", "mod" }, { "categories", QStringList{ "economy" } } }).curseforgeCanAnswer());
        QVERIFY(!Filters::fromVariant({ { "type", "mod" }, { "categories", QStringList{ "magic", "food" } } }).curseforgeCanAnswer());
        QVERIFY(Filters::fromVariant({ { "type", "mod" }, { "categories", QStringList{ "magic" } } }).curseforgeCanAnswer());
        QVERIFY(!Filters::fromVariant({ { "type", "shader" }, { "loaders", QStringList{ "iris" } } }).curseforgeCanAnswer());
    }

    void curseforgeUrlTakesOneVersionAndLoaderIds()
    {
        Filters f = Filters::fromVariant({ { "type", "mod" }, { "loaders", QStringList{ "quilt" } }, { "gameVersions", QStringList{ "1.21.1", "1.20.1" } } });
        QCOMPARE(f.curseforgeVersions(), QStringList({ "1.21.1", "1.20.1" }));
        const QUrl url = curseforgeSearchUrl("https://api.curseforge.com/v1", "sodium", f, "1.21.1", 0, 30);
        const QUrlQuery query(url);
        QCOMPARE(query.queryItemValue("classId"), QString("6"));
        QCOMPARE(query.queryItemValue("gameVersion"), QString("1.21.1"));
        QCOMPARE(query.queryItemValue("modLoaderTypes", QUrl::FullyDecoded), QString("[5,4]"));
        QCOMPARE(query.queryItemValue("searchFilter"), QString("sodium"));
    }

    void keysNeverCollide()
    {
        QCOMPARE(projectKey("modrinth", "AANobbMI"), QString("AANobbMI"));
        QCOMPARE(projectKey("curseforge", "394468"), QString("cf:394468"));
        QCOMPARE(sourceOfKey("cf:394468"), QString("curseforge"));
        QCOMPARE(rawIdOfKey("cf:394468"), QString("394468"));
        QCOMPARE(rawIdOfKey("AANobbMI"), QString("AANobbMI"));
    }

    void versionsFitTheInstance()
    {
        const Target fabric{ "1.21.1", "fabric" };
        QVERIFY(versionFits("mod", { "1.21.1", "1.21" }, { "fabric" }, fabric));
        QVERIFY(!versionFits("mod", { "1.21.1" }, { "forge" }, fabric));
        QVERIFY(!versionFits("mod", { "1.20.1" }, { "fabric" }, fabric));
        // Quilt loads Fabric mods, Fabric does not load Quilt mods.
        QVERIFY(versionFits("mod", { "1.21.1" }, { "fabric" }, Target{ "1.21.1", "quilt" }));
        QVERIFY(!versionFits("mod", { "1.21.1" }, { "quilt" }, fabric));
        // Vanilla loads no mods, but takes resource packs.
        QVERIFY(!versionFits("mod", { "1.21.1" }, { "fabric" }, Target{ "1.21.1", "" }));
        QVERIFY(versionFits("resourcepack", { "1.21.1" }, {}, Target{ "1.21.1", "" }));
        QVERIFY(!versionFits("resourcepack", { "1.20.1" }, {}, Target{ "1.21.1", "" }));
    }

    void whyAProjectDoesNotFit()
    {
        const Target target{ "1.21.1", "fabric" };
        QVERIFY(projectFits("mod", { "1.21.1" }, { "fabric", "quilt" }, target).ok);
        const Fit noLoader = projectFits("mod", { "1.21.1" }, { "forge", "neoforge" }, target);
        QVERIFY(!noLoader.ok);
        QCOMPARE(noLoader.reason, QString("No Fabric build"));
        QCOMPARE(noLoader.detail, QString("Forge and NeoForge only"));
        const Fit noVersion = projectFits("mod", { "1.20.4", "1.20.1" }, { "fabric" }, target);
        QCOMPARE(noVersion.reason, QString("No Fabric build for 1.21.1"));
        QCOMPARE(noVersion.detail, QString("Newest is for 1.20.4"));
        QCOMPARE(projectFits("mod", { "1.21.1" }, { "fabric" }, Target{ "1.21.1", "" }).reason, QString("Vanilla can't load mods"));
    }

    void pickPrefersReleasesThatFit()
    {
        const Target target{ "1.21.1", "fabric" };
        QVariantList versions = { version("beta", "beta", { "1.21.1" }, { "fabric" }), version("wrong", "release", { "1.20.1" }, { "fabric" }),
                                  version("good", "release", { "1.21.1" }, { "fabric" }), version("older", "release", { "1.21.1" }, { "fabric" }) };
        QCOMPARE(pickVersion(versions, "mod", target), 2);
        versions = { version("a", "alpha", { "1.21.1" }, { "fabric" }), version("b", "beta", { "1.21.1" }, { "fabric" }) };
        QCOMPARE(pickVersion(versions, "mod", target), 0);
        versions = { version("x", "release", { "1.19.2" }, { "fabric" }) };
        QCOMPARE(pickVersion(versions, "mod", target), -1);
    }

    void statusFollowsWhatIsInstalled()
    {
        Installed have;
        have.key = "AANobbMI";
        have.versionId = "v1";
        have.versionNumber = "0.5.0";
        Fit fit;
        QCOMPARE(statusFor(&have, "v1", "0.5.0", fit).state, QString("installed"));
        const Status update = statusFor(&have, "v2", "0.6.0", fit);
        QCOMPARE(update.state, QString("update"));
        QCOMPARE(update.installed, QString("0.5.0"));
        QCOMPARE(update.latest, QString("0.6.0"));
        // Not knowing the newest build yet is not an update.
        QCOMPARE(statusFor(&have, QString(), QString(), fit).state, QString("installed"));
        QCOMPARE(statusFor(nullptr, "v2", "0.6.0", fit).state, QString("available"));
        Fit no;
        no.ok = false;
        no.reason = "No Fabric build";
        QCOMPARE(statusFor(nullptr, QString(), QString(), no).state, QString("incompatible"));
        // Something already installed stays installed even when it would not fit now.
        QCOMPARE(statusFor(&have, QString(), QString(), no).state, QString("installed"));
    }

    void installedSetFindsByKeyAndHash()
    {
        InstalledSet set;
        Installed a;
        a.key = "cf:123";
        a.hash = "ABCDEF";
        a.versionNumber = "1.0";
        set.add(a);
        QVERIFY(set.contains("cf:123"));
        QCOMPARE(set.find("cf:123")->versionNumber, QString("1.0"));
        QVERIFY(set.findByHash("abcdef") != nullptr);
        QVERIFY(set.find("123") == nullptr);
    }

    void dependenciesAreWalkedOnceAndSkipWhatIsThere()
    {
        // app needs lib and cfg; lib needs cfg and core; core is already installed; cfg needs app (a loop).
        const QHash<QString, QStringList> graph = { { "app", { "lib", "cfg" } }, { "lib", { "cfg", "core" } }, { "cfg", { "app" } }, { "core", {} } };
        InstalledSet have;
        Installed core;
        core.key = "core";
        have.add(core);
        const auto needs = [&graph](const QString& key) {
            QList<Require> out;
            for (const QString& dep : graph.value(key))
                out.append({ dep, dep.toUpper() });
            return out;
        };
        const QList<Require> out = requiredFor("app", needs, have);
        QCOMPARE(out.size(), 2);
        QCOMPARE(out.at(0).key, QString("lib"));
        QCOMPARE(out.at(1).title, QString("CFG"));
    }

    void relevanceInterleavesAndTheSameProjectIsOneRow()
    {
        QVariantList out;
        MergeState state;
        const QList<QVariantMap> modrinth = { row("AAA", "Sodium", "jellysquid3", "modrinth", "sodium"), row("BBB", "Lithium", "jellysquid3", "modrinth", "lithium") };
        const QList<QVariantMap> flame = { row("cf:1", "Sodium", "jellysquid3", "curseforge", "sodium"), row("cf:2", "Sodium Extra", "FlashyReese", "curseforge", "sodium-extra") };
        mergeHits(out, state, modrinth, flame, "relevance");
        QCOMPARE(out.size(), 3);
        QCOMPARE(out.at(0).toMap().value("id").toString(), QString("AAA"));
        QCOMPARE(out.at(0).toMap().value("alsoOn").toString(), QString("curseforge"));
        QCOMPARE(out.at(0).toMap().value("alsoId").toString(), QString("cf:1"));
        // The same page again adds nothing.
        mergeHits(out, state, modrinth, flame, "relevance");
        QCOMPARE(out.size(), 3);
    }

    void titleMatchGoesFromExactToNothing()
    {
        QCOMPARE(titleMatch("All the Mods", "all the mods"), 100);
        QCOMPARE(titleMatch("All the Mods 10", "all the mods"), 69);
        // The more a title adds after the words, the further it is from them.
        QVERIFY(titleMatch("All the Mods 10: To the Sky ATM10SKY", "all the mods") < titleMatch("All the Mods 10 - ATM10", "all the mods"));
        QCOMPARE(titleMatch("ATM10: All the Mods to the Sky", "all the mods"), 55);
        QCOMPARE(titleMatch("All the MrCrayfish's Mods [FABRIC]", "all the mods"), 40);
        QCOMPARE(titleMatch("Allthemodium", "the mod"), 25);
        QCOMPARE(titleMatch("Sodium", "all the mods"), 0);
        QCOMPARE(titleMatch("Sodium", ""), 0);
    }

    // What the sites gave for "all the mods" one day, cut down: Modrinth put a small
    // mod first and CurseForge a long tail match. The packs people mean come first.
    void searchPutsWhatWasMeantFirst()
    {
        QVariantList out;
        MergeState state;
        const QList<QVariantMap> modrinth = {
            row("m1", "All the MrCrayfish's Mods [FABRIC]", "a", "modrinth", "atmc", 22500),
            row("m2", "Allthemodium", "b", "modrinth", "allthemodium", 4100000),
            row("m3", "All the Mods 9", "ATMTeam", "modrinth", "atm9", 1900000),
        };
        const QList<QVariantMap> flame = {
            row("cf:1", "All the Mods Expanded", "c", "curseforge", "atme", 8000),
            row("cf:2", "All the Mods 10", "ATMTeam", "curseforge", "atm10", 9800000),
            row("cf:3", "ATM10: To the Sky", "ATMTeam", "curseforge", "atm10sky", 1200000),
        };
        mergeHits(out, state, modrinth, flame, "relevance", "all the mods");
        QCOMPARE(out.size(), 6);
        QCOMPARE(out.at(0).toMap().value("title").toString(), QString("All the Mods 10"));
        QCOMPARE(out.at(1).toMap().value("title").toString(), QString("All the Mods 9"));
        // Small projects whose names only hold the words come after the packs.
        const auto at = [&out](const QString& title) {
            for (qsizetype i = 0; i < out.size(); i++) {
                if (out.at(i).toMap().value("title").toString() == title)
                    return i;
            }
            return qsizetype(-1);
        };
        QVERIFY(at("All the MrCrayfish's Mods [FABRIC]") > at("All the Mods 9"));
        QVERIFY(at("All the Mods Expanded") > at("All the Mods 9"));

        // With nothing typed the sites' orders stand, side by side.
        QVariantList plain;
        MergeState fresh;
        mergeHits(plain, fresh, modrinth, flame, "relevance");
        QCOMPARE(plain.at(0).toMap().value("id").toString(), QString("m1"));
        QCOMPARE(plain.at(1).toMap().value("id").toString(), QString("cf:1"));
    }

    // CurseForge's own first answer for "all the mods" in December 2026, and the pack people mean fourth.
    void theMainPackBeatsItsSpinOff()
    {
        QVariantList out;
        MergeState state;
        const QList<QVariantMap> flame = {
            row("cf:1", "All the Mods 10: To the Sky ATM10SKY", "ATMTeam", "curseforge", "atm10sky", 3900000),
            row("cf:2", "All the Mods: All the Magic - ATM", "ATMTeam", "curseforge", "atm-magic", 185000),
            row("cf:3", "All the Mods 9 - To the Sky - atm9sky", "ATMTeam", "curseforge", "atm9sky", 3100000),
            row("cf:4", "All the Mods 10 - ATM10", "ATMTeam", "curseforge", "atm10", 23400000),
        };
        mergeHits(out, state, {}, flame, "relevance", "all the mods");
        QCOMPARE(out.at(0).toMap().value("id").toString(), QString("cf:4"));
    }

    void anExactTitleBeatsAPopularNeighbour()
    {
        QVariantList out;
        MergeState state;
        mergeHits(out, state, { row("a", "Sodium Extra", "x", "modrinth", "sodium-extra", 40000000), row("b", "Sodium", "y", "modrinth", "sodium", 90000000) }, {}, "relevance", "sodium");
        QCOMPARE(out.at(0).toMap().value("id").toString(), QString("b"));
        out.clear();
        state = MergeState();
        // A small project that is exactly the name still beats a big one that only starts with it.
        mergeHits(out, state, { row("big", "Jade Addons", "x", "modrinth", "jade-addons", 5000000), row("small", "Jade", "y", "modrinth", "jade", 300000) }, {}, "relevance", "jade");
        QCOMPARE(out.at(0).toMap().value("id").toString(), QString("small"));
    }

    void sameNameByAnotherAuthorStaysSeparate()
    {
        QVariantList out;
        MergeState state;
        mergeHits(out, state, { row("AAA", "Waystones", "BlayTheNinth", "modrinth", "waystones") }, { row("cf:9", "Waystones", "somebody_else", "curseforge", "waystones-fork") }, "relevance");
        QCOMPARE(out.size(), 2);
    }

    void otherSortsOrderByTheirNumber()
    {
        QVariantList out;
        MergeState state;
        mergeHits(out, state, { row("AAA", "One", "a", "modrinth", "one", 50), row("BBB", "Two", "b", "modrinth", "two", 10) }, { row("cf:1", "Three", "c", "curseforge", "three", 90) }, "downloads");
        QCOMPARE(out.at(0).toMap().value("id").toString(), QString("cf:1"));
        QCOMPARE(out.at(2).toMap().value("id").toString(), QString("BBB"));
    }

    void modrinthSearchBecomesHits()
    {
        const QByteArray body = "{\"hits\":[{\"project_id\":\"AANobbMI\",\"slug\":\"sodium\",\"project_type\":\"mod\",\"title\":\"Sodium\",\"author\":\"jellysquid3\","
            "\"description\":\"The fastest rendering mod.\",\"icon_url\":\"https://cdn.modrinth.com/data/AANobbMI/icon.png\",\"downloads\":120000000,\"follows\":30000,"
            "\"date_created\":\"2021-01-03T10:00:00.000Z\",\"date_modified\":\"2026-09-01T10:00:00.000Z\",\"categories\":[\"fabric\",\"neoforge\",\"optimization\"],"
            "\"display_categories\":[\"optimization\"],\"versions\":[\"1.20.1\",\"1.21\",\"1.21.1\"],\"client_side\":\"required\",\"server_side\":\"unsupported\","
            "\"license\":\"LicenseRef-All-Rights-Reserved\"}],\"offset\":0,\"limit\":30,\"total_hits\":412}";
        const Page page = parseModrinthSearch(body, "mod");
        QVERIFY(page.valid);
        QCOMPARE(page.total, 412);
        QCOMPARE(page.hits.size(), 1);
        const QVariantMap hit = page.hits.constFirst();
        QCOMPARE(hit.value("id").toString(), QString("AANobbMI"));
        QCOMPARE(hit.value("source").toString(), QString("modrinth"));
        QCOMPARE(hit.value("loaders").toStringList(), QStringList({ "fabric", "neoforge" }));
        QCOMPARE(hit.value("categories").toStringList(), QStringList({ "optimization" }));
        // Newest first, which is the other way round from the site.
        QCOMPARE(hit.value("gameVersions").toStringList().first(), QString("1.21.1"));
        QCOMPARE(hit.value("license").toString(), QString("All rights reserved"));
        QVERIFY(!hit.value("openSource").toBool());
        QVERIFY(hit.value("icon").toString().startsWith("image://discover/"));
        QCOMPARE(remoteImageUrl(hit.value("icon").toString().mid(17)), QString("https://cdn.modrinth.com/data/AANobbMI/icon.png"));
        QVERIFY(hit.value("updated").toLongLong() > hit.value("created").toLongLong());
        QVERIFY(!parseModrinthSearch("not json", "mod").valid);
    }

    void curseforgeSearchBecomesHits()
    {
        const QByteArray body = "{\"data\":[{\"id\":394468,\"name\":\"Sodium\",\"slug\":\"sodium\",\"classId\":6,\"summary\":\"Rendering.\",\"downloadCount\":90000000,"
            "\"dateCreated\":\"2020-12-01T10:00:00.00Z\",\"dateModified\":\"2026-09-02T10:00:00.00Z\",\"authors\":[{\"name\":\"jellysquid3\"}],"
            "\"categories\":[{\"id\":6814,\"name\":\"Performance\"},{\"id\":999,\"name\":\"Odd One\"}],"
            "\"logo\":{\"thumbnailUrl\":\"https://media.forgecdn.net/avatars/thumbnails/1/2/256/256/x.png\"},"
            "\"latestFilesIndexes\":[{\"gameVersion\":\"1.20.1\",\"modLoader\":4},{\"gameVersion\":\"1.21.1\",\"modLoader\":4},{\"gameVersion\":\"1.21.1\",\"modLoader\":6},{\"gameVersion\":\"Fabric\",\"modLoader\":4}],"
            "\"allowModDistribution\":false}],\"pagination\":{\"index\":0,\"pageSize\":30,\"resultCount\":1,\"totalCount\":57}}";
        const Page page = parseCurseforgeSearch(body, "mod");
        QVERIFY(page.valid);
        QCOMPARE(page.total, 57);
        const QVariantMap hit = page.hits.constFirst();
        QCOMPARE(hit.value("id").toString(), QString("cf:394468"));
        QCOMPARE(hit.value("source").toString(), QString("curseforge"));
        QCOMPARE(hit.value("follows").toInt(), -1);
        QCOMPARE(hit.value("loaders").toStringList(), QStringList({ "fabric", "neoforge" }));
        QCOMPARE(hit.value("gameVersions").toStringList(), QStringList({ "1.21.1", "1.20.1" }));
        // A category that means the same as a Modrinth one takes its key, any other keeps its name.
        QCOMPARE(hit.value("categories").toStringList(), QStringList({ "optimization", "Odd One" }));
        QVERIFY(hit.value("thirdPartyBlocked").toBool());
        QCOMPARE(hit.value("author").toString(), QString("jellysquid3"));
    }

    void gameVersionsSortAsNumbers()
    {
        QCOMPARE(sortedNewestFirst({ "1.9", "1.21.1", "1.21", "1.8.9", "24w14a", "1.20.4" }), QStringList({ "1.21.1", "1.21", "1.20.4", "1.9", "1.8.9", "24w14a" }));
    }

    void descriptionKeepsOnlyWhatIsSafe()
    {
        const QString html = descriptionHtml(
            "# Title\n\nText with a [site](https://example.org/a) and a [file](file:///C:/secret.txt).\n\n"
            "<script>alert(1)</script>\n\n![shot](https://cdn.modrinth.com/data/x/images/a.png)\n\n"
            "![badge](https://img.shields.io/badge/a-b.svg)\n\n<img src='https://example.org/b.jpg' width=300>\n",
            true);
        QVERIFY(!html.contains("script"));
        QVERIFY(!html.contains("shields"));
        QVERIFY(!html.contains("file:///"));
        QVERIFY(html.contains("href=\"https://example.org/a\""));
        // A title becomes a second level heading, and every picture goes through the provider.
        QVERIFY(html.contains("<h2>Title</h2>"));
        QCOMPARE(html.count("<img src=\"image://discover/"), 2);
        QVERIFY(!html.contains("width=300"));
    }

    void modrinthVersionKeepsWhatTheInstallNeeds()
    {
        const QByteArray body = "{\"id\":\"ver1\",\"project_id\":\"AANobbMI\",\"name\":\"Sodium 0.6.5\",\"version_number\":\"0.6.5+mc1.21.1\",\"version_type\":\"release\","
            "\"game_versions\":[\"1.21\",\"1.21.1\"],\"loaders\":[\"fabric\",\"quilt\"],\"date_published\":\"2026-08-01T10:00:00.000Z\",\"downloads\":1234,"
            "\"changelog\":\"Fixed a crash.\\n\\n![x](https://example.org/x.png)\","
            "\"dependencies\":[{\"project_id\":\"P7dR8mSH\",\"version_id\":null,\"dependency_type\":\"required\"},{\"project_id\":\"zzz\",\"dependency_type\":\"optional\"}],"
            "\"files\":[{\"url\":\"https://cdn.modrinth.com/data/AANobbMI/versions/ver1/sodium.jar\",\"filename\":\"sodium.jar\",\"primary\":true,\"size\":1048576,"
            "\"hashes\":{\"sha1\":\"aa\",\"sha512\":\"bb\"}}]}";
        const ParsedVersion parsed = modrinthVersion(QJsonDocument::fromJson(body).object());
        QVERIFY(parsed.valid);
        QCOMPARE(parsed.row.value("id").toString(), QString("ver1"));
        QCOMPARE(parsed.row.value("size").toLongLong(), 1048576);
        QCOMPARE(parsed.row.value("gameVersions").toStringList().first(), QString("1.21.1"));
        QCOMPARE(parsed.row.value("dependencies").toList().size(), 2);
        QCOMPARE(parsed.row.value("dependencies").toList().first().toMap().value("kind").toString(), QString("required"));
        QVERIFY(!parsed.row.value("changelog").toString().contains("<img"));
        QCOMPARE(parsed.indexed.fileName, QString("sodium.jar"));
        QCOMPARE(parsed.indexed.hashType, QString("sha512"));
    }

    void richDescriptionRetainsAuthorLayoutAndAnimation()
    {
        const QString html = projectDescriptionHtml(
            "<div align='center'><a href='https://discord.gg/test'><img src='https://cdn.example.org/icon.gif' width='48' height='48' /></a> "
            "<img src='https://cdn.example.org/banner.png' style='width:75%;height:auto;text-align:center' /></div>", false);
        QVERIFY(html.contains("<div align=\"center\">"));
        QVERIFY(html.contains("href=\"https://discord.gg/test\""));
        QVERIFY(html.contains("src=\"https://cdn.example.org/icon.gif\""));
        QVERIFY(html.contains("width=\"48\" height=\"48\""));
        QVERIFY(html.contains("style=\"width:75%;height:auto;text-align:center\""));
        QVERIFY(!html.contains("image://"));
        QVERIFY(html.contains("</a>"));
    }

    void richDescriptionAllowsPlayersButRejectsExecutableContent()
    {
        const QString html = projectDescriptionHtml(
            "<iframe src='https://www.youtube.com/embed/abc-123' width='560' height='315'></iframe>"
            "<iframe src='https://evil.example/embed/abc'></iframe>"
            "<video poster='https://cdn.example.org/poster.jpg'><source src='https://cdn.example.org/movie.webm'></video>"
            "<img src='file:///secret' onerror='bad()' style='width:48px;position:fixed;background:url(file:///secret)'>"
            "<a href='jav&#97;script:bad()' onclick='bad()'>bad</a><script>bad()</script><base href='file:///'>", true);
        QVERIFY(html.contains("src=\"https://www.youtube.com/embed/abc-123\""));
        QCOMPARE(html.count("<iframe"), 1);
        QVERIFY(html.contains("<video"));
        QVERIFY(html.contains("controls playsinline"));
        QVERIFY(html.contains("src=\"https://cdn.example.org/movie.webm\""));
        QVERIFY(!html.contains("evil.example"));
        QVERIFY(!html.contains("file:///"));
        QVERIFY(!html.contains("onerror"));
        QVERIFY(!html.contains("onclick"));
        QVERIFY(!html.contains("javascript:"));
        QVERIFY(!html.contains("<script"));
        QVERIFY(!html.contains("position:"));
        QVERIFY(!html.contains("<base"));
    }

    // A second copy of a pack is told apart from the first, whatever case the first is in.
    void aSecondCopyOfAPackGetsItsOwnName()
    {
        const QString pack = "SmoothCraft: Fabric & Forge Edition – Boost FPS & Visuals";
        QCOMPARE(Discovery::freeInstanceName(pack, { "Homestead - A Cozy Survival Experience" }), pack);
        QCOMPARE(Discovery::freeInstanceName(pack, { pack }), pack + " (2)");
        QCOMPARE(Discovery::freeInstanceName(pack, { pack.toLower(), pack + " (2)" }), pack + " (3)");
        QCOMPARE(Discovery::freeInstanceName("Pack (2)", { "Pack (2)" }), QString("Pack (2) (2)"));
    }

    // Packs installed before their version was written down have none to replace; the
    // old code put the new version between every letter of the name.
    void anUpdatedPackKeepsAReadableName()
    {
        const QString name = "Minimalist Mangrove SMP Season 3: Modded.";
        QCOMPARE(Discovery::updatedInstanceName(name, "", "1.1.1"), name);
        QCOMPARE(Discovery::updatedInstanceName(name, "1.1.0", "1.1.1"), name);
        QCOMPARE(Discovery::updatedInstanceName("Mangrove 1.1.0", "1.1.0", "1.1.1"), QString("Mangrove 1.1.1"));
        QCOMPARE(Discovery::updatedInstanceName("Mangrove 1.1.0", "1.1.0", ""), QString("Mangrove 1.1.0"));
    }
};

QTEST_GUILESS_MAIN(DiscoverTest)

#include "Discover_test.moc"
