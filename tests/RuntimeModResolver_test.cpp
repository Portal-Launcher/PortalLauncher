// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include <QHash>

#include "minecraft/runtime/ModResolver.h"

using namespace Runtime;

namespace {

QStringList slugsOf(const ResolveResult& result)
{
    QStringList out;
    for (const ChosenMod& mod : result.chosen)
        out.append(mod.slug);
    return out;
}

QSet<QString> setOf(const QStringList& list)
{
    return QSet<QString>(list.cbegin(), list.cend());
}

const SkippedMod* skippedFor(const ResolveResult& result, const char* slug)
{
    return result.findSkipped(QString::fromLatin1(slug));
}

ResolveRequest request(Loader loader, const char* mc, ModTier tier = ModTier::Safe, bool shaders = false)
{
    ResolveRequest r;
    r.loader = loader;
    r.minecraftVersion = QString::fromLatin1(mc);
    r.tier = tier;
    r.hasShaderPacks = shaders;
    r.gpu = GpuVendor::Nvidia;
    return r;
}

InstalledMod installed(const char* modId, const char* slug = "", const char* file = "")
{
    return { QString::fromLatin1(modId), QString::fromLatin1(slug), QString::fromLatin1(file) };
}

// ---- a small made-up Modrinth for the cases the recorded one cannot show

ModrinthVersion version(const QString& id,
                        const QString& type,
                        const QStringList& loaders,
                        const QStringList& games,
                        const QString& published = QStringLiteral("2026-01-01T00:00:00Z"),
                        const QList<ModrinthDependency>& deps = {})
{
    ModrinthVersion v;
    v.id = id;
    v.projectId = QStringLiteral("proj");
    v.versionNumber = id;
    v.versionType = type;
    v.published = QDateTime::fromString(published, Qt::ISODate);
    v.loaders = loaders;
    v.gameVersions = games;
    ModrinthFile file;
    file.url = QStringLiteral("https://cdn.example.test/%1.jar").arg(id);
    file.fileName = id + QStringLiteral(".jar");
    file.sha1 = QString(40, QLatin1Char('a'));
    file.sha512 = QString(128, QLatin1Char('b'));
    file.size = 1234;
    file.primary = true;
    v.files = { file };
    v.dependencies = deps;
    return v;
}

ModrinthDependency needs(const QString& projectId)
{
    ModrinthDependency d;
    d.projectId = projectId;
    d.type = ModrinthDependency::Type::Required;
    return d;
}

ModrinthDependency clashesWith(const QString& projectId)
{
    ModrinthDependency d;
    d.projectId = projectId;
    d.type = ModrinthDependency::Type::Incompatible;
    return d;
}

class ScriptedSource : public ModrinthSource {
   public:
    /** A project with the id "id-<slug>" and builds for fabric on 1.21.1 unless told otherwise. */
    void add(const QString& slug,
             const QList<ModrinthDependency>& deps = {},
             const QString& type = QStringLiteral("release"),
             const QString& clientSide = QStringLiteral("optional"))
    {
        ModrinthProject project;
        project.id = QStringLiteral("id-") + slug;
        project.slug = slug;
        project.title = slug.toUpper();
        project.projectType = QStringLiteral("mod");
        project.clientSide = clientSide;
        projects.insert(slug, project);
        builds.insert(slug, { version(slug + QStringLiteral("-1"), type, { QStringLiteral("fabric") }, { QStringLiteral("1.21.1") },
                                      QStringLiteral("2026-01-01T00:00:00Z"), deps) });
    }

    Lookup<ModrinthProject> project(const QString& idOrSlug) override
    {
        ++projectCalls;
        const QString slug = idOrSlug.startsWith(QLatin1String("id-")) ? idOrSlug.mid(3) : idOrSlug;
        const auto found = projects.constFind(slug);
        if (found == projects.constEnd())
            return Lookup<ModrinthProject>::notFound(QStringLiteral("nothing called %1").arg(idOrSlug));
        return Lookup<ModrinthProject>::success(*found);
    }

    Lookup<QList<ModrinthVersion>> versions(const QString& idOrSlug, const QStringList&, const QString& gameVersion) override
    {
        const QString slug = idOrSlug.startsWith(QLatin1String("id-")) ? idOrSlug.mid(3) : idOrSlug;
        QList<ModrinthVersion> out;
        for (const ModrinthVersion& v : builds.value(slug)) {
            if (v.gameVersions.contains(gameVersion))
                out.append(v);
        }
        return Lookup<QList<ModrinthVersion>>::success(out);
    }

    Lookup<LoaderNeeds> declaredNeeds(const ModrinthFile& file) override
    {
        lookedInto.append(file.fileName);
        if (file.fileName == unreachable)
            return Lookup<LoaderNeeds>::failed(QStringLiteral("the line went dead (test)"));
        LoaderNeeds needs;
        if (fabricLoader.contains(file.fileName))
            needs.add(QStringLiteral("fabric.mod.json"), R"({"depends":{"fabricloader":")" + fabricLoader.value(file.fileName) + R"("}})");
        return Lookup<LoaderNeeds>::success(needs);
    }

    QMap<QString, ModrinthProject> projects;
    QMap<QString, QList<ModrinthVersion>> builds;
    int projectCalls = 0;
    /** file name -> the range of Fabric Loader that jar asks for */
    QMap<QString, QByteArray> fabricLoader;
    QStringList lookedInto;
    QString unreachable;
};

/**
 * Another source that also looks ahead. What it is handed it asks the other source about at once, last first,
 * the way answers from a network may come back, and keeps; declaredNeeds then answers from that.
 */
class LookingAhead : public ModrinthSource, public LooksAhead {
   public:
    explicit LookingAhead(ModrinthSource& inner) : m_inner(inner) {}

    Lookup<ModrinthProject> project(const QString& idOrSlug) override { return m_inner.project(idOrSlug); }
    Lookup<QList<ModrinthVersion>> versions(const QString& idOrSlug, const QStringList& loaders, const QString& gameVersion) override
    {
        return m_inner.versions(idOrSlug, loaders, gameVersion);
    }
    Lookup<LoaderNeeds> declaredNeeds(const ModrinthFile& file) override
    {
        const auto kept = m_kept.constFind(file.url);
        if (kept != m_kept.constEnd()) {
            ++answeredAhead;
            return *kept;
        }
        return m_inner.declaredNeeds(file);
    }
    void lookAhead(const QList<ModrinthFile>& files) override
    {
        for (const ModrinthFile& file : files)
            handed.append(file.fileName);
        for (auto file = files.crbegin(); file != files.crend(); ++file)
            m_kept.insert(file->url, m_inner.declaredNeeds(*file));
    }

    QStringList handed;
    int answeredAhead = 0;

   private:
    ModrinthSource& m_inner;
    QHash<QString, Lookup<LoaderNeeds>> m_kept;
};

/** Everything a result says, in its order, to compare two of them. */
QString everything(const ResolveResult& result)
{
    QStringList out;
    for (const ChosenMod& mod : result.chosen)
        out.append(QStringLiteral("chosen %1 %2 %3 %4 %5").arg(mod.slug, mod.versionId, mod.fileName, mod.neededBy, mod.buildLoader));
    for (const SkippedMod& mod : result.skipped)
        out.append(QStringLiteral("skipped %1 %2 %3").arg(mod.slug, skipReasonId(mod.reason), mod.detail));
    out.append(result.warnings);
    out.append(result.notes);
    return out.join(QLatin1Char('\n'));
}

ModTable tableOf(const QByteArray& mods)
{
    return ModTable::fromJson("{\"schema\":1,\"mods\":[" + mods + "]}");
}

QByteArray entryJson(const char* slug, const char* tier = "safe", const char* extra = "")
{
    return QByteArray("{\"slug\":\"") + slug + "\",\"name\":\"" + slug + "\",\"role\":\"logic\",\"tier\":\"" + tier +
           "\",\"loaders\":[\"fabric\"],\"modIds\":[\"" + slug + "\"]" + (*extra ? QByteArray(",") + extra : QByteArray()) + "}";
}

ResolveRequest fabric121()
{
    return request(Loader::Fabric, "1.21.1", ModTier::Optional);
}

/** Three releases of one mod: the newest two need Fabric Loader 0.16.10, the oldest 0.14. */
ScriptedSource threeReleases()
{
    ScriptedSource source;
    source.add(QStringLiteral("mod"));
    const QStringList fabric = { QStringLiteral("fabric") };
    const QStringList game = { QStringLiteral("1.21.1") };
    source.builds[QStringLiteral("mod")] = {
        version(QStringLiteral("v1"), QStringLiteral("release"), fabric, game, QStringLiteral("2026-01-01T00:00:00Z")),
        version(QStringLiteral("v3"), QStringLiteral("release"), fabric, game, QStringLiteral("2026-03-01T00:00:00Z")),
        version(QStringLiteral("v2"), QStringLiteral("release"), fabric, game, QStringLiteral("2026-02-01T00:00:00Z")),
    };
    source.fabricLoader = { { QStringLiteral("v3.jar"), ">=0.16.10" },
                            { QStringLiteral("v2.jar"), ">=0.16.10" },
                            { QStringLiteral("v1.jar"), ">=0.14" } };
    return source;
}

}  // namespace

class ModResolverTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- tiers

    void safeTierOnFabric121PicksTheHabitualFive()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        const ResolveResult result = ModResolver(table, source).resolve(request(Loader::Fabric, "1.21.1"));
        QCOMPARE(setOf(slugsOf(result)),
                 setOf({ "sodium", "immediatelyfast", "entityculling", "fabric-api", "lithium", "ferrite-core", "modernfix" }));
        // a library comes before what needs it
        QVERIFY(slugsOf(result).indexOf(QStringLiteral("fabric-api")) < slugsOf(result).indexOf(QStringLiteral("entityculling")));
        QCOMPARE(result.findChosen(QStringLiteral("fabric-api"))->neededBy, QStringLiteral("entityculling"));
        QCOMPARE(result.findChosen(QStringLiteral("fabric-api"))->role, QStringLiteral("library"));
        QVERIFY(!result.consentRequired);
        QVERIFY(!result.needsLoaderAdded);
    }

    void tiersAreCumulative()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ModResolver resolver(table, source);
        const QSet<QString> safe = setOf(slugsOf(resolver.resolve(request(Loader::Fabric, "1.21.1", ModTier::Safe))));
        const QSet<QString> more = setOf(slugsOf(resolver.resolve(request(Loader::Fabric, "1.21.1", ModTier::More))));
        const QSet<QString> optional = setOf(slugsOf(resolver.resolve(request(Loader::Fabric, "1.21.1", ModTier::Optional))));
        QVERIFY(safe.size() < more.size());
        QVERIFY(more.size() < optional.size());
        QVERIFY(more.contains(safe));
        QVERIFY(optional.contains(more));
        for (const char* slug : { "moreculling", "badoptimizations", "scalablelux", "krypton", "ixeris", "cloth-config" })
            QVERIFY2(more.contains(QString::fromLatin1(slug)), slug);
        for (const char* slug : { "distanthorizons", "nvidium", "c2me-fabric", "dashloader" })
            QVERIFY2(optional.contains(QString::fromLatin1(slug)) && !more.contains(QString::fromLatin1(slug)), slug);
        const ResolveResult onlySafe = resolver.resolve(request(Loader::Fabric, "1.21.1", ModTier::Safe));
        QCOMPARE(skippedFor(onlySafe, "moreculling")->reason, SkipReason::TierNotSelected);
        QCOMPARE(skippedFor(onlySafe, "distanthorizons")->reason, SkipReason::TierNotSelected);
    }

    void safeTierNeverUsesAnythingButReleases()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ModResolver resolver(table, source);
        for (Loader loader : { Loader::Fabric, Loader::Quilt, Loader::NeoForge }) {
            for (const char* mc : { "1.20.1", "1.21.1", "1.21.11", "26.3" }) {
                for (ModTier tier : { ModTier::Safe, ModTier::More }) {
                    const ResolveResult result = resolver.resolve(request(loader, mc, tier));
                    for (const ChosenMod& mod : result.chosen)
                        QVERIFY2(mod.versionType == QLatin1String("release"),
                                 qPrintable(QStringLiteral("%1 on %2 %3").arg(mod.slug, loaderId(loader), QString::fromLatin1(mc))));
                }
            }
        }
        for (const char* mc : { "1.16.5", "1.18.2", "1.19.2", "1.20.1" }) {
            for (const ChosenMod& mod : resolver.resolve(request(Loader::Forge, mc, ModTier::More)).chosen)
                QVERIFY2(mod.versionType == QLatin1String("release"), qPrintable(mod.slug));
        }
    }

    void optionalTierUsesBetasAndAlphasOnlyWithAWarning()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        const ResolveResult result = ModResolver(table, source).resolve(fabric121());
        QCOMPARE(result.findChosen(QStringLiteral("dashloader"))->versionType, QStringLiteral("beta"));
        QCOMPARE(result.findChosen(QStringLiteral("c2me-fabric"))->versionType, QStringLiteral("alpha"));
        QVERIFY(result.warnings.join(QLatin1Char('\n')).contains(QLatin1String("DashLoader")));
        QVERIFY(result.warnings.join(QLatin1Char('\n')).contains(QLatin1String("an alpha build")));
        QVERIFY(result.warnings.join(QLatin1Char('\n')).contains(QLatin1String("a beta build")));
    }

    void onlyAlphaBuildsAreSkippedUnlessTheTableAllowsThem()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r = request(Loader::Fabric, "26.3", ModTier::More);
        const ResolveResult result = ModResolver(table, source).resolve(r);
        const SkippedMod* lux = skippedFor(result, "scalablelux");
        QVERIFY(lux);
        QCOMPARE(lux->reason, SkipReason::OnlyUnstableBuilds);
        QVERIFY(lux->detail.contains(QLatin1String("only alpha builds")));

        // the same mod with allowAlpha in the table is taken
        const ModTable allowed = tableOf(
            R"({"slug":"scalablelux","name":"ScalableLux","role":"lighting","tier":"more","loaders":["fabric"],"allowAlpha":true})");
        QVERIFY(allowed.isValid());
        QVERIFY(ModResolver(allowed, source).resolve(r).findChosen(QStringLiteral("scalablelux")));
    }

    void betasCanBeSwitchedOff()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r = request(Loader::Fabric, "1.21.11", ModTier::Optional);
        const ResolveResult on = ModResolver(table, source).resolve(r);
        QVERIFY(on.findChosen(QStringLiteral("nvidium")));
        r.allowBeta = false;
        const ResolveResult off = ModResolver(table, source).resolve(r);
        QVERIFY(!off.findChosen(QStringLiteral("nvidium")));
        QCOMPARE(skippedFor(off, "nvidium")->reason, SkipReason::OnlyUnstableBuilds);
        QVERIFY(skippedFor(off, "nvidium")->detail.contains(QLatin1String("betas are switched off")));
    }

    // ---- which renderer, per loader and version

    void theRendererFollowsTheLoaderAndVersion_data()
    {
        QTest::addColumn<int>("loader");
        QTest::addColumn<QString>("mc");
        QTest::addColumn<QString>("renderer");
        for (const char* mc : { "1.20.1", "1.21.1", "1.21.11", "26.3" }) {
            QTest::addRow("fabric %s", mc) << int(Loader::Fabric) << QString::fromLatin1(mc) << "sodium";
            QTest::addRow("quilt %s", mc) << int(Loader::Quilt) << QString::fromLatin1(mc) << "sodium";
        }
        QTest::newRow("neoforge 1.20.1") << int(Loader::NeoForge) << "1.20.1" << "embeddium";
        for (const char* mc : { "1.21.1", "1.21.11", "26.3" })
            QTest::addRow("neoforge %s", mc) << int(Loader::NeoForge) << QString::fromLatin1(mc) << "sodium";
        for (const char* mc : { "1.16.5", "1.18.2", "1.19.2", "1.20.1" })
            QTest::addRow("forge %s", mc) << int(Loader::Forge) << QString::fromLatin1(mc) << "embeddium";
    }
    void theRendererFollowsTheLoaderAndVersion()
    {
        QFETCH(int, loader);
        QFETCH(QString, mc);
        QFETCH(QString, renderer);
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r;
        r.loader = static_cast<Loader>(loader);
        r.minecraftVersion = mc;
        const ResolveResult result = ModResolver(table, source).resolve(r);
        QVERIFY2(result.findChosen(renderer), qPrintable(slugsOf(result).join(QLatin1Char(','))));
        // exactly one replacement renderer, never two
        int renderers = 0;
        for (const char* slug : { "sodium", "embeddium", "rubidium" })
            renderers += result.findChosen(QString::fromLatin1(slug)) ? 1 : 0;
        QCOMPARE(renderers, 1);
        // the others say why not
        const char* others[] = { "sodium", "embeddium", "rubidium" };
        for (const char* slug : others) {
            if (renderer != QLatin1String(slug))
                QVERIFY2(skippedFor(result, slug), slug);
        }
    }

    void forgeNeverGetsSodiumAndQuiltRunsFabricBuilds()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ModResolver resolver(table, source);
        const ResolveResult forge = resolver.resolve(request(Loader::Forge, "1.20.1", ModTier::Optional));
        QVERIFY(!forge.findChosen(QStringLiteral("sodium")));
        QCOMPARE(skippedFor(forge, "sodium")->reason, SkipReason::LoaderNotSupported);
        QVERIFY(skippedFor(forge, "sodium")->detail.contains(QLatin1String("Forge")));
        const ResolveResult quilt = resolver.resolve(request(Loader::Quilt, "1.21.1"));
        QCOMPARE(quilt.findChosen(QStringLiteral("sodium"))->buildLoader, QStringLiteral("fabric"));
    }

    void neoForge1201UsesForgeBuilds()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        const ResolveResult result = ModResolver(table, source).resolve(request(Loader::NeoForge, "1.20.1"));
        QVERIFY(result.findChosen(QStringLiteral("embeddium")));
        QVERIFY(result.findChosen(QStringLiteral("ferrite-core")));
        QCOMPARE(skippedFor(result, "sodium")->reason, SkipReason::NoBuildForVersion);
        // Lithium has no NeoForge 1.20.1 build, its Forge port Canary does
        QCOMPARE(skippedFor(result, "lithium")->reason, SkipReason::NoBuildForVersion);
        QVERIFY(result.findChosen(QStringLiteral("canary")));
    }

    void logicModsExcludeEachOther()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ModResolver resolver(table, source);
        const ResolveResult neo = resolver.resolve(request(Loader::NeoForge, "1.21.1"));
        QVERIFY(neo.findChosen(QStringLiteral("lithium")));
        QCOMPARE(skippedFor(neo, "canary")->reason, SkipReason::ConflictsWithChosen);
        const ResolveResult forge = resolver.resolve(request(Loader::Forge, "1.19.2"));
        QVERIFY(forge.findChosen(QStringLiteral("canary")));
        QVERIFY(!forge.findChosen(QStringLiteral("lithium")));
    }

    // ---- other mods already on the PC

    void aRendererReplacementOnThePcMeansNoSodium_data()
    {
        QTest::addColumn<QString>("modId");
        QTest::newRow("optifine") << "optifine";
        QTest::newRow("optifabric") << "optifabric";
        QTest::newRow("vulkanmod") << "vulkanmod";
        QTest::newRow("canvas") << "canvas";
        QTest::newRow("embeddium") << "embeddium";
        QTest::newRow("rubidium") << "rubidium";
        QTest::newRow("capitals and underscores") << "Optifine";
    }
    void aRendererReplacementOnThePcMeansNoSodium()
    {
        QFETCH(QString, modId);
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r = request(Loader::Fabric, "1.21.1");
        r.installed = { { modId, QString(), QStringLiteral("thing.jar") } };
        const ResolveResult result = ModResolver(table, source).resolve(r);
        QVERIFY(!result.findChosen(QStringLiteral("sodium")));
        QCOMPARE(skippedFor(result, "sodium")->reason, SkipReason::ConflictsWithInstalled);
        QVERIFY(skippedFor(result, "sodium")->detail.contains(QLatin1String("thing.jar")));
        // and not a different renderer in its place
        QVERIFY(!result.findChosen(QStringLiteral("embeddium")));
        // the rest of the layer is unaffected
        QVERIFY(result.findChosen(QStringLiteral("lithium")));
    }

    void optifineKeepsEveryRendererAwayOnForgeToo()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r = request(Loader::Forge, "1.20.1");
        r.installed = { installed("optifine", "", "OptiFine_1.20.1_HD_U_I6.jar") };
        const ResolveResult result = ModResolver(table, source).resolve(r);
        for (const char* slug : { "embeddium", "rubidium", "sodium" })
            QVERIFY2(!result.findChosen(QString::fromLatin1(slug)), slug);
        QCOMPARE(skippedFor(result, "embeddium")->reason, SkipReason::ConflictsWithInstalled);
    }

    void modsAlreadyThereAreNotAddedAgain()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r = request(Loader::Fabric, "1.21.1");
        r.installed = { installed("sodium", "sodium", "sodium-fabric-0.5.jar"), installed("ferritecore", "", "ferritecore.jar"),
                        installed("", "modernfix", "mf.jar") };
        const ResolveResult result = ModResolver(table, source).resolve(r);
        for (const char* slug : { "sodium", "ferrite-core", "modernfix" }) {
            QVERIFY2(!result.findChosen(QString::fromLatin1(slug)), slug);
            QCOMPARE(skippedFor(result, slug)->reason, SkipReason::AlreadyInstalled);
        }
        QVERIFY(skippedFor(result, "sodium")->detail.contains(QLatin1String("sodium-fabric-0.5.jar")));
        QVERIFY(result.findChosen(QStringLiteral("lithium")));
    }

    void idsAreMatchedWithoutCaseOrSeparators()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r = request(Loader::Fabric, "1.21.1");
        r.installed = { installed("Ferrite_Core") };
        QCOMPARE(skippedFor(ModResolver(table, source).resolve(r), "ferrite-core")->reason, SkipReason::AlreadyInstalled);
    }

    void aJarKnownOnlyByFileNameCannotBeMatched()
    {
        // documented: the launcher has to pass the mod id or the slug
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r = request(Loader::Fabric, "1.21.1");
        r.installed = { installed("", "", "lithium-fabric-0.15.jar") };
        QVERIFY(ModResolver(table, source).resolve(r).findChosen(QStringLiteral("lithium")));
    }

    void installedDependenciesAreNotAddedAgain()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        // the Fabric API's own mod id is "fabric", Quilt's replacement says quilted_fabric_api
        for (const char* id : { "fabric", "fabric-api", "quilted_fabric_api" }) {
            ResolveRequest r = request(Loader::Fabric, "1.21.1");
            r.installed = { installed(id) };
            const ResolveResult result = ModResolver(table, source).resolve(r);
            QVERIFY2(result.findChosen(QStringLiteral("entityculling")), id);
            QVERIFY2(!result.findChosen(QStringLiteral("fabric-api")), id);
        }
        ResolveRequest bare = request(Loader::Fabric, "1.21.1");
        QVERIFY(ModResolver(table, source).resolve(bare).findChosen(QStringLiteral("fabric-api")));
    }

    void conflictsAreFoundInBothDirections()
    {
        // one-way conflict: ferrite-core does not like memoryleakfix, memoryleakfix says nothing back
        const ModTable table =
            tableOf(entryJson("ferrite-core", "safe", R"("conflicts":{"slugs":["memoryleakfix"]})").replace("fabric", "forge") + "," +
                    entryJson("memoryleakfix").replace("fabric", "forge"));
        QVERIFY2(table.isValid(), qPrintable(table.errors().join(QLatin1Char('\n'))));
        Testing::FixtureModrinth source;
        ModResolver resolver(table, source);

        ResolveRequest withLeakFix = request(Loader::Forge, "1.20.1");
        withLeakFix.installed = { installed("memoryleakfix") };
        QCOMPARE(skippedFor(resolver.resolve(withLeakFix), "ferrite-core")->reason, SkipReason::ConflictsWithInstalled);

        ResolveRequest withFerrite = request(Loader::Forge, "1.20.1");
        withFerrite.installed = { installed("ferritecore") };
        // memoryleakfix itself lists nothing, but the installed FerriteCore's table entry does
        QCOMPARE(skippedFor(resolver.resolve(withFerrite), "memoryleakfix")->reason, SkipReason::ConflictsWithInstalled);

        // and between two candidates, whichever comes first wins
        const ResolveResult both = resolver.resolve(request(Loader::Forge, "1.20.1"));
        QVERIFY(both.findChosen(QStringLiteral("ferrite-core")));
        QCOMPARE(skippedFor(both, "memoryleakfix")->reason, SkipReason::ConflictsWithChosen);
        const ModTable reversed =
            tableOf(entryJson("memoryleakfix").replace("fabric", "forge") + "," +
                    entryJson("ferrite-core", "safe", R"("conflicts":{"slugs":["memoryleakfix"]})").replace("fabric", "forge"));
        const ResolveResult swapped = ModResolver(reversed, source).resolve(request(Loader::Forge, "1.20.1"));
        QVERIFY(swapped.findChosen(QStringLiteral("memoryleakfix")));
        QCOMPARE(skippedFor(swapped, "ferrite-core")->reason, SkipReason::ConflictsWithChosen);
    }

    // ---- shader packs

    void shaderPacksPickTheRendererTheirLoaderNeeds_data()
    {
        QTest::addColumn<int>("loader");
        QTest::addColumn<QString>("mc");
        QTest::addColumn<QString>("shaderMod");
        QTest::addColumn<QString>("renderer");
        for (const char* mc : { "1.20.1", "1.21.1", "26.3" }) {
            QTest::addRow("fabric %s", mc) << int(Loader::Fabric) << QString::fromLatin1(mc) << "iris" << "sodium";
            QTest::addRow("quilt %s", mc) << int(Loader::Quilt) << QString::fromLatin1(mc) << "iris" << "sodium";
        }
        QTest::newRow("neoforge 1.20.1") << int(Loader::NeoForge) << "1.20.1" << "oculus" << "embeddium";
        QTest::newRow("neoforge 1.21.1") << int(Loader::NeoForge) << "1.21.1" << "iris" << "sodium";
        QTest::newRow("neoforge 26.3") << int(Loader::NeoForge) << "26.3" << "iris" << "sodium";
        // the Oculus builds before 1.20.1 are tied to Rubidium, so Rubidium wins over Embeddium there
        QTest::newRow("forge 1.16.5") << int(Loader::Forge) << "1.16.5" << "oculus" << "rubidium";
        QTest::newRow("forge 1.18.2") << int(Loader::Forge) << "1.18.2" << "oculus" << "rubidium";
        QTest::newRow("forge 1.19.2") << int(Loader::Forge) << "1.19.2" << "oculus" << "rubidium";
        QTest::newRow("forge 1.20.1") << int(Loader::Forge) << "1.20.1" << "oculus" << "embeddium";
    }
    void shaderPacksPickTheRendererTheirLoaderNeeds()
    {
        QFETCH(int, loader);
        QFETCH(QString, mc);
        QFETCH(QString, shaderMod);
        QFETCH(QString, renderer);
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r;
        r.loader = static_cast<Loader>(loader);
        r.minecraftVersion = mc;
        r.tier = ModTier::More;
        r.hasShaderPacks = true;
        const ResolveResult result = ModResolver(table, source).resolve(r);
        QVERIFY2(result.findChosen(shaderMod), qPrintable(slugsOf(result).join(QLatin1Char(','))));
        QVERIFY2(result.findChosen(renderer), qPrintable(slugsOf(result).join(QLatin1Char(','))));
        QCOMPARE(result.findChosen(renderer)->neededBy, shaderMod);
        // the renderer comes first, then the shader loader that needs it
        QVERIFY(slugsOf(result).indexOf(renderer) < slugsOf(result).indexOf(shaderMod));
        // and only one renderer
        int renderers = 0;
        for (const char* slug : { "sodium", "embeddium", "rubidium" })
            renderers += result.findChosen(QString::fromLatin1(slug)) ? 1 : 0;
        QCOMPARE(renderers, 1);
    }

    void withoutShaderPacksNoShaderLoaderIsAdded()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        const ResolveResult result = ModResolver(table, source).resolve(request(Loader::Fabric, "1.21.1", ModTier::More));
        QVERIFY(!result.findChosen(QStringLiteral("iris")));
        QCOMPARE(skippedFor(result, "iris")->reason, SkipReason::NeedsShaderPacks);
        const ResolveResult forge = ModResolver(table, source).resolve(request(Loader::Forge, "1.20.1", ModTier::More));
        QCOMPARE(skippedFor(forge, "oculus")->reason, SkipReason::NeedsShaderPacks);
    }

    void aShaderLoaderThatIsAlreadyThereIsKept()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r = request(Loader::Fabric, "1.21.1", ModTier::More, true);
        r.installed = { installed("iris", "iris", "iris.jar") };
        const ResolveResult result = ModResolver(table, source).resolve(r);
        QCOMPARE(skippedFor(result, "iris")->reason, SkipReason::AlreadyInstalled);
        QVERIFY(result.findChosen(QStringLiteral("sodium")));
    }

    void optifineWithShaderPacksMeansNoIrisAndNoSodium()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r = request(Loader::Fabric, "1.20.1", ModTier::More, true);
        r.installed = { installed("optifabric") };
        const ResolveResult result = ModResolver(table, source).resolve(r);
        QVERIFY(!result.findChosen(QStringLiteral("iris")));
        QVERIFY(!result.findChosen(QStringLiteral("sodium")));
        QCOMPARE(skippedFor(result, "iris")->reason, SkipReason::ConflictsWithInstalled);
        // the mods that have nothing to do with rendering are still offered
        QVERIFY(result.findChosen(QStringLiteral("lithium")));
    }

    void nvidiumNeedsAnNvidiaCardAndNoShaderPacks()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ResolveRequest r = fabric121();
        QVERIFY(ModResolver(table, source).resolve(r).findChosen(QStringLiteral("nvidium")));
        for (GpuVendor vendor : { GpuVendor::Amd, GpuVendor::Intel, GpuVendor::Unknown }) {
            r.gpu = vendor;
            const ResolveResult result = ModResolver(table, source).resolve(r);
            QCOMPARE(skippedFor(result, "nvidium")->reason, SkipReason::NeedsGpu);
            QVERIFY(skippedFor(result, "nvidium")->detail.contains(QLatin1String("NVIDIA")));
        }
        r.gpu = GpuVendor::Nvidia;
        r.hasShaderPacks = true;
        QCOMPARE(skippedFor(ModResolver(table, source).resolve(r), "nvidium")->reason, SkipReason::SkippedWithShaderPacks);
    }

    void farViewModsExcludeEachOther()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        const ResolveResult result = ModResolver(table, source).resolve(request(Loader::Fabric, "1.21.11", ModTier::Optional));
        QVERIFY(result.findChosen(QStringLiteral("distanthorizons")));
        QCOMPARE(skippedFor(result, "voxy")->reason, SkipReason::ConflictsWithChosen);
        ResolveRequest r = request(Loader::Fabric, "1.21.11", ModTier::Optional);
        r.installed = { installed("voxy") };
        const ResolveResult other = ModResolver(table, source).resolve(r);
        QCOMPARE(skippedFor(other, "distanthorizons")->reason, SkipReason::ConflictsWithInstalled);
    }

    // ---- vanilla

    void vanillaNeedsAConsentStepAndNeverGetsOneSilently()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ModResolver resolver(table, source);
        const ResolveResult preview = resolver.resolve(request(Loader::Vanilla, "1.21.1"));
        QCOMPARE(preview.requestedLoader, Loader::Vanilla);
        QCOMPARE(preview.effectiveLoader, Loader::Fabric);
        QVERIFY(preview.needsLoaderAdded);
        QVERIFY(preview.consentRequired);
        QVERIFY(preview.consentText.contains(QLatin1String("Fabric")));
        QVERIFY(preview.consentText.contains(QLatin1String("until you agree")));
        // it still shows what would be added, so the question can be asked with facts
        QVERIFY(preview.findChosen(QStringLiteral("sodium")));

        ResolveRequest agreed = request(Loader::Vanilla, "1.21.1");
        agreed.fabricConsentGiven = true;
        const ResolveResult after = resolver.resolve(agreed);
        QVERIFY(after.needsLoaderAdded);
        QVERIFY(!after.consentRequired);
        QCOMPARE(slugsOf(after), slugsOf(preview));
        QCOMPARE(slugsOf(preview), slugsOf(resolver.resolve(request(Loader::Fabric, "1.21.1"))));
    }

    void otherLoadersNeverAskForConsent()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        for (Loader loader : { Loader::Fabric, Loader::Quilt, Loader::Forge, Loader::NeoForge }) {
            const ResolveResult result = ModResolver(table, source).resolve(request(loader, loader == Loader::Forge ? "1.20.1" : "1.21.1"));
            QVERIFY(!result.consentRequired);
            QVERIFY(!result.needsLoaderAdded);
            QCOMPARE(result.effectiveLoader, loader);
            QVERIFY(result.consentText.isEmpty());
        }
    }

    void anUnknownGameVersionAsksModrinthNothing()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        for (const char* version : { "", "   " }) {
            ResolveRequest r = request(Loader::Fabric, version);
            const ResolveResult result = ModResolver(table, source).resolve(r);
            QVERIFY(result.chosen.isEmpty());
            QVERIFY(result.skipped.isEmpty());
            QCOMPARE(result.warnings.size(), qsizetype(1));
            QVERIFY(result.warnings.first().contains(QLatin1String("unknown")));
        }
        QVERIFY(source.calls.isEmpty());
    }
    // ---- Modrinth saying no, or nothing

    void projectsMarkedAsNotForClientsAreSkipped()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        source.clientSideOverride.insert(QStringLiteral("lithium"), QStringLiteral("unsupported"));
        const ResolveResult result = ModResolver(table, source).resolve(request(Loader::Fabric, "1.21.1"));
        QVERIFY(!result.findChosen(QStringLiteral("lithium")));
        QCOMPARE(skippedFor(result, "lithium")->reason, SkipReason::ClientUnsupported);
    }

    void aNetworkFailureSkipsOneModAndWarns()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        source.failing.insert(QStringLiteral("sodium"));
        const ResolveResult result = ModResolver(table, source).resolve(request(Loader::Fabric, "1.21.1"));
        QVERIFY(!result.findChosen(QStringLiteral("sodium")));
        QCOMPARE(skippedFor(result, "sodium")->reason, SkipReason::LookupFailed);
        QVERIFY(result.warnings.join(QLatin1Char('\n')).contains(QLatin1String("Sodium")));
        QVERIFY(result.findChosen(QStringLiteral("lithium")));
    }

    void aProjectModrinthDoesNotKnowIsSkipped()
    {
        const ModTable table = tableOf(entryJson("ghost-mod") + "," + entryJson("lithium"));
        Testing::FixtureModrinth source;
        source.missing.insert(QStringLiteral("ghost-mod"));
        const ResolveResult result = ModResolver(table, source).resolve(request(Loader::Fabric, "1.21.1"));
        QCOMPARE(skippedFor(result, "ghost-mod")->reason, SkipReason::NotOnModrinth);
        QVERIFY(result.findChosen(QStringLiteral("lithium")));
    }

    void noBuildForTheGameVersionIsSaidPlainly()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        const ResolveResult result = ModResolver(table, source).resolve(request(Loader::Fabric, "26.3"));
        const SkippedMod* modernfix = skippedFor(result, "modernfix");
        QVERIFY(modernfix);
        QCOMPARE(modernfix->reason, SkipReason::NoBuildForVersion);
        QVERIFY(modernfix->detail.contains(QLatin1String("26.3")));
        QVERIFY(modernfix->detail.contains(QLatin1String("Fabric")));
    }

    // ---- what the answer carries

    void everyChosenModCarriesWhatTheDownloaderNeeds()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ModResolver resolver(table, source);
        int checked = 0;
        for (Loader loader : { Loader::Fabric, Loader::Quilt, Loader::NeoForge, Loader::Forge }) {
            const QStringList versions = loader == Loader::Forge ? QStringList{ "1.16.5", "1.18.2", "1.19.2", "1.20.1" }
                                                                 : QStringList{ "1.20.1", "1.21.1", "1.21.11", "26.3" };
            for (const QString& mc : versions) {
                for (bool shaders : { false, true }) {
                    ResolveRequest r;
                    r.loader = loader;
                    r.minecraftVersion = mc;
                    r.tier = ModTier::Optional;
                    r.hasShaderPacks = shaders;
                    r.gpu = GpuVendor::Nvidia;
                    const ResolveResult result = resolver.resolve(r);
                    QVERIFY(!result.chosen.isEmpty());
                    QSet<QString> seen;
                    for (const ChosenMod& mod : result.chosen) {
                        const QByteArray who = (mod.slug + QStringLiteral(" on ") + loaderId(loader) + QLatin1Char(' ') + mc).toUtf8();
                        QVERIFY2(mod.url.startsWith(QLatin1String("https://cdn.modrinth.com/data/")), who.constData());
                        QVERIFY2(mod.url.endsWith(QLatin1String(".jar")), who.constData());
                        QVERIFY2(mod.fileName.endsWith(QLatin1String(".jar")), who.constData());
                        QVERIFY2(mod.sha1.size() == 40, who.constData());
                        QVERIFY2(mod.sha512.size() == 128, who.constData());
                        QVERIFY2(mod.size > 0, who.constData());
                        QVERIFY2(!mod.versionId.isEmpty() && !mod.projectId.isEmpty() && !mod.versionNumber.isEmpty(), who.constData());
                        QVERIFY2(!mod.name.isEmpty() && !mod.why.isEmpty() && !mod.role.isEmpty() && !mod.buildLoader.isEmpty(),
                                 who.constData());
                        QVERIFY2(!seen.contains(mod.slug), who.constData());
                        if (!mod.neededBy.isEmpty())
                            QVERIFY2(seen.contains(mod.neededBy) == false && result.findChosen(mod.neededBy) != nullptr, who.constData());
                        seen.insert(mod.slug);
                        ++checked;
                    }
                    // a dependency always comes before the mod that needs it
                    for (const ChosenMod& mod : result.chosen) {
                        if (!mod.neededBy.isEmpty())
                            QVERIFY(slugsOf(result).indexOf(mod.slug) < slugsOf(result).indexOf(mod.neededBy));
                    }
                    for (const SkippedMod& skip : result.skipped) {
                        QVERIFY2(!skip.detail.isEmpty() && !skip.name.isEmpty(), qPrintable(skip.slug));
                        QVERIFY2(!skip.detail.contains(QChar(0x2014)), qPrintable(skip.slug));
                        QVERIFY2(!result.findChosen(skip.slug), qPrintable(skip.slug + QStringLiteral(" is both chosen and skipped")));
                        QVERIFY2(!skipReasonId(skip.reason).isEmpty(), qPrintable(skip.slug));
                    }
                    // every table entry is accounted for exactly once, as chosen or skipped
                    for (const ModEntry& entry : table.mods())
                        QVERIFY2(result.findChosen(entry.slug) != nullptr || result.findSkipped(entry.slug) != nullptr,
                                 qPrintable(entry.slug));
                }
            }
        }
        QVERIFY(checked > 300);
    }

    void conflictingModsNeverEndUpTogether()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ModResolver resolver(table, source);
        for (Loader loader : { Loader::Fabric, Loader::Quilt, Loader::NeoForge, Loader::Forge }) {
            const QStringList versions = loader == Loader::Forge ? QStringList{ "1.16.5", "1.18.2", "1.19.2", "1.20.1" }
                                                                 : QStringList{ "1.20.1", "1.21.1", "1.21.11", "26.3" };
            for (const QString& mc : versions) {
                for (bool shaders : { false, true }) {
                    ResolveRequest r;
                    r.loader = loader;
                    r.minecraftVersion = mc;
                    r.tier = ModTier::Optional;
                    r.hasShaderPacks = shaders;
                    r.gpu = GpuVendor::Nvidia;
                    const ResolveResult result = resolver.resolve(r);
                    for (const ChosenMod& a : result.chosen) {
                        const ModEntry* entry = table.find(a.slug);
                        if (!entry)
                            continue;
                        for (const ChosenMod& b : result.chosen) {
                            const ModEntry* other = table.find(b.slug);
                            if (!other || a.slug == b.slug)
                                continue;
                            const bool clash = entry->conflicts.slugs.contains(b.slug) || entry->conflicts.modIds.contains(b.slug) || [&] {
                                for (const QString& id : other->modIds) {
                                    if (entry->conflicts.modIds.contains(id))
                                        return true;
                                }
                                return false;
                            }();
                            QVERIFY2(!clash, qPrintable(QStringLiteral("%1 and %2 on %3 %4").arg(a.slug, b.slug, loaderId(loader), mc)));
                        }
                    }
                    // at most one replacement renderer, one far view mod, one light engine, one logic mod
                    for (const QStringList& group : { QStringList{ "sodium", "embeddium", "rubidium" },
                                                      QStringList{ "distanthorizons", "voxy" }, QStringList{ "starlight", "scalablelux" },
                                                      QStringList{ "lithium", "canary" }, QStringList{ "iris", "oculus" } }) {
                        int count = 0;
                        for (const QString& slug : group)
                            count += result.findChosen(slug) ? 1 : 0;
                        QVERIFY2(count <= 1, qPrintable(group.join(QLatin1Char(',')) + QStringLiteral(" on ") + loaderId(loader) +
                                                        QLatin1Char(' ') + mc));
                    }
                }
            }
        }
    }

    void theSameRequestGivesTheSameAnswer()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth first;
        Testing::FixtureModrinth second;
        const ResolveResult a = ModResolver(table, first).resolve(request(Loader::NeoForge, "1.21.1", ModTier::Optional, true));
        const ResolveResult b = ModResolver(table, second).resolve(request(Loader::NeoForge, "1.21.1", ModTier::Optional, true));
        QCOMPARE(slugsOf(a), slugsOf(b));
        QCOMPARE(a.warnings, b.warnings);
        for (qsizetype i = 0; i < a.chosen.size(); ++i)
            QCOMPARE(a.chosen.at(i).versionId, b.chosen.at(i).versionId);
        QCOMPARE(a.skipped.size(), b.skipped.size());
    }

    void modrinthIsAskedOnlyAboutWhatCouldMatter()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth source;
        ModResolver(table, source).resolve(request(Loader::Fabric, "1.21.1"));
        // nothing for another loader, another tier or a shader loader without shader packs is looked up
        for (const char* slug : { "embeddium", "rubidium", "canary", "oculus", "iris", "moreculling", "distanthorizons", "nvidium" })
            QCOMPARE(source.count(QStringLiteral("project ") + QString::fromLatin1(slug)), 0);
        // and nothing is asked twice
        QSet<QString> seen;
        for (const QString& call : source.calls) {
            QVERIFY2(!seen.contains(call), qPrintable(call));
            seen.insert(call);
        }
        QVERIFY(source.calls.size() < 40);
    }

    // ---- dependencies, with a made-up Modrinth

    void aDependencyChainIsAddedFromTheBottomUp()
    {
        ScriptedSource source;
        source.add(QStringLiteral("core"));
        source.add(QStringLiteral("lib"), { needs(QStringLiteral("id-core")) });
        source.add(QStringLiteral("app"), { needs(QStringLiteral("id-lib")) });
        const ModTable table = tableOf(entryJson("app"));
        const ResolveResult result = ModResolver(table, source).resolve(fabric121());
        QCOMPARE(slugsOf(result), (QStringList{ "core", "lib", "app" }));
        QCOMPARE(result.findChosen(QStringLiteral("lib"))->neededBy, QStringLiteral("app"));
        QCOMPARE(result.findChosen(QStringLiteral("core"))->neededBy, QStringLiteral("lib"));
        QVERIFY(result.warnings.isEmpty());
    }

    void aMissingLinkInTheChainSkipsTheWholeChain()
    {
        ScriptedSource source;
        source.add(QStringLiteral("lib"), { needs(QStringLiteral("id-core")) });
        source.add(QStringLiteral("core"));
        source.builds[QStringLiteral("core")].clear();  // core has no build for this game version
        source.add(QStringLiteral("app"), { needs(QStringLiteral("id-lib")) });
        source.add(QStringLiteral("fine"));
        const ModTable table = tableOf(entryJson("app") + "," + entryJson("fine"));
        const ResolveResult result = ModResolver(table, source).resolve(fabric121());
        QCOMPARE(slugsOf(result), QStringList{ "fine" });
        const SkippedMod* app = skippedFor(result, "app");
        QVERIFY(app);
        QCOMPARE(app->reason, SkipReason::DependencyUnavailable);
        QVERIFY(app->detail.contains(QLatin1String("lib")));
        QVERIFY(app->detail.contains(QLatin1String("core")));
    }

    void whatAFailedModPulledInDoesNotStay()
    {
        // "first" needs "helper" and gets it, then "second-dep" turns out to be unavailable for "first"
        ScriptedSource source;
        source.add(QStringLiteral("helper"));
        source.add(QStringLiteral("gone"));
        source.builds[QStringLiteral("gone")].clear();
        source.add(QStringLiteral("first"), { needs(QStringLiteral("id-helper")), needs(QStringLiteral("id-gone")) });
        const ModTable table = tableOf(entryJson("first"));
        const ResolveResult result = ModResolver(table, source).resolve(fabric121());
        QVERIFY(result.chosen.isEmpty());
        QCOMPARE(skippedFor(result, "first")->reason, SkipReason::DependencyUnavailable);
    }

    void circularRequirementsDoNotLoopForever()
    {
        ScriptedSource source;
        source.add(QStringLiteral("a"), { needs(QStringLiteral("id-b")) });
        source.add(QStringLiteral("b"), { needs(QStringLiteral("id-a")) });
        const ModTable table = tableOf(entryJson("a"));
        const ResolveResult result = ModResolver(table, source).resolve(fabric121());
        QCOMPARE(slugsOf(result), (QStringList{ "b", "a" }));
    }

    void aChainThatIsTooLongIsRefused()
    {
        ScriptedSource source;
        source.add(QStringLiteral("m7"));
        for (int i = 6; i >= 0; --i)
            source.add(QStringLiteral("m%1").arg(i), { needs(QStringLiteral("id-m%1").arg(i + 1)) });
        const ModTable table = tableOf(entryJson("m0"));
        const ResolveResult result = ModResolver(table, source).resolve(fabric121());
        QVERIFY(result.chosen.isEmpty());
        QVERIFY(skippedFor(result, "m0")->detail.contains(QLatin1String("too long")));
    }

    void theTablesOwnRequirementsAreAddedToo()
    {
        ScriptedSource source;
        source.add(QStringLiteral("extra"));
        source.add(QStringLiteral("main"));
        const ModTable table = tableOf(entryJson("main", "safe", R"("requires":{"*":["extra"]})"));
        const ResolveResult result = ModResolver(table, source).resolve(fabric121());
        QCOMPARE(slugsOf(result), (QStringList{ "extra", "main" }));
    }

    void modrinthsIncompatibleListIsHonoured()
    {
        ScriptedSource source;
        source.add(QStringLiteral("rival"));
        source.add(QStringLiteral("picky"), { clashesWith(QStringLiteral("id-rival")) });
        const ModTable table = tableOf(entryJson("picky"));

        ResolveRequest r = fabric121();
        r.installed = { installed("rival") };
        const ResolveResult withRival = ModResolver(table, source).resolve(r);
        QCOMPARE(skippedFor(withRival, "picky")->reason, SkipReason::IncompatibleWithInstalled);

        // and against something Portal itself chose first
        const ModTable both = tableOf(entryJson("rival") + "," + entryJson("picky"));
        const ResolveResult chosenFirst = ModResolver(both, source).resolve(fabric121());
        QVERIFY(chosenFirst.findChosen(QStringLiteral("rival")));
        QCOMPARE(skippedFor(chosenFirst, "picky")->reason, SkipReason::ConflictsWithChosen);

        // nothing in the way: it is added
        QVERIFY(ModResolver(table, source).resolve(fabric121()).findChosen(QStringLiteral("picky")));
    }

    void aRequiredModThatConflictsWithAnInstalledOneBlocksTheDependent()
    {
        ScriptedSource source;
        source.add(QStringLiteral("engine-a"));
        source.add(QStringLiteral("addon"), { needs(QStringLiteral("id-engine-a")) });
        const ModTable table = tableOf(entryJson("engine-a", "safe", R"("conflicts":{"modIds":["engine-b"]})") + "," + entryJson("addon"));
        ResolveRequest r = fabric121();
        r.installed = { installed("engine-b", "", "engine-b.jar") };
        const ResolveResult result = ModResolver(table, source).resolve(r);
        QVERIFY(result.chosen.isEmpty());
        QCOMPARE(skippedFor(result, "engine-a")->reason, SkipReason::ConflictsWithInstalled);
        QCOMPARE(skippedFor(result, "addon")->reason, SkipReason::DependencyUnavailable);
        QVERIFY(skippedFor(result, "addon")->detail.contains(QLatin1String("engine-b.jar")));
    }

    // ---- the loader version a jar asks for

    void theNewestBuildTheLoaderAcceptsIsTaken()
    {
        ScriptedSource source = threeReleases();
        const ModTable table = tableOf(entryJson("mod"));
        ResolveRequest r = fabric121();
        r.loaderVersion = QStringLiteral("0.16.4");
        const ResolveResult old = ModResolver(table, source).resolve(r);
        QCOMPARE(old.findChosen(QStringLiteral("mod"))->versionId, QStringLiteral("v1"));
        QCOMPARE(source.lookedInto, (QStringList{ "v3.jar", "v2.jar", "v1.jar" }));
        // and the log says why it is not the newest
        QCOMPARE(old.notes.size(), qsizetype(1));
        QVERIFY(old.notes.first().contains(QLatin1String("0.16.10 or newer")));
        QVERIFY(old.warnings.isEmpty());

        source.lookedInto.clear();
        r.loaderVersion = QStringLiteral("0.16.14");
        const ResolveResult current = ModResolver(table, source).resolve(r);
        QCOMPARE(current.findChosen(QStringLiteral("mod"))->versionId, QStringLiteral("v3"));
        QCOMPARE(source.lookedInto, (QStringList{ "v3.jar" }));
        QVERIFY(current.notes.isEmpty());
    }

    // ---- looking into jars ahead of the walk

    void lookingAheadChangesNothingInTheAnswer()
    {
        const ModTable table = ModTable::builtIn();
        Testing::FixtureModrinth plain;
        Testing::FixtureModrinth inner;
        LookingAhead ahead(inner);
        int compared = 0;
        for (Loader loader : { Loader::Vanilla, Loader::Fabric, Loader::Quilt, Loader::NeoForge, Loader::Forge }) {
            const QStringList versions = loader == Loader::Forge ? QStringList{ "1.16.5", "1.18.2", "1.19.2", "1.20.1" }
                                                                 : QStringList{ "1.20.1", "1.21.1", "1.21.11", "26.3" };
            for (const QString& mc : versions) {
                for (ModTier tier : { ModTier::Safe, ModTier::Optional }) {
                    for (bool shaders : { false, true }) {
                        ResolveRequest r = request(loader, "", tier, shaders);
                        r.minecraftVersion = mc;
                        const QString one = everything(ModResolver(table, plain).resolve(r));
                        const QString other = everything(ModResolver(table, ahead).resolve(r));
                        QCOMPARE(other, one);
                        ++compared;
                    }
                }
            }
        }
        QCOMPARE(compared, 80);
        QVERIFY(!ahead.handed.isEmpty());
    }

    void lookingAheadKeepsWhichBuildIsTakenAndWhy()
    {
        for (const char* loaderVersion : { "0.16.4", "0.16.14", "" }) {
            for (bool deadLine : { false, true }) {
                ScriptedSource plain = threeReleases();
                ScriptedSource inner = threeReleases();
                if (deadLine) {
                    plain.unreachable = QStringLiteral("v3.jar");
                    inner.unreachable = QStringLiteral("v3.jar");
                }
                LookingAhead ahead(inner);
                ResolveRequest r = fabric121();
                r.loaderVersion = QString::fromLatin1(loaderVersion);
                const ModTable table = tableOf(entryJson("mod"));
                const QString one = everything(ModResolver(table, plain).resolve(r));
                const QString other = everything(ModResolver(table, ahead).resolve(r));
                QCOMPARE(other, one);
                // only the best build is looked into ahead; the walk goes on to older ones itself, as before
                QCOMPARE(ahead.handed, QStringList{ "v3.jar" });
                QCOMPARE(ahead.answeredAhead, 1);
            }
        }
    }

    void onlyWhatTheWalkWouldLookIntoIsHandedAheadInTableOrder()
    {
        ScriptedSource source;
        for (const char* slug : { "first", "later", "group", "here", "lib" })
            source.add(QString::fromLatin1(slug));
        source.add(QStringLiteral("needy"), { needs(QStringLiteral("id-lib")) });
        source.add(QStringLiteral("nobuild"));
        source.builds[QStringLiteral("nobuild")].clear();
        const ModTable table = tableOf(entryJson("first") + "," + entryJson("group", "optional") + "," + entryJson("ghost") + "," +
                                       entryJson("here") + "," + entryJson("nobuild") + "," + entryJson("needy") + "," + entryJson("later"));
        ResolveRequest r = request(Loader::Fabric, "1.21.1", ModTier::Safe);
        r.installed = { installed("here") };
        LookingAhead ahead(source);
        const ResolveResult result = ModResolver(table, ahead).resolve(r);
        // not the tier asked for, not on Modrinth, installed already, no build: none of them is looked into
        QCOMPARE(ahead.handed, (QStringList{ "first-1.jar", "needy-1.jar", "later-1.jar" }));
        QCOMPARE(slugsOf(result), (QStringList{ "first", "lib", "needy", "later" }));
        // a dependency is looked into by the walk, when it gets there
        QCOMPARE(ahead.answeredAhead, 3);
    }

    void onQuiltTheFabricVersionItStandsInForDecides()
    {
        ScriptedSource source = threeReleases();
        ResolveRequest r = fabric121();
        r.loader = Loader::Quilt;
        r.loaderVersion = QStringLiteral("0.26.4");
        r.standsInForFabric = QStringLiteral("0.16.4");
        const ModTable table = tableOf(entryJson("mod").replace(R"(["fabric"])", R"(["fabric","quilt"])"));
        QCOMPARE(ModResolver(table, source).resolve(r).findChosen(QStringLiteral("mod"))->versionId, QStringLiteral("v1"));
    }

    void aModWithNoFittingBuildIsSkippedAndSoIsWhatNeedsIt()
    {
        ScriptedSource source;
        source.add(QStringLiteral("base"));
        source.add(QStringLiteral("addon"), { needs(QStringLiteral("id-base")) });
        source.fabricLoader = { { QStringLiteral("base-1.jar"), ">=0.17" } };
        ResolveRequest r = fabric121();
        r.loaderVersion = QStringLiteral("0.16.4");
        const ResolveResult result = ModResolver(tableOf(entryJson("addon") + "," + entryJson("base")), source).resolve(r);
        QVERIFY(result.chosen.isEmpty());
        QCOMPARE(skippedFor(result, "base")->reason, SkipReason::NeedsOtherVersion);
        QCOMPARE(skippedFor(result, "base")->detail,
                 QStringLiteral("base needs Fabric Loader 0.17 or newer, and this instance has 0.16.4."));
        QCOMPARE(skippedFor(result, "addon")->reason, SkipReason::DependencyUnavailable);
    }

    void aJarThatCannotBeFetchedIsAFailedLookupAndNotAGuess()
    {
        ScriptedSource source = threeReleases();
        source.unreachable = QStringLiteral("v3.jar");
        ResolveRequest r = fabric121();
        r.loaderVersion = QStringLiteral("0.16.4");
        const ResolveResult result = ModResolver(tableOf(entryJson("mod")), source).resolve(r);
        QVERIFY(result.chosen.isEmpty());
        QCOMPARE(skippedFor(result, "mod")->reason, SkipReason::LookupFailed);
    }

    // ---- choosing among builds

    void releasesBeatBetasBeatAlphasAndNewerBeatsOlder()
    {
        const QStringList fabric = { QStringLiteral("fabric") };
        const QString game = QStringLiteral("1.21.1");
        const QList<ModrinthVersion> list = {
            version(QStringLiteral("old-release"), QStringLiteral("release"), fabric, { game }, QStringLiteral("2026-01-01T00:00:00Z")),
            version(QStringLiteral("new-release"), QStringLiteral("release"), fabric, { game }, QStringLiteral("2026-03-01T00:00:00Z")),
            version(QStringLiteral("newest-beta"), QStringLiteral("beta"), fabric, { game }, QStringLiteral("2026-06-01T00:00:00Z")),
            version(QStringLiteral("newest-alpha"), QStringLiteral("alpha"), fabric, { game }, QStringLiteral("2026-07-01T00:00:00Z")),
        };
        QCOMPARE(pickModrinthVersion(list, fabric, game, true, true).version->id, QStringLiteral("new-release"));
        QCOMPARE(pickModrinthVersion(list, fabric, game, false, false).version->id, QStringLiteral("new-release"));
        const QList<ModrinthVersion> noRelease = { list.at(2), list.at(3) };
        QCOMPARE(pickModrinthVersion(noRelease, fabric, game, true, true).version->id, QStringLiteral("newest-beta"));
        QCOMPARE(pickModrinthVersion(noRelease, fabric, game, true, false).version->id, QStringLiteral("newest-beta"));
        QCOMPARE(pickModrinthVersion(noRelease, fabric, game, false, true).version->id, QStringLiteral("newest-alpha"));
        const VersionPick none = pickModrinthVersion(noRelease, fabric, game, false, false);
        QCOMPARE(none.kind, VersionPick::Kind::OnlyUnstable);
        QVERIFY(none.version == nullptr);
        QVERIFY(none.unstableDetail.contains(QLatin1String("beta")));
    }

    void quiltsOwnBuildBeatsAFabricBuildOfTheSameKind()
    {
        const QStringList compat = { QStringLiteral("quilt"), QStringLiteral("fabric") };
        const QString game = QStringLiteral("1.21.1");
        const QList<ModrinthVersion> list = {
            version(QStringLiteral("fabric-newer"), QStringLiteral("release"), { QStringLiteral("fabric") }, { game },
                    QStringLiteral("2026-05-01T00:00:00Z")),
            version(QStringLiteral("quilt-older"), QStringLiteral("release"), { QStringLiteral("quilt"), QStringLiteral("fabric") },
                    { game }, QStringLiteral("2026-02-01T00:00:00Z")),
        };
        QCOMPARE(pickModrinthVersion(list, compat, game, true, true).version->id, QStringLiteral("quilt-older"));
        // but a stable Fabric build beats a Quilt beta
        const QList<ModrinthVersion> mixed = {
            version(QStringLiteral("fabric-release"), QStringLiteral("release"), { QStringLiteral("fabric") }, { game }),
            version(QStringLiteral("quilt-beta"), QStringLiteral("beta"), { QStringLiteral("quilt") }, { game }),
        };
        QCOMPARE(pickModrinthVersion(mixed, compat, game, true, true).version->id, QStringLiteral("fabric-release"));
    }

    void buildsForOtherGameVersionsLoadersOrWithoutFilesAreIgnored()
    {
        const QString game = QStringLiteral("1.21.1");
        ModrinthVersion wrongGame =
            version(QStringLiteral("wrong-game"), QStringLiteral("release"), { QStringLiteral("fabric") }, { QStringLiteral("1.20.1") });
        ModrinthVersion wrongLoader =
            version(QStringLiteral("wrong-loader"), QStringLiteral("release"), { QStringLiteral("forge") }, { game });
        ModrinthVersion noFile = version(QStringLiteral("no-file"), QStringLiteral("release"), { QStringLiteral("fabric") }, { game });
        noFile.files.clear();
        const VersionPick pick = pickModrinthVersion({ wrongGame, wrongLoader, noFile }, { QStringLiteral("fabric") }, game, true, true);
        QCOMPARE(pick.kind, VersionPick::Kind::NoBuild);
        QVERIFY(pick.version == nullptr);
        QCOMPARE(pickModrinthVersion({}, { QStringLiteral("fabric") }, game, true, true).kind, VersionPick::Kind::NoBuild);
    }

    void tiesAreBrokenTheSameWayEveryTime()
    {
        const QStringList fabric = { QStringLiteral("fabric") };
        const QString game = QStringLiteral("1.21.1");
        const QList<ModrinthVersion> a = { version(QStringLiteral("bbb"), QStringLiteral("release"), fabric, { game }),
                                           version(QStringLiteral("aaa"), QStringLiteral("release"), fabric, { game }) };
        QList<ModrinthVersion> b = a;
        std::reverse(b.begin(), b.end());
        QCOMPARE(pickModrinthVersion(a, fabric, game, true, true).version->id, QStringLiteral("aaa"));
        QCOMPARE(pickModrinthVersion(b, fabric, game, true, true).version->id, QStringLiteral("aaa"));
    }

    void thePrimaryFileIsTheOneDownloaded()
    {
        ModrinthVersion v =
            version(QStringLiteral("two-files"), QStringLiteral("release"), { QStringLiteral("fabric") }, { QStringLiteral("1.21.1") });
        ModrinthFile sources = v.files.first();
        sources.primary = false;
        sources.fileName = QStringLiteral("two-files-sources.jar");
        ModrinthFile main = v.files.first();
        main.fileName = QStringLiteral("two-files.jar");
        main.primary = true;
        v.files = { sources, main };
        QCOMPARE(v.primaryFile()->fileName, QStringLiteral("two-files.jar"));
        v.files = { sources };
        QCOMPARE(v.primaryFile()->fileName, QStringLiteral("two-files-sources.jar"));
        v.files.clear();
        QVERIFY(v.primaryFile() == nullptr);
    }
};

PORTAL_TEST_MAIN(ModResolverTest)
#include "RuntimeModResolver_test.moc"
