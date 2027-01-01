// SPDX-License-Identifier: GPL-3.0-only
/*
 *  The settings files of mods: read, changed one value at a time, and merged when a pack brings new ones.
 */
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "minecraft/PlayersFiles.h"
#include "modconfig/ConfigFile.h"
#include "modconfig/ModSettings.h"

using namespace ModConfig;

namespace {

QString key(const QString& dotted)
{
    return dotted.split('/').join(QChar(0x1f));
}

const QByteArray kToml =
    "#Client settings\r\n"
    "[client]\r\n"
    "\t#How far ponder scenes zoom.\r\n"
    "\t#Range: 0 ~ 100\r\n"
    "\tzoom = 40\r\n"
    "\t#Default: 1.5\r\n"
    "\t#Range: > 0.5\r\n"
    "\tspeed = 2.0 # beside\r\n"
    "\t#Allowed Values: LOW, HIGH\r\n"
    "\tquality = \"LOW\"\r\n"
    "\tblocked = [\"minecraft:stone\", 'create:cog']\r\n"
    "\tmany = [\r\n\t\t\"a#b\",\r\n\t\t\"c\",\r\n\t]\r\n"
    "\r\n"
    "[client.\"over lay\"]\r\n"
    "\tshow = true\r\n"
    "\twhen = 2024-01-02\r\n"
    "\ttext = \"\"\"\r\nlong = 1\r\n\"\"\"\r\n";

const QByteArray kJson =
    "{\n"
    "  // How dark it gets\n"
    "  \"fog\": 0.5,\n"
    "  \"names\": [\"a\", \"b\"],\n"
    "  \"deep\": {\n"
    "    \"on\": true, // beside\n"
    "    'single': 'it\\'s',\n"
    "    bare: null\n"
    "  },\n"
    "  \"rules\": [{ \"x\": 1 }]\n"
    "}\n";

const QByteArray kCfg =
    "# Configuration file\n"
    "\n"
    "##########\n"
    "# general\n"
    "##########\n"
    "\n"
    "general {\n"
    "    # How many. [range: 0 ~ 10, default: 5]\n"
    "    I:count=7\n"
    "    B:\"Show it\"=false\n"
    "    S:list <\n"
    "        one\n"
    "        two\n"
    "     >\n"
    "\n"
    "    inner {\n"
    "        D:scale=1.5\n"
    "    }\n"
    "}\n";

}  // namespace

class ModConfigTest : public QObject {
    Q_OBJECT

   private slots:
    void toml()
    {
        const File file = File::parse(kToml, Syntax::Toml);
        QVERIFY(file.isValid());
        const Value* zoom = file.find(key("client/zoom"));
        QVERIFY(zoom);
        QVERIFY(zoom->kind == Kind::Whole);
        QCOMPARE(zoom->comment, QString("How far ponder scenes zoom."));
        QCOMPARE(zoom->from.value(), 0.0);
        QCOMPARE(zoom->to.value(), 100.0);
        QCOMPARE(file.find(key("client/speed"))->fallback.value(), QString("1.5"));
        QCOMPARE(file.find(key("client/quality"))->choices, QStringList({ "LOW", "HIGH" }));
        QCOMPARE(file.find(key("client/blocked"))->items, QStringList({ "minecraft:stone", "create:cog" }));
        QCOMPARE(file.find(key("client/many"))->items, QStringList({ "a#b", "c" }));
        QVERIFY(file.find(key("client/over lay/show"))->kind == Kind::Toggle);
        QVERIFY(file.find(key("client/over lay/when"))->kind == Kind::Other);
        QVERIFY(file.find(key("client/over lay/text"))->kind == Kind::Other);
    }

    void onlyTheValueChanges()
    {
        const File file = File::parse(kToml, Syntax::Toml);
        QByteArray wanted = kToml;
        wanted.replace("zoom = 40", "zoom = 55");
        QCOMPARE(file.with(key("client/zoom"), " 55 ").bytes, wanted);
        QVERIFY(!file.with(key("client/zoom"), "101").ok());
        QVERIFY(!file.with(key("client/zoom"), "4.5").ok());
        QVERIFY(!file.with(key("client/zoom"), "1\nb = 2").ok());
        wanted = kToml;
        wanted.replace("speed = 2.0 #", "speed = 3.0 #");
        QCOMPARE(file.with(key("client/speed"), "3").bytes, wanted);
        // Quotes and line breaks stay inside the text.
        const auto text = file.with(key("client/quality"), "a\"\n[x]\nb = 1");
        QVERIFY(text.ok());
        QCOMPARE(File::parse(text.bytes, Syntax::Toml).find(key("client/quality"))->text, QString("a\"\n[x]\nb = 1"));
        const auto list = file.with(key("client/many"), "x, y, z");
        QVERIFY(list.ok());
        QVERIFY(list.bytes.contains("many = [\r\n\t\t\"x\",\r\n\t\t\"y\",\r\n\t\t\"z\"\r\n\t]"));
        QVERIFY(file.with(key("client/many"), "").bytes.contains("many = []"));
    }

    void json()
    {
        const File file = File::parse(kJson, Syntax::Json);
        QVERIFY(file.isValid());
        QCOMPARE(file.find(key("fog"))->comment, QString("How dark it gets"));
        QCOMPARE(file.find(key("deep/on"))->comment, QString("beside"));
        QCOMPARE(file.find(key("deep/single"))->text, QString("it's"));
        QVERIFY(file.find(key("rules"))->kind == Kind::Other);
        QByteArray wanted = kJson;
        wanted.replace("\"on\": true,", "\"on\": false,");
        QCOMPARE(file.with(key("deep/on"), "false").bytes, wanted);
        QVERIFY(!file.with(key("rules"), "1").ok());
        for (const QByteArray& bad : { QByteArray("{ \"a\": 1"), QByteArray("{ \"a\": 1 } x"), QByteArray("{ \"a\": tru }"), QByteArray("{\"a\":1 \"b\":2}"), QByteArray("[1]"), QByteArray("") })
            QVERIFY2(!File::parse(bad, Syntax::Json).isValid(), bad.constData());
        // A letter outside the first plane comes back whole.
        const QString face = QString::fromUcs4(U"\U0001F600 \u00e4");
        QCOMPARE(File::parse(file.with(key("deep/single"), face).bytes, Syntax::Json).find(key("deep/single"))->text, face);
    }

    void forge()
    {
        const File file = File::parse(kCfg, Syntax::Forge);
        QVERIFY(file.isValid());
        const Value* count = file.find(key("general/count"));
        QCOMPARE(count->comment, QString("How many."));
        QCOMPARE(count->fallback.value(), QString("5"));
        QCOMPARE(count->to.value(), 10.0);
        QCOMPARE(file.find(key("general/list"))->items, QStringList({ "one", "two" }));
        QCOMPARE(file.find(key("general/inner/scale"))->text, QString("1.5"));
        QByteArray wanted = kCfg;
        wanted.replace("        two\n", "        two\n        three\n");
        QCOMPARE(file.with(key("general/list"), "one, two, three").bytes, wanted);
        wanted = kCfg;
        wanted.replace("it\"=false", "it\"=true");
        QCOMPARE(file.with(key("general/Show it"), "true").bytes, wanted);
        // Some other program's .cfg.
        QVERIFY(!File::parse("a=1\nb=2\n", Syntax::Forge).isValid());
    }

    void properties()
    {
        const File file = File::parse("#note\nshaderPack=Comp v1.zip\nenable=true\npath=C\\:\\\\a\n", Syntax::Properties);
        QVERIFY(file.isValid());
        QCOMPARE(file.find("path")->text, QString("C:\\a"));
        QCOMPARE(file.with("shaderPack", QString::fromUtf8("B\\\u00e4.zip")).bytes, QByteArray("#note\nshaderPack=B\\\\\\u00e4.zip\nenable=true\npath=C\\:\\\\a\n"));
    }

    void mergeKeepsWhatThePlayerChose()
    {
        const QByteArray base = "[a]\n# one\nx = 1\ny = 1\n";
        // The game has written it anew with everything in it, and the player changed x, z and deep.
        const QByteArray mine = "[a]\n# one\nx = 5\ny = 1\n# three\nz = 9\n[a.b]\ndeep = true\n";
        const QByteArray theirs = "[a]\n# one, in new words\nx = 2\ny = 3\nnew = 4";
        const auto merged = merge(Syntax::Toml, base, mine, theirs);
        QVERIFY(merged);
        QCOMPARE(merged->kept, 1);
        QCOMPARE(merged->given, 0);
        QCOMPARE(merged->bytes, QByteArray("[a]\n# one, in new words\nx = 5\ny = 3\nnew = 4\n# three\nz = 9\n\n[a.b]\ndeep = true\n"));
    }

    void mergeJson()
    {
        const QByteArray base = "{\"a\": 1, \"o\": {\"p\": false}}";
        const QByteArray mine = "{\n  \"a\": 2,\n  \"o\": {\n    \"p\": true\n  },\n  \"own\": {\n    \"q\": [1, 2]\n  }\n}\n";
        for (const QByteArray& theirs : { QByteArray("{\"a\": 3, \"o\": {\"p\": false, \"n\": 1}}"), QByteArray("{\n  \"a\": 3, // why\n  \"o\": {},\n}\n") }) {
            const auto merged = merge(Syntax::Json, base, mine, theirs);
            QVERIFY(merged);
            QCOMPARE(merged->kept, 2);
            const File file = File::parse(merged->bytes, Syntax::Json);
            QCOMPARE(file.find("a")->text, QString("2"));
            QCOMPARE(file.find(key("o/p"))->text, QString("true"));
            QCOMPARE(file.find(key("own/q"))->items, QStringList({ "1", "2" }));
        }
    }

    void mergeLists()
    {
        const auto items = [](const std::optional<Merged>& merged, Syntax syntax) { return merged ? File::parse(merged->bytes, syntax).find("l")->items : QStringList("nothing"); };
        // Taken out b and put in x; the pack brings d.
        const auto toml = merge(Syntax::Toml, "l = [\"a\", \"b\", \"c, c\"]\n", "l = [\"a\", \"x\", \"c, c\"]\n", "l = [\n  \"a\",\n  \"b\",\n  \"c, c\",\n  \"#d\"\n]\n");
        QCOMPARE(items(toml, Syntax::Toml), QStringList({ "a", "x", "c, c", "#d" }));
        QCOMPARE(toml->kept, 1);
        QCOMPARE(items(merge(Syntax::Json, R"({"l": ["a"]})", R"({"l": []})", R"({"l": ["a", "b"]})"), Syntax::Json), QStringList({ "b" }));
        QCOMPARE(items(merge(Syntax::Json, R"({"l": []})", R"({"l": ["m"]})", R"({"l": ["b"]})"), Syntax::Json), QStringList({ "b", "m" }));
        // A place on the screen is no list of things.
        QCOMPARE(items(merge(Syntax::Json, R"({"l": [1, 2]})", R"({"l": [5, 2]})", R"({"l": [1, 9]})"), Syntax::Json), QStringList({ "5", "2" }));
        // One with the author's notes in it stays as the pack has it, and that is said.
        const auto noted = merge(Syntax::Toml, "l = [\"a\"]\n", "l = [\"a\", \"m\"]\n", "l = [\n  \"a\", # why\n  \"b\"\n]\n");
        QCOMPARE(noted->given, 1);
        QVERIFY(noted->bytes.contains("# why"));
    }

    void mergeForge()
    {
        QByteArray mine = kCfg;
        mine.replace("count=7", "count=9").replace("scale=1.5", "scale=2.5");
        QByteArray theirs = kCfg;
        theirs.replace("count=7", "count=3").replace("    inner {\n        D:scale=1.5\n    }\n", "");
        const auto merged = merge(Syntax::Forge, kCfg, mine, theirs);
        QVERIFY(merged);
        const File file = File::parse(merged->bytes, Syntax::Forge);
        QCOMPARE(file.find(key("general/count"))->text, QString("9"));
        QCOMPARE(file.find(key("general/inner/scale"))->text, QString("2.5"));
    }

    // Where nobody can tell, the whole file goes the old way, or the pack's value does.
    void theFileVersionIsThePacks()
    {
        const auto merged = merge(Syntax::Json, R"({"configVersion": 1, "a": 1})", R"({"configVersion": 2, "a": 2})", R"({"configVersion": 1, "a": 1, "b": 1})");
        QVERIFY(merged);
        QCOMPARE(merged->bytes, QByteArray(R"({"configVersion": 1, "a": 2, "b": 1})"));
        QCOMPARE(merged->kept, 1);
    }

    void mergeKnowsItsLimits()
    {
        const QByteArray rules = "[[rule]]\nid = 1\n[[rule]]\nid = 2\n";
        QVERIFY(!merge(Syntax::Toml, rules, "[[rule]]\nid = 3\n", "[[rule]]\nid = 2\n"));
        QVERIFY(merge(Syntax::Toml, rules, rules, "[[rule]]\nid = 2\n"));
        QVERIFY(!merge(Syntax::Toml, "a = 1", "a = ", "a = 2"));
        const auto range = merge(Syntax::Toml, "a = 1\n", "a = 50\n", "#Range: 0 ~ 10\na = 2\n");
        QVERIFY(range);
        QCOMPARE(range->given, 1);
        QCOMPARE(range->bytes, QByteArray("#Range: 0 ~ 10\na = 2\n"));
        const auto set = merge(Syntax::Toml, "a = 1\n", "a = 1\nb = 1\n", "a = 1\nb = 2\n");
        QCOMPARE(set->given, 1);
        QCOMPARE(set->bytes, QByteArray("a = 1\nb = 2\n"));
    }

    void anUpdateOfAPack()
    {
        QTemporaryDir dir;
        const auto put = [&dir](const QString& path, const QByteArray& bytes) {
            QDir().mkpath(QFileInfo(dir.filePath(path)).absolutePath());
            QFile file(dir.filePath(path));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(bytes);
        };
        put("live/minecraft/config/fog.toml", "fog = 1\nrain = 1\n");
        put("live/minecraft/config/same.toml", "a = 1\n");
        PlayersFiles::record(dir.filePath("live"), "minecraft");
        QCOMPARE(PlayersFiles::asBrought(dir.filePath("live"), "config/fog.toml").value(), QByteArray("fog = 1\nrain = 1\n"));
        put("live/minecraft/config/fog.toml", "fog = 7\nrain = 1\n");
        put("live/minecraft/config/same.toml", "#Written by the mod\na = 1\n");
        put("staged/minecraft/config/fog.toml", "fog = 2\nrain = 2\n");
        put("staged/minecraft/config/same.toml", "a = 2\n");
        const auto decision = PlayersFiles::decide(dir.filePath("live"), dir.filePath("staged"), "minecraft", {});
        QCOMPARE(decision.carried, 1);
        QCOMPARE(decision.keepOld, QStringList{ "minecraft/config/fog.toml" });
        QFile now(dir.filePath("staged/minecraft/config/fog.toml"));
        QVERIFY(now.open(QIODevice::ReadOnly));
        QCOMPARE(now.readAll(), QByteArray("fog = 7\nrain = 2\n"));
    }

    void whoseItIs()
    {
        const ModNames mods{ { "sodium", "Sodium" }, { "sodium-extra", "Sodium Extra" }, { "jei", "Just Enough Items" }, { "create", "Create" }, { "createaddition", "Create Crafts & Additions" } };
        QCOMPARE(modOf("sodium-extra-options.json", mods), QString("sodium-extra"));
        QCOMPARE(modOf("sodium-options.json", mods), QString("sodium"));
        QCOMPARE(modOf("jei/colors.cfg", mods), QString("jei"));
        QCOMPARE(modOf("createaddition-common.toml", mods), QString("createaddition"));
        QCOMPARE(modOf("justenoughitems.cfg", mods), QString("jei"));
        QCOMPARE(modOf("creativecore.json", mods), QString());
    }

    void writingAndTakingBack()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("a.toml");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("a = 1\n");
        file.close();
        const Saved saved = write(path, "a", "2", dir.filePath("copies"));
        QVERIFY(saved.ok);
        QCOMPARE(QDir(dir.filePath("copies")).entryList(QDir::Files).size(), 1);
        QVERIFY(takeBack(path, saved).ok);
        QVERIFY(!takeBack(path, saved).ok);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("a = 1\n"));
    }

    void remarksInPlainJson()
    {
        const QByteArray bytes = "{\n  \"max\": { \"//\": \"The most.\", \"//default\": 5, \"value\": 7 },\n  \"//near\": \"How near.\",\n  \"near\": true\n}\n";
        const File file = File::parse(bytes, Syntax::Json);
        QVERIFY(file.isValid());
        const Value* max = file.find(QStringList{ "max", "value" }.join(QChar(0x1f)));
        QVERIFY(max);
        QCOMPARE(max->comment, QString("The most."));
        QCOMPARE(max->fallback.value_or(QString()), QString("5"));
        QCOMPARE(titleOf(*max), QString("Max"));
        QVERIFY(sectionsOf(*max).isEmpty());
        QCOMPARE(file.find("near")->comment, QString("How near."));
        QVERIFY(file.find("//near")->remark);
        QVERIFY(!file.find("near")->remark);

        const File other = File::parse("{ \"newts\": { \"comment\": \"Spawn newts.\", \"value\": true }, \"comment\": \"mine\" }", Syntax::Json);
        const Value* newts = other.find(QStringList{ "newts", "value" }.join(QChar(0x1f)));
        QVERIFY(newts);
        QCOMPARE(newts->comment, QString("Spawn newts."));
        // With no value beside it, it may be a setting of that name.
        QVERIFY(!other.find("comment")->remark);
    }

    void listsKeepWhatDoesNotShow()
    {
        const QByteArray bytes = "none = [\"\"]\nsome = [\" spaced \", \"b\"]\n";
        const File file = File::parse(bytes, Syntax::Toml);
        QCOMPARE(file.with("none", "").bytes, bytes);
        QCOMPARE(file.with("none", "minecraft:fly").bytes, QByteArray("none = [\"minecraft:fly\"]\nsome = [\" spaced \", \"b\"]\n"));
        QCOMPARE(file.with("some", file.find("some")->text + ", c").bytes, QByteArray("none = [\"\"]\nsome = [\" spaced \", \"b\", \"c\"]\n"));
    }

    void aLineWithoutAValueInProperties()
    {
        const QByteArray bytes = "# First half,\nsecond half.\nquick=true\nalone\nslow=false\n";
        const File file = File::parse(bytes, Syntax::Properties);
        QVERIFY(file.isValid());
        QCOMPARE(file.values().size(), 2);
        QCOMPARE(file.find("quick")->comment, QString("First half,\nsecond half."));
        QCOMPARE(file.with("slow", "true").bytes, QByteArray("# First half,\nsecond half.\nquick=true\nalone\nslow=true\n"));
    }

    void aColourInPropertiesIsNoNumber()
    {
        const File file = File::parse("back=2E3440\nsize=2.5\n", Syntax::Properties);
        QVERIFY(file.find("back")->kind == Kind::Text);
        QVERIFY(file.find("size")->kind == Kind::Decimal);
        QCOMPARE(file.with("back", "000000").bytes, QByteArray("back=000000\nsize=2.5\n"));
    }

    // Against real files, only read: every value set to itself has to leave the others alone.
    void realFiles()
    {
        const QString folder = qEnvironmentVariable("PORTAL_CONFIG_SAMPLES");
        if (folder.isEmpty())
            QSKIP("PORTAL_CONFIG_SAMPLES names no folder");
        int files = 0;
        int read = 0;
        int values = 0;
        QHash<QString, int> bad;
        QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            if (syntaxOf(path) == Syntax::None || !path.contains("/config/") || it.fileInfo().size() > 1024 * 1024)
                continue;
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                continue;
            files++;
            const QByteArray bytes = file.readAll();
            const File parsed = File::parse(bytes, syntaxOf(path));
            if (!parsed.isValid()) {
                if (bad[it.fileInfo().suffix()]++ < 25)
                    qInfo() << "not read:" << path;
                continue;
            }
            read++;
            values += static_cast<int>(parsed.values().size());
            for (qsizetype i = 0; i < std::min<qsizetype>(parsed.values().size(), 30); i++) {
                const Value& value = parsed.values().at(i);
                if (value.kind == Kind::Other)
                    continue;
                const auto changed = parsed.with(value.key(), value.text);
                if (!changed.ok()) {
                    if (bad["!" + changed.problem]++ < 6)
                        qInfo() << path << value.path << changed.problem << value.text.left(60);
                    continue;
                }
                const File again = File::parse(changed.bytes, syntaxOf(path));
                if (!File::same(*again.find(value.key()), value) && bad["different"]++ < 12)
                    qInfo() << "different:" << path << value.path << value.text.left(80) << again.find(value.key())->text.left(80);
            }
            const auto merged = merge(syntaxOf(path), bytes, bytes, bytes);
            if ((!merged || merged->bytes != bytes) && bad["merge"]++ < 12)
                qInfo() << "not merged:" << path;
        }
        qInfo() << files << "files," << read << "read," << values << "values" << bad;
        QCOMPARE(bad.value("different") + bad.value("merge"), 0);
    }
};

QTEST_GUILESS_MAIN(ModConfigTest)

#include "ModConfig_test.moc"
