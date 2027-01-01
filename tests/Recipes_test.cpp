// SPDX-License-Identifier: GPL-3.0-only
#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>

#include "recipes/ItemPictures.h"
#include "recipes/JarPick.h"
#include "recipes/RecipeBook.h"
#include "recipes/RecipeFile.h"

using namespace Recipes;

class RecipesTest : public QObject {
    Q_OBJECT

    static void put(const QString& path, const QByteArray& bytes)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(bytes);
    }
    static QByteArray png(const QColor& colour)
    {
        QImage image(16, 16, QImage::Format_ARGB32);
        image.fill(colour);
        QByteArray out;
        QBuffer buffer(&out);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        return out;
    }

   private slots:
    void shaped();
    void writtenDifferently();
    void ofMods();
    void conditions();
    void book();
    void ofOneMod();
    void whatIsFetched();
    void realPack();
};

void RecipesTest::shaped()
{
    Recipe recipe;
    QCOMPARE(readRecipe(R"({"type":"minecraft:crafting_shaped","key":{"#":{"tag":"minecraft:planks"},"s":[{"item":"stick"},{"item":"minecraft:bone"}]},"pattern":["##","s"],"result":{"id":"minecraft:thing","count":3}})", &recipe), Read::Recipe);
    QCOMPARE(recipe.kind, Kind::Shaped);
    QCOMPARE(recipe.width, 2);
    QCOMPARE(recipe.height, 2);
    QCOMPARE(recipe.in.size(), 4);
    QCOMPARE(recipe.in.at(0).at(0).thing, QByteArray("#minecraft:planks"));
    QCOMPARE(recipe.in.at(2).size(), 2);
    QCOMPARE(recipe.in.at(2).at(0).thing, QByteArray("minecraft:stick"));
    QVERIFY(recipe.in.at(3).isEmpty());
    QCOMPARE(recipe.out.at(0).at(0).count, 3);
}

// 1.21.2 and later write an ingredient as a plain string, older ones put the count beside the result.
void RecipesTest::writtenDifferently()
{
    Recipe recipe;
    QCOMPARE(readRecipe(R"({"type":"minecraft:crafting_shapeless","ingredients":["#minecraft:logs",["minecraft:a","minecraft:b"]],"result":{"id":"minecraft:c"}})", &recipe), Read::Recipe);
    QCOMPARE(recipe.in.at(0).at(0).thing, QByteArray("#minecraft:logs"));
    QCOMPARE(recipe.in.at(1).size(), 2);
    QCOMPARE(readRecipe(R"({"type":"minecraft:stonecutting","ingredient":{"item":"minecraft:stone"},"result":"minecraft:stone_slab","count":2})", &recipe), Read::Recipe);
    QCOMPARE(recipe.out.at(0).at(0).count, 2);
    QCOMPARE(readRecipe(R"({"type":"minecraft:blasting","ingredient":{"item":"a:ore"},"result":"a:bar","cookingtime":100,"experience":0.7})", &recipe), Read::Recipe);
    QCOMPARE(recipe.ticks, 100);
    QCOMPARE(readRecipe(R"({"type":"minecraft:smithing_transform","base":{"item":"a:b"},"addition":{"item":"a:c"},"template":[],"result":{"id":"a:d"}})", &recipe), Read::Recipe);
    QCOMPARE(recipe.in.size(), 3);
    QVERIFY(recipe.in.at(0).isEmpty());
}

void RecipesTest::ofMods()
{
    Recipe recipe;
    QCOMPARE(readRecipe(R"({"type":"create:mixing","ingredients":[{"item":"a:x"},{"amount":250,"fluid":"minecraft:water"},{"type":"neoforge:difference","base":{"tag":"c:gems"},"subtracted":{"item":"a:y"}}],"results":[{"id":"a:z","chance":0.25}]})", &recipe), Read::Recipe);
    QCOMPARE(recipe.in.size(), 3);
    QCOMPARE(recipe.in.at(1).at(0), (Stack{ "~minecraft:water", 250, 0 }));
    QCOMPARE(recipe.in.at(2).at(0).thing, QByteArray("#c:gems"));
    QCOMPARE(int(recipe.out.at(0).at(0).percent), 25);

    QCOMPARE(readRecipe(R"({"type":"mi:mixer","item_inputs":[{"amount":2,"item":"a:x"}],"fluid_inputs":[{"amount":1,"tag":"c:honey"}],"item_outputs":[{"amount":1,"item":"a:z"}],"eu":2})", &recipe), Read::Recipe);
    QCOMPARE(recipe.in.size(), 2);

    QCOMPARE(readRecipe(R"({"type":"rf:bench","materials":[{"count":3,"ingredient":{"item":"a:x"}}],"result":{"id":"a:z"}})", &recipe), Read::Recipe);
    QCOMPARE(recipe.in.at(0).at(0).count, 3);

    // Five times round, and the results are shares of a whole.
    QCOMPARE(readRecipe(R"({"type":"create:sequenced_assembly","ingredient":{"tag":"c:plates/gold"},"loops":5,"results":[{"chance":120.0,"id":"a:z"},{"chance":30.0,"id":"a:y"}],"sequence":[{"type":"create:deploying","ingredients":[{"item":"a:half"},{"item":"a:cog"}],"results":[{"id":"a:half"}]},{"type":"create:pressing","ingredients":[{"item":"a:half"}],"results":[{"id":"a:half"}]}],"transitional_item":{"id":"a:half"}})", &recipe), Read::Recipe);
    QCOMPARE(recipe.in.size(), 2);
    QCOMPARE(recipe.in.at(1).at(0), (Stack{ "a:cog", 5, 0 }));
    QCOMPARE(int(recipe.out.at(0).at(0).percent), 80);

    // One part of it isn't known: nothing is shown instead of half of it.
    QCOMPARE(readRecipe(R"({"type":"m:infusion","input":{"type":"m:crop_component","crop":"m:x"},"result":{"id":"a:z"}})", &recipe), Read::Unreadable);
    QCOMPARE(readRecipe(R"({"type":"m:ritual","ingredients":[{"item":"a:x"}],"sacrifice":{"tag":"m:cows"},"result":{"id":"a:z"}})", &recipe), Read::Unreadable);
    QCOMPARE(readRecipe("not json", &recipe), Read::Unreadable);
    QCOMPARE(readRecipe(R"({"type":"minecraft:crafting_special_armordye"})", &recipe), Read::Nothing);
}

void RecipesTest::conditions()
{
    struct : Conditions::Known {
        Conditions::Truth mod(const QByteArray& id) const override { return id == "create" ? Conditions::Truth::Yes : Conditions::Truth::No; }
        Conditions::Truth tag(const QByteArray& id) const override { return id == "c:tin" ? Conditions::Truth::Yes : Conditions::Truth::No; }
        Conditions::Truth item(const QByteArray&) const override { return Conditions::Truth::Maybe; }
    } known;
    const auto holds = [&known](const QByteArray& json) {
        Recipe recipe;
        readRecipe(R"({"type":"minecraft:smelting","ingredient":"a:a","result":"a:b","neoforge:conditions":)" + json + "}", &recipe);
        return Conditions::mayHold(recipe.when, known);
    };
    QVERIFY(holds("[]"));
    QVERIFY(holds(R"([{"type":"neoforge:mod_loaded","modid":"create"}])"));
    QVERIFY(!holds(R"([{"type":"neoforge:mod_loaded","modid":"mekanism"}])"));
    QVERIFY(!holds(R"([{"type":"neoforge:not","value":{"type":"neoforge:mod_loaded","modid":"create"}}])"));
    QVERIFY(holds(R"([{"type":"neoforge:not","value":{"type":"neoforge:tag_empty","tag":"c:tin"}}])"));
    QVERIFY(!holds(R"([{"type":"neoforge:not","value":{"type":"neoforge:tag_empty","tag":"c:lead"}}])"));
    QVERIFY(holds(R"([{"type":"neoforge:or","values":[{"type":"neoforge:mod_loaded","modid":"x"},{"type":"x:flag","flag":"y"}]}])"));
    QVERIFY(!holds(R"([{"type":"x:flag"},{"type":"neoforge:mod_loaded","modid":"x"}])"));
    // What it can't know stays, also turned around.
    QVERIFY(holds(R"([{"type":"neoforge:not","value":{"type":"neoforge:item_exists","item":"create:x"}}])"));
}

void RecipesTest::book()
{
    QTemporaryDir folder;
    const QString game = folder.filePath("game");
    put(game + "/data/minecraft/recipe/planks.json", R"({"type":"minecraft:crafting_shapeless","ingredients":["minecraft:oak_log"],"result":{"id":"minecraft:oak_planks","count":4}})");
    put(game + "/data/minecraft/recipe/stick.json", R"({"type":"minecraft:crafting_shaped","key":{"#":"#minecraft:planks"},"pattern":["#","#"],"result":{"id":"minecraft:stick","count":4}})");
    // Where the game was before, which it doesn't read any more.
    put(game + "/data/minecraft/recipes/old.json", R"({"type":"minecraft:crafting_shapeless","ingredients":["minecraft:oak_log"],"result":{"id":"minecraft:stick"}})");
    put(game + "/data/minecraft/tags/item/planks.json", R"({"values":["minecraft:oak_planks"]})");
    put(game + "/assets/minecraft/lang/en_us.json", R"({"block.minecraft.oak_planks":"Oak Planks","item.minecraft.stick":"Stick","block.minecraft.oak_log":"Oak Log","gui.done":"Done"})");
    put(game + "/assets/minecraft/models/item/stick.json", R"({"parent":"item/handheld","textures":{"layer0":"minecraft:item/stick"}})");
    put(game + "/assets/minecraft/textures/item/stick.png", png(Qt::red));
    put(game + "/assets/minecraft/models/item/oak_planks.json", R"({"parent":"minecraft:block/cube"})");
    put(game + "/assets/minecraft/models/block/cube.json", R"({"display":{"gui":{"rotation":[30,225,0],"scale":[0.625,0.625,0.625]}},"textures":{"all":"block/oak"},"elements":[{"from":[0,0,0],"to":[16,16,16],"faces":{"up":{"texture":"#all"},"down":{"texture":"#all"},"north":{"texture":"#all"},"south":{"texture":"#all"},"east":{"texture":"#all"},"west":{"texture":"#all"}}}]})");
    put(game + "/assets/minecraft/textures/block/oak.png", png(Qt::white));

    const QString mod = folder.filePath("mod");
    put(mod + "/fabric.mod.json", R"({"id":"birch","name":"Birch Things"})");
    put(mod + "/data/minecraft/tags/item/planks.json", R"({"values":["birch:planks",{"id":"gone:planks","required":false}]})");
    put(mod + "/assets/birch/lang/en_us.json", R"({"block.birch.planks":"Birch Planks"})");
    put(mod + "/assets/birch/lang/de_de.json", R"({"block.birch.planks":"Birkenbretter"})");
    put(mod + "/data/birch/recipe/gone.json", R"({"type":"minecraft:crafting_shapeless","ingredients":["gone:thing"],"result":{"id":"birch:planks"}})");
    put(mod + "/data/birch/recipe/odd.json", R"({"type":"birch:odd","input":{"type":"birch:x"},"result":{"id":"birch:planks"}})");

    Places places;
    places.gameJar = game;
    places.mods = { mod };
    // A data pack of one world goes beside the recipes, not over them.
    const QString pack = folder.filePath("pack");
    put(pack + "/data/minecraft/recipe/stick.json", R"({"type":"minecraft:stonecutting","ingredient":"minecraft:oak_log","result":{"id":"minecraft:stick"}})");
    places.worlds = { { "Home", { pack } } };
    places.language = "de_de";
    const QString cache = folder.filePath("cache/x.book");

    // A folder stands for a jar in here, which is why the tags of the game don't count as known.
    for (int turn = 0; turn < 2; turn++) {
        const auto book = Book::open(places, cache, nullptr);
        QVERIFY(book);
        QCOMPARE(book->fresh(), turn == 0 ? 3 : 0);
        QCOMPARE(book->recipes(), 3);
        QCOMPARE(book->unreadable(), 1);
        const int stick = book->find("minecraft:stick");
        QCOMPARE(book->name(stick), QStringLiteral("Stick"));
        QCOMPARE(book->madeBy(stick).size(), 2);
        QCOMPARE(book->card(book->madeBy(stick).at(1)).world, QStringLiteral("Home"));
        const int planks = book->find("birch:planks");
        QCOMPARE(book->name(planks), QStringLiteral("Birkenbretter"));
        QCOMPARE(book->ownerOf("birch:planks"), QStringLiteral("Birch Things"));
        QCOMPARE(book->usedIn(planks).size(), 1);
        const Card card = book->card(book->usedIn(planks).at(0));
        QCOMPARE(card.height, 2);
        QCOMPARE(book->choices(card.in.at(0)), (QList<QByteArray>{ "minecraft:oak_planks", "birch:planks" }));
        QCOMPARE(book->search("stick"), QList<int>{ stick });
        QCOMPARE(book->search("@birch"), QList<int>{ planks });
        QCOMPARE(book->search("oak").size(), 2);
        QVERIFY(book->search("nothing like it").isEmpty());

        ItemPictures pictures(book->parts());
        QCOMPARE(pictures.picture("minecraft:stick", 32).pixelColor(16, 16), QColor(Qt::red));
        const QImage block = pictures.picture("minecraft:oak_planks", 64);
        QCOMPARE(block.pixelColor(32, 15).red(), 255);
        QVERIFY(block.pixelColor(20, 40).red() > block.pixelColor(44, 40).red());
        QCOMPARE(block.pixelColor(2, 2).alpha(), 0);
        QVERIFY(pictures.picture("birch:planks", 32).isNull());
    }
    // Damaged, it is made again.
    QFile file(cache);
    QVERIFY(file.resize(file.size() / 2));
    QCOMPARE(Book::open(places, cache, nullptr)->recipes(), 3);
}

// A mod nobody has yet: the list is what it brings, and the game is only there for what goes in.
void RecipesTest::ofOneMod()
{
    QTemporaryDir folder;
    const QString game = folder.filePath("game");
    put(game + "/data/minecraft/recipe/stick.json", R"({"type":"minecraft:crafting_shaped","key":{"#":"minecraft:oak_planks"},"pattern":["#","#"],"result":{"id":"minecraft:stick","count":4}})");
    put(game + "/assets/minecraft/lang/en_us.json", R"({"item.minecraft.stick":"Stick"})");
    const QString mod = folder.filePath("mod");
    put(mod + "/fabric.mod.json", R"({"id":"birch","name":"Birch Things"})");
    put(mod + "/assets/birch/lang/en_us.json", R"({"item.birch.wand":"Wand","block.birch.lamp":"Lamp"})");
    put(mod + "/assets/birch/models/item/wand.json", "{\"parent\":\"item/generated\"}");
    put(mod + "/assets/birch/models/item/lamp.json", "{\"parent\":\"item/generated\"}");
    put(mod + "/assets/birch/models/item/lamp_glowing.json", "{\"parent\":\"item/generated\"}");
    put(mod + "/data/birch/recipe/wand.json", R"({"type":"minecraft:crafting_shapeless","ingredients":["minecraft:stick","#c:ingots/tin"],"result":{"id":"birch:wand"}})");
    put(mod + "/data/birch/recipe/stick.json", R"({"type":"minecraft:stonecutting","ingredient":"birch:wand","result":{"id":"minecraft:stick"}})");

    Places places;
    places.gameJar = game;
    places.mods = { mod };
    places.modsOnly = true;
    places.language = "en_us";
    auto book = Book::open(places, folder.filePath("x.book"), nullptr);
    QVERIFY(book);
    // The lamp has no recipe and is there all the same, and its model for being switched on is no item.
    QCOMPARE(book->listed(), (QList<int>{ book->find("birch:lamp"), book->find("birch:wand") }));
    QCOMPARE(book->ofMods(), 2);
    QCOMPARE(book->recipes(), 3);
    // Tin comes from some other mod, so nothing is known about it, and that is no reason to leave the wand out.
    QCOMPARE(book->madeBy(book->find("birch:wand")).size(), 1);
    QCOMPARE(book->madeBy(book->find("minecraft:stick")).size(), 2);

    // A data pack has no items, only ways to make them.
    const QString pack = folder.filePath("pack");
    put(pack + "/data/more/recipe/planks.json", R"({"type":"minecraft:crafting_shapeless","ingredients":["minecraft:stick"],"result":{"id":"minecraft:oak_planks"}})");
    places.mods = { pack };
    book = Book::open(places, folder.filePath("x.book"), nullptr);
    QVERIFY(book);
    QCOMPARE(book->listed(), QList<int>{ book->find("minecraft:oak_planks") });
}

void RecipesTest::whatIsFetched()
{
    const auto entry = [](const QByteArray& name, qint64 size = 100) {
        PackPieces::Entry out;
        out.name = name;
        out.size = size;
        return out;
    };
    const auto names = [](const QList<PackPieces::Entry>& all) {
        QList<QByteArray> out;
        for (const PackPieces::Entry& one : all)
            out.append(one.name);
        return out;
    };
    const QList<PackPieces::Entry> jar{ entry("META-INF/neoforge.mods.toml"), entry("META-INF/jarjar/library.jar", 900000), entry("a/Code.class"), entry("assets/a/lang/en_us.json"),
                                        entry("assets/a/lang/fr_fr.json"), entry("assets/a/lang/de_de.json"), entry("assets/a/models/item/x.json"), entry("assets/a/models/block/x.obj"),
                                        entry("assets/a/textures/item/x.png"), entry("assets/a/textures/item/huge.png", 9000000), entry("assets/a/textures/entity/x.png"), entry("assets/a/sounds/x.ogg"),
                                        entry("data/a/recipe/x.json"), entry("data/a/loot_table/x.json"), entry("data/c/tags/item/x.json"), entry("data/a/tags/block/x.json") };
    QCOMPARE(names(aboutItems(jar, "de_de")), (QList<QByteArray>{ "META-INF/neoforge.mods.toml", "assets/a/lang/en_us.json", "assets/a/lang/de_de.json", "assets/a/models/item/x.json", "assets/a/textures/item/x.png",
                                                                 "data/a/recipe/x.json", "data/c/tags/item/x.json" }));
    // Nothing but mods inside: those are what it is.
    QCOMPARE(names(aboutItems({ entry("fabric.mod.json"), entry("META-INF/jars/real.jar"), entry("a/Code.class") }, "en_us")), (QList<QByteArray>{ "fabric.mod.json", "META-INF/jars/real.jar" }));
}

// RECIPES_MODS=<mods folder> RECIPES_GAME=<client jar>: how long a real pack takes. Nothing is written but the cache in the temporary folder.
void RecipesTest::realPack()
{
    if (!qEnvironmentVariableIsSet("RECIPES_MODS"))
        QSKIP("only when asked for");
    QTemporaryDir folder;
    Places places;
    places.gameJar = qEnvironmentVariable("RECIPES_GAME");
    places.loaderJar = qEnvironmentVariable("RECIPES_LOADER");
    places.loader = "neoforge";
    places.language = "en_us";
    for (const QFileInfo& jar : QDir(qEnvironmentVariable("RECIPES_MODS")).entryInfoList({ "*.jar" }, QDir::Files, QDir::Name))
        places.mods.append(jar.absoluteFilePath());
    for (const char* turn : { "first", "again" }) {
        QElapsedTimer clock;
        clock.start();
        const auto book = Book::open(places, folder.filePath("x.book"), nullptr);
        qInfo() << turn << clock.elapsed() << "ms," << places.mods.size() << "mods," << book->recipes() << "recipes," << book->unreadable() << "left out," << book->listed().size() << "items, kept" << QFileInfo(folder.filePath("x.book")).size() / 1024 << "KB";
        clock.restart();
        const auto found = book->search("iron ingot");
        qInfo() << "search" << clock.elapsed() << "ms," << found.size() << "found";
        ItemPictures pictures(book->parts());
        int none = 0;
        int asked = 0;
        clock.restart();
        QHash<QByteArray, int> missing;
        for (qsizetype i = 0; i < book->listed().size(); i += 40) {
            asked++;
            const QByteArray thing = book->thing(book->listed().at(i));
            if (pictures.picture(thing, 64).isNull()) {
                none++;
                missing[thing.first(thing.indexOf(':'))]++;
            }
        }
        qInfo() << asked << "pictures in" << clock.elapsed() << "ms," << none << "without one" << missing;
    }
}

QTEST_MAIN(RecipesTest)

#include "Recipes_test.moc"
