// SPDX-License-Identifier: GPL-3.0-only
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QTranslator>
#include <QUrl>

#include "discover/FrontPicks.h"
#include "discover/FrontPlan.h"
#include "discover/InstallsLeft.h"
#include "discover/PlayedRecord.h"
#include "discover/ReviewWords.h"

using namespace Discovery;
using namespace Discovery::Front;

namespace {

constexpr qint64 kNow = 1'800'000'000'000;
constexpr qint64 kDay = 24LL * 60 * 60 * 1000;

QVariantMap project(const QString& id, const QString& title, const QString& maker, double follows = 100, double downloads = 10000, int days = 30)
{
    return { { "id", id },           { "title", title },         { "author", maker },           { "authorId", maker + "-id" }, { "source", id.startsWith("cf:") ? "curseforge" : "modrinth" },
             { "type", "modpack" },  { "follows", follows },     { "downloads", downloads },    { "cover", "picture" },        { "created", double(kNow - days * kDay) },
             { "updated", double(kNow - kDay) } };
}

QVariantMap entry(const QVariantMap& hit)
{
    return { { "hit", hit }, { "why", "" } };
}

QStringList ids(const QVariantList& entries)
{
    QStringList out;
    for (const QVariant& one : entries)
        out.append(one.toMap().value("hit").toMap().value("id").toString());
    return out;
}

QJsonObject json(const char* text)
{
    return QJsonDocument::fromJson(text).object();
}

// A language that knows every sentence but one.
class Foreign : public QTranslator {
   public:
    QString translate(const char*, const char* source, const char*, int) const override { return QByteArray(source) == "Said another way" ? QString() : QLatin1Char('*') + QString::fromUtf8(source); }
    bool isEmpty() const override { return false; }
};

bool nothing(const QVariantMap&)
{
    return false;
}

// What the service says about a week: whose collections they are, which one is highlighted, and what comes after.
QJsonObject weeks()
{
    // Not as a raw string: in front of the class, one makes moc miss the Q_OBJECT below.
    QByteArray said(
        "{"
        "'kinds':{'mod':{'collections':[{'id':'old-way','title':'For older launchers','items':[{'site':'modrinth','id':'OLDWAY11'}]}]}},"
        "'week':{'from':'2026-12-21','title':'Snow week','text':'Everything cold','star':'packs01','collections':["
        "{'id':'mods0001','kind':'mod','title':'Quiet mods','text':'Small ones','by':{'id':'acc-1','name':'Marlow'},'cover':'/covers/abc.webp',"
        "'items':[{'site':'modrinth','id':'AAAAAAAA','kind':'mod','line':'Start here'},{'site':'curseforge','id':'77','kind':'shader'},{'site':'modrinth','id':'AAAAAAAA','kind':'mod'}]},"
        "{'id':'packs01','kind':'modpack','title':'Packs','by':{'id':'acc-2','name':'Ann'},'items':[{'site':'modrinth','id':'BBBBBBBB','kind':'modpack'}]},"
        "{'id':'shade01','kind':'shader','title':'Shaders','by':{'id':'acc-2','name':'Ann'},'items':[{'site':'modrinth','id':'CCCCCCCC','kind':'shader'}]},"
        "{'id':'slow-days','kind':'mod','title':'Slow days','cover':'https://cdn.modrinth.com/data/a/images/b.png','items':[{'site':'modrinth','id':'DDDDDDDD','kind':'mod'}]}]},"
        "'next':{'from':'2026-12-28','title':'','text':'','collections':["
        "{'id':'mods0002','kind':'mod','title':'Next ones','by':{'id':'acc-1','name':'Marlow'},'items':[{'site':'modrinth','id':'EEEEEEEE','kind':'mod'}]}]}}");
    return json(said.replace('\'', '"').constData());
}

}  // namespace

class DiscoverFrontTest : public QObject {
    Q_OBJECT

   private slots:
    // The page says each project once, whichever section or site it came from.
    void eachProjectOnce()
    {
        Shelf first;
        first.key = "rising";
        first.entries = { entry(project("aaaaaaaa", "Better Farms", "ann")), entry(project("bbbbbbbb", "Deep Down", "ben")) };
        Shelf second;
        second.key = "fresh";
        second.entries = { entry(project("cf:77", "Better Farms", "ann")), entry(project("cccccccc", "Sky Rails", "cat")) };
        const QVariantList page = settle({ first, second }, nothing);
        QCOMPARE(page.size(), 2);
        QCOMPARE(ids(page.at(0).toMap().value("items").toList()), QStringList({ "aaaaaaaa", "bbbbbbbb" }));
        QCOMPARE(ids(page.at(1).toMap().value("items").toList()), QStringList({ "cccccccc" }));
    }

    // With too little left a section goes, and what it held is free for the next.
    void thinSectionsGo()
    {
        Shelf thin;
        thin.key = "thin";
        thin.least = 3;
        thin.entries = { entry(project("aaaaaaaa", "One", "ann")), entry(project("bbbbbbbb", "Two", "ben")) };
        Shelf after;
        after.key = "after";
        after.entries = { entry(project("aaaaaaaa", "One", "ann")) };
        const QVariantList page = settle({ thin, after }, nothing);
        QCOMPARE(page.size(), 1);
        QCOMPARE(page.at(0).toMap().value("key").toString(), QString("after"));
    }

    // What is true of all of them is said once, above them.
    void oneReasonForAll()
    {
        const auto why = [](const QString& id, const QString& maker, const QString& text) {
            QVariantMap row{ { "hit", project(id, id, maker) }, { "why", text } };
            row.insert("together", "They share Create");
            return QVariant(row);
        };
        Shelf shelf;
        shelf.reason = "Its own";
        shelf.entries = { why("aaaaaaaa", "ann", "Shares Create"), why("bbbbbbbb", "ben", "Shares Create") };
        QVariantMap section = settle({ shelf }, nothing).at(0).toMap();
        QCOMPARE(section.value("reason").toString(), QString("They share Create"));
        QCOMPARE(section.value("items").toList().at(1).toMap().value("why").toString(), QString());
        shelf.entries.append(why("cccccccc", "cat", "Shares Farms"));
        section = settle({ shelf }, nothing).at(0).toMap();
        QCOMPARE(section.value("reason").toString(), QString("Its own"));
        QCOMPARE(section.value("items").toList().at(0).toMap().value("why").toString(), QString("Shares Create"));
    }

    void oneMakerDoesNotFillARow()
    {
        Shelf shelf;
        shelf.each = 2;
        for (int i = 0; i < 5; i++)
            shelf.entries.append(entry(project(QString("aaaaaaa%1").arg(i), QString("Pack %1").arg(i), "ann")));
        shelf.entries.append(entry(project("bbbbbbbb", "Other", "ben")));
        const QVariantList page = settle({ shelf }, nothing);
        QCOMPARE(ids(page.at(0).toMap().value("items").toList()), QStringList({ "aaaaaaa0", "aaaaaaa1", "bbbbbbbb" }));
    }

    void whatOneHasStaysOutUnlessAskedFor()
    {
        const auto mine = [](const QVariantMap& hit) { return hit.value("id").toString() == "aaaaaaaa"; };
        Shelf shelf;
        shelf.entries = { entry(project("aaaaaaaa", "One", "ann")), entry(project("bbbbbbbb", "Two", "ben")) };
        QCOMPARE(ids(settle({ shelf }, mine).at(0).toMap().value("items").toList()), QStringList({ "bbbbbbbb" }));
        shelf.owned = true;
        QCOMPARE(ids(settle({ shelf }, mine).at(0).toMap().value("items").toList()), QStringList({ "aaaaaaaa", "bbbbbbbb" }));
    }

    // Picked first, then a turn for each section; only with a picture, one a maker.
    void theLeadIsMixed()
    {
        QVariantMap bare = project("dddddddd", "No picture", "dan");
        bare.insert("cover", QString());
        Shelf rising;
        rising.entries = { entry(bare), entry(project("aaaaaaaa", "One", "ann")), entry(project("bbbbbbbb", "Two", "ann")) };
        Shelf fresh;
        fresh.entries = { entry(project("cccccccc", "Three", "cat")), entry(project("eeeeeeee", "Four", "eve")) };
        const QVariantList five = lead({ entry(project("pppppppp", "Chosen", "pam")) }, { rising, fresh }, nothing);
        QCOMPARE(ids(five), QStringList({ "pppppppp", "aaaaaaaa", "cccccccc", "eeeeeeee" }));
        // One that came from a shelf saying it for all of them says it for itself up here.
        rising.reason = "Fits 2 of your instances";
        QVariantMap silent = entry(project("aaaaaaaa", "One", "ann"));
        silent.insert("why", QString());
        rising.entries = { silent };
        QCOMPARE(lead({}, { rising }, nothing).at(0).toMap().value("why").toString(), QString("Fits 2 of your instances"));
    }

    void newAndLoved()
    {
        QVERIFY(isLovedNew(project("a", "Loved", "ann", 40, 900, 30), kNow));
        QVERIFY(!isLovedNew(project("a", "Too new", "ann", 40, 900, 3), kNow));
        QVERIFY(!isLovedNew(project("a", "Old", "ann", 40, 900, 200), kNow));
        QVERIFY(!isLovedNew(project("a", "Unloved", "ann", 2, 90000, 30), kNow));
        // CurseForge does not say how many follow it.
        QVERIFY(isLovedNew(project("cf:1", "Flame", "ann", -1, 9000, 30), kNow));
        QVERIFY(!isLovedNew(project("cf:1", "Flame", "ann", -1, 900, 30), kNow));
        // As many followers in less time counts for more.
        QVERIFY(lovedNewScore(project("a", "Quick", "ann", 100, 900, 20), kNow) > lovedNewScore(project("b", "Slow", "ann", 100, 900, 80), kNow));
    }

    void quietFavorites()
    {
        QVERIFY(isQuiet(project("a", "Quiet", "ann", 80, 4000, 400), kNow));
        QVERIFY(!isQuiet(project("a", "Known", "ann", 9000, 4000000, 400), kNow));
        QVERIFY(!isQuiet(project("a", "New", "ann", 80, 4000, 20), kNow));
        QVariantMap left = project("a", "Left behind", "ann", 80, 4000, 900);
        left.insert("updated", double(kNow - 500 * kDay));
        QVERIFY(!isQuiet(left, kNow));
    }

    // A pack is what it is because of mods few packs have; one nobody shares says nothing.
    void distinctiveMods()
    {
        const auto mod = [](const QString& id, const QStringList& categories) { return QVariantMap{ { "id", id }, { "type", "mod" }, { "categories", categories } }; };
        const QList<QVariantMap> mods{ mod("sodium", { "optimization" }), mod("create", { "technology" }), mod("origins", { "magic" }), mod("rare", { "mobs" }), mod("api", { "library", "technology" }) };
        const QHash<QString, qint64> packs{ { "sodium", 9000 }, { "create", 2000 }, { "origins", 400 }, { "rare", 3 }, { "api", 8000 } };
        QCOMPARE(distinctive(mods, packs, 4), QStringList({ "origins", "create" }));
    }

    void modsThatGoTogether()
    {
        const QList<Company> found = company({ { "a", "b", "b", "mine" }, { "a", "b" }, { "a", "c" } }, { "mine" }, 2);
        QCOMPARE(found.size(), 2);
        QCOMPARE(found.at(0).key, QString("a"));
        QCOMPARE(found.at(0).packs, 3);
        // Twice in one pack is one pack.
        QCOMPARE(found.at(1).packs, 2);
    }

    void whatWasPutAway()
    {
        for (const char* title : { "[Archived] Old Pack", "Old Pack (Discontinued)", "Old Pack - DISCONTINUED", "ARCHIVED: Old Pack", "Old Pack [deprecated, use New Pack]" })
            QVERIFY2(putAway(project("aaaaaaaa", title, "ann")), title);
        for (const char* title : { "Abandoned Ruins", "The Archives", "Legacies", "Archivist's Tower" })
            QVERIFY2(!putAway(project("aaaaaaaa", title, "ann")), title);
        QVariantList entries{ entry(project("aaaaaaaa", "[Archived] Old", "ann")), entry(project("bbbbbbbb", "New", "bob")) };
        leaveOutPutAway(&entries);
        QCOMPARE(entries.size(), 1);
    }

    // A section that could not be asked about today comes from the page before, and still gives way to what is above it.
    void nothingNewIsNoNewPage()
    {
        const auto section = [](const QString& key, const QVariantList& items) { return QVariant(QVariantMap{ { "key", key }, { "items", items } }); };
        const auto entry = [](const QString& id, double downloads, const QStringList& people = {}) {
            QVariantList faces;
            for (const QString& one : people)
                faces.append(QVariantMap{ { "id", one } });
            return QVariant(QVariantMap{ { "hit", project(id, id, id, 100, downloads) }, { "people", faces } });
        };
        const QVariantList page{ section("lead", { entry("a", 10), entry("b", 10) }), section("collections", { QVariantMap{ { "id", "slow-days" } } }) };
        QVERIFY(samePage(page, { section("lead", { entry("a", 900), entry("b", 10) }), page.at(1) }));
        QVERIFY(!samePage(page, { section("lead", { entry("b", 10), entry("a", 10) }), page.at(1) }));
        QVERIFY(!samePage(page, { page.at(0) }));
        QVERIFY(!samePage(page, { page.at(0), section("collections", { QVariantMap{ { "id", "gears" } } }) }));

        // Somebody blocked is gone from the page at once, and the rest of it stays.
        const QVariantList known{ page.at(0), section("friends", { entry("c", 1, { "ann" }), entry("d", 1, { "bad", "ann" }) }), section("more", { entry("e", 1, { "bad" }) }) };
        const QVariantList left = without(known, { "bad" });
        QCOMPARE(left.size(), 2);
        QCOMPARE(left.at(1).toMap().value("items").toList().size(), 1);
        QVERIFY(samePage(without(known, {}), known));
    }

    void aSectionAgain()
    {
        Shelf because;
        because.key = "because";
        because.form = "because";
        because.title = "Because you play %1";
        because.reason = "They carry the mods that make it what it is";
        because.least = 1;
        because.extra = { { "instanceId", "abc" } };
        because.entries = { entry(project("aaaaaaaa", "One", "ann")), entry(project("bbbbbbbb", "Two", "bob")) };
        const QVariantMap before = settle({ because }, nothing).first().toMap();

        Shelf empty;
        empty.key = "because";
        empty.least = 1;
        const Shelf back = again(before, empty);
        QCOMPARE(back.title, because.title);
        QCOMPARE(back.extra, because.extra);
        QCOMPARE(settle({ back }, nothing).first().toMap(), before);

        Shelf above;
        above.key = "rising";
        above.entries = { entry(project("aaaaaaaa", "One", "ann")) };
        QCOMPARE(settle({ above, back }, nothing).at(1).toMap().value("items").toList().size(), 1);
        // At the top of the page the reason would not say whose mods they are.
        for (const QVariant& one : lead({}, { back }, nothing))
            QCOMPARE(one.toMap().value("instanceId").toString(), QString("abc"));
        // Nor which version it was found for.
        Shelf fits;
        fits.extra = { { "version", "1.21.1" }, { "loader", "fabric" } };
        fits.entries = { entry(project("cccccccc", "Three", "cat")) };
        const QVariantMap found = lead({}, { fits }, nothing).first().toMap();
        QCOMPARE(found.value("version").toString(), QString("1.21.1"));
        QCOMPARE(found.value("loader").toString(), QString("fabric"));
        QVERIFY(!found.contains("instanceId"));
    }

    void collectionsTakeTurns()
    {
        const QDate day(2026, 6, 22);
        QList<Collection> own = ownCollections("modpack");
        own.removeIf([](const Collection& one) { return one.id.startsWith("xmas-") || one.id.startsWith("winter-"); });
        QStringList first;
        for (int i = 0; i < own.size(); i++)
            first.append(picksFor("modpack", {}, day.addDays(i)).collections.at(0).id);
        QCOMPARE(QSet<QString>(first.begin(), first.end()).size(), own.size());
        for (const char* type : { "modpack", "mod", "shader", "resourcepack", "datapack" }) {
            for (const Collection& one : ownCollections(type))
                QVERIFY2(one.cover.startsWith("image://discover/"), qPrintable(one.id));
        }
        // The owner's own stay where the owner put them.
        const QJsonObject ours{ { "id", "ours" },
                                { "title", "Ours" },
                                { "cover", "https://cdn.modrinth.com/data/a/images/b.png" },
                                { "items", QJsonArray{ QJsonObject{ { "site", "modrinth" }, { "id", "BBBBBBBB" } } } } };
        const QJsonObject kind{ { "collections", QJsonArray{ ours } } };
        const QJsonObject document{ { "kinds", QJsonObject{ { "mod", kind } } } };
        for (int i = 0; i < 4; i++) {
            const Collection top = picksFor("mod", document, day.addDays(i)).collections.at(0);
            QCOMPARE(top.id, QString("ours"));
            QVERIFY(top.cover.contains("b.png"));
        }
    }

    void everyCollectionCanBeFound()
    {
        const QDate day(2026, 6, 22);
        for (const char* type : { "modpack", "mod", "shader", "resourcepack", "datapack" }) {
            const QList<Collection> all = standingCollections(type, {}, day);
            // Three new ones a week for three weeks before one comes back.
            QVERIFY2(all.size() >= 9, type);
            for (const Collection& one : all) {
                QVERIFY2(!one.id.startsWith("xmas-") && !one.id.startsWith("winter-"), qPrintable(one.id));
                const Collection again = ownCollection(one.id);
                QCOMPARE(again.title, one.title);
                QCOMPARE(again.kind, QString(type));
                // Its own title finds it.
                QVERIFY2(answers(one, one.title), qPrintable(one.title));
            }
        }
        QVERIFY(ownCollection("nobody").id.isEmpty());
        QVERIFY(ownCollection("xmas-mods").id.isEmpty());

        // The document's own come first, and one that is not out hides the launcher's of the same name.
        const QString id = ownCollections("shader").at(0).id;
        const QJsonObject ours{ { "id", "ours" }, { "title", "Ours" }, { "items", QJsonArray{ QJsonObject{ { "site", "modrinth" }, { "id", "BBBBBBBB" } } } } };
        const QJsonObject away{ { "id", id }, { "title", "Away" }, { "to", "2026-01-01" } };
        const QJsonObject document{ { "kinds", QJsonObject{ { "shader", QJsonObject{ { "collections", QJsonArray{ ours, away } } } } } } };
        const QList<Collection> all = standingCollections("shader", document, day);
        QCOMPARE(all.at(0).id, QString("ours"));
        QVERIFY(std::none_of(all.cbegin(), all.cend(), [&id](const Collection& one) { return one.id == id; }));
    }

    // The service may be older or newer than the launcher, with a sentence that is not translated here.
    void wordsComeFromTheLauncherWhenTheServiceHasOthers()
    {
        const Collection mine = ownCollection("slow-days");
        const QString first = mine.items.at(0).key;
        const QJsonObject theirs{ { "id", "slow-days" }, { "kind", "modpack" }, { "title", mine.title }, { "text", "Said another way" },
                                  { "items", QJsonArray{ QJsonObject{ { "site", "modrinth" }, { "id", first }, { "line", "Said another way" } },
                                                         QJsonObject{ { "site", "modrinth" }, { "id", "NEWNEWNE" }, { "line", "Said another way" } } } } };
        // In English what the service says is what is shown.
        QCOMPARE(collectionFrom(theirs, {}).text, QString("Said another way"));
        QCOMPARE(collectionFrom(theirs, {}).items.at(0).line, QString("Said another way"));
        Foreign foreign;
        QVERIFY(QCoreApplication::installTranslator(&foreign));
        const Collection shown = collectionFrom(theirs, {});
        QCOMPARE(shown.title, "*" + mine.title);
        QCOMPARE(shown.text, "*" + mine.text);
        QCOMPARE(shown.items.at(0).line, "*" + mine.items.at(0).line);
        // Something the launcher does not have in it: there are no words of its own for that.
        QCOMPARE(shown.items.at(1).line, QString("Said another way"));
        // Somebody's own words stay theirs.
        QJsonObject somebodys = theirs;
        somebodys.insert("by", QJsonObject{ { "id", "someone" }, { "name", "Someone" } });
        QCOMPARE(collectionFrom(somebodys, {}).title, mine.title);
        QCoreApplication::removeTranslator(&foreign);

        QVERIFY(names(QJsonObject{ { "kinds", QJsonObject{ { "modpack", QJsonObject{ { "collections", QJsonArray{ theirs } } } } } } }, "slow-days"));
        QVERIFY(!names({}, "slow-days"));
    }

    void searchKnowsCollections()
    {
        Collection one;
        one.title = "Mods for more FPS";
        one.text = "Put these in any instance to make it run better.";
        QVERIFY(answers(one, "fps"));
        QVERIFY(answers(one, "FPS mods"));
        QVERIFY(answers(one, "more fps"));
        // The text helps, and on its own is not enough.
        QVERIFY(answers(one, "fps better"));
        QVERIFY(!answers(one, "better"));
        QVERIFY(!answers(one, "fps shaders"));
        // Two letters are the start of too much.
        QVERIFY(!answers(one, "mo"));
        QVERIFY(!answers(one, " "));
        one.title = QString::fromUtf8("\xe6\x9b\xb4\xe5\xa4\x9a\xe5\xb8\xa7\xe6\x95\xb0\xe7\x9a\x84\xe6\xa8\xa1\xe7\xbb\x84");
        QVERIFY(answers(one, QString::fromUtf8("\xe5\xb8\xa7\xe6\x95\xb0")));
    }

    void whatACollectionRunsOn()
    {
        const auto hit = [](const QString& type, const QStringList& versions, const QStringList& loaders) {
            return QVariantMap{ { "type", type }, { "gameVersions", versions }, { "loaders", loaders } };
        };
        Collection one;
        one.id = "handy";
        // Portal's own mods were tried on one version, whatever else they are there for.
        const QVariantMap mod = hit("mod", { "1.21.1", "1.21.8" }, { "fabric", "neoforge" });
        const Facts own = factsOf(one, { mod, mod, mod });
        QCOMPARE(own.game, QString("1.21.1"));
        QCOMPARE(own.loader, QString("neoforge"));
        QVERIFY(!own.single);

        QCOMPARE(own.oneOf, 0);

        // One of the first four, as its text says, and the small ones after them go along.
        Collection old = ownCollection("old-look");
        QList<QVariantMap> looks;
        for (const Pick& pick : old.items) {
            QVariantMap pack = hit("resourcepack", { "1.21.1" }, {});
            pack.insert("id", pick.key);
            looks.append(pack);
        }
        QVERIFY(!factsOf(old, looks).single);
        QCOMPARE(factsOf(old, looks).oneOf, 4);
        // One of the four was taken down.
        looks.removeAt(1);
        QCOMPARE(factsOf(old, looks).oneOf, 3);
        QVERIFY(factsOf(ownCollection("new-terrain"), {}).newWorld && !factsOf(old, looks).newWorld);

        // Somebody else's: what most of them are there for, and the newest release of those.
        one.byId = "someone";
        const Facts theirs = factsOf(one, { mod, hit("mod", { "1.21.8", "25w31a" }, { "fabric" }), hit("mod", { "1.20.1", "1.21.8" }, { "fabric" }) });
        QCOMPARE(theirs.game, QString("1.21.8"));
        QCOMPARE(theirs.loader, QString("fabric"));

        const QVariantMap shader = hit("shader", { "1.21.10", "1.21.9" }, {});
        const Facts shaders = factsOf(one, { shader, shader, shader });
        QVERIFY(shaders.single);
        QCOMPARE(shaders.oneOf, 3);
        QCOMPARE(shaders.game, QString("1.21.10"));
        QCOMPARE(shaders.loader, QString("fabric"));
        const Facts packs = factsOf(one, { hit("datapack", { "1.21.1" }, {}), hit("datapack", { "1.21.1", "1.21" }, {}) });
        QVERIFY(!packs.single && packs.loader.isEmpty());
        QCOMPARE(packs.game, QString("1.21.1"));
        QVERIFY(factsOf(one, { hit("modpack", { "1.21.1" }, { "fabric" }) }).game.isEmpty());
    }

    void christmasComesAndGoes()
    {
        const QStringList christmas{ "xmas-data", "xmas-mods", "xmas-packs", "xmas-textures" };
        const QStringList winter{ "winter-data", "winter-packs", "winter-textures", "xmas-shaders", "xmas-winter" };
        const auto holiday = [](const QString& id) { return id.startsWith("xmas-") || id.startsWith("winter-"); };
        for (const char* type : { "modpack", "mod", "shader", "resourcepack", "datapack" }) {
            for (const QDate& day : { QDate(2026, 12, 20), QDate(2026, 12, 24), QDate(2027, 1, 4), QDate(2027, 7, 1) }) {
                const Picks picks = picksFor(type, {}, day);
                QVERIFY2(picks.collections.size() >= 3 && picks.weekTitle.isEmpty(), type);
                for (const Collection& one : picks.collections)
                    QVERIFY2(!holiday(one.id) && one.by == "Portal", qPrintable(one.id));
            }
            for (const QDate& day : { QDate(2026, 12, 25), QDate(2026, 12, 26), QDate(2027, 1, 3) }) {
                const bool first = day.day() == 25;
                const Picks picks = picksFor(type, {}, day);
                QStringList found;
                for (const Collection& one : picks.collections) {
                    found.append(one.id);
                    QCOMPARE(one.by, QString("ZambieD"));
                    QVERIFY(!one.byId.isEmpty() && !one.kind.isEmpty());
                }
                // All of it on every page and nothing else, the highlighted one first.
                QCOMPARE(found.at(0), QString(first ? "xmas-mods" : "xmas-winter"));
                found.sort();
                QCOMPARE(found, first ? christmas : winter);
                QCOMPARE(picks.weekTitle, QString(first ? "Happy holidays" : "ZambieD's winter picks"));
            }
        }
    }

    void aWeekSaysWhichCollections()
    {
        const Picks picks = picksFor("mod", weeks(), QDate(2026, 12, 23), "https://portal.test/v1");
        QVERIFY(picks.weekly);
        QCOMPARE(picks.weekTitle, QString("Snow week"));
        QCOMPARE(picks.weekText, QString("Everything cold"));
        QStringList found;
        for (const Collection& one : picks.collections)
            found.append(one.id);
        // The highlighted one leads on every page; the shaders stay on theirs, and nothing is added from the launcher.
        QCOMPARE(found, QStringList({ "packs01", "mods0001", "slow-days" }));
        const Collection& quiet = picks.collections.at(1);
        QCOMPARE(quiet.by, QString("Marlow"));
        QCOMPARE(quiet.byId, QString("acc-1"));
        QCOMPARE(quiet.items.at(0).line, QString("Start here"));
        // Portal's own has nobody to open.
        QCOMPARE(picks.collections.at(2).by, QString("Portal"));
        QVERIFY(picks.collections.at(2).byId.isEmpty());
    }

    void coversTheServiceKeeps()
    {
        const QString with = picksFor("mod", weeks(), QDate(2026, 12, 23), "https://portal.test/v1").collections.at(1).cover;
        QVERIFY(with.startsWith("image://discover/"));
        QVERIFY2(QUrl::fromPercentEncoding(with.toUtf8()).contains("https://portal.test/v1/covers/abc.webp"), qPrintable(with));
        // With no service named there is no address to ask.
        QVERIFY(picksFor("mod", weeks(), QDate(2026, 12, 23)).collections.at(1).cover.isEmpty());
    }

    void eachThingIsAskedForAsWhatItIs()
    {
        const QHash<QString, QStringList> keys = picksFor("mod", weeks(), QDate(2026, 12, 23)).keys("mod");
        QCOMPARE(keys.value("mod"), QStringList({ "AAAAAAAA", "DDDDDDDD" }));
        QCOMPARE(keys.value("shader"), QStringList({ "cf:77" }));
        QCOMPARE(keys.value("modpack"), QStringList({ "BBBBBBBB" }));
        QCOMPARE(keys.size(), 3);
    }

    void theNextWeekBeginsByItself()
    {
        QCOMPARE(picksFor("mod", weeks(), QDate(2026, 12, 27)).weekTitle, QString("Snow week"));
        const Picks next = picksFor("mod", weeks(), QDate(2026, 12, 28));
        QCOMPARE(next.collections.size(), 1);
        QCOMPARE(next.collections.at(0).id, QString("mods0002"));
        QVERIFY(next.weekTitle.isEmpty());
        // A kind the week has nothing for keeps what it always had.
        const Picks shaders = picksFor("shader", weeks(), QDate(2026, 12, 28));
        QVERIFY(!shaders.weekly);
        QVERIFY(!shaders.collections.isEmpty());
    }

    void aBlockedMakersCollectionGoes()
    {
        const auto poster = [](const QString& id) { return QVariantMap{ { "id", id }, { "people", QVariantList{ QVariantMap{ { "id", "acc-" + id }, { "name", id } } } } }; };
        const QVariantList page{ QVariantMap{ { "key", "collections" }, { "form", "collections" }, { "items", QVariantList{ poster("a"), poster("b"), QVariantMap{ { "id", "own" } } } } } };
        const QVariantList left = without(page, { "acc-b" });
        QCOMPARE(left.first().toMap().value("items").toList().size(), 2);
        QCOMPARE(left.first().toMap().value("items").toList().at(1).toMap().value("id").toString(), QString("own"));
    }

    void picksHaveDates()
    {
        const QJsonObject document = json(R"({"kinds":{"modpack":{
            "lead":[{"site":"modrinth","id":"AAAAAAAA","line":"Now","from":"2026-12-01","to":"2026-12-31"},{"site":"curseforge","id":"77","line":"Later","from":"2027-01-01"}],
            "collections":[{"id":"slow-days","title":"Ours is replaced","text":"","items":[{"site":"modrinth","id":"BBBBBBBB"}]}],
            "creator":{"site":"modrinth","id":"USER1234","name":"Ann","items":["AAAAAAAA"]}}}})");
        const Picks picks = picksFor("modpack", document, QDate(2026, 12, 22));
        QCOMPARE(picks.lead.size(), 1);
        QCOMPARE(picks.lead.at(0).key, QString("AAAAAAAA"));
        QCOMPARE(picks.collections.at(0).title, QString("Ours is replaced"));
        int same = 0;
        for (const Collection& one : picks.collections)
            same += one.id == "slow-days" ? 1 : 0;
        QCOMPARE(same, 1);
        QCOMPARE(picks.maker.value("key").toString(), QString("modrinth:USER1234"));
        QCOMPARE(picksFor("modpack", document, QDate(2027, 1, 5)).lead.at(0).key, QString("cf:77"));
        // With no answer from the service there is still something chosen by hand.
        QVERIFY(picksFor("modpack", {}, QDate(2026, 12, 22)).collections.size() >= 3);
    }

    void reviewKeys()
    {
        QCOMPARE(reviewKey("AANobbMI"), QString("modrinth:AANobbMI"));
        QCOMPARE(reviewKey("cf:238222"), QString("curseforge:238222"));
        QCOMPARE(reviewKey("sodium"), QString());
        QCOMPARE(reviewKey("cf:abc"), QString());
        QCOMPARE(reviewKey(""), QString());
        for (const QString& key : { QString("AANobbMI"), QString("cf:238222") })
            QCOMPARE(keyFromReview(reviewKey(key)), key);
        QCOMPARE(keyFromReview("elsewhere:1"), QString());
    }

    // A number for every project, one for the two sites where they are known to be the same, and rounded as the service does.
    void ratings()
    {
        const RatingList list(json(R"({"v":1,"made":5000,"r":{"modrinth:AANobbMI":[300,400],"curseforge:394468":[1,3],"curseforge:77":[2,2],"modrinth:moved123":[80,100,55],"modrinth:broken12":[9,4]},
            "twins":{"curseforge:394468":"modrinth:AANobbMI"},"best":{"mod":["modrinth:AANobbMI"]}})"));
        QVERIFY(RatingList::fits(list.json()));
        QVERIFY(!RatingList::fits({}));
        QCOMPARE(list.made(), 5000);
        QCOMPARE(list.under({ "curseforge:394468", "modrinth:AANobbMI" }), QStringList{ "modrinth:AANobbMI" });
        QCOMPARE(list.under({ "curseforge:77", "modrinth:moved123" }).size(), 2);
        QCOMPARE(list.tally("modrinth:AANobbMI"), (Tally{ 300, 400 }));
        QCOMPARE(list.tally("modrinth:nobody12"), Tally{});
        QCOMPARE(list.tally("modrinth:broken12"), (Tally{ 4, 4 }));
        QCOMPARE(list.lately("modrinth:moved123"), 55);
        QCOMPARE(list.lately("modrinth:AANobbMI"), -1);
        QCOMPARE(list.best("mod").size(), 1);
        QVERIFY(list.best("shader").isEmpty());
        QVERIFY(ratingOf(Tally{}).isEmpty());
        QCOMPARE(ratingOf({ 80, 100 }, 55).value("lately").toInt(), 55);
        QVERIFY(!ratingOf({ 80, 100 }, 80).contains("lately"));
        QCOMPARE(percentOf({ 999, 1000 }), 99);
        QCOMPARE(percentOf({ 1, 1000 }), 1);
        QCOMPARE(percentOf({ 2, 3 }), 67);
        QCOMPARE(percentOf({ 5, 5 }), 100);
        QCOMPARE(percentOf({ 0, 5 }), 0);
    }

    // What was there while it was played, and for how long: kept when it is gone, and not claimed by what came later.
    // What was asked for and is not in yet outlives Portal, and is only asked for again where it still makes sense.
    void installsThatWereLeft()
    {
        constexpr qint64 now = 1'800'000'000'000;
        InstallLeft one;
        one.key = "AANobbMI";
        one.instance = "fabric";
        one.version = "v7";
        one.title = "Sodium";
        one.hits = { { { "id", "AANobbMI" }, { "title", "Sodium" }, { "type", "mod" }, { "loaders", QStringList{ "fabric" } } } };
        one.since = now - 1000;
        InstallLeft pack = one;
        pack.key = "pack";
        pack.instance.clear();
        InstallLeft many = one;
        many.key = "many:fabric:3";
        many.many = { "AANobbMI", "gvQqBUqZ" };
        InstallLeft old = one;
        old.key = "old";
        old.since = now - kInstallsLeftFor - 1;
        InstallLeft nameless = one;
        nameless.key = "nameless";
        nameless.hits.clear();

        const QList<InstallLeft> back = readLeft(writeLeft({ one, pack, many, old, nameless }), now);
        QCOMPARE(back.size(), 3);
        QVERIFY(back.at(0).sameAs(one));
        QCOMPARE(back.at(0).version, QStringLiteral("v7"));
        QCOMPARE(back.at(0).hits.first().value("loaders").toStringList(), QStringList{ "fabric" });
        QCOMPARE(back.at(2).many, many.many);

        const auto nothing = [](const QString&, const QString&) { return false; };
        const auto sodium = [](const QString& key, const QString& instance) { return key == QLatin1String("AANobbMI") && !instance.isEmpty(); };
        const auto anywhere = [](const QString&) { return true; };
        const auto nowhere = [](const QString&) { return false; };
        QCOMPARE(stillWanted(back, nothing, anywhere).size(), 3);
        // Sodium went in after all: only the pack and the other half of the two are left.
        const QList<InstallLeft> rest = stillWanted(back, sodium, anywhere);
        QCOMPARE(rest.size(), 2);
        QCOMPARE(rest.last().many, QStringList{ "gvQqBUqZ" });
        // The instance has gone: the pack becomes one of its own.
        QCOMPARE(stillWanted(back, nothing, nowhere).size(), 1);
        QCOMPARE(together({ one }, { one, pack }).size(), 2);
        QVERIFY(readLeft({}, now).isEmpty());
    }

    void playedWith()
    {
        PlayedRecord record;
        record.add("AANobbMI", 1200, "0.6", "1.21.1", 1000);
        record.add("AANobbMI", 600, "0.7", "1.21.4", 3000);
        record.add("AANobbMI", 60, "0.5", "1.20", 2000);
        record.add("cf:238222", 0, "1", "1.21", 1);
        QCOMPARE(record.of("AANobbMI"), (PlayedRecord::One{ 1860, "0.7", "1.21.4", 3000 }));
        QCOMPARE(record.size(), 1);
        record.begin({ { "AANobbMI", { 7200, "0.4", "1.19", 500 } }, { "cf:238222", { 90, "1", "1.21", 4 } } });
        QCOMPARE(record.of("AANobbMI"), (PlayedRecord::One{ 7200, "0.7", "1.21.4", 3000 }));
        // Only once: what an instance played since is written down game by game.
        record.begin({ { "cf:238222", { 9000, "2", "1.21", 9 } } });
        QCOMPARE(record.of("cf:238222").seconds, 90);
        const PlayedRecord again(record.json());
        QVERIFY(again.begun() && again.writable());
        QCOMPARE(again.of("AANobbMI"), record.of("AANobbMI"));
        // A newer Portal's file is read and left alone.
        QVERIFY(!PlayedRecord(json(R"({"v":2,"projects":{"AANobbMI":{"s":60}}})")).writable());
        QVERIFY(PlayedRecord(QJsonObject()).writable());
    }

    // The player's own press is in the number at once, and in it only once when the service has counted it too.
    void ratingsWithMine()
    {
        QCOMPARE(withAnswer({ 2, 3 }, 0, 3), (Tally{ 3, 4 }));
        QCOMPARE(withAnswer({ 2, 3 }, 3, 3), (Tally{ 2, 3 }));
        QCOMPARE(withAnswer({ 2, 3 }, 3, 1), (Tally{ 1, 3 }));
        QCOMPARE(withAnswer({ 2, 3 }, 1, 0), (Tally{ 2, 2 }));
        QCOMPARE(withAnswer({ 2, 3 }, 2, 3), (Tally{ 2, 3 }));
        QCOMPARE(withAnswer({}, 3, 0), Tally{});
    }
};

QTEST_GUILESS_MAIN(DiscoverFrontTest)

#include "DiscoverFront_test.moc"
