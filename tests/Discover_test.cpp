// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QUrlQuery>

#include "discover/DiscoverFetch.h"
#include "discover/DiscoverInstall.h"
#include "discover/DiscoverMatch.h"
#include "discover/DiscoverParse.h"
#include "discover/DiscoverProjectCache.h"
#include "discover/DiscoverQuery.h"
#include "discover/DiscoverStages.h"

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
    void videosOfADescription()
    {
        const QVariantList found = videosIn(
            "<p><iframe src=\"https://www.youtube.com/embed/dQw4w9WgXcQ?start=3&amp;rel=0\"></iframe>"
            "<a href=\"https://youtu.be/dQw4w9WgXcQ\">again</a> <a href=\"https://www.youtube.com/watch?t=1&amp;v=abcdefghij_\">two</a>"
            "<a href=\"https://www.youtube.com/@somebody\">channel</a> <a href=\"https://example.com/mp4\">no</a>"
            "<iframe src=\"https://player.vimeo.com/video/123\"></iframe>"
            "<video poster=\"https://example.com/a.png\"><source src=\"https://example.com/a.webm\"></video>"
            "<a href=\"https://example.com/b.MP4\">file</a> <a href=\"javascript:x.mp4\">bad</a> https://youtu.be/ABCDEFGHIJK<br></p>");
        QStringList plays;
        for (const QVariant& one : found)
            plays.append(one.toMap().value("play").toString());
        QCOMPARE(plays, QStringList({ "https://www.youtube-nocookie.com/embed/dQw4w9WgXcQ", "https://www.youtube-nocookie.com/embed/abcdefghij_",
                                      "https://player.vimeo.com/video/123", "https://example.com/a.webm", "https://example.com/b.MP4",
                                      "https://www.youtube-nocookie.com/embed/ABCDEFGHIJK" }));
        QCOMPARE(found.at(1).toMap().value("page").toString(), QString("https://www.youtube.com/watch?v=abcdefghij_"));
        QCOMPARE(found.at(3).toMap().value("url").toString(), imageUrl("https://example.com/a.png"));
        QCOMPARE(found.at(3).toMap().value("file").toBool(), true);
        QVERIFY(videosIn(QString()).isEmpty());
    }

    void picturesThatMove()
    {
        const auto webp = [](char flags) { return QByteArray("RIFF\x10\x10\0\0WEBPVP8X\x0a\0\0\0", 20) + flags + QByteArray(8, '\0'); };
        QVERIFY(movingPicture("GIF89a........."));
        QVERIFY(movingPicture(webp(0x12)));
        QVERIFY(!movingPicture(webp(0x10)));
        QVERIFY(!movingPicture(QByteArray("RIFF\x10\x10\0\0WEBPVP8 \x0a\0\0\0", 20) + QByteArray(8, '\2')));
        QVERIFY(!movingPicture("\x89PNG"));
        QVERIFY(!movingPicture({}));
    }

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
        // In 1.20.1 NeoForge still runs what is made for Forge.
        f.fitVersion = "1.20.1";
        QCOMPARE(f.loadersWanted(), QStringList({ "neoforge", "forge" }));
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
        // NeoForge loads Forge mods in 1.20.1 and in no later version, and never the other way round.
        QVERIFY(versionFits("mod", { "1.20.1" }, { "forge" }, Target{ "1.20.1", "neoforge" }));
        QVERIFY(!versionFits("mod", { "1.21.1" }, { "forge" }, Target{ "1.21.1", "neoforge" }));
        QVERIFY(!versionFits("mod", { "1.20.1" }, { "neoforge" }, Target{ "1.20.1", "forge" }));
        QVERIFY(projectFits("mod", { "1.20.1" }, { "forge" }, Target{ "1.20.1", "neoforge" }).ok);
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

    void anOlderReleaseIsNoUpdateForABeta()
    {
        const Target target{ "1.21.1", "fabric" };
        const QVariantList versions = { version("beta2", "beta", { "1.21.1" }, { "fabric" }), version("beta1", "beta", { "1.21.1" }, { "fabric" }),
                                        version("good", "release", { "1.21.1" }, { "fabric" }), version("older", "release", { "1.21.1" }, { "fabric" }) };
        const int picked = pickVersion(versions, "mod", target);
        QCOMPARE(picked, 2);
        QCOMPARE(notOlder(versions, "beta1", picked, "mod", target), 1);
        QCOMPARE(notOlder(versions, "good", picked, "mod", target), 2);
        QCOMPARE(notOlder(versions, "older", picked, "mod", target), 2);
        // one the list does not hold, or nothing installed: as picked
        QCOMPARE(notOlder(versions, "gone", picked, "mod", target), 2);
        QCOMPARE(notOlder(versions, QString(), picked, "mod", target), 2);
        QCOMPARE(notOlder(versions, "beta1", -1, "mod", target), -1);
        // uploaded later, but for the Minecraft version the instance had before: what fits now is an update
        const QVariantList moved = { version("before", "release", { "1.20.1" }, { "fabric" }), version("now", "release", { "1.21.1" }, { "fabric" }) };
        QCOMPARE(notOlder(moved, "before", pickVersion(moved, "mod", target), "mod", target), 1);
        // a pack fits anywhere
        const QVariantList packs = { version("alpha", "alpha", { "1.21.1" }, { "fabric" }), version("last", "release", { "1.20.1" }, { "fabric" }) };
        QCOMPARE(notOlder(packs, "alpha", 1, "modpack", Target()), 0);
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
        QVERIFY(!hit.value("land").toBool());
    }

    // The maker puts only some categories forward, and what a pack does to a world is no less so for that.
    void aPackThatChangesTheLandIsKnown()
    {
        const auto one = [](const char* body) { return parseModrinthSearch(QByteArray("{\"hits\":[") + body + "],\"total_hits\":1}", "datapack").hits.constFirst(); };
        QVERIFY(one("{\"project_id\":\"AAAAAAAA\",\"title\":\"A\",\"categories\":[\"adventure\",\"worldgen\"],\"display_categories\":[\"adventure\"]}").value("land").toBool());
        QVERIFY(one("{\"project_id\":\"AAAAAAAA\",\"title\":\"A\",\"categories\":[\"adventure\"],\"additional_categories\":[\"worldgen\"]}").value("land").toBool());
        QVERIFY(!one("{\"project_id\":\"AAAAAAAA\",\"title\":\"A\",\"categories\":[\"utility\"]}").value("land").toBool());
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

    void descriptionLinksKeepEveryQueryPart()
    {
        const QString fromMarkdown = descriptionHtml("[x](https://a.b/?a=1&b=2)", true);
        QVERIFY(fromMarkdown.contains("href=\"https://a.b/?a=1&amp;b=2\""));
        QVERIFY(!fromMarkdown.contains("&amp;amp;"));
        const QString fromHtml = descriptionHtml("<p><a href=\"https://a.b/?a=1&amp;b=2\">x</a></p>", false);
        QVERIFY(fromHtml.contains("href=\"https://a.b/?a=1&amp;b=2\""));
        QVERIFY(!fromHtml.contains("&amp;amp;"));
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

    // Most data packs on Modrinth are there as a mod too, and the game reads only .zip files from a world's folder.
    void aDataPackIsNeverTheModOfTheSameName()
    {
        const auto file = [](const QString& name, bool primary, const QString& kind = QString()) {
            return QJsonObject{ { "url", "https://cdn.modrinth.com/data/x/" + name }, { "filename", name }, { "primary", primary }, { "size", 5 }, { "file_type", kind.isEmpty() ? QJsonValue() : QJsonValue(kind) },
                                { "hashes", QJsonObject{ { "sha1", "aa" }, { "sha512", "bb" } } } };
        };
        const auto build = [](const QString& id, const QJsonArray& loaders, const QJsonArray& files) {
            return modrinthVersion(QJsonObject{ { "id", id }, { "project_id", "vanilla" }, { "name", id }, { "version_number", "1.4.31" }, { "version_type", "release" }, { "game_versions", QJsonArray{ "1.21.1" } },
                                                { "loaders", loaders }, { "date_published", "2026-08-01T10:00:00.000Z" }, { "dependencies", QJsonArray() }, { "files", files } });
        };
        const ParsedVersion mod = build("mod", { "fabric", "forge" }, { file("a.jar", true) });
        const ParsedVersion plugin = build("plugin", { "paper", "spigot" }, { file("a-paper.jar", true) });
        const ParsedVersion pack = build("pack", { "datapack" }, { file("a.zip", true) });
        const ParsedVersion both = build("both", { "datapack", "fabric" }, { file("b.jar", true), file("b-data.zip", false), file("b-textures.zip", false, "required-resource-pack") });
        const ParsedVersion jar = build("jar", { "datapack", "fabric" }, { file("c.jar", true) });
        QVERIFY(mod.valid && plugin.valid && pack.valid && both.valid && jar.valid);

        const Target fabric{ "1.21.1", "fabric" };
        const auto rows = [](const QList<ParsedVersion>& versions) {
            QVariantList out;
            for (const ParsedVersion& version : versions)
                out.append(version.row);
            return out;
        };
        // Uploaded first, the mod is still not what a world gets, and the data pack not what the mods get.
        QCOMPARE(pickVersion(rows({ mod, plugin, jar, pack }), "datapack", fabric), 3);
        QCOMPARE(pickVersion(rows({ pack, plugin, mod }), "mod", fabric), 2);
        QCOMPARE(pickVersion(rows({ mod, plugin, jar }), "datapack", fabric), -1);
        QCOMPARE(pickVersion(rows({ pack }), "datapack", Target{ "1.21.1", "" }), 0);
        // One version with both: the mod is its main file, and the data pack lies beside it.
        QCOMPARE(pickVersion(rows({ both }), "datapack", fabric), 0);
        QCOMPARE(pickVersion(rows({ both }), "mod", fabric), 0);
        QCOMPARE(both.indexed.fileName, QString("b.jar"));
        QCOMPARE(both.packed.fileName, QString("b-data.zip"));
        QVERIFY(pack.packed.fileName.isEmpty());
        // CurseForge says nothing about it, and keeps the two apart itself.
        QCOMPARE(pickVersion({ version("cf", "release", { "1.21.1" }, {}) }, "datapack", fabric), 0);

        const VersionScope scope = versionScope("datapack", "1.21.1", "fabric");
        QCOMPARE(scope.loaders, QStringList({ "datapack" }));
        QVERIFY(!QUrlQuery(curseforgeFilesUrl("https://api.curseforge.com/v1", "1", scope)).hasQueryItem("modLoaderType"));
    }

    // A mod can name one build of what it needs, and some name only the build and not whose it is.
    void aNeedKeepsTheBuildItNames()
    {
        const QByteArray body = R"({"id":"ver1","project_id":"AANobbMI","name":"A","version_number":"1","version_type":"release","game_versions":["1.21.1"],"loaders":["fabric"],"date_published":"2026-08-01T10:00:00.000Z",
            "dependencies":[{"project_id":"P7dR8mSH","version_id":"build1","dependency_type":"required"},{"project_id":null,"version_id":"build2","dependency_type":"required"},
            {"project_id":null,"version_id":null,"file_name":"by-hand.jar","dependency_type":"required"}],
            "files":[{"url":"https://cdn.modrinth.com/data/AANobbMI/versions/ver1/a.jar","filename":"a.jar","primary":true,"size":1,"hashes":{"sha1":"aa","sha512":"bb"}}]})";
        const QVariantList needs = modrinthVersion(QJsonDocument::fromJson(body).object()).row.value("dependencies").toList();
        QCOMPARE(needs.size(), 2);
        QCOMPARE(needs.at(0).toMap().value("projectId").toString(), QString("P7dR8mSH"));
        QCOMPARE(needs.at(0).toMap().value("versionId").toString(), QString("build1"));
        QVERIFY(needs.at(1).toMap().value("projectId").toString().isEmpty());
        QCOMPARE(needs.at(1).toMap().value("versionId").toString(), QString("build2"));
        QCOMPARE(QUrl::fromPercentEncoding(idList({ "build1", "build2" }).toLatin1()), QString(R"(["build1","build2"])"));
    }

    // One project can be a mod and a data pack at once.
    void whatIsNeededIsWhatTheAskerCanUse()
    {
        QCOMPARE(kindOfNeed("mod", { "fabric" }, "mod", "fabric"), QString("mod"));
        QCOMPARE(kindOfNeed("mod", { "datapack" }, "mod", "fabric"), QString("datapack"));
        QCOMPARE(kindOfNeed("mod", { "datapack", "fabric" }, "mod", "fabric"), QString("mod"));
        QCOMPARE(kindOfNeed("mod", { "datapack", "fabric" }, "datapack", "fabric"), QString("datapack"));
        QCOMPARE(kindOfNeed("mod", { "datapack", "fabric" }, "mod", ""), QString("datapack"));
        QCOMPARE(kindOfNeed("resourcepack", { "minecraft" }, "mod", "fabric"), QString("resourcepack"));
    }

    // What a friend's launcher says about the pack it plays, and nothing that is not one.
    void aPackIsKnownByItsWord()
    {
        QCOMPARE(packKey("modrinth:AANobbMI:ver1"), projectKey("modrinth", "AANobbMI"));
        QCOMPARE(packKey("flame:12345"), projectKey("curseforge", "12345"));
        for (const char* odd : { "", "modrinth:", "modrinth:../x", "flame:abc", "https://modrinth.com/modpack/x", "modrinth:a/b", "MODRINTH:abc" })
            QVERIFY2(packKey(odd).isEmpty(), odd);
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
        // A name with a percent sign and a digit is a name, and no place for the number.
        QCOMPARE(Discovery::freeInstanceName("Speed 50%2", { "Speed 50%2" }), QString("Speed 50%2 (2)"));
        QVERIFY(Discovery::downloadProblem("lantern%2B1.jar", 500, {}).contains("lantern%2B1.jar"));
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
        // Only the version as a whole, wherever it stands.
        QCOMPARE(Discovery::updatedInstanceName("ATM9 0.2.59", "0.2.59", "0.2.60"), QString("ATM9 0.2.60"));
        QCOMPARE(Discovery::updatedInstanceName("ATM9 9", "9", "10"), QString("ATM9 10"));
        QCOMPARE(Discovery::updatedInstanceName("Pack 1.20.1 v1", "1", "2"), QString("Pack 1.20.1 v2"));
        QCOMPARE(Discovery::updatedInstanceName("1 (copy of 1)", "1", "2"), QString("2 (copy of 2)"));
        QCOMPARE(Discovery::updatedInstanceName("Pack 11.2", "1.2", "1.3"), QString("Pack 11.2"));
        QCOMPARE(Discovery::updatedInstanceName("Pack 1.2.5", "1.2", "1.3"), QString("Pack 1.2.5"));
    }

    // ---- a project page, part by part ----

    // The description is on the page the moment the project has answered; nothing waits for the versions.
    void aProjectIsPublishedPartByPart()
    {
        ProjectStages stages;
        QCOMPARE(stages.pageState(), QString("idle"));
        stages.begin(ProjectStages::Detail);
        stages.begin(ProjectStages::Description);
        stages.begin(ProjectStages::Versions);
        stages.begin(ProjectStages::Members);
        QCOMPARE(stages.pageState(), QString("loading"));
        QCOMPARE(stages.state(ProjectStages::Description), QString("loading"));

        stages.arrived(ProjectStages::Detail);
        stages.arrived(ProjectStages::Description);
        QCOMPARE(stages.state(ProjectStages::Detail), QString("ready"));
        QCOMPARE(stages.state(ProjectStages::Description), QString("ready"));
        QCOMPARE(stages.state(ProjectStages::Versions), QString("loading"));
        QCOMPARE(stages.state(ProjectStages::Members), QString("loading"));
        QVERIFY(stages.busy());

        stages.arrived(ProjectStages::Versions);
        QCOMPARE(stages.pageState(), QString("ready"));
        QCOMPARE(stages.state(ProjectStages::Members), QString("loading"));
        stages.arrived(ProjectStages::Members);
        QVERIFY(!stages.busy());

        const QVariantMap map = stages.toMap();
        QCOMPARE(map.value("detail").toString(), QString("ready"));
        QCOMPARE(map.value("versions").toString(), QString("ready"));
        // Nothing asked for the names of what the versions need yet.
        QCOMPARE(map.value("names").toString(), QString("idle"));
        QCOMPARE(map.value("saved").toBool(), false);
        QCOMPARE(map.value("busy").toBool(), false);
    }

    void eachPartOfAProjectFailsOnItsOwn()
    {
        ProjectStages stages;
        stages.begin(ProjectStages::Detail);
        stages.begin(ProjectStages::Description);
        stages.begin(ProjectStages::Versions);
        stages.begin(ProjectStages::Members);
        stages.arrived(ProjectStages::Detail);
        stages.arrived(ProjectStages::Description);
        stages.failed(ProjectStages::Versions, "rateLimited");
        stages.failed(ProjectStages::Members, "offline");

        QCOMPARE(stages.state(ProjectStages::Versions), QString("error"));
        QCOMPARE(stages.state(ProjectStages::Members), QString("error"));
        QCOMPARE(stages.state(ProjectStages::Description), QString("ready"));
        QCOMPARE(stages.toMap().value("versionsError").toString(), QString("rateLimited"));
        QCOMPARE(stages.toMap().value("membersError").toString(), QString("offline"));
        QCOMPARE(stages.toMap().value("descriptionError").toString(), QString());
        // What the project is did arrive, so the page stands.
        QCOMPARE(stages.pageState(), QString("ready"));
        QCOMPARE(stages.pageError(), QString());

        // Asked again, the part alone goes back to loading and then is there.
        stages.begin(ProjectStages::Versions);
        QCOMPARE(stages.state(ProjectStages::Versions), QString("loading"));
        stages.arrived(ProjectStages::Versions);
        QCOMPARE(stages.state(ProjectStages::Versions), QString("ready"));
        QCOMPARE(stages.toMap().value("versionsError").toString(), QString());
    }

    void aProjectWithNothingToShowIsAnError()
    {
        ProjectStages stages;
        stages.begin(ProjectStages::Detail);
        stages.begin(ProjectStages::Versions);
        stages.failed(ProjectStages::Detail, "server");
        // The versions may still come.
        QCOMPARE(stages.pageState(), QString("loading"));
        stages.failed(ProjectStages::Versions, "rateLimited");
        QCOMPARE(stages.pageState(), QString("error"));
        QCOMPARE(stages.pageError(), QString("rateLimited"));

        // A project the site does not have is an error at once.
        ProjectStages gone;
        gone.begin(ProjectStages::Detail);
        gone.begin(ProjectStages::Versions);
        gone.failed(ProjectStages::Detail, "notFound");
        QCOMPARE(gone.pageState(), QString("error"));
        QCOMPARE(gone.pageError(), QString("missing"));

        ProjectStages off;
        off.begin(ProjectStages::Detail);
        off.begin(ProjectStages::Versions);
        off.failed(ProjectStages::Detail, "offline");
        off.failed(ProjectStages::Versions, "failed");
        QCOMPARE(off.pageState(), QString("error"));
        QCOMPARE(off.pageError(), QString("offline"));
    }

    void aKeptCopyIsShownAtOnceAndGivesWayToTheFreshAnswer()
    {
        ProjectStages stages;
        stages.begin(ProjectStages::Detail);
        stages.arrived(ProjectStages::Detail, true);
        QCOMPARE(stages.state(ProjectStages::Detail), QString("ready"));
        QVERIFY(stages.saved(ProjectStages::Detail));
        // The request for the fresh answer is still out.
        QVERIFY(stages.loading(ProjectStages::Detail));
        QVERIFY(stages.toMap().value("saved").toBool());

        // It could not be had: the kept copy stays up, and is no error.
        stages.failed(ProjectStages::Detail, "offline");
        QCOMPARE(stages.state(ProjectStages::Detail), QString("ready"));
        QCOMPARE(stages.toMap().value("detailError").toString(), QString());
        QVERIFY(stages.saved(ProjectStages::Detail));

        stages.begin(ProjectStages::Detail);
        stages.arrived(ProjectStages::Detail);
        QVERIFY(!stages.saved(ProjectStages::Detail));
        QVERIFY(!stages.loading(ProjectStages::Detail));
        // A kept copy that is read late never stands in for the fresh answer.
        stages.arrived(ProjectStages::Detail, true);
        QVERIFY(!stages.saved(ProjectStages::Detail));
        QVERIFY(!stages.toMap().value("saved").toBool());
    }

    void aCancelledRequestLeavesThePartAsItWas()
    {
        ProjectStages stages;
        stages.begin(ProjectStages::Versions);
        stages.cancelled(ProjectStages::Versions);
        QCOMPARE(stages.state(ProjectStages::Versions), QString("idle"));
        QCOMPARE(stages.pageState(), QString("idle"));

        stages.begin(ProjectStages::Versions);
        stages.arrived(ProjectStages::Versions);
        stages.begin(ProjectStages::Versions);
        stages.cancelled(ProjectStages::Versions);
        QCOMPARE(stages.state(ProjectStages::Versions), QString("ready"));
        QVERIFY(!stages.busy());

        // The builds for another instance are not this page's.
        stages.clear(ProjectStages::Versions);
        QCOMPARE(stages.state(ProjectStages::Versions), QString("idle"));
    }

    void loadingAheadOfAClickIsHeldToAFewAMinute()
    {
        PrefetchBudget budget;
        const qint64 now = 1000000;
        for (int i = 0; i < 3; i++)
            QVERIFY(budget.take("modrinth", now + i, 3));
        QVERIFY(!budget.take("modrinth", now + 10, 3));
        QCOMPARE(budget.taken("modrinth", now + 10), 3);
        // Each site has its own count.
        QVERIFY(budget.take("curseforge", now + 10, 3));
        // A minute on there is room again.
        QVERIFY(budget.take("modrinth", now + 60 * 1000 + 5, 3));
        QCOMPARE(budget.taken("modrinth", now + 60 * 1000 + 5), 1);

        // A site that asked for fewer requests gets none ahead of a click until then.
        budget.holdOff("curseforge", now + 120 * 1000);
        QVERIFY(!budget.take("curseforge", now + 90 * 1000, 3));
        QVERIFY(budget.take("curseforge", now + 120 * 1000, 3));
    }

    // ---- what is kept of a project between runs ----

    void aSeenProjectIsKeptOnDisk()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const ProjectCache cache(dir.filePath("projects"));
        const QByteArray body = "{\"id\":\"AANobbMI\",\"title\":\"Sodium\"}";
        QVERIFY(cache.read("AANobbMI", "project").isEmpty());
        QVERIFY(cache.store("AANobbMI", "project", body));
        qint64 savedAt = 0;
        QCOMPARE(cache.read("AANobbMI", "project", &savedAt), body);
        QVERIFY(savedAt > 0);
        QVERIFY(cache.size() > 0);

        // Each part of each project is its own copy.
        QVERIFY(cache.read("AANobbMI", "versions").isEmpty());
        QVERIFY(cache.read("curseforge:238222", "project").isEmpty());
        QVERIFY(cache.store("curseforge:238222", "versions@1.21.1|fabric", "[1]"));
        QCOMPARE(cache.read("curseforge:238222", "versions@1.21.1|fabric"), QByteArray("[1]"));
        QVERIFY(cache.read("curseforge:238222", "versions").isEmpty());
        QCOMPARE(cache.read("AANobbMI", "project"), body);

        // The next run finds it.
        const ProjectCache again(dir.filePath("projects"));
        QCOMPARE(again.read("AANobbMI", "project"), body);

        // No answer is nothing to keep.
        QVERIFY(!cache.store("AANobbMI", "members", QByteArray()));
        QVERIFY(cache.read("AANobbMI", "members").isEmpty());
    }

    void aChangedAnswerReplacesTheKeptCopy()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const ProjectCache cache(dir.filePath("projects"));
        const QByteArray first = "{\"title\":\"Sodium\",\"downloads\":1}";
        const QByteArray second = "{\"title\":\"Sodium\",\"downloads\":2}";
        QVERIFY(cache.store("AANobbMI", "project", first));
        // The same answer again: nothing is written, and the caller is told what it shows still holds.
        QVERIFY(!cache.store("AANobbMI", "project", first));
        QCOMPARE(cache.read("AANobbMI", "project"), first);
        QVERIFY(cache.store("AANobbMI", "project", second));
        QCOMPARE(cache.read("AANobbMI", "project"), second);

        // A file that is not a kept copy reads as nothing, and the next answer takes its place.
        QFile broken(cache.fileFor("AANobbMI", "project"));
        QVERIFY(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
        broken.write("not a kept copy");
        broken.close();
        QVERIFY(cache.read("AANobbMI", "project").isEmpty());
        QVERIFY(cache.store("AANobbMI", "project", second));
        QCOMPARE(cache.read("AANobbMI", "project"), second);
    }

    void theKeptCopiesStayUnderTheirCap()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const qint64 cap = 20 * 1024;
        const ProjectCache cache(dir.filePath("projects"), cap);
        QRandomGenerator random(42);
        const QDateTime start = QDateTime::currentDateTimeUtc().addSecs(-3600);
        for (int i = 0; i < 10; i++) {
            // Bytes that do not pack down, so every copy is a little over 4 KiB on disk.
            QByteArray body(4096, Qt::Uninitialized);
            for (char& byte : body)
                byte = static_cast<char>(random.bounded(256));
            const QString key = QString("project%1").arg(i);
            QVERIFY(cache.store(key, "project", body));
            // Written a minute apart, the first the longest ago.
            QFile file(cache.fileFor(key, "project"));
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(start.addSecs(i * 60), QFileDevice::FileModificationTime));
        }
        QVERIFY(cache.size() > cap);

        const qint64 left = cache.trim();
        QVERIFY(left <= cap);
        QVERIFY(left > 0);
        QCOMPARE(left, cache.size());
        // The oldest went, the newest stayed.
        QVERIFY(cache.read("project0", "project").isEmpty());
        QVERIFY(cache.read("project1", "project").isEmpty());
        QVERIFY(!cache.read("project9", "project").isEmpty());
        QVERIFY(!cache.read("project8", "project").isEmpty());
        // Under the cap there is nothing to remove.
        QCOMPARE(cache.trim(), left);
        QVERIFY(!cache.read("project9", "project").isEmpty());
    }

    void aCopySeenAgainIsKeptLongest()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const qint64 cap = 6 * 1024;
        const ProjectCache cache(dir.filePath("projects"), cap);
        QRandomGenerator random(7);
        const QDateTime start = QDateTime::currentDateTimeUtc().addSecs(-3600);
        QByteArray first;
        for (int i = 0; i < 2; i++) {
            QByteArray body(4096, Qt::Uninitialized);
            for (char& byte : body)
                byte = static_cast<char>(random.bounded(256));
            if (i == 0)
                first = body;
            const QString key = QString("project%1").arg(i);
            QVERIFY(cache.store(key, "project", body));
            QFile file(cache.fileFor(key, "project"));
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(start.addSecs(i * 60), QFileDevice::FileModificationTime));
        }
        // The older one answers the same again: nothing is written, but it is the one kept.
        QVERIFY(!cache.store("project0", "project", first));
        qint64 savedAt = 0;
        QCOMPARE(cache.read("project0", "project", &savedAt), first);
        QVERIFY(savedAt > start.addSecs(600).toMSecsSinceEpoch());
        cache.trim();
        QVERIFY(!cache.read("project0", "project").isEmpty());
        QVERIFY(cache.read("project1", "project").isEmpty());
    }

    // ---- the versions a page asks for ----

    void aPageForAnInstanceAsksOnlyForItsBuilds()
    {
        const VersionScope fabric = versionScope("mod", "1.21.1", "fabric");
        QCOMPARE(fabric.game, QString("1.21.1"));
        QCOMPARE(fabric.loaders, QStringList({ "fabric" }));
        QVERIFY(!fabric.all());
        QCOMPARE(fabric.key(), QString("1.21.1|fabric"));
        // Quilt runs Fabric's builds too.
        QCOMPARE(versionScope("mod", "1.21.1", "quilt").loaders, QStringList({ "quilt", "fabric" }));
        // Only mods are made for a loader.
        const VersionScope pack = versionScope("resourcepack", "1.21.1", "fabric");
        QVERIFY(pack.loaders.isEmpty());
        QCOMPARE(pack.key(), QString("1.21.1|"));
        // A modpack is its own instance; a page with no instance wants everything.
        QVERIFY(versionScope("modpack", "1.21.1", "fabric").all());
        QVERIFY(VersionScope().all());
        QCOMPARE(VersionScope().key(), QString());

        const QString base = "https://api.modrinth.com/v2";
        const QUrl url = modrinthVersionsUrl(base, "AANobbMI", fabric);
        QCOMPARE(url.path(), QString("/v2/project/AANobbMI/version"));
        const QUrlQuery query(url);
        // The changelogs are left out: each is read when its row is opened.
        QCOMPARE(query.queryItemValue("include_changelog"), QString("false"));
        QCOMPARE(query.queryItemValue("game_versions", QUrl::FullyDecoded), QString("[\"1.21.1\"]"));
        QCOMPARE(query.queryItemValue("loaders", QUrl::FullyDecoded), QString("[\"fabric\"]"));
        QVERIFY(!url.toString(QUrl::FullyEncoded).contains('"'));

        const QUrlQuery quilt(modrinthVersionsUrl(base, "AANobbMI", versionScope("mod", "1.21.1", "quilt")));
        QCOMPARE(quilt.queryItemValue("loaders", QUrl::FullyDecoded), QString("[\"quilt\",\"fabric\"]"));

        // Every version: nothing narrows the list, and the changelogs still stay out.
        const QUrlQuery whole(modrinthVersionsUrl(base, "AANobbMI", VersionScope()));
        QCOMPARE(whole.queryItemValue("include_changelog"), QString("false"));
        QVERIFY(!whole.hasQueryItem("game_versions"));
        QVERIFY(!whole.hasQueryItem("loaders"));

        // Modrinth has its own names for snapshots.
        const QUrlQuery pre(modrinthVersionsUrl(base, "AANobbMI", versionScope("resourcepack", "1.21 Pre-Release 1", QString())));
        QCOMPARE(pre.queryItemValue("game_versions", QUrl::FullyDecoded), QString("[\"1.21-pre1\"]"));
        QVERIFY(!pre.hasQueryItem("loaders"));
    }

    void curseforgeFilesAreAskedForTheInstance()
    {
        const QString base = "https://api.curseforge.com/v1";
        const QUrl url = curseforgeFilesUrl(base, "238222", versionScope("mod", "1.21.1", "neoforge"));
        QCOMPARE(url.path(), QString("/v1/mods/238222/files"));
        const QUrlQuery query(url);
        QCOMPARE(query.queryItemValue("pageSize"), QString("50"));
        QCOMPARE(query.queryItemValue("index"), QString("0"));
        QCOMPARE(query.queryItemValue("gameVersion"), QString("1.21.1"));
        QCOMPARE(query.queryItemValue("modLoaderType"), QString("6"));

        // It takes one loader; Quilt can use two kinds of build, so only the game version narrows.
        const QUrlQuery quilt(curseforgeFilesUrl(base, "238222", versionScope("mod", "1.21.1", "quilt")));
        QCOMPARE(quilt.queryItemValue("gameVersion"), QString("1.21.1"));
        QVERIFY(!quilt.hasQueryItem("modLoaderType"));
        // The same for NeoForge in 1.20.1, which runs Forge's builds too.
        QVERIFY(!QUrlQuery(curseforgeFilesUrl(base, "238222", versionScope("mod", "1.20.1", "neoforge"))).hasQueryItem("modLoaderType"));

        const QUrlQuery shader(curseforgeFilesUrl(base, "238222", versionScope("shader", "1.20.1", "fabric")));
        QCOMPARE(shader.queryItemValue("gameVersion"), QString("1.20.1"));
        QVERIFY(!shader.hasQueryItem("modLoaderType"));

        const QUrlQuery whole(curseforgeFilesUrl(base, "238222", VersionScope(), 50, 50));
        QCOMPARE(whole.queryItemValue("index"), QString("50"));
        QVERIFY(!whole.hasQueryItem("gameVersion"));
        QVERIFY(!whole.hasQueryItem("modLoaderType"));
    }

    // ---- whole answers, read off the window's thread ----

    void aVersionListIsReadNewestFirst()
    {
        const QByteArray body =
            "[{\"id\":\"old\",\"project_id\":\"AANobbMI\",\"name\":\"Sodium 0.6.0\",\"version_number\":\"0.6.0\",\"version_type\":\"release\","
            "\"game_versions\":[\"1.21.1\"],\"loaders\":[\"fabric\"],\"date_published\":\"2026-07-01T10:00:00.000Z\",\"downloads\":10,\"dependencies\":[],"
            "\"files\":[{\"url\":\"https://cdn.modrinth.com/data/AANobbMI/versions/old/sodium.jar\",\"filename\":\"sodium.jar\",\"primary\":true,\"size\":10,"
            "\"hashes\":{\"sha1\":\"aa\",\"sha512\":\"bb\"}}]},"
            "{\"id\":\"new\",\"project_id\":\"AANobbMI\",\"name\":\"Sodium 0.6.5\",\"version_number\":\"0.6.5\",\"version_type\":\"release\","
            "\"game_versions\":[\"1.21.1\"],\"loaders\":[\"fabric\"],\"date_published\":\"2026-08-01T10:00:00.000Z\",\"downloads\":20,\"dependencies\":[],"
            "\"files\":[{\"url\":\"https://cdn.modrinth.com/data/AANobbMI/versions/new/sodium.jar\",\"filename\":\"sodium.jar\",\"primary\":true,\"size\":20,"
            "\"hashes\":{\"sha1\":\"cc\",\"sha512\":\"dd\"}}]},"
            "{\"id\":\"nofile\",\"project_id\":\"AANobbMI\",\"version_number\":\"0.1\",\"files\":[]}]";
        const QList<ParsedVersion> versions = parseVersionList(body, false);
        QCOMPARE(versions.size(), 2);
        QCOMPARE(versions.at(0).row.value("id").toString(), QString("new"));
        QCOMPARE(versions.at(1).row.value("id").toString(), QString("old"));
        // Asked without changelogs, a row has none until it is opened.
        QCOMPARE(versions.at(0).row.value("changelog").toString(), QString());
        // Something that is not a list holds no versions.
        QVERIFY(parseVersionList("{\"error\":\"not_found\"}", false).isEmpty());
        QVERIFY(parseVersionList(QByteArray(), true).isEmpty());
    }

    void aProjectAnswerIsReadWhole()
    {
        const QByteArray modrinth =
            "{\"id\":\"AANobbMI\",\"slug\":\"sodium\",\"title\":\"Sodium\",\"description\":\"Fast\",\"body\":\"# Hello there\",\"project_type\":\"mod\","
            "\"loaders\":[\"fabric\"],\"gallery\":[],\"published\":\"2021-01-03T00:53:34.185936Z\"}";
        const ProjectAnswer project = parseProject(modrinth, false, QString(), QString());
        QVERIFY(project.ok);
        QCOMPARE(project.addonId, QString("AANobbMI"));
        QCOMPARE(project.hit.value("title").toString(), QString("Sodium"));
        QCOMPARE(project.hit.value("type").toString(), QString("mod"));
        // Modrinth sends the description with the project.
        QVERIFY(project.detail.value("description").toString().contains("Hello there"));
        QVERIFY(project.detail.contains("gallery"));
        QVERIFY(project.detail.contains("links"));
        QVERIFY(project.detail.value("published").toDouble() > 0);
        // What a search already called it wins over the site's own filing.
        QCOMPARE(parseProject(modrinth, false, "datapack", QString()).hit.value("type").toString(), QString("datapack"));

        const QByteArray curseforge =
            "{\"data\":{\"id\":238222,\"name\":\"Just Enough Items\",\"slug\":\"jei\",\"summary\":\"Items and recipes\","
            "\"links\":{\"websiteUrl\":\"https://www.curseforge.com/minecraft/mc-mods/jei\"},"
            "\"authors\":[{\"id\":1,\"name\":\"mezz\",\"avatarUrl\":\"\"}],\"dateCreated\":\"2015-11-23T22:55:58.84Z\"}}";
        const ProjectAnswer mod = parseProject(curseforge, true, "mod", "Author");
        QVERIFY(mod.ok);
        QCOMPARE(mod.hit.value("title").toString(), QString("Just Enough Items"));
        QCOMPARE(mod.websiteUrl, QString("https://www.curseforge.com/minecraft/mc-mods/jei"));
        QCOMPARE(mod.detail.value("members").toList().size(), 1);
        QCOMPARE(mod.detail.value("members").toList().first().toMap().value("role").toString(), QString("Author"));
        // CurseForge keeps the description behind a request of its own.
        QVERIFY(!mod.detail.contains("description"));

        QVERIFY(!parseProject("[]", false, QString(), QString()).ok);
        QVERIFY(!parseProject("{\"data\":null}", true, QString(), QString()).ok);
        QVERIFY(!parseProject(QByteArray(), true, QString(), QString()).ok);
    }

    void membersNameTheOwner()
    {
        const QByteArray body =
            "[{\"role\":\"Developer\",\"user\":{\"username\":\"helper\",\"avatar_url\":\"\"}},"
            "{\"role\":\"Lead\",\"is_owner\":true,\"user\":{\"username\":\"jelly\",\"avatar_url\":\"\"}},"
            "{\"role\":\"Ghost\",\"user\":{}}]";
        const MembersAnswer answer = parseMembers(body);
        QCOMPARE(answer.members.size(), 2);
        QCOMPARE(answer.owner, QString("jelly"));
        QCOMPARE(answer.members.first().toMap().value("name").toString(), QString("helper"));
        QVERIFY(parseMembers("{}").members.isEmpty());
        QCOMPARE(parseMembers("{}").owner, QString());
    }
};

QTEST_GUILESS_MAIN(DiscoverTest)

#include "Discover_test.moc"
