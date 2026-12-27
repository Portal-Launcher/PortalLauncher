// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "favorites/FavoritePlan.h"
#include "favorites/FavoriteStore.h"

using namespace Favorites;

namespace {

QVariantMap hit(const QString& id, const QString& title, const QString& author, const QString& slug, const QString& type = QStringLiteral("mod"))
{
    return { { "id", id },     { "title", title },          { "author", author },      { "slug", slug },
             { "type", type }, { "summary", "A summary" },  { "gameVersions", QStringList{ "1.21.1", "1.20.1" } }, { "loaders", QStringList{ "fabric" } } };
}

void writeFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(data);
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

}  // namespace

class FavoritesTest : public QObject {
    Q_OBJECT

   private slots:
    void roundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-favorites.json");
        Store store(path);
        QCOMPARE(store.load(), Loaded::Nothing);
        Entry sodium = fromHit(hit("AANobbMI", "Sodium", "jellysquid3", "sodium"), 1000);
        sodium.twin = "cf:394468";
        sodium.formerTitles = { "Sodium Fabric" };
        sodium.gone.insert("curseforge", 5000);
        QVERIFY(store.add(sodium));
        QVERIFY(store.add(fromHit(hit("cf:238222", "Just Enough Items (JEI)", "mezz", "jei"), 2000)));
        QVariantMap terrain = hit("8oi3bsk5", "Terralith", "Starmute", "terralith", "datapack");
        terrain.insert("land", true);
        QVERIFY(store.add(fromHit(terrain, 2500)));
        const QString list = store.addList("Every instance", 3000);
        QVERIFY(store.setInList("AANobbMI", list, true));
        QVERIFY(Store::write(path, store.serialize()));

        Store again(path);
        QCOMPARE(again.load(), Loaded::Ok);
        QCOMPARE(again.count(), 3);
        QCOMPARE(again.entries(), store.entries());
        QVERIFY(asHit(*again.find("8oi3bsk5")).value("land").toBool() && !asHit(*again.find("AANobbMI")).value("land").toBool());
        QCOMPARE(again.lists(), store.lists());
        // Found by either site's id.
        QVERIFY(again.find("cf:394468"));
        QCOMPARE(again.find("cf:394468")->id, QStringLiteral("AANobbMI"));
        QCOMPARE(again.countIn(list), 1);
    }

    void newerFileKeepsWhatItDoesNotKnow()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-favorites.json");
        QJsonObject fav{ { "id", "AANobbMI" }, { "title", "Sodium" }, { "type", "mod" }, { "added", 10 }, { "rating", 5 }, { "notes", QJsonObject{ { "text", "always" } } } };
        QJsonObject root{ { "version", 3 }, { "favorites", QJsonArray{ fav } }, { "lists", QJsonArray{} }, { "folders", QJsonArray{ "x" } } };
        writeFile(path, QJsonDocument(root).toJson());

        Store store(path);
        QCOMPARE(store.load(), Loaded::Ok);
        QCOMPARE(store.fileFormat(), 3);
        QVERIFY(QFile::exists(dir.filePath("portal-favorites.v3.json")));
        QVERIFY(Store::write(path, store.serialize()));
        const QJsonObject written = QJsonDocument::fromJson(readFile(path)).object();
        QCOMPARE(written.value("folders").toArray().size(), 1);
        const QJsonObject back = written.value("favorites").toArray().first().toObject();
        QCOMPARE(back.value("rating").toInt(), 5);
        QCOMPARE(back.value("notes").toObject().value("text").toString(), QStringLiteral("always"));
    }

    void damagedFileFallsBackToTheCopyBefore()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-favorites.json");
        Store store(path);
        store.add(fromHit(hit("AANobbMI", "Sodium", "jellysquid3", "sodium"), 1));
        QVERIFY(Store::write(path, store.serialize()));
        store.add(fromHit(hit("gvQqBUqZ", "Lithium", "jellysquid3", "lithium"), 2));
        QVERIFY(Store::write(path, store.serialize()));
        // Cut off halfway, the way a full disk or a crash elsewhere leaves a file.
        const QByteArray whole = readFile(path);
        writeFile(path, whole.left(whole.size() / 2));

        Store again(path);
        QCOMPARE(again.load(), Loaded::Restored);
        QCOMPARE(again.count(), 1);
        QVERIFY(!again.setAside().isEmpty());
        QVERIFY(QFile::exists(again.setAside()));
        QCOMPARE(readFile(again.setAside()), whole.left(whole.size() / 2));
        // The damaged one is no longer where the next write goes.
        QVERIFY(!QFile::exists(path));
    }

    void unreadableIsNeverStartedOverSilently()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-favorites.json");
        writeFile(path, "this is not json");
        Store store(path);
        QCOMPARE(store.load(), Loaded::Unreadable);
        QCOMPARE(store.count(), 0);
        QVERIFY(QFile::exists(store.setAside()));
        QCOMPARE(readFile(store.setAside()), QByteArray("this is not json"));
        // A second damaged file gets a name of its own instead of replacing the first.
        writeFile(path, "{ broken");
        Store second(path);
        QCOMPARE(second.load(), Loaded::Unreadable);
        QVERIFY(second.setAside() != store.setAside());
        QVERIFY(QFile::exists(store.setAside()));
    }

    void bothSitesAreOneFavorite()
    {
        // The same mod, the same slug on both sites.
        QVERIFY(sameProject(hit("AANobbMI", "Sodium", "jellysquid3", "sodium"), hit("cf:394468", "Sodium", "JellySquid", "sodium")));
        // The same author, slugs that differ.
        QVERIFY(sameProject(hit("abc", "Better Leaves", "Motschen", "better-leaves-mr"), hit("cf:1", "Better Leaves", "motschen", "betterleaves")));
        // Two mods with one name by two people: never one favorite.
        QVERIFY(!sameProject(hit("abc", "Better Leaves", "Motschen", "better-leaves"), hit("cf:2", "Better Leaves", "SomeoneElse", "better-leaves-remastered")));
        // Discover's merge also takes one author's name inside the other's; a favorite does not.
        QVERIFY(!sameProject(hit("abc", "Waystones", "Blay", "waystones-x"), hit("cf:3", "Waystones", "BlayTheNinth", "waystones")));
        // Two listings on one site are two projects, whatever they are called.
        QVERIFY(!sameProject(hit("abc", "Sodium", "a", "sodium"), hit("def", "Sodium", "a", "sodium")));
        // A resource pack and a mod of one name are not one thing.
        QVERIFY(!sameProject(hit("abc", "Fresh", "a", "fresh", "mod"), hit("cf:4", "Fresh", "a", "fresh", "resourcepack")));
    }

    void twinsAndGone()
    {
        Store store;
        Entry e = fromHit(hit("AANobbMI", "Sodium", "jellysquid3", "sodium"), 1);
        QVERIFY(store.add(e));
        QVERIFY(store.setTwin("AANobbMI", "cf:394468"));
        QCOMPARE(store.find("cf:394468")->id, QStringLiteral("AANobbMI"));
        // A listing that is already its own favorite is not taken as a twin.
        QVERIFY(store.add(fromHit(hit("cf:999", "Other", "x", "other"), 2)));
        Store copy = store;
        QVERIFY(!copy.setTwin("cf:999", "AANobbMI"));
        // Gone from the starred site only: installs go to the twin.
        Entry* sodium = store.findMutable("AANobbMI");
        sodium->gone.insert("modrinth", 5);
        QVERIFY(!sodium->isGone());
        QCOMPARE(sodium->liveKey(), QStringLiteral("cf:394468"));
        sodium->gone.insert("curseforge", 6);
        QVERIFY(sodium->isGone());
        // Adding the same project twice, by either id, does nothing.
        QVERIFY(!store.add(fromHit(hit("cf:394468", "Sodium", "j", "sodium"), 3)));
    }

    void renamedKeepsItsOldName()
    {
        Entry e = fromHit(hit("P7dR8mSH", "Fabric API", "modmuss50", "fabric-api"), 1);
        QVERIFY(absorb(e, hit("P7dR8mSH", "Fabric API (Legacy)", "", "fabric-api"), 50));
        QCOMPARE(e.title, QStringLiteral("Fabric API (Legacy)"));
        QCOMPARE(e.formerTitles, QStringList{ "Fabric API" });
        // An empty author from Modrinth's project call keeps the saved one.
        QCOMPARE(e.author, QStringLiteral("modmuss50"));
        QCOMPARE(e.checked, 50);
        QVERIFY(matches(e, "fabric api"));
        QVERIFY(nameScore(e, "Fabric API") > 0);
        // Renamed back: the old old name is not listed twice.
        absorb(e, hit("P7dR8mSH", "Fabric API", "", "fabric-api"), 60);
        QCOMPARE(e.formerTitles, QStringList{ "Fabric API (Legacy)" });
    }

    void lists()
    {
        Store store;
        store.add(fromHit(hit("a", "A", "x", "a"), 1));
        store.add(fromHit(hit("b", "B", "x", "b"), 2));
        const QString every = store.addList("Every instance", 1);
        QCOMPARE(store.addList("  ", 1), QString());
        const QString again = store.addList("every instance", 2);
        QCOMPARE(store.list(again)->name, QStringLiteral("every instance (2)"));
        QVERIFY(store.setInList("a", every, true));
        QVERIFY(store.setInList("b", every, true));
        QVERIFY(!store.setInList("b", every, true));
        QVERIFY(store.renameList(every, "Always"));
        QCOMPARE(store.list(every)->name, QStringLiteral("Always"));
        List removed;
        int at = -1;
        const QStringList members = store.removeList(every, &removed, &at);
        QCOMPARE(members.size(), 2);
        QVERIFY(store.find("a")->lists.isEmpty());
        // Removing a list keeps its favorites, and undo puts the list and its members back.
        QCOMPARE(store.count(), 2);
        store.restoreList(removed, at, members);
        QCOMPARE(store.countIn(every), 2);
        QCOMPARE(store.lists().first().id, every);
    }

    void aListAsAFile()
    {
        Store store;
        Entry sodium = fromHit(hit("AANobbMI", "Sodium", "jellysquid3", "sodium"), 1);
        sodium.twin = "cf:394468";
        store.add(sodium);
        store.add(fromHit(hit("cf:238222", "Just Enough Items (JEI)", "mezz", "jei"), 2));
        const QByteArray file = exportFile("Every instance", store.entries(), 100);
        QVERIFY(!file.contains("added"));
        const Import read = readImport(file);
        QVERIFY(read.ok);
        QCOMPARE(read.name, QStringLiteral("Every instance"));
        QCOMPARE(read.items.size(), 2);
        // Newest first, the way the store keeps them.
        const Entry back = fromShared(read.items.at(0), 5);
        QCOMPARE(back.id, QStringLiteral("cf:238222"));
        const Entry both = fromShared(read.items.at(1), 5);
        QCOMPARE(both.id, QStringLiteral("AANobbMI"));
        QCOMPARE(both.twin, QStringLiteral("cf:394468"));

        // Anything that is not a list, and entries that name nothing usable, are turned away.
        QVERIFY(!readImport("{\"favorites\": []}").ok);
        QVERIFY(!readImport("garbage").ok);
        const Import odd = readImport(R"({"kind":"portal-favorites","items":[{"title":"x"},{"title":"y","modrinth":"../etc"},{"title":"z","curseforge":12},{"curseforge":12}]})");
        QVERIFY(odd.ok);
        QCOMPARE(odd.items.size(), 1);
        QCOMPARE(odd.skipped, 3);
        QCOMPARE(odd.items.first().curseforge, QStringLiteral("12"));
        QCOMPARE(exportName("To try: <today>"), QStringLiteral("To try today.portal-favorites.json"));
        QCOMPARE(exportName("..."), QStringLiteral("Favorites.portal-favorites.json"));
    }

    void planSaysItFirst()
    {
        QList<Fact> facts;
        auto fact = [](const QString& key, const QString& type, const QString& state) {
            Fact f;
            f.key = key;
            f.title = key;
            f.type = type;
            f.state = state;
            return f;
        };
        facts.append(fact("sodium", "mod", "available"));
        facts.append(fact("lithium", "mod", "installed"));
        facts.append(fact("iris", "mod", "update"));
        Fact create = fact("create", "mod", "incompatible");
        create.reason = "No Fabric build";
        create.detail = "NeoForge and Forge only";
        facts.append(create);
        Fact gone = fact("bobby", "mod", "available");
        gone.gone = true;
        gone.goneFrom = "modrinth";
        facts.append(gone);
        facts.append(fact("pack", "modpack", "available"));
        Fact shader = fact("bsl", "shader", "available");
        shader.shaderLoader = false;
        facts.append(shader);
        Fact offline = fact("starred-offline", "mod", "incompatible");
        offline.known = false;
        facts.append(offline);
        facts.append(fact("sodium", "mod", "available"));

        const Plan p = plan(facts);
        QCOMPARE(p.add.size(), 3);
        QCOMPARE(p.add.at(0).key, QStringLiteral("sodium"));
        QCOMPARE(p.add.at(1).note, QStringLiteral("Needs Iris or Oculus to show"));
        QCOMPARE(p.add.at(2).note, QStringLiteral("Not checked yet"));
        QCOMPARE(p.there.size(), 2);
        QCOMPARE(p.updates, 1);
        QCOMPARE(p.wontFit.size(), 1);
        QCOMPARE(p.wontFit.first().detail, QStringLiteral("NeoForge and Forge only"));
        QCOMPARE(p.gone.size(), 1);
        QCOMPARE(p.gone.first().reason, QStringLiteral("No longer on Modrinth"));
        QCOMPARE(p.packs.size(), 1);
        // The repeat is counted once.
        QCOMPARE(p.total(), 8);
    }

    void fiveHundred()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-favorites.json");
        Store store(path);
        for (int i = 0; i < 500; i++)
            store.add(fromHit(hit(QStringLiteral("id%1").arg(i), QStringLiteral("YUNG's Better Nether Fortresses (NeoForge) %1").arg(i), "YUNGNICKYOUNG", "slug"), i));
        QElapsedTimer timer;
        timer.start();
        QVERIFY(Store::write(path, store.serialize()));
        Store again(path);
        QCOMPARE(again.load(), Loaded::Ok);
        QCOMPARE(again.count(), 500);
        QVERIFY2(timer.elapsed() < 500, qPrintable(QString::number(timer.elapsed())));
        QVERIFY(again.find("id499"));
    }

    void shaderLoadersAreKnownByTheirOwnId()
    {
        using Favorites::ModSeen;
        // Renamed by hand: the id still says Iris.
        QVERIFY(Favorites::loadsShaders({ { "sodium", "sodium-fabric-0.6.5+mc1.21.1.jar", true }, { "iris", "shaders-do-not-rename-me.jar", true } }));
        QVERIFY(Favorites::loadsShaders({ { "oculus", "oculus-mc1.20.1-1.8.0.jar", true } }));
        QVERIFY(Favorites::loadsShaders({ { "optifabric", "OptiFabric-1.14.3.jar", true } }));
        QVERIFY(Favorites::loadsShaders({ { "OptiFine", "OptiFine_1.20.1_HD_U_I6.jar", true } }));
        // A name that only sounds like one: its id says otherwise.
        QVERIFY(!Favorites::loadsShaders({ { "iris_flywheel_compat", "iris-flywheel-compat-forge-1.20.1-0.2.2.jar", true } }));
        QVERIFY(!Favorites::loadsShaders({ { "irisbloom", "[Let's Do] Iris Bloom Flowers 1.21.1 v2.0.3 NeoForge.jar", true } }));
        // Switched off, it loads nothing.
        QVERIFY(!Favorites::loadsShaders({ { "iris", "iris-fabric-1.8.8+mc1.21.1.jar", false } }));
        // Not read yet: the file's name stands in.
        QVERIFY(Favorites::loadsShaders({ { "", "iris-fabric-1.8.8+mc1.21.1.jar", true } }));
        QVERIFY(!Favorites::loadsShaders({ { "", "sodium-fabric-0.6.5+mc1.21.1.jar", true } }));
        QVERIFY(!Favorites::loadsShaders({}));
    }
};

QTEST_GUILESS_MAIN(FavoritesTest)

#include "Favorites_test.moc"
