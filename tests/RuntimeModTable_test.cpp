// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include "minecraft/runtime/McVersion.h"
#include "minecraft/runtime/ModTable.h"

using namespace Runtime;

namespace {

QByteArray tableWith(const QByteArray& mods, const QByteArray& extra = QByteArray())
{
    return "{\"schema\":1," + extra + "\"mods\":[" + mods + "]}";
}

const QByteArray goodEntry = R"({"slug":"alpha","name":"Alpha","role":"renderer","tier":"safe","loaders":["fabric"],"modIds":["alpha"]})";

QJsonObject projectFixture(const QString& slug)
{
    return QJsonDocument::fromJson(Testing::readFile(Testing::dataPath(QStringLiteral("modrinth/project/%1.json").arg(slug)))).object();
}

}  // namespace

class ModTableTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- the table that ships

    void theShippedTableLoadsWithoutErrors()
    {
        const ModTable table = ModTable::builtIn();
        QVERIFY2(table.isValid(), qPrintable(table.errors().join(QLatin1Char('\n'))));
        QVERIFY(table.mods().size() >= 20);
    }

    void everyEntryTellsAPersonWhatItIs()
    {
        const ModTable table = ModTable::builtIn();
        for (const ModEntry& entry : table.mods()) {
            const QByteArray who = entry.slug.toUtf8();
            QVERIFY2(!entry.name.isEmpty(), who.constData());
            QVERIFY2(!entry.notes.isEmpty(), who.constData());
            QVERIFY2(!entry.license.isEmpty(), who.constData());
            QVERIFY2(!entry.modIds.isEmpty(), who.constData());
            QVERIFY2(!entry.loaders.isEmpty(), who.constData());
            // anything that is not a free license needs a note about what that means
            const bool free = !entry.license.startsWith(QLatin1String("LicenseRef-"));
            QVERIFY2(free || !entry.licenseNote.isEmpty(), who.constData());
        }
    }

    void theShippedFileHasNoEmDashes()
    {
        QFile file(QStringLiteral(":/minecraft/runtime/mods.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!QString::fromUtf8(file.readAll()).contains(QChar(0x2014)));
    }

    void everyRoleAndEveryTierIsRepresented()
    {
        const ModTable table = ModTable::builtIn();
        for (ModRole role : allModRoles()) {
            bool found = false;
            for (const ModEntry& entry : table.mods())
                found = found || entry.role == role;
            QVERIFY2(found, qPrintable(modRoleId(role)));
        }
        QSet<int> tiers;
        for (const ModEntry& entry : table.mods())
            tiers.insert(static_cast<int>(entry.tier));
        QCOMPARE(tiers.size(), 3);
    }

    void everyLoaderHasSomethingToOffer()
    {
        const ModTable table = ModTable::builtIn();
        for (Loader loader : { Loader::Fabric, Loader::Quilt, Loader::Forge, Loader::NeoForge }) {
            int count = 0;
            for (const ModEntry& entry : table.mods())
                count += entry.supports(loader) ? 1 : 0;
            QVERIFY2(count >= 8, qPrintable(loaderId(loader)));
        }
    }

    void priorityOrderMatchesWhatTheResolverRelies()
    {
        const ModTable table = ModTable::builtIn();
        auto index = [&](const QString& slug) {
            for (qsizetype i = 0; i < table.mods().size(); ++i) {
                if (table.mods().at(i).slug == slug)
                    return static_cast<int>(i);
            }
            return -1;
        };
        QVERIFY(index(QStringLiteral("sodium")) >= 0);
        QVERIFY(index(QStringLiteral("sodium")) < index(QStringLiteral("embeddium")));
        QVERIFY(index(QStringLiteral("embeddium")) < index(QStringLiteral("rubidium")));
        QVERIFY(index(QStringLiteral("lithium")) < index(QStringLiteral("canary")));
    }

    void conflictListsNeverNameTheEntryItself()
    {
        const ModTable table = ModTable::builtIn();
        for (const ModEntry& entry : table.mods()) {
            QVERIFY2(!entry.conflicts.slugs.contains(entry.slug), qPrintable(entry.slug));
            for (const QString& id : entry.modIds)
                QVERIFY2(!entry.conflicts.modIds.contains(id), qPrintable(entry.slug));
        }
    }

    void everyRendererReplacementExcludesTheOthers()
    {
        const ModTable table = ModTable::builtIn();
        const ModEntry* sodium = table.find(QStringLiteral("sodium"));
        QVERIFY(sodium);
        for (const char* id : { "optifine", "optifabric", "vulkanmod", "embeddium", "rubidium", "canvas" })
            QVERIFY2(sodium->conflicts.modIds.contains(QLatin1String(id)), id);
        const ModEntry* embeddium = table.find(QStringLiteral("embeddium"));
        QVERIFY(embeddium);
        QVERIFY(embeddium->conflicts.modIds.contains(QStringLiteral("sodium")));
        QVERIFY(embeddium->conflicts.modIds.contains(QStringLiteral("optifine")));
    }

    // ---- the table against what was recorded from Modrinth

    void theVerificationRecordIsPresentAndDated()
    {
        const ModVerification verification = ModVerification::builtIn();
        QVERIFY(verification.isValid());
        QVERIFY(QDate::fromString(verification.verifiedOn(), Qt::ISODate).isValid());
        const QJsonObject index =
            QJsonDocument::fromJson(Testing::readFile(Testing::dataPath(QStringLiteral("modrinth/index.json")))).object();
        QCOMPARE(verification.verifiedOn(), index.value(QLatin1String("fetchedOn")).toString());
    }

    void theCheckedGameVersionsAreTheOnesTheBriefAsksFor()
    {
        const ModVerification verification = ModVerification::builtIn();
        for (const char* loader : { "fabric", "quilt", "neoforge" }) {
            const QStringList versions = verification.checkedVersions(QString::fromLatin1(loader));
            QCOMPARE(versions.size(), qsizetype(4));
            QVERIFY(versions.contains(QStringLiteral("1.20.1")));
            QVERIFY(versions.contains(QStringLiteral("1.21.1")));
            // a later 1.21.x and the newest 26.x
            int later121 = 0;
            int yearly = 0;
            for (const QString& version : versions) {
                const McVersion parsed = McVersion::parse(version);
                if (parsed.major() == 1 && parsed.minor() == 21 && parsed.patch() > 1)
                    ++later121;
                if (parsed.isYearly())
                    ++yearly;
            }
            QCOMPARE(later121, 1);
            QCOMPARE(yearly, 1);
        }
        QCOMPARE(verification.checkedVersions(QStringLiteral("forge")),
                 (QStringList{ QStringLiteral("1.16.5"), QStringLiteral("1.18.2"), QStringLiteral("1.19.2"), QStringLiteral("1.20.1") }));
    }

    void everyLoaderTheTableClaimsHasARealBuildSomewhere()
    {
        const ModTable table = ModTable::builtIn();
        const ModVerification verification = ModVerification::builtIn();
        for (const ModEntry& entry : table.mods()) {
            for (Loader loader : entry.loaders) {
                QVERIFY2(!verification.versionsWithBuild(entry.slug, loaderId(loader)).isEmpty(),
                         qPrintable(QStringLiteral("%1 claims %2 but no build was found").arg(entry.slug, loaderId(loader))));
            }
        }
    }

    void noBuildWasFoundForALoaderTheTableDoesNotMention()
    {
        // a mod that has builds the table forgot about is a table that is too timid
        const ModTable table = ModTable::builtIn();
        const ModVerification verification = ModVerification::builtIn();
        for (const ModEntry& entry : table.mods()) {
            for (Loader loader : { Loader::Fabric, Loader::Quilt, Loader::Forge, Loader::NeoForge }) {
                if (entry.supports(loader))
                    continue;
                const QStringList found = verification.versionsWithBuild(entry.slug, loaderId(loader));
                // Quilt and NeoForge on 1.20.1 borrow Fabric and Forge builds, so only complain when the entry does not cover the loader it
                // borrows from
                const bool borrowed = (loader == Loader::Quilt && entry.supports(Loader::Fabric)) ||
                                      (loader == Loader::NeoForge && entry.supports(Loader::Forge));
                // Embeddium also has Fabric builds, left out on purpose: Sodium is the better renderer there
                const bool onPurpose = entry.slug == QLatin1String("embeddium") && (loader == Loader::Fabric || loader == Loader::Quilt);
                if (!found.isEmpty() && !borrowed && !onPurpose)
                    QFAIL(qPrintable(QStringLiteral("%1 has %2 builds (%3) that the table leaves out")
                                         .arg(entry.slug, loaderId(loader), found.join(QLatin1Char(',')))));
            }
        }
    }

    void everyRecordedBuildHasItsFixtureFile()
    {
        const ModVerification verification = ModVerification::builtIn();
        for (const QString& slug : verification.slugs()) {
            for (const QString& loader :
                 { QStringLiteral("fabric"), QStringLiteral("quilt"), QStringLiteral("forge"), QStringLiteral("neoforge") }) {
                for (const QString& version : verification.versionsWithBuild(slug, loader)) {
                    const QStringList ids = compatibleLoaderIds(*loaderFromId(loader), version);
                    const QString file = QStringLiteral("modrinth/version/%1@%2@%3.json").arg(slug, ids.join(QLatin1Char('+')), version);
                    QVERIFY2(QFileInfo::exists(Testing::dataPath(file)), qPrintable(file));
                }
            }
        }
    }

    void theTableAgreesWithModrinthAboutLicenses()
    {
        const ModTable table = ModTable::builtIn();
        for (const ModEntry& entry : table.mods()) {
            const QJsonObject project = projectFixture(entry.slug);
            QVERIFY2(!project.isEmpty(), qPrintable(entry.slug));
            QCOMPARE(entry.license, project.value(QLatin1String("license")).toObject().value(QLatin1String("id")).toString());
        }
    }

    void everyEntryIsAModOnModrinth()
    {
        const ModTable table = ModTable::builtIn();
        for (const ModEntry& entry : table.mods()) {
            const QJsonObject project = projectFixture(entry.slug);
            QCOMPARE(project.value(QLatin1String("slug")).toString(), entry.slug);
            QCOMPARE(project.value(QLatin1String("project_type")).toString(), QStringLiteral("mod"));
        }
    }

    void theBestBuildTypeIsRecorded()
    {
        const ModVerification verification = ModVerification::builtIn();
        QCOMPARE(verification.bestBuild(QStringLiteral("sodium"), QStringLiteral("fabric"), QStringLiteral("1.21.1")),
                 QStringLiteral("release"));
        QVERIFY(verification.bestBuild(QStringLiteral("sodium"), QStringLiteral("forge"), QStringLiteral("1.20.1")).isEmpty());
        QCOMPARE(verification.bestBuild(QStringLiteral("c2me-fabric"), QStringLiteral("fabric"), QStringLiteral("1.21.1")),
                 QStringLiteral("alpha"));
    }

    // ---- reading a table people edit

    void aMinimalEntryIsEnough()
    {
        const ModTable table = ModTable::fromJson(tableWith(goodEntry));
        QVERIFY2(table.isValid(), qPrintable(table.errors().join(QLatin1Char('\n'))));
        QCOMPARE(table.mods().size(), qsizetype(1));
        const ModEntry& entry = table.mods().first();
        QCOMPARE(entry.slug, QStringLiteral("alpha"));
        QCOMPARE(entry.role, ModRole::Renderer);
        QCOMPARE(entry.tier, ModTier::Safe);
        QCOMPARE(entry.loaders, (QList<Loader>{ Loader::Fabric }));
        QVERIFY(!entry.needsShaderPacks && !entry.skipWithShaderPacks && !entry.allowAlpha);
        QVERIFY(!entry.gpu.has_value());
    }

    void everyFieldIsRead()
    {
        const QByteArray full = R"({
            "slug":"beta","name":"Beta","role":"farview","tier":"optional","loaders":["quilt","neoforge","forge"],
            "modIds":["beta","beta2"],"conflicts":{"modIds":["x"],"slugs":["y","z"]},
            "requires":{"*":["lib"],"quilt":["qlib"]},
            "needsShaderPacks":true,"allowAlpha":true,"gpu":"AMD","license":"MIT","licenseNote":"n","notes":"because"})";
        const ModTable table = ModTable::fromJson(tableWith(full));
        QVERIFY2(table.isValid(), qPrintable(table.errors().join(QLatin1Char('\n'))));
        const ModEntry& entry = *table.find(QStringLiteral("beta"));
        QCOMPARE(entry.role, ModRole::FarView);
        QCOMPARE(entry.tier, ModTier::Optional);
        QCOMPARE(entry.loaders.size(), qsizetype(3));
        QCOMPARE(entry.modIds, (QStringList{ QStringLiteral("beta"), QStringLiteral("beta2") }));
        QCOMPARE(entry.conflicts.modIds, QStringList{ QStringLiteral("x") });
        QCOMPARE(entry.conflicts.slugs, (QStringList{ QStringLiteral("y"), QStringLiteral("z") }));
        QCOMPARE(entry.needsFor(Loader::Quilt), (QStringList{ QStringLiteral("lib"), QStringLiteral("qlib") }));
        QCOMPARE(entry.needsFor(Loader::Forge), QStringList{ QStringLiteral("lib") });
        QVERIFY(entry.needsShaderPacks);
        QVERIFY(entry.allowAlpha);
        QCOMPARE(*entry.gpu, GpuVendor::Amd);
        QCOMPARE(entry.license, QStringLiteral("MIT"));
        QCOMPARE(entry.notes, QStringLiteral("because"));
    }

    void problemsAreReportedWithTheEntryAndTheField_data()
    {
        QTest::addColumn<QByteArray>("entry");
        QTest::addColumn<QString>("expected");
        QTest::newRow("no slug") << QByteArray(R"({"name":"x","role":"logic","tier":"safe","loaders":["fabric"]})") << "slug is missing";
        QTest::newRow("unknown role") << QByteArray(R"({"slug":"a","role":"turbo","tier":"safe","loaders":["fabric"]})")
                                      << "role \"turbo\"";
        QTest::newRow("unknown tier") << QByteArray(R"({"slug":"a","role":"logic","tier":"wild","loaders":["fabric"]})") << "tier \"wild\"";
        QTest::newRow("unknown loader") << QByteArray(R"({"slug":"a","role":"logic","tier":"safe","loaders":["liteloader"]})")
                                        << "loader \"liteloader\"";
        QTest::newRow("vanilla is not a loader here")
            << QByteArray(R"({"slug":"a","role":"logic","tier":"safe","loaders":["vanilla"]})") << "loader \"vanilla\"";
        QTest::newRow("no loaders") << QByteArray(R"({"slug":"a","role":"logic","tier":"safe","loaders":[]})") << "loaders is empty";
        QTest::newRow("loaders wrong type") << QByteArray(R"({"slug":"a","role":"logic","tier":"safe","loaders":"fabric"})")
                                            << "loaders must be a list";
        QTest::newRow("modIds wrong type") << QByteArray(R"({"slug":"a","role":"logic","tier":"safe","loaders":["fabric"],"modIds":[1]})")
                                           << "modIds must be a list";
        QTest::newRow("conflicts wrong type")
            << QByteArray(R"({"slug":"a","role":"logic","tier":"safe","loaders":["fabric"],"conflicts":{"slugs":"b"}})")
            << "conflicts.modIds and conflicts.slugs";
        QTest::newRow("conflicts itself")
            << QByteArray(R"({"slug":"a","role":"logic","tier":"safe","loaders":["fabric"],"conflicts":{"slugs":["a"]}})") << "itself";
        QTest::newRow("requires bad key")
            << QByteArray(R"({"slug":"a","role":"logic","tier":"safe","loaders":["fabric"],"requires":{"windows":["b"]}})")
            << "requires.windows";
        QTest::newRow("contradiction")
            << QByteArray(
                   R"({"slug":"a","role":"logic","tier":"safe","loaders":["fabric"],"needsShaderPacks":true,"skipWithShaderPacks":true})")
            << "never be true";
        QTest::newRow("bad gpu") << QByteArray(R"({"slug":"a","role":"logic","tier":"safe","loaders":["fabric"],"gpu":"3dfx"})")
                                 << "gpu \"3dfx\"";
    }
    void problemsAreReportedWithTheEntryAndTheField()
    {
        QFETCH(QByteArray, entry);
        QFETCH(QString, expected);
        const ModTable table = ModTable::fromJson(tableWith(entry));
        QVERIFY(!table.isValid());
        QVERIFY2(table.errors().join(QLatin1Char('\n')).contains(expected), qPrintable(table.errors().join(QLatin1Char('\n'))));
        QVERIFY(table.errors().first().startsWith(QLatin1String("mods[0]")));
        QVERIFY(table.mods().isEmpty());
    }

    void oneBadEntryDoesNotSpoilTheOthers()
    {
        const QByteArray bad = R"({"slug":"broken","role":"nope","tier":"safe","loaders":["fabric"]})";
        const ModTable table = ModTable::fromJson(
            tableWith(goodEntry + "," + bad + "," + QByteArray(R"({"slug":"omega","role":"logic","tier":"more","loaders":["forge"]})")));
        QCOMPARE(table.mods().size(), qsizetype(2));
        QVERIFY(table.find(QStringLiteral("alpha")));
        QVERIFY(table.find(QStringLiteral("omega")));
        QVERIFY(!table.find(QStringLiteral("broken")));
        QCOMPARE(table.errors().size(), qsizetype(1));
        QVERIFY(table.errors().first().startsWith(QLatin1String("mods[1] (broken)")));
    }

    void duplicateSlugsAreRejected()
    {
        const ModTable table = ModTable::fromJson(tableWith(goodEntry + "," + goodEntry));
        QCOMPARE(table.mods().size(), qsizetype(1));
        QVERIFY(table.errors().join(QLatin1Char('\n')).contains(QLatin1String("appears twice")));
    }

    void damagedFilesAreReportedNotCrashedOn_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::addColumn<QString>("expected");
        QTest::newRow("not json") << QByteArray("{ nope") << "not valid JSON";
        QTest::newRow("empty") << QByteArray() << "not valid JSON";
        QTest::newRow("array") << QByteArray("[]") << "not valid JSON";
        QTest::newRow("no schema") << QByteArray(R"({"mods":[]})") << "schema";
        QTest::newRow("future schema") << QByteArray(R"({"schema":2,"mods":[]})") << "schema";
        QTest::newRow("mods missing") << QByteArray(R"({"schema":1})") << "\"mods\" must be a list";
        QTest::newRow("mods not a list") << QByteArray(R"({"schema":1,"mods":{}})") << "\"mods\" must be a list";
    }
    void damagedFilesAreReportedNotCrashedOn()
    {
        QFETCH(QByteArray, json);
        QFETCH(QString, expected);
        const ModTable table = ModTable::fromJson(json);
        QVERIFY(!table.isValid());
        QVERIFY2(table.errors().join(QLatin1Char('\n')).contains(expected), qPrintable(table.errors().join(QLatin1Char('\n'))));
        QVERIFY(table.mods().isEmpty());
    }

    void aTableCanBeReadFromAFile()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("mods.json"));
        QVERIFY(Testing::writeFile(path, tableWith(goodEntry)));
        const ModTable table = ModTable::fromFile(path);
        QVERIFY(table.isValid());
        QCOMPARE(table.mods().size(), qsizetype(1));
        const ModTable missing = ModTable::fromFile(dir.filePath(QStringLiteral("nothing.json")));
        QVERIFY(!missing.isValid());
        QVERIFY(missing.errors().first().contains(QLatin1String("cannot read")));
    }

    void idsAreComparedWithoutDashesOrCase()
    {
        QCOMPARE(ModTable::normalizeId(QStringLiteral("Cloth-Config")), ModTable::normalizeId(QStringLiteral("cloth_config")));
        QCOMPARE(ModTable::normalizeId(QStringLiteral(" Fabric_API ")), QStringLiteral("fabricapi"));
    }

    void aliasesExtendWhatCountsAsHavingAProject()
    {
        const ModTable table = ModTable::fromJson(tableWith(goodEntry, R"("aliases":{"fabric-api":["fabric","Quilted_Fabric_API"]},)"));
        QVERIFY(table.isValid());
        const QStringList forApi = table.satisfiers(QStringLiteral("fabric-api"));
        QVERIFY(forApi.contains(QStringLiteral("fabricapi")));
        QVERIFY(forApi.contains(QStringLiteral("fabric")));
        QVERIFY(forApi.contains(QStringLiteral("quiltedfabricapi")));
        // a table entry answers to its own mod ids too
        QVERIFY(table.satisfiers(QStringLiteral("alpha")).contains(QStringLiteral("alpha")));
        QCOMPARE(table.satisfiers(QStringLiteral("unknown-thing")), QStringList{ QStringLiteral("unknownthing") });
    }

    void aliasesMustBeLists()
    {
        const ModTable table = ModTable::fromJson(tableWith(goodEntry, R"("aliases":{"fabric-api":"fabric"},)"));
        QVERIFY(!table.isValid());
        QVERIFY(table.errors().first().contains(QLatin1String("aliases.fabric-api")));
        QCOMPARE(table.mods().size(), qsizetype(1));
    }

    void roleAndTierIdsRoundTrip()
    {
        for (ModRole role : allModRoles())
            QCOMPARE(*modRoleFromId(modRoleId(role)), role);
        for (ModTier tier : { ModTier::Safe, ModTier::More, ModTier::Optional })
            QCOMPARE(*modTierFromId(modTierId(tier)), tier);
        QVERIFY(!modRoleFromId(QStringLiteral("physics")).has_value());
        QVERIFY(!modTierFromId(QStringLiteral("everything")).has_value());
        QCOMPARE(allModRoles().size(), qsizetype(12));
    }

    void verificationReadsItsOwnFormat()
    {
        const QByteArray json = R"({"verifiedOn":"2026-01-02","minecraft":{"fabric":["1.20.1","1.21.1"]},
            "mods":{"alpha":{"fabric":{"1.21.1":"beta"}},"none":{}}})";
        const ModVerification verification = ModVerification::fromJson(json);
        QVERIFY(verification.isValid());
        QCOMPARE(verification.verifiedOn(), QStringLiteral("2026-01-02"));
        QCOMPARE(verification.bestBuild(QStringLiteral("alpha"), QStringLiteral("fabric"), QStringLiteral("1.21.1")),
                 QStringLiteral("beta"));
        QCOMPARE(verification.versionsWithBuild(QStringLiteral("alpha"), QStringLiteral("fabric")),
                 QStringList{ QStringLiteral("1.21.1") });
        QVERIFY(verification.versionsWithBuild(QStringLiteral("none"), QStringLiteral("fabric")).isEmpty());
        QVERIFY(verification.slugs().contains(QStringLiteral("none")));
        QVERIFY(!ModVerification::fromJson("garbage").isValid());
    }
};

PORTAL_TEST_MAIN(ModTableTest)
#include "RuntimeModTable_test.moc"
