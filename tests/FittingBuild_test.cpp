// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Which build of a mod goes in: the newest that starts beside the mods that are there.
 */
#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include "discover/FittingBuild.h"

using namespace Discovery;
using Runtime::JarSays;
using Runtime::ModSays;

namespace {

JarSays jar(const QString& id, const QString& version, const QList<Runtime::LoaderNeeds::Need>& needs = {}, const QList<Runtime::LoaderNeeds::Need>& breaks = {})
{
    ModSays mod;
    mod.id = id;
    mod.name = id;
    mod.version = version;
    mod.needs = needs;
    mod.breaks = breaks;
    JarSays says;
    says.mods.insert(QStringLiteral("fabric.mod.json"), { mod });
    return says;
}

JarPart part(const QString& id, const QStringList& numbers, bool dependency = false)
{
    JarPart out;
    out.title = id;
    out.dependency = dependency;
    for (const QString& number : numbers)
        out.builds.append({ id + number, number, {}, 0, {} });
    return out;
}

const Runtime::LoaderFacts kFabric{ Runtime::Loader::Fabric, "0.16.10", {}, "1.21.1" };

}  // namespace

class FittingBuildTest : public QObject {
    Q_OBJECT

   private slots:
    void walksBackToOneThatFitsWhatIsThere()
    {
        const QList<Runtime::ModFile> have{ { "sodium.jar", true, jar("sodium", "0.5.11") } };
        const auto look = [](const JarBuild& build) -> std::optional<JarSays> {
            if (build.number == "1.8.1")
                return jar("iris", "1.8.1", { { "sodium", { ">=0.6.1" } } });
            if (build.number == "1.8.0")
                return jar("iris", "1.8.0", { { "sodium", { ">=0.6.0" } } });
            return jar("iris", "1.7.2", { { "sodium", { ">=0.5.11 <0.6" } } });
        };
        const auto choice = fittingBuilds({ part("iris", { "1.8.1", "1.8.0", "1.7.2" }) }, have, kFabric, {}, look);
        QCOMPARE(choice.constFirst().at, 2);
        QCOMPARE(choice.constFirst().note, QString("1.8.1 needs sodium 0.6.1 or newer, so iris 1.7.2 was chosen."));
        // Nothing in the way: the newest, and nothing to say.
        const auto fine = fittingBuilds({ part("iris", { "1.8.1", "1.7.2" }) }, { { "sodium.jar", true, jar("sodium", "0.6.13") } }, kFabric, {}, look);
        QCOMPARE(fine.constFirst().at, 0);
        QVERIFY(fine.constFirst().note.isEmpty());
    }

    void theOneThatWasAskedForStays()
    {
        const auto look = [](const JarBuild& build) -> std::optional<JarSays> {
            return build.id.startsWith("iris") ? jar("iris", build.number, { { "sodium", { "0.6.13" } } }) : jar("sodium", build.number);
        };
        const auto choice = fittingBuilds({ part("iris", { "1.8", "1.7" }), part("sodium", { "0.7.0", "0.6.13", "0.6.12" }, true) }, {}, kFabric, {}, look);
        QCOMPARE(choice.at(0).at, 0);
        QCOMPARE(choice.at(1).at, 1);
    }

    void aModThatIsThereAndRefusesTheNewOne()
    {
        const QList<Runtime::ModFile> have{ { "old.jar", true, jar("old", "1.0", {}, { { "fresh", { ">=2.0" } } }) } };
        const auto look = [](const JarBuild& build) -> std::optional<JarSays> { return jar("fresh", build.number); };
        const auto choice = fittingBuilds({ part("fresh", { "2.1", "2.0", "1.9" }) }, have, kFabric, {}, look);
        QCOMPARE(choice.constFirst().at, 2);
    }

    void withoutAnAnswerTheNewestStays()
    {
        const QList<Runtime::ModFile> have{ { "sodium.jar", true, jar("sodium", "0.5.11") } };
        const auto needy = [](const JarBuild& build) -> std::optional<JarSays> { return jar("iris", build.number, { { "sodium", { ">=0.6.1" } } }); };
        const JarChoice stays = fittingBuilds({ part("iris", { "3", "2", "1" }) }, have, kFabric, {}, needy).constFirst();
        QCOMPARE(stays.at, 0);
        QVERIFY(stays.stops);
        QCOMPARE(stays.note, QString("iris 3 needs sodium 0.6.1 or newer, so the game will not start yet."));
        const auto silent = [](const JarBuild&) -> std::optional<JarSays> { return {}; };
        QCOMPARE(fittingBuilds({ part("iris", { "3", "2", "1" }) }, have, kFabric, {}, silent).constFirst().at, 0);
        // The same mod, about to be replaced, asks for nothing any more.
        JarPart update = part("sodium", { "0.6.0" });
        update.replaces = "sodium.jar";
        const auto fresh = [](const JarBuild& build) -> std::optional<JarSays> { return jar("sodium", build.number); };
        QCOMPARE(fittingBuilds({ update }, have, kFabric, {}, fresh).constFirst().at, 0);
    }

    // Without an address and a size no jar can be looked into, and the newest would always stay.
    void aBuildAsTheSitesListIt()
    {
        const auto file = [](const char* name, int size, bool primary) {
            return QJsonObject{ { "primary", primary }, { "filename", name }, { "url", QStringLiteral("https://cdn.modrinth.com/%1").arg(QLatin1String(name)) }, { "size", size },
                                { "hashes", QJsonObject{ { "sha512", "ab" }, { "sha1", "cd" } } } };
        };
        const QJsonObject modrinth{ { "id", "bAo1Qhte" }, { "project_id", "YL57xq9U" }, { "name", "Iris" }, { "version_number", "1.8.14" }, { "version_type", "release" },
                                    { "game_versions", QJsonArray{ "1.21.1" } }, { "loaders", QJsonArray{ "fabric" } }, { "date_published", "2026-12-10T10:00:00Z" },
                                    { "dependencies", QJsonArray() }, { "files", QJsonArray{ file("iris-sources.jar", 5, false), file("iris.jar", 2901234, true) } } };
        const JarBuild one = jarBuildOf(modrinthVersion(modrinth));
        QCOMPARE(one.url, QString("https://cdn.modrinth.com/iris.jar"));
        QCOMPARE(one.size, 2901234);
        QCOMPARE(one.number, QString("1.8.14"));

        const QJsonObject curseforge{ { "id", 5810000 }, { "modId", 455508 }, { "displayName", "Iris 1.8.14" }, { "fileName", "iris.jar" }, { "releaseType", 1 },
                                      { "fileDate", "2026-12-10T10:00:00Z" }, { "fileLength", 2901234 }, { "downloadUrl", "https://edge.forgecdn.net/files/5810/0/iris.jar" },
                                      { "gameVersions", QJsonArray{ "1.21.1", "Fabric" } }, { "hashes", QJsonArray{ QJsonObject{ { "value", "ab" }, { "algo", 1 } } } },
                                      { "dependencies", QJsonArray() } };
        const JarBuild other = jarBuildOf(curseforgeVersion(curseforge));
        QCOMPARE(other.url, QString("https://edge.forgecdn.net/files/5810/0/iris.jar"));
        QCOMPARE(other.size, 2901234);
    }

    // Asks Modrinth for a real jar. Only when it is told to.
    void aRealJar()
    {
        const QString url = qEnvironmentVariable("PORTAL_JAR_URL");
        if (url.isEmpty())
            QSKIP("PORTAL_JAR_URL names no jar");
        const auto says = lookAtJar({ {}, {}, url, qEnvironmentVariable("PORTAL_JAR_SIZE").toLongLong(), {} });
        QVERIFY(says);
        for (const auto& mods : says->mods) {
            for (const ModSays& mod : mods)
                qInfo() << mod.id << mod.version << mod.needs.size() << "needs";
        }
        QVERIFY(says->complete);
    }
};

QTEST_GUILESS_MAIN(FittingBuildTest)

#include "FittingBuild_test.moc"
