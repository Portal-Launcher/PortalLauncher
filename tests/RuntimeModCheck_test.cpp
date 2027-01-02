// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "archive/ArchiveWriter.h"
#include "minecraft/ModSides.h"
#include "minecraft/runtime/ModCheck.h"

using namespace Runtime;

namespace {

using Files = QList<std::pair<QString, QByteArray>>;

QByteArray fabric(const QByteArray& id, const QByteArray& version, const QByteArray& depends = "{}", const QByteArray& more = {})
{
    return "{\"schemaVersion\":1,\"id\":\"" + id + "\",\"name\":\"The " + id + "\",\"version\":\"" + version + "\",\"depends\":" + depends + more + "}";
}

QByteArray neo(const QByteArray& id, const QByteArray& version, const QByteArray& dependency = {})
{
    return "modLoader=\"javafml\"\nloaderVersion=\"[1,)\"\n[[mods]]\nmodId=\"" + id + "\"\nversion=\"" + version + "\"\ndisplayName=\"The " + id + "\"\n" + dependency;
}

QByteArray needs(const QByteArray& of, const QByteArray& id, const QByteArray& range, const QByteArray& how = "type=\"required\"")
{
    return "[[dependencies." + of + "]]\nmodId=\"" + id + "\"\n" + how + "\nversionRange=\"" + range + "\"\nside=\"BOTH\"\n";
}

const LoaderFacts kFabric{ Loader::Fabric, "0.16.10", {}, "1.21.1" };
const LoaderFacts kNeo{ Loader::NeoForge, "21.1.90", {}, "1.21.1" };

}  // namespace

class RuntimeModCheckTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_temp;
    int m_count = 0;

    QString folder() { return m_temp.filePath(QString::number(++m_count)); }

    static void jar(const QString& path, const Files& files)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        MMCZip::ArchiveWriter zip(path);
        QVERIFY(zip.open().has_value());
        for (const auto& [name, bytes] : files)
            QVERIFY(zip.addFile(name, bytes).has_value());
        QVERIFY(zip.close().has_value());
    }

    QByteArray packed(const Files& files)
    {
        const QString path = folder() + "/one.jar";
        jar(path, files);
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    JarSays readJarOf(const Files& files)
    {
        const QString path = folder() + "/one.jar";
        jar(path, files);
        return readJar(path);
    }

    static QString said(const QList<ModStop>& stops)
    {
        static const char* const words[] = { "missing", "off", "version", "refuses", "clash" };
        QStringList out;
        for (const ModStop& stop : stops)
            out.append(QStringList{ words[static_cast<int>(stop.kind)], stop.what, stop.wanted, stop.have, stop.file, stop.by.join('+') }.join('|'));
        return out.join('\n');
    }

   private slots:
    void tagsForAList()
    {
        const QString mods = folder();
        jar(mods + "/map.jar", { { "fabric.mod.json", fabric("map", "1.0.0", R"({"cloth-config":"*","minecraft":"*","tiny":"*"})", R"(,"environment":"client","jars":[{"file":"META-INF/jars/tiny.jar"}])") },
                                 { "META-INF/jars/tiny.jar", packed({ { "fabric.mod.json", fabric("tiny", "1.0.0") } }) } });
        jar(mods + "/cloth.jar", { { "fabric.mod.json", fabric("cloth-config2", "1.0.0", "{}", R"(,"provides":["cloth-config"])") } });
        jar(mods + "/tiny.jar", { { "fabric.mod.json", fabric("tiny", "2.0.0") } });
        jar(mods + "/backups.jar", { { "fabric.mod.json", fabric("backups", "1.0.0", R"({"cloth-config2":"*"})", R"(,"environment":"server")") } });
        jar(mods + "/off.jar.disabled", { { "fabric.mod.json", fabric("off", "1.0.0", R"({"cloth-config":"*"})") } });
        const auto tags = ModSides::tags(mods, "fabric");
        QCOMPARE(tags.value("map.jar").side, QString("client"));
        QCOMPARE(tags.value("backups.jar").side, QString("server"));
        QCOMPARE(tags.value("cloth.jar").side, QString());
        // Under either of its names, but not by a mod that is off, or by one that does nothing on a player's PC.
        QCOMPARE(tags.value("cloth.jar").neededBy, QStringList{ "map.jar" });
        // The map brings its own copy along.
        QVERIFY(tags.value("tiny.jar").neededBy.isEmpty());
        QVERIFY(!tags.contains("off.jar"));
    }

    void aModThatIsNotThere()
    {
        const QString mods = folder();
        jar(mods + "/litematica.jar", { { "fabric.mod.json", fabric("litematica", "0.19.0", R"({"minecraft":"1.21.1","fabricloader":">=0.15","malilib":">=0.21.0"})") } });
        jar(mods + "/tweakeroo.jar", { { "fabric.mod.json", fabric("tweakeroo", "0.21.0", R"({"malilib":">=0.21.0"})") } });
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString("missing|MaLiLib|0.21.0 or newer|||The litematica+The tweakeroo"));
        QCOMPARE(said(modStops(readModFolder(mods), kFabric, { "malilib" })), QString());

        jar(mods + "/malilib.jar.disabled", { { "fabric.mod.json", fabric("malilib", "0.21.0") } });
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString("off|The malilib|0.21.0 or newer|0.21.0|malilib.jar|The litematica+The tweakeroo"));

        QVERIFY(QFile::rename(mods + "/malilib.jar.disabled", mods + "/malilib.jar"));
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString());
    }

    // A line of a crash is a class; whose it is, is asked of the folders in the jars, the ones inside them included.
    void whichCodeIsInAJar()
    {
        const QByteArray deep = packed({ { "fabric.mod.json", fabric("flywheel", "1.0.0") }, { "dev/engine_room/flywheel/lib/Mesh.class", "x" } });
        const JarSays says = readJarOf({ { "fabric.mod.json", fabric("create", "6.0.4", "{}", R"(,"jars":[{"file":"META-INF/jars/flywheel.jar"}])") },
                                         { "META-INF/jars/flywheel.jar", deep },
                                         { "com/simibubi/create/Create.class", "x" },
                                         { "assets/create/lang/en_us.json", "{}" } });
        QVERIFY(says.packages.contains("com/simibubi/create"));
        QVERIFY(says.packages.contains("dev/engine_room/flywheel/lib"));
        QVERIFY(!says.packages.contains("assets/create/lang"));
    }

    void oneThatIsTooOld()
    {
        const QString mods = folder();
        jar(mods + "/a.jar", { { "fabric.mod.json", fabric("a", "1.0.0", R"({"cloth-config":[">=15.0.0","99.x"]})") } });
        jar(mods + "/cloth.jar", { { "fabric.mod.json", fabric("cloth-config2", "11.1.118+fabric", "{}", R"(,"provides":["cloth-config"])") } });
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString("version|The cloth-config2|>=15.0.0 or 99.x|11.1.118+fabric|cloth.jar|The a"));
        // a version that is not only numbers is not judged
        jar(mods + "/cloth.jar", { { "fabric.mod.json", fabric("cloth-config", "11.1.118-beta.2") } });
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString());
    }

    void whatIsPackedInsideCounts()
    {
        const QString mods = folder();
        const QByteArray deep = packed({ { "fabric.mod.json", fabric("fabric-events", "1.0.0", R"({"something-absent":"*"})") } });
        const QByteArray module = packed({ { "fabric.mod.json", fabric("fabric-base", "0.4.0", "{}", R"(,"jars":[{"file":"META-INF/jars/deep.jar"}])") }, { "META-INF/jars/deep.jar", deep } });
        jar(mods + "/api.jar", { { "fabric.mod.json", fabric("fabric-api", "0.100.0", "{}", R"(,"jars":[{"file":"META-INF/jars/base.jar"}])") }, { "META-INF/jars/base.jar", module } });
        jar(mods + "/user.jar", { { "fabric.mod.json", fabric("user", "1.0.0", R"({"fabric-base":">=0.4","fabric-events":"*"})") } });
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString());

        // It names a jar that is not in it: what it brings along is not known, so nothing is called missing.
        jar(mods + "/api.jar", { { "fabric.mod.json", fabric("fabric-api", "0.100.0", "{}", R"(,"jars":[{"file":"META-INF/jars/base.jar"}])") } });
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString());
    }

    void neoForgeSaysItsOwnWay()
    {
        const QString mods = folder();
        jar(mods + "/jei-addon.jar", { { "META-INF/neoforge.mods.toml", neo("addon", "1.0", needs("addon", "jei", "[19.0,)") + needs("addon", "emi", "[1,)", "type=\"optional\"") + needs("addon", "neoforge", "[21.1,)")) } });
        QCOMPARE(said(modStops(readModFolder(mods), kNeo)), QString("missing|Just Enough Items|19.0 or newer|||The addon"));
        const QByteArray lib = packed({ { "META-INF/neoforge.mods.toml", neo("jei", "19.21.0.247") } });
        jar(mods + "/pack.jar", { { "META-INF/jarjar/metadata.json", R"({"jars":[{"path":"META-INF/jarjar/jei.jar"}]})" }, { "META-INF/jarjar/jei.jar", lib } });
        QCOMPARE(said(modStops(readModFolder(mods), kNeo)), QString());

        // With something that carries Fabric mods over, nothing is certain.
        QVERIFY(QFile::remove(mods + "/pack.jar"));
        jar(mods + "/connector.jar", { { "META-INF/neoforge.mods.toml", neo("connector", "2.0") } });
        QCOMPARE(said(modStops(readModFolder(mods), kNeo)), QString());
    }

    void oneThatRefusesThisGame()
    {
        const QString mods = folder();
        jar(mods + "/old.jar", { { "fabric.mod.json", fabric("old", "1.0.0", R"({"minecraft":"~1.20.1","gone":"*"})") } });
        jar(mods + "/new.jar", { { "fabric.mod.json", fabric("new", "1.0.0", R"({"fabricloader":">=0.17.0"})") } });
        // The one that cannot run here at all is not also asked what it is missing.
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString("refuses|Fabric Loader|0.17.0 or newer|0.16.10|new.jar|The new\nrefuses|Minecraft|~1.20.1|1.21.1|old.jar|The old"));
    }

    void twoThatDoNotGoTogether()
    {
        const QString mods = folder();
        jar(mods + "/a.jar", { { "fabric.mod.json", fabric("a", "1.0.0", "{}", R"(,"breaks":{"b":"<2.0.0","c":"*","d":"1.x","gone":"*"})") } });
        jar(mods + "/b.jar", { { "fabric.mod.json", fabric("b", "1.4.0+build.7") } });
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString("clash|The b||1.4.0+build.7|b.jar|The a"));
        jar(mods + "/b.jar", { { "fabric.mod.json", fabric("b", "2.0.0") } });
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString());
        // Written in a way that is not surely read the same by the loader: nothing is said.
        jar(mods + "/b.jar", { { "fabric.mod.json", fabric("b", "1.4.0-beta.1") } });
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString());

        const QString neoMods = folder();
        jar(neoMods + "/a.jar", { { "META-INF/neoforge.mods.toml", neo("a", "1.0", needs("a", "b", "[1,2)", "type=\"incompatible\"")) } });
        jar(neoMods + "/b.jar", { { "META-INF/neoforge.mods.toml", neo("b", "1.5") } });
        QCOMPARE(said(modStops(readModFolder(neoMods), kNeo)), QString("clash|The b||1.5|b.jar|The a"));
        jar(neoMods + "/b.jar", { { "META-INF/neoforge.mods.toml", neo("b", "2.0.1") } });
        QCOMPARE(said(modStops(readModFolder(neoMods), kNeo)), QString());
    }

    // A mod it can do without still has to be the right one when it is there.
    void anOptionalOneInTheWrongVersion()
    {
        const QString mods = folder();
        jar(mods + "/a.jar", { { "META-INF/neoforge.mods.toml", neo("a", "1.0", needs("a", "jei", "[19.0,)", "type=\"optional\"")) } });
        QCOMPARE(said(modStops(readModFolder(mods), kNeo)), QString());
        jar(mods + "/jei.jar", { { "META-INF/neoforge.mods.toml", neo("jei", "18.2") } });
        QCOMPARE(said(modStops(readModFolder(mods), kNeo)), QString("version|The jei|19.0 or newer|18.2|jei.jar|The a"));
        // The version a build tool was meant to write in, and did not.
        jar(mods + "/jei.jar", { { "META-INF/neoforge.mods.toml", neo("jei", "${file.jarVersion}") } });
        QCOMPARE(said(modStops(readModFolder(mods), kNeo)), QString());
        // Another mod's table is not this one's word.
        jar(mods + "/a.jar", { { "META-INF/neoforge.mods.toml", neo("a", "1.0", needs("somebody", "absent", "[1,)")) } });
        QCOMPARE(said(modStops(readModFolder(mods), kNeo)), QString());
    }

    void whatEverybodyCanLiveWith()
    {
        const QString mods = folder();
        jar(mods + "/a.jar", { { "fabric.mod.json", fabric("a", "1.0.0", R"({"malilib":"*"})") } });
        jar(mods + "/b.jar", { { "fabric.mod.json", fabric("b", "1.0.0", R"({"malilib":">=0.21.0"})") } });
        jar(mods + "/c.jar", { { "fabric.mod.json", fabric("c", "1.0.0", R"({"malilib":">=0.9.5"})") } });
        QCOMPARE(said(modStops(readModFolder(mods), kFabric)), QString("missing|MaLiLib|0.21.0 or newer|||The a+The b+The c"));
        QCOMPARE(modStops(readModFolder(mods), kFabric).first().ranges.size(), 3);
        // The one that is there switched off is too old for one of them, so switching it on is no answer.
        jar(mods + "/malilib.jar.disabled", { { "fabric.mod.json", fabric("malilib", "0.10.0") } });
        const QList<ModStop> stops = modStops(readModFolder(mods), kFabric);
        QCOMPARE(stops.size(), 1);
        QCOMPARE(stops.first().kind, ModStop::Kind::Missing);
        QCOMPARE(stops.first().byFiles.size(), 3);
        QCOMPARE(stops.first().file, QString("malilib.jar"));
        QCOMPARE(stops.first().ranges.size(), 3);
    }

    // Packs and players can rewrite what a mod asks for, and then its own word does not count.
    void whatAPackHasRewritten()
    {
        const QString game = folder();
        const QString mods = game + "/mods";
        jar(mods + "/a.jar", { { "fabric.mod.json", fabric("a", "1.0.0", R"({"b":"*"})") } });
        QCOMPARE(rewrittenMods(game, Loader::Fabric), std::optional<QStringList>(QStringList()));
        const auto config = [&game](const QString& name, const QByteArray& text) {
            QVERIFY(QDir().mkpath(game + "/config"));
            QFile file(game + "/config/" + name);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        };
        config("fabric_loader_dependencies.json", R"({"version":1,"overrides":{"a":{"-depends":{"b":""}}}})");
        const auto rewritten = rewrittenMods(game, Loader::Fabric);
        QCOMPARE(rewritten, std::optional<QStringList>(QStringList{ "a" }));
        QCOMPARE(modStops(readModFolder(mods), kFabric).size(), 1);
        QCOMPARE(modStops(readModFolder(mods), kFabric, {}, *rewritten).size(), 0);
        config("fabric_loader_dependencies.json", "{ half");
        QVERIFY(!rewrittenMods(game, Loader::Fabric));

        config("fml.toml", "earlyWindowControl = true\n[dependencyOverrides]\nb = [\"-jei\"]\n");
        QCOMPARE(rewrittenMods(game, Loader::NeoForge), std::optional<QStringList>(QStringList{ "b" }));
        config("fml.toml", "[dependencyOverrides\n");
        QVERIFY(!rewrittenMods(game, Loader::NeoForge));
        QCOMPARE(rewrittenMods(game, Loader::Forge), std::optional<QStringList>(QStringList()));
    }

    void oneModInTwoFiles()
    {
        const JarSays both = readJarOf({ { "fabric.mod.json", fabric("sodium", "1.0.0") }, { "META-INF/neoforge.mods.toml", neo("embeddium", "1.0") } });
        const JarSays onFabric = readJarOf({ { "fabric.mod.json", fabric("sodium", "2.0.0") } });
        const JarSays onForge = readJarOf({ { "META-INF/mods.toml", neo("embeddium", "2.0") } });
        const JarSays library = readJarOf({ { "META-INF/mods.toml", "modLoader=\"lowcodefml\"\n" } });
        QVERIFY(sameMod(both, onFabric, "fabric"));
        QVERIFY(sameMod(both, onFabric, "quilt"));
        QVERIFY(!sameMod(both, onFabric, "neoforge"));
        // An older jar for NeoForge that only has Forge's file.
        QVERIFY(sameMod(both, onForge, "neoforge"));
        QVERIFY(!sameMod(both, onForge, "forge"));
        // Nobody's mod is not the same as another that is nobody's.
        QVERIFY(!sameMod(library, library, "forge"));
    }

    void aJarThatIsNotWhole()
    {
        const Files files{ { "fabric.mod.json", fabric("a", "1.0.0", R"({"b":"*"})") }, { "big.bin", QByteArray(200000, 'x') } };
        const QByteArray whole = packed(files);
        const auto readBytes = [](const QByteArray& bytes) {
            return readJar([bytes](qint64 from, qint64 length) -> std::optional<QByteArray> { return bytes.mid(from, length); }, bytes.size());
        };
        QVERIFY(readBytes(whole).complete);
        for (const qsizetype size : { qsizetype(0), qsizetype(3), qsizetype(30), whole.size() / 2, whole.size() - 30 })
            QVERIFY2(!readBytes(whole.left(size)).complete, qPrintable(QString::number(size)));
        QVERIFY(!readJarOf({ { "fabric.mod.json", "{\"id\":" } }).complete);
        QVERIFY(!readJarOf({ { "META-INF/neoforge.mods.toml", "[[mods]\nmodId=" } }).complete);
    }

    void whoSaysItIsOnlyForTheScreen()
    {
        const auto fabricMod = readJarOf({ { "fabric.mod.json", fabric("a", "1", "{}", R"(,"environment":"client")") } }).mods.value("fabric.mod.json");
        QCOMPARE(fabricMod.size(), 1);
        QVERIFY(fabricMod.first().clientOnly);
        QVERIFY(!readJarOf({ { "fabric.mod.json", fabric("a", "1") } }).mods.value("fabric.mod.json").first().clientOnly);
        QVERIFY(readJarOf({ { "META-INF/mods.toml", neo("a", "1", "displayTest=\"IGNORE_ALL_VERSION\"\n") } }).mods.value("META-INF/mods.toml").first().clientOnly);
        QVERIFY(readJarOf({ { "META-INF/mods.toml", "clientSideOnly=true\n" + neo("a", "1") } }).mods.value("META-INF/mods.toml").first().clientOnly);
        QVERIFY(!readJarOf({ { "META-INF/mods.toml", neo("a", "1") } }).mods.value("META-INF/mods.toml").first().clientOnly);
    }

    void whereAJarSaysItIsFor()
    {
        const auto sideIn = [this](const Files& files, const QString& loader) { return sideOf(readJarOf(files), loader); };
        const auto fabricSide = [&](const QByteArray& said) { return sideIn({ { "fabric.mod.json", fabric("a", "1", "{}", said) } }, "fabric"); };
        QCOMPARE(fabricSide(R"(,"environment":"client")"), Side::Players);
        QCOMPARE(fabricSide(R"(,"environment":"server")"), Side::Server);
        QCOMPARE(fabricSide(R"(,"environment":"*")"), Side::Both);
        QCOMPARE(fabricSide(""), Side::Unknown);
        const QByteArray quilt = R"({"quilt_loader":{"id":"a","version":"1"},"minecraft":{"environment":"client"}})";
        QCOMPARE(sideIn({ { "quilt.mod.json", quilt } }, "quilt"), Side::Players);
        // Both files: each loader goes by its own.
        QCOMPARE(sideIn({ { "quilt.mod.json", quilt }, { "fabric.mod.json", fabric("a", "1", "{}", R"(,"environment":"*")") } }, "quilt"), Side::Players);
        QCOMPARE(sideIn({ { "quilt.mod.json", quilt }, { "fabric.mod.json", fabric("a", "1", "{}", R"(,"environment":"*")") } }, "fabric"), Side::Both);
        const auto forgeSide = [&](const QByteArray& toml) { return sideIn({ { "META-INF/neoforge.mods.toml", toml } }, "neoforge"); };
        const auto wants = [](const QByteArray& side) { return "[[dependencies.a]]\nmodId=\"minecraft\"\ntype=\"required\"\nversionRange=\"[1.21,)\"\nside=\"" + side + "\"\n"; };
        const QByteArray mod = "[[mods]]\nmodId=\"a\"\nversion=\"1\"\n";
        QCOMPARE(forgeSide("clientSideOnly=true\n" + mod), Side::Players);
        QCOMPARE(forgeSide(mod + wants("CLIENT")), Side::Players);
        QCOMPARE(forgeSide(mod + wants("SERVER")), Side::Server);
        QCOMPARE(forgeSide(mod + "displayTest=\"IGNORE_SERVER_VERSION\"\n"), Side::Server);
        // The template says BOTH, and things for a server say they need no match as well: neither is an answer.
        QCOMPARE(forgeSide(mod + wants("BOTH")), Side::Unknown);
        QCOMPARE(forgeSide(mod + "displayTest=\"IGNORE_ALL_VERSION\"\n"), Side::Unknown);
        QCOMPARE(forgeSide(mod), Side::Unknown);
    }

    void theSiteOnlyCountsWhenTheJarSaysNothing()
    {
        using Site = ModPlatform::SideType;
        QCOMPARE(ModSides::settle(Side::Both, Site::ClientSide), Side::Both);
        QCOMPARE(ModSides::settle(Side::Players, Site::UniversalSide), Side::Players);
        QCOMPARE(ModSides::settle(Side::Unknown, Site::ClientSide), Side::Players);
        QCOMPARE(ModSides::settle(Side::Unknown, Site::UniversalSide), Side::Both);
        QCOMPARE(ModSides::settle(Side::Unknown, Site::NoSide), Side::Unknown);
    }

    void doubtSaysNothing()
    {
        const QString mods = folder();
        jar(mods + "/a.jar", { { "fabric.mod.json", fabric("a", "1.0.0", R"({"b":"*"})") } });
        QCOMPARE(modStops(readModFolder(mods), kFabric).size(), 1);
        QCOMPARE(modStops(readModFolder(mods), { Loader::Vanilla, {}, {}, "1.21.1" }).size(), 0);
        QCOMPARE(modStops(readModFolder(mods), { Loader::Quilt, "0.27.0", "0.16.0", "1.21.1" }).size(), 0);
        // a jar for servers only is not loaded here, so what it asks for does not matter
        jar(mods + "/a.jar", { { "fabric.mod.json", fabric("a", "1.0.0", R"({"b":"*"})", R"(,"environment":"server")") } });
        QCOMPARE(modStops(readModFolder(mods), kFabric).size(), 0);
        // half a download could be the very mod that is asked for
        jar(mods + "/a.jar", { { "fabric.mod.json", fabric("a", "1.0.1", R"({"b":"*"})") } });
        QFile half(mods + "/half.jar");
        QVERIFY(half.open(QIODevice::WriteOnly));
        half.write("<html>not a jar</html>");
        half.close();
        QCOMPARE(modStops(readModFolder(mods), kFabric).size(), 0);
        QVERIFY(readModFolder(m_temp.filePath("nowhere")).isEmpty());
    }
};

QTEST_GUILESS_MAIN(RuntimeModCheckTest)
#include "RuntimeModCheck_test.moc"
