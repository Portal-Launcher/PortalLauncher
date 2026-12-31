// SPDX-License-Identifier: GPL-3.0-only
// Mod updates: the look (batches, the cache, a site that is gone or says to wait,
// a version taken down), what an update brings along, the swap that leaves each
// mod whole whatever fails, holds and skips, undo of a run, a run cut off by a
// close, hiding what an instance has, and one count for every place.
// Every reply here is made up; nothing talks to a real service.
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <functional>

#include "InstanceTask.h"
#include "SafeNames.h"
#include "archive/ArchiveWriter.h"
#include "discover/DiscoverHide.h"
#include "modplatform/PackUpdateChecker.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "updates/UpdateFacts.h"
#include "updates/UpdateSwap.h"

using namespace Updates;

namespace {

QJsonObject modrinthVersion(const QString& project, const QString& id, const QString& number, const QString& sha512, const QString& channel = QStringLiteral("release"),
                            const QString& date = QStringLiteral("2026-11-20T10:00:00Z"), const QJsonArray& deps = {}, const QString& status = QStringLiteral("listed"))
{
    return { { "id", id },
             { "project_id", project },
             { "version_number", number },
             { "name", number },
             { "version_type", channel },
             { "status", status },
             { "date_published", date },
             { "changelog", QStringLiteral("- Fixed a crash") },
             { "game_versions", QJsonArray{ "1.21.1" } },
             { "loaders", QJsonArray{ "fabric" } },
             { "dependencies", deps },
             { "files", QJsonArray{ QJsonObject{ { "primary", true },
                                                 { "filename", project + QLatin1Char('-') + number + QStringLiteral(".jar") },
                                                 { "url", QStringLiteral("http://localhost/cdn/") + id },
                                                 { "size", 1000 },
                                                 { "hashes", QJsonObject{ { "sha512", sha512 }, { "sha1", sha512.left(40) } } } } } } };
}

QJsonObject need(const QString& project, const QString& version = QString(), const QString& kind = QStringLiteral("required"))
{
    return { { "project_id", project }, { "version_id", version.isEmpty() ? QJsonValue() : QJsonValue(version) }, { "dependency_type", kind } };
}

Have have(const QString& key, const QString& versionId, const QString& number, const QString& hash, const QString& title = QString())
{
    Have h;
    h.key = key;
    h.versionId = versionId;
    h.versionNumber = number;
    h.fileName = key + QLatin1Char('-') + number + QStringLiteral(".jar");
    h.hash = hash;
    h.hashFormat = QStringLiteral("sha512");
    h.title = title.isEmpty() ? key : title;
    h.slug = key;
    return h;
}

Discovery::Target fabric()
{
    return { QStringLiteral("1.21.1"), QStringLiteral("fabric") };
}

void write(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

QByteArray read(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Every file under a folder with its bytes, for "nothing changed" checks.
QMap<QString, QByteArray> snapshot(const QString& root)
{
    QMap<QString, QByteArray> out;
    QDir dir(root);
    const QStringList files = dir.entryList(QDir::Files | QDir::Hidden);
    for (const QString& name : files)
        out.insert(name, read(dir.filePath(name)));
    for (const QString& sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden)) {
        const auto inner = snapshot(dir.filePath(sub));
        for (auto it = inner.cbegin(); it != inner.cend(); ++it)
            out.insert(sub + QLatin1Char('/') + it.key(), it.value());
    }
    return out;
}

QString toml(const QString& fileName, const QString& version)
{
    return QStringLiteral("filename = '%1'\nname = 'Thing'\nx-prismlauncher-version-number = '%2'\n").arg(fileName, version);
}

}  // namespace

// Elsewhere on Windows only: to Linux and macOS a "C:" is a folder like any other, in the game's.
#ifdef Q_OS_WIN
static constexpr const char* kElsewhere = "C:/outside.txt";
#else
static constexpr const char* kElsewhere = "/C:/outside.txt";
#endif

class UpdatesTest : public QObject {
    Q_OBJECT

    // A mods folder with two mods and their index entries, and a run that updates both.
    struct Bench {
        QTemporaryDir dir;
        QString mods;
        Journal journal;
        Bench()
        {
            mods = dir.filePath(QStringLiteral("mods"));
            QDir().mkpath(mods + QStringLiteral("/.index"));
            write(mods + QStringLiteral("/sodium-0.6.0.jar"), "old sodium");
            write(mods + QStringLiteral("/lithium-0.13.jar.disabled"), "old lithium");
            write(mods + QStringLiteral("/keep-me.jar"), "untouched");
            write(mods + QStringLiteral("/.index/sodium.pw.toml"), toml(QStringLiteral("sodium-0.6.0.jar"), QStringLiteral("0.6.0")).toUtf8());
            write(mods + QStringLiteral("/.index/lithium.pw.toml"), toml(QStringLiteral("lithium-0.13.jar"), QStringLiteral("0.13")).toUtf8());
            journal.id = QStringLiteral("run-1");
            journal.dir = dir.filePath(QStringLiteral("runs/run-1"));
            journal.instanceId = QStringLiteral("x");
            auto step = [this](const QString& key, const QString& oldName, const QString& newName) {
                SwapStep s;
                s.key = key;
                s.title = key;
                s.folder = mods;
                s.indexDir = mods + QStringLiteral("/.index");
                s.oldName = oldName;
                s.newName = newName;
                s.staged = QDir(journal.newDir()).filePath(newName);
                write(s.staged, "new " + key.toUtf8());
                s.state = QStringLiteral("staged");
                return s;
            };
            journal.steps.append(step(QStringLiteral("sodium"), QStringLiteral("sodium-0.6.0.jar"), QStringLiteral("sodium-0.6.5.jar")));
            journal.steps.append(step(QStringLiteral("lithium"), QStringLiteral("lithium-0.13.jar.disabled"), QStringLiteral("lithium-0.14.jar.disabled")));
            journal.save();
        }
        Home home() const { return { QStringLiteral("x"), dir.path(), { mods } }; }
        // Writes the index entry the way the launcher does: by slug, naming the new file.
        static bool index(const SwapStep& step)
        {
            QFile file(QDir(step.indexDir).filePath(step.key + QStringLiteral(".pw.toml")));
            if (!file.open(QIODevice::WriteOnly))
                return false;
            QString name = step.newName;
            if (name.endsWith(QLatin1String(".disabled")))
                name.chop(9);
            file.write(toml(name, step.toVersion).toUtf8());
            return true;
        }
    };

   private slots:
    // ---- the look ----

    void modrinthIsAskedInBatchesTwoRequestsEach()
    {
        QList<Have> haves;
        for (int i = 0; i < 250; i++)
            haves.append(have(QStringLiteral("p%1").arg(i), QStringLiteral("v%1").arg(i), QStringLiteral("1.0"), QStringLiteral("h%1").arg(i)));
        const QList<Ask> asks = modrinthAsks(haves, fabric(), { QStringLiteral("release") });
        QCOMPARE(asks.size(), 6);
        int asked = 0;
        for (const Ask& ask : asks) {
            QVERIFY(ask.size <= kBatch);
            if (ask.kind == QLatin1String("newest")) {
                asked += ask.size;
                const QJsonObject body = QJsonDocument::fromJson(ask.body).object();
                QCOMPARE(body.value("loaders").toArray().first().toString(), QStringLiteral("fabric"));
                QCOMPARE(body.value("game_versions").toArray().first().toString(), QStringLiteral("1.21.1"));
                QCOMPARE(body.value("version_types").toArray().size(), 1);
                QCOMPARE(ask.path, QStringLiteral("/version_files/update"));
            }
        }
        QCOMPARE(asked, 250);
    }

    void curseforgeIsAskedByProjectThenByFile()
    {
        QList<Have> haves;
        for (int i = 1; i <= 150; i++)
            haves.append(have(QStringLiteral("cf:%1").arg(i), QString::number(1000 + i), QStringLiteral("1"), QStringLiteral("x")));
        haves.append(have(QStringLiteral("modrinthone"), QStringLiteral("v"), QStringLiteral("1"), QStringLiteral("h")));
        const QList<Ask> mods = flameModAsks(haves);
        QCOMPARE(mods.size(), 2);
        QCOMPARE(mods.at(0).size + mods.at(1).size, 150);
        QCOMPARE(modrinthAsks(haves, fabric(), { QStringLiteral("release") }).size(), 2);
        // The same file twice is asked for once.
        QCOMPARE(flameFileAsks({ QStringLiteral("5"), QStringLiteral("5"), QStringLiteral("6") }).constFirst().size, 2);
    }

    void aNewerBuildIsAnOfferAndTheSameOneIsNot()
    {
        QList<Have> haves{ have(QStringLiteral("sodium"), QStringLiteral("a1"), QStringLiteral("0.6.0"), QStringLiteral("aaa")),
                           have(QStringLiteral("lithium"), QStringLiteral("b1"), QStringLiteral("0.13"), QStringLiteral("bbb")) };
        QHash<QString, Build> current{ { QStringLiteral("sodium"), modrinthBuild(modrinthVersion("sodium", "a1", "0.6.0", "aaa", "release", "2026-10-01T00:00:00Z")) },
                                       { QStringLiteral("lithium"), modrinthBuild(modrinthVersion("lithium", "b1", "0.13", "bbb")) } };
        QHash<QString, Build> newest{ { QStringLiteral("sodium"), modrinthBuild(modrinthVersion("sodium", "a2", "0.6.5", "ccc")) },
                                      { QStringLiteral("lithium"), modrinthBuild(modrinthVersion("lithium", "b1", "0.13", "bbb")) } };
        const Found found = settle(haves, current, newest, channelsFrom("[]"), fabric());
        QCOMPARE(found.offers.size(), 1);
        QCOMPARE(found.offers.value("sodium").to.number, QStringLiteral("0.6.5"));
        QCOMPARE(found.offers.value("sodium").from.number, QStringLiteral("0.6.0"));
    }

    void aWithdrawnVersionIsNotOffered()
    {
        QList<Have> haves{ have(QStringLiteral("bobby"), QStringLiteral("a1"), QStringLiteral("5.2.4"), QStringLiteral("aaa")) };
        QHash<QString, Build> newest{ { QStringLiteral("bobby"), modrinthBuild(modrinthVersion("bobby", "a2", "5.2.5", "bbb", "release", "2026-11-20T10:00:00Z", {}, "archived")) } };
        const Found found = settle(haves, {}, newest, channelsFrom("[]"), fabric());
        QVERIFY(found.offers.isEmpty());
        QCOMPARE(found.withdrawn, QStringList{ "bobby" });
        // CurseForge says it with a file status.
        const Build gone = flameBuild(QJsonObject{ { "id", 7 }, { "modId", 3 }, { "fileStatus", 8 }, { "isAvailable", false }, { "displayName", "x.jar" } });
        QVERIFY(!gone.listed());
    }

    void channelsAreHonoured()
    {
        QCOMPARE(channelsFrom("[\"release\"]"), QStringList{ "release" });
        QCOMPARE(channelsFrom("[]").size(), 3);
        QList<Have> haves{ have(QStringLiteral("continuity"), QStringLiteral("a1"), QStringLiteral("3.0.0"), QStringLiteral("aaa")) };
        QHash<QString, Build> newest{ { QStringLiteral("continuity"), modrinthBuild(modrinthVersion("continuity", "a2", "3.0.1-beta.1", "bbb", "beta")) } };
        QVERIFY(settle(haves, {}, newest, channelsFrom("[\"release\"]"), fabric()).offers.isEmpty());
        QCOMPARE(settle(haves, {}, newest, channelsFrom("[\"release\",\"beta\"]"), fabric()).offers.size(), 1);
    }

    void curseforgeNewestFitsGameLoaderAndChannel()
    {
        const QJsonObject mod{ { "id", 238222 },
                               { "latestFilesIndexes", QJsonArray{ QJsonObject{ { "gameVersion", "1.20.1" }, { "fileId", 500 }, { "releaseType", 1 }, { "modLoader", 1 } },
                                                                   QJsonObject{ { "gameVersion", "1.20.1" }, { "fileId", 600 }, { "releaseType", 2 }, { "modLoader", 1 } },
                                                                   QJsonObject{ { "gameVersion", "1.21.1" }, { "fileId", 900 }, { "releaseType", 1 }, { "modLoader", 1 } },
                                                                   QJsonObject{ { "gameVersion", "1.20.1" }, { "fileId", 800 }, { "releaseType", 1 }, { "modLoader", 4 } } } } };
        const QByteArray body = QJsonDocument(QJsonObject{ { "data", QJsonArray{ mod } } }).toJson();
        const Discovery::Target forge{ QStringLiteral("1.20.1"), QStringLiteral("forge") };
        QCOMPARE(flameNewest(body, forge, { QStringLiteral("release") }).value("cf:238222"), QStringLiteral("500"));
        QCOMPARE(flameNewest(body, forge, channelsFrom("[]")).value("cf:238222"), QStringLiteral("600"));
    }

    // The one rule for "this pack has an update", for the notices and for Discover.
    void aPackIsOnlyUpdatedToWhatIsNewer()
    {
        using ModPlatform::IndexedVersionTypeValue;
        auto build = [](const QString& id, const QString& name, IndexedVersionTypeValue channel, const QString& day, const QStringList& games) {
            ModPlatform::IndexedVersion version;
            version.fileId = id;
            version.version = QStringLiteral("Pack ") + name;
            version.versionNumber = name;
            version.versionType = channel;
            version.date = day + QStringLiteral("T12:00:00Z");
            version.mcVersion = games;
            return version;
        };
        const QStringList game{ "1.21.1" };
        const PackRuns here{ "1.21.1", { ModLoaderType::Fabric } };
        const QVector<ModPlatform::IndexedVersion> versions{
            build("60", "6.0-beta", IndexedVersionTypeValue::Beta, "2026-05-01", game),
            build("59", "5.9", IndexedVersionTypeValue::Release, "2026-04-01", game),
            build("58", "5.8", IndexedVersionTypeValue::Release, "2026-03-01", game),
            build("50", "5.0-beta", IndexedVersionTypeValue::Beta, "2026-02-01", game),
        };
        // A release does not go to a beta, and a beta does not go back to the release before it.
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "59", "5.9", here), -1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "60", "6.0-beta", here), -1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "58", "5.8", here), 1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "50", "5.0-beta", here), 0);
        // Without its id a Modrinth pack is known by its name or its number; what is not listed is left alone.
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", QString(), "Pack 5.8", here), 1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "wrong", "5.8", here), 1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "wrong", "mine", here), -1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", QString(), QString(), here), -1);
        QCOMPARE(PackUpdateChecker::newerVersion({}, "modrinth", "59", "5.9", here), -1);
        // CurseForge lists only its newest files: a lower number than all of them is an older one.
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "flame", "12", "1.2", here), 1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "flame", "55", "5.5", here), -1);
        // Then only the instance says what it runs, and without that nothing is offered.
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "flame", "12", "1.2", {}), -1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "flame", "12", "1.2", { "1.21.10", { ModLoaderType::Fabric } }), -1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "flame", "12", "1.2", { "1.20.1", { ModLoaderType::Fabric } }), 1);
    }

    // One pack often comes for several loaders, each as a version of its own.
    void aPackStaysOnItsLoader()
    {
        auto build = [](const QString& id, const QString& day, const QSet<ModLoaderType>& loaders) {
            ModPlatform::IndexedVersion version;
            version.fileId = id;
            version.version = id;
            version.versionType = ModPlatform::IndexedVersionTypeValue::Release;
            version.date = day + QStringLiteral("T12:00:00Z");
            version.mcVersion = QStringList{ "1.21.11" };
            version.loaders = loaders;
            return version;
        };
        const PackRuns neoforge{ "1.21.11", { ModLoaderType::NeoForge } };
        const PackRuns fabric{ "1.21.11", { ModLoaderType::Fabric } };
        const QVector<ModPlatform::IndexedVersion> versions{
            build("90", "2026-06-01", { ModLoaderType::Fabric }),
            build("80", "2026-05-01", { ModLoaderType::NeoForge }),
            build("70", "2026-04-01", { ModLoaderType::NeoForge }),
            build("60", "2026-03-01", { ModLoaderType::Fabric, ModLoaderType::NeoForge }),
            build("50", "2026-02-01", {}),
        };
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "80", QString(), neoforge), -1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "70", QString(), neoforge), 1);
        // Not known from the instance either way: the version says it.
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "70", QString(), {}), 1);
        // Where the version is for both, or does not say, the instance does.
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "60", QString(), neoforge), 1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "60", QString(), fabric), 0);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "50", QString(), neoforge), 1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "flame", "12", QString(), neoforge), 1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "flame", "12", QString(), fabric), 0);
    }

    void aPackStaysOnItsMinecraftWhereItCan()
    {
        using ModPlatform::IndexedVersionTypeValue;
        auto build = [](const QString& id, const QString& day, const QStringList& games) {
            ModPlatform::IndexedVersion version;
            version.fileId = id;
            version.version = id;
            version.versionType = IndexedVersionTypeValue::Release;
            version.date = day + QStringLiteral("T12:00:00Z");
            version.mcVersion = games;
            return version;
        };
        const PackRuns here{ "1.21.1", { ModLoaderType::Fabric } };
        const QVector<ModPlatform::IndexedVersion> versions{
            build("fix for the old one", "2026-05-01", { "1.20.1" }),
            build("new game", "2026-04-01", { "1.21.10" }),
            build("newest here", "2026-03-01", { "1.21.1" }),
            build("first here", "2026-02-01", { "1.21", "1.21.1" }),
        };
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "first here", QString(), here), 2);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "newest here", QString(), here), 1);
        QCOMPARE(PackUpdateChecker::newerVersion(versions, "modrinth", "new game", QString(), here), -1);
    }

    // NeoForge for 1.20.1 was still Forge under another name, and most mods for it are only marked for Forge.
    void neoForgeOnTheFirstVersionTakesForgesBuilds()
    {
        QCOMPARE(loadersThatRun("neoforge", "1.20.1").join(' '), QStringLiteral("neoforge forge"));
        QCOMPARE(loadersThatRun("neoforge", "1.21.1").join(' '), QStringLiteral("neoforge"));
        QCOMPARE(loadersThatRun("quilt", "1.20.1").join(' '), QStringLiteral("quilt fabric"));
        QCOMPARE(loadersThatRun("forge", "1.20.1").join(' '), QStringLiteral("forge"));
        QVERIFY(loadersThatRun("", "1.20.1").isEmpty());

        const QJsonObject mod{ { "id", 238222 },
                               { "latestFilesIndexes", QJsonArray{ QJsonObject{ { "gameVersion", "1.20.1" }, { "fileId", 500 }, { "releaseType", 1 }, { "modLoader", 1 } },
                                                                   QJsonObject{ { "gameVersion", "1.21.1" }, { "fileId", 900 }, { "releaseType", 1 }, { "modLoader", 1 } } } } };
        const QByteArray body = QJsonDocument(QJsonObject{ { "data", QJsonArray{ mod } } }).toJson();
        QCOMPARE(flameNewest(body, { QStringLiteral("1.20.1"), QStringLiteral("neoforge") }, channelsFrom("[]")).value("cf:238222"), QStringLiteral("500"));
        QVERIFY(flameNewest(body, { QStringLiteral("1.21.1"), QStringLiteral("neoforge") }, channelsFrom("[]")).isEmpty());

        // The same version for Forge, sent up after the one for NeoForge that is here, is no update. The next version is.
        const QList<Have> haves{ have("jei", "v1", "15.3-neoforge", "h1") };
        auto build = [](const QString& id, const QString& number, const QString& loader, const QString& date) {
            QJsonObject version = modrinthVersion("jei", id, number, id, "release", date);
            version.insert("loaders", QJsonArray{ loader });
            return modrinthBuild(version);
        };
        const QHash<QString, Build> current{ { "jei", build("v1", "15.3-neoforge", "neoforge", "2026-10-01T10:00:00Z") } };
        const Discovery::Target target{ QStringLiteral("1.20.1"), QStringLiteral("neoforge") };
        QVERIFY(settle(haves, current, { { "jei", build("v2", "15.3-forge", "forge", "2026-10-01T10:05:00Z") } }, channelsFrom("[]"), target).offers.isEmpty());
        QVERIFY(settle(haves, current, { { "jei", build("v3", "15.4-forge", "forge", "2026-10-02T10:00:00Z") } }, channelsFrom("[]"), target).offers.contains("jei"));
    }

    void curseforgeVersionsAreReadOutOfFileNames()
    {
        QCOMPARE(flameVersionNumber("create-forge-1.20.1-0.5.1.j", { "1.20.1" }), QStringLiteral("0.5.1.j"));
        QCOMPARE(flameVersionNumber("jei-1.20.1-forge-15.3.0.4", { "1.20.1" }), QStringLiteral("15.3.0.4"));
        QCOMPARE(flameVersionNumber("Waystones 14.1.6", {}), QStringLiteral("14.1.6"));
        QCOMPARE(flameVersionNumber("Supplementaries", { "1.20.1" }), QStringLiteral("Supplementaries"));
        QCOMPARE(flameBuild(QJsonObject{ { "id", 1 }, { "modId", 2 }, { "displayName", "balm-forge-1.20.1-7.3.10.jar" }, { "gameVersions", QJsonArray{ "1.20.1", "Forge" } } }).number,
                 QStringLiteral("7.3.10"));
    }

    void aBrowserOnlyFileIsKnownAsOne()
    {
        const Build blocked = flameBuild(QJsonObject{ { "id", 9 }, { "modId", 4 }, { "fileStatus", 4 }, { "displayName", "s.jar" }, { "fileName", "s.jar" }, { "downloadUrl", QJsonValue() } });
        QVERIFY(blocked.browserOnly());
        QVERIFY(blocked.listed());
    }

    void aBrowserOnlyFilesPageIsTheOneItsKindHas()
    {
        const Build flame = flameBuild(QJsonObject{ { "id", 9 }, { "modId", 4 }, { "displayName", "s.zip" }, { "fileName", "s.zip" }, { "downloadUrl", QJsonValue() } });
        const QString site = QStringLiteral("https://www.curseforge.com/minecraft/");
        QCOMPARE(filePage(flame, "mod", {}, "jei"), site + "mc-mods/jei/files/9");
        QCOMPARE(filePage(flame, "resourcepack", {}, "faithful-32x"), site + "texture-packs/faithful-32x/files/9");
        // The updates call a shader one thing and the instance's page another.
        QCOMPARE(filePage(flame, "shader", {}, "bsl"), site + "shaders/bsl/files/9");
        QCOMPARE(filePage(flame, "shaderpack", {}, "bsl"), site + "shaders/bsl/files/9");
        QCOMPARE(filePage(flame, "datapack", {}, "terralith"), site + "data-packs/terralith/files/9");
        // A run from before the kind was written down has the folder to tell it by.
        QCOMPARE(filePage(flame, {}, "C:/x/minecraft/shaderpacks", "bsl"), site + "shaders/bsl/files/9");
        QCOMPARE(filePage(flame, {}, "C:/x/minecraft/mods", "jei"), site + "mc-mods/jei/files/9");
        // A library nobody has named yet: its number leads there too.
        QCOMPARE(filePage(flame, "mod", {}, "cf:4"), QStringLiteral("https://www.curseforge.com/projects/4"));
        QCOMPARE(filePage(modrinthBuild(modrinthVersion("AANobbMI", "v1", "1", "h")), "mod", {}, {}), QStringLiteral("https://modrinth.com/mod/AANobbMI/version/v1"));
    }

    void theCacheRoundTripsAndKnowsWhenFilesChanged()
    {
        QList<Have> haves{ have(QStringLiteral("sodium"), QStringLiteral("a1"), QStringLiteral("0.6.0"), QStringLiteral("aaa")) };
        Saved saved;
        saved.fingerprint = fingerprint(haves, fabric(), channelsFrom("[]"));
        saved.checkedAt = 1234;
        Offer offer;
        offer.have = haves.first();
        offer.to = modrinthBuild(modrinthVersion("sodium", "a2", "0.6.5", "ccc"));
        saved.found.offers.insert("sodium", offer);
        Saved back;
        QVERIFY(readSaved(writeSaved(saved), &back));
        QCOMPARE(back.checkedAt, 1234);
        QCOMPARE(back.found.offers.value("sodium").to.number, QStringLiteral("0.6.5"));
        QCOMPARE(back.found.offers.value("sodium").to.url, offer.to.url);
        QCOMPARE(back.fingerprint, saved.fingerprint);
        // Same files in another order: the same fingerprint. One file changed, or another channel: not.
        QList<Have> more = haves;
        more.append(have(QStringLiteral("lithium"), QStringLiteral("b1"), QStringLiteral("1"), QStringLiteral("bbb")));
        QList<Have> reversed{ more.at(1), more.at(0) };
        QCOMPARE(fingerprint(more, fabric(), channelsFrom("[]")), fingerprint(reversed, fabric(), channelsFrom("[]")));
        QVERIFY(fingerprint(more, fabric(), channelsFrom("[]")) != fingerprint(haves, fabric(), channelsFrom("[]")));
        QVERIFY(fingerprint(haves, fabric(), channelsFrom("[\"release\"]")) != saved.fingerprint);
    }

    void anAnswerStandsForAsLongAsThePersonWants()
    {
        const qint64 hour = 3600 * 1000;
        const qint64 now = 1000 * hour;
        QVERIFY(stillFresh(now - 5 * hour, now, 6, now - hour));
        QVERIFY(!stillFresh(now - 7 * hour, now, 6, now - hour));
        QVERIFY(!stillFresh(0, now, 6, 0));
        // Only when Portal starts: an answer from before this start is asked for again, one from after it stands.
        QVERIFY(!stillFresh(now - 2 * hour, now, 0, now - hour));
        QVERIFY(stillFresh(now - hour / 2, now, 0, now - hour));
        // Not even then: it stands until the person asks.
        QVERIFY(stillFresh(now - 900 * hour, now, 0, 0));
    }

    void offlineAndThrottlingBackOff()
    {
        Backoff backoff;
        backoff.failed(QStringLiteral("offline"), 0, 0);
        QVERIFY(backoff.waiting(59000));
        QVERIFY(!backoff.waiting(60000));
        backoff.failed(QStringLiteral("offline"), 0, 60000);
        QCOMPARE(backoff.until(), 60000 + 120000);
        // Many in a row stop at the cap rather than growing without end.
        for (int i = 0; i < 20; i++)
            backoff.failed(QStringLiteral("offline"), 0, 0);
        QCOMPARE(backoff.until(), 1800 * 1000);
        backoff.succeeded();
        QVERIFY(!backoff.waiting(0));

        // A site that says when to come back is believed, and never asked sooner than half a minute.
        Backoff throttled;
        throttled.failed(QStringLiteral("rateLimited"), 90, 0);
        QCOMPARE(throttled.until(), 90 * 1000);
        QCOMPARE(throttled.problem(), QStringLiteral("rateLimited"));
        Backoff impatient;
        impatient.failed(QStringLiteral("rateLimited"), 2, 0);
        QCOMPARE(impatient.until(), 30 * 1000);
        impatient.failed(QStringLiteral("rateLimited"), 2, 0);
        QCOMPARE(impatient.until(), 60 * 1000);
    }

    // ---- the plan ----

    void anUpdateSaysWhatItBringsAndWhatItDrops()
    {
        PlanInput input;
        input.target = fabric();
        input.haves = { have("zoomify", "z1", "2.13", "z"), have("ipn", "i1", "2.0", "i"), have("libipn", "l1", "6", "l"), have("flk", "f1", "1.12", "f"),
                        have("other", "o1", "1", "o") };
        input.current.insert("ipn", modrinthBuild(modrinthVersion("ipn", "i1", "2.0", "i", "release", "2026-01-01T00:00:00Z", { need("libipn"), need("flk") })));
        input.current.insert("other", modrinthBuild(modrinthVersion("other", "o1", "1", "o")));
        Offer zoom;
        zoom.have = input.haves.at(0);
        zoom.to = modrinthBuild(modrinthVersion("zoomify", "z2", "2.14", "zz", "release", "2026-11-20T10:00:00Z", { need("yacl") }));
        Offer ipn;
        ipn.have = input.haves.at(1);
        ipn.to = modrinthBuild(modrinthVersion("ipn", "i2", "2.1", "ii", "release", "2026-11-20T10:00:00Z", { need("libipn") }));
        input.offers = { { "zoomify", zoom }, { "ipn", ipn } };
        input.chosen = { "zoomify", "ipn" };
        input.titleOf = [](const QString& key) { return key == QLatin1String("yacl") ? QStringLiteral("YetAnotherConfigLib") : key; };
        const Plan made = plan(input);
        QCOMPARE(made.rows.size(), 2);
        QCOMPARE(made.adds, QStringList{ "yacl" });
        QCOMPARE(made.drops, QStringList{ "flk" });
        QCOMPARE(made.risky, 0);

        // With "Install what a mod needs" off nothing is promised, and what will be missing is said beforehand.
        PlanInput alone = input;
        alone.bringsNeeds = false;
        const Plan left = plan(alone);
        QVERIFY(left.adds.isEmpty());
        // The rows go by name, so zoomify is the last one.
        QCOMPARE(left.rows.last().key, QString("zoomify"));
        QCOMPARE(left.rows.last().risks.size(), 1);
        QVERIFY(left.rows.last().risks.first().text.contains("YetAnotherConfigLib"));

        // Something else still needing the old library keeps it from being "no longer needed".
        input.current.insert("other", modrinthBuild(modrinthVersion("other", "o1", "1", "o", "release", "2026-01-01T00:00:00Z", { need("flk") })));
        QVERIFY(plan(input).drops.isEmpty());
    }

    // Switching on what somebody switched off is said beforehand, and only done for what the version there now does not need.
    void aNeededLibraryThatIsSwitchedOffIsNamed()
    {
        PlanInput input;
        input.target = fabric();
        input.haves = { have("zoomify", "z1", "2.13", "z"), have("yacl", "y1", "3.6", "y", "YetAnotherConfigLib") };
        input.haves[1].disabled = true;
        Offer zoom;
        zoom.have = input.haves.at(0);
        zoom.to = modrinthBuild(modrinthVersion("zoomify", "z2", "2.14", "zz", "release", "2026-11-20T10:00:00Z", { need("yacl") }));
        input.offers = { { "zoomify", zoom } };
        input.chosen = { "zoomify" };
        const Plan made = plan(input);
        QVERIFY(made.adds.isEmpty());
        QCOMPARE(made.risky, 1);
        QCOMPARE(made.rows.first().risks.first().kind, QStringLiteral("needsOff"));
        QVERIFY(made.rows.first().risks.first().text.contains("YetAnotherConfigLib"));

        input.current.insert("zoomify", modrinthBuild(modrinthVersion("zoomify", "z1", "2.13", "z", "release", "2026-01-01T00:00:00Z", { need("yacl") })));
        QCOMPARE(plan(input).risky, 0);
        QVERIFY(needsOneOf(input.current.value("zoomify"), { "yacl" }));
        QVERIFY(!needsOneOf(input.current.value("zoomify"), { "flk" }));

        // A mod that is off itself starts nothing.
        input.current.clear();
        input.offers["zoomify"].have.disabled = true;
        QCOMPARE(plan(input).risky, 0);
    }

    void anotherModNeedingTheOldVersionIsARisk()
    {
        PlanInput input;
        input.target = fabric();
        input.haves = { have("sodium", "s1", "0.6.0", "s"), have("indium", "n1", "1.0", "n") };
        input.current.insert("indium", modrinthBuild(modrinthVersion("indium", "n1", "1.0", "n", "release", "2026-01-01T00:00:00Z", { need("sodium", "s1") })));
        Offer sodium;
        sodium.have = input.haves.at(0);
        sodium.to = modrinthBuild(modrinthVersion("sodium", "s2", "0.6.5", "ss"));
        input.offers = { { "sodium", sodium } };
        input.chosen = { "sodium" };
        input.titleOf = [](const QString& key) { return key == QLatin1String("indium") ? QStringLiteral("Indium") : key; };
        const Plan made = plan(input);
        QCOMPARE(made.risky, 1);
        QCOMPARE(made.rows.first().risks.first().kind, QStringLiteral("needsOld"));
        QVERIFY(made.rows.first().risks.first().text.contains("Indium"));
    }

    void aPackSetModAndABrowserFileAreRisks()
    {
        PlanInput input;
        input.target = fabric();
        Have packed = have("lithium", "l1", "0.13", "l");
        packed.origin = QStringLiteral("pack");
        input.haves = { packed, have("cf:4", "100", "2.8", "x") };
        Offer lithium;
        lithium.have = packed;
        lithium.to = modrinthBuild(modrinthVersion("lithium", "l2", "0.14", "ll"));
        Offer supp;
        supp.have = input.haves.at(1);
        supp.to = flameBuild(QJsonObject{ { "id", 200 }, { "modId", 4 }, { "fileStatus", 4 }, { "displayName", "supp.jar" }, { "fileName", "supp.jar" },
                                           { "gameVersions", QJsonArray{ "1.21.1", "Fabric" } } });
        input.offers = { { "lithium", lithium }, { "cf:4", supp } };
        input.chosen = { "lithium", "cf:4" };
        input.packManaged = true;
        const Plan made = plan(input);
        QCOMPARE(made.risky, 2);
        QCOMPARE(made.browser, 1);
        QStringList kinds;
        for (const PlanRow& row : made.rows) {
            for (const Risk& risk : row.risks)
                kinds.append(risk.kind);
        }
        QVERIFY(kinds.contains("pack"));
        QVERIFY(kinds.contains("browser"));
        // Outside a pack-made instance the same mod is nobody's to set.
        input.packManaged = false;
        QCOMPARE(plan(input).risky, 1);
    }

    void aBuildForAnotherGameVersionIsARisk()
    {
        PlanInput input;
        input.target = fabric();
        input.haves = { have("debugify", "d1", "1", "d") };
        QJsonObject newer = modrinthVersion("debugify", "d2", "2", "dd");
        newer.insert("game_versions", QJsonArray{ "1.21.4" });
        Offer offer;
        offer.have = input.haves.first();
        offer.to = modrinthBuild(newer);
        input.offers = { { "debugify", offer } };
        input.chosen = { "debugify" };
        QCOMPARE(plan(input).rows.first().risks.first().kind, QStringLiteral("game"));
    }

    // ---- holds, skips and one count everywhere ----

    void heldAndSkippedUpdatesAreNotCountedAndRowsAgree()
    {
        QHash<QString, Offer> offers;
        auto add = [&offers](const QString& key, const QString& origin = QString()) {
            Offer offer;
            offer.have = have(key, key + "1", "1", key);
            offer.have.origin = origin;
            offer.to = modrinthBuild(modrinthVersion(key, key + "2", "2", key + key));
            offers.insert(key, offer);
        };
        add("a");
        add("b");
        add("c");
        add("d", "pack");
        Choices choices;
        choices.skips.insert(pinKey("c"), "c2");
        choices.reasons.insert(pinKey("b"), { QStringLiteral("Breaks my waypoints"), 5 });
        const QSet<QString> pins{ pinKey("b") };
        const Tally inPack = tally(offers, [&pins](const QString& key) { return pins.contains(key); }, choices, true);
        QCOMPARE(inPack.counted, QStringList{ "a" });
        QCOMPARE(inPack.held, 1);
        QCOMPARE(inPack.skipped, 1);
        QCOMPARE(inPack.packSet, 1);
        // The instance's rows: a row shows a newer version unless skipped or pack-set; a held row
        // says what it is held from but is not counted. The rows' count is then the same number.
        int rowsCounted = 0;
        for (auto it = inPack.rowVersions.cbegin(); it != inPack.rowVersions.cend(); ++it)
            rowsCounted += pins.contains(pinKey(it.key())) ? 0 : 1;
        QCOMPARE(rowsCounted, inPack.counted.size());
        // A newer version than the one skipped is offered again.
        offers["c"].to = modrinthBuild(modrinthVersion("c", "c3", "3", "ccc"));
        QCOMPARE(tally(offers, [&pins](const QString& key) { return pins.contains(key); }, choices, false).counted, (QStringList{ "a", "c", "d" }));

        const Choices back = Choices::parse(choices.write());
        QCOMPARE(back.skips.value(pinKey("c")), QStringLiteral("c2"));
        QCOMPARE(back.reasons.value(pinKey("b")).text, QStringLiteral("Breaks my waypoints"));
        QCOMPARE(pinKey("cf:12"), QStringLiteral("curseforge:12"));
        QCOMPARE(pinKey("AANobbMI"), QStringLiteral("modrinth:AANobbMI"));
    }

    void aVersionThatCrashedStaysOut()
    {
        const WentOut sodium{ "AANobbMI", "s2", "mc1.21.1-0.6.2-fabric", "sodium-fabric-0.6.2+mc1.21.1.jar", 100 };
        const WentOut iris{ "YL57xq9U", "i2", "1.8.1+1.21.1-fabric", "iris-fabric-1.8.1+mc1.21.1.jar", 100 };
        const WentOut later{ "P7dR8mSH", "f9", "0.116.1+1.21.1", "fabric-api-0.116.1+1.21.1.jar", 900 };
        const WentOut byHand{ "", "", "2.0", "my-own-2.0.jar", 0 };

        // The mod the crash names is the only one that is left out.
        Choices named;
        QCOMPARE(leaveOutAfterCrash(named, { sodium, iris, later, byHand }, "sodium-fabric-0.6.2+mc1.21.1.jar", 500), 1);
        QCOMPARE(named.skips.value(pinKey("AANobbMI")), QStringLiteral("s2"));
        QVERIFY(!named.skips.contains(pinKey("YL57xq9U")));
        QCOMPARE(named.crashes.value(pinKey("AANobbMI")).of, 1);

        // Nobody is named: all that were there are, and each says it is one of them.
        Choices unnamed;
        QCOMPARE(leaveOutAfterCrash(unnamed, { sodium, iris, later, byHand }, QString(), 500), 2);
        QCOMPARE(unnamed.crashes.value(pinKey("YL57xq9U")).of, 2);
        QVERIFY(!unnamed.skips.contains(pinKey("P7dR8mSH")));
        QCOMPARE(Choices::parse(unnamed.write()).crashes, unnamed.crashes);
        QVERIFY(!Choices().write().contains("crashes"));
    }

    // ---- putting files in place ----

    void aRemovedModsUpdateIsNotCountedUntilItIsBack()
    {
        QList<Have> haves{ have("sodium", "v1", "0.6.0", "h1"), have("lithium", "v2", "0.13", "h2") };
        QHash<QString, Offer> offers;
        for (const Have& one : std::as_const(haves)) {
            Offer offer;
            offer.have = one;
            offer.to = modrinthBuild(modrinthVersion(one.key, "newer", "9.9", "hash"));
            offers.insert(one.key, offer);
        }
        QCOMPARE(offersHere(offers, haves).size(), 2);
        // Switched off since: still an update, for the file as it is now.
        haves[1].disabled = true;
        QVERIFY(offersHere(offers, haves).value("lithium").have.disabled);
        // Removed, and another version put in by hand: neither has this update.
        const Have gone = haves.takeFirst();
        haves[0].versionId = QStringLiteral("v3");
        QVERIFY(offersHere(offers, haves).isEmpty());
        haves.append(gone);
        QCOMPARE(QStringList(offersHere(offers, haves).keys()).join(' '), QStringLiteral("sodium"));
    }

    void aRunPutsEveryModInPlace()
    {
        Bench bench;
        const FileOps ops = FileOps::real(Bench::index);
        QCOMPARE(swapOne(bench.journal, 0, ops), FileProblem::None);
        QCOMPARE(swapOne(bench.journal, 1, ops), FileProblem::None);
        const QDir mods(bench.mods);
        QVERIFY(mods.exists("sodium-0.6.5.jar"));
        QVERIFY(!mods.exists("sodium-0.6.0.jar"));
        // A mod that was off stays off.
        QVERIFY(mods.exists("lithium-0.14.jar.disabled"));
        QCOMPARE(read(mods.filePath("keep-me.jar")), QByteArray("untouched"));
        QCOMPARE(bench.journal.doneCount(), 2);
        QVERIFY(read(mods.filePath(".index/sodium.pw.toml")).contains("sodium-0.6.5.jar"));
    }

    void eachStepThatFailsLeavesTheModAsItWas_data()
    {
        QTest::addColumn<QString>("where");
        QTest::addColumn<int>("problem");
        QTest::newRow("saving the old index entry") << "copy" << int(FileProblem::DiskFull);
        QTest::newRow("setting the old file aside") << "moveOld" << int(FileProblem::InUse);
        QTest::newRow("putting the new file in") << "moveNew" << int(FileProblem::NoPermission);
        QTest::newRow("writing the new index entry") << "index" << int(FileProblem::Other);
    }

    void eachStepThatFailsLeavesTheModAsItWas()
    {
        QFETCH(QString, where);
        QFETCH(int, problem);
        Bench bench;
        const auto before = snapshot(bench.mods);
        FileOps ops = FileOps::real(Bench::index);
        const FileOps real = ops;
        const QString staged = bench.journal.steps.at(0).staged;
        ops.copy = [real, where, problem](const QString& from, const QString& to) {
            if (where == QLatin1String("copy") && from.endsWith("sodium.pw.toml"))
                return FileProblem(problem);
            return real.copy(from, to);
        };
        ops.move = [real, where, problem, staged](const QString& from, const QString& to) {
            if (where == QLatin1String("moveOld") && from.endsWith("sodium-0.6.0.jar") && to.contains("/kept/"))
                return FileProblem(problem);
            if (where == QLatin1String("moveNew") && from == staged)
                return FileProblem(problem);
            return real.move(from, to);
        };
        ops.index = [where](const SwapStep& step) { return where == QLatin1String("index") ? false : Bench::index(step); };

        QCOMPARE(int(swapOne(bench.journal, 0, ops)), problem);
        QCOMPARE(snapshot(bench.mods), before);
        QCOMPARE(bench.journal.steps.at(0).problem, problemWord(FileProblem(problem)));
        // The fetched file is still there, so trying again does not fetch it again.
        QVERIFY(QFileInfo::exists(staged));
        QCOMPARE(bench.journal.steps.at(0).state, QStringLiteral("staged"));
        // And the other mod of the run goes through as if nothing happened.
        QCOMPARE(swapOne(bench.journal, 1, FileOps::real(Bench::index)), FileProblem::None);
        QVERIFY(QDir(bench.mods).exists("sodium-0.6.0.jar"));
    }

    void aWholeRunIsUndone()
    {
        Bench bench;
        const auto before = snapshot(bench.mods);
        const FileOps ops = FileOps::real(Bench::index);
        QCOMPARE(swapOne(bench.journal, 0, ops), FileProblem::None);
        QCOMPARE(swapOne(bench.journal, 1, ops), FileProblem::None);
        QVERIFY(snapshot(bench.mods) != before);
        // From the journal on disk, as a later start of the launcher would.
        std::optional<Journal> loaded = Journal::load(bench.journal.dir, bench.home());
        QVERIFY(loaded.has_value());
        QStringList problems;
        QVERIFY(undo(*loaded, ops, &problems));
        QVERIFY(problems.isEmpty());
        QCOMPARE(snapshot(bench.mods), before);
        QCOMPARE(Journal::load(bench.journal.dir, bench.home())->state, QStringLiteral("undone"));
    }

    // Two updates of one mod, and the first is taken back: the old file must not land beside the newest one.
    void undoLeavesAModThatWasUpdatedAgain()
    {
        Bench bench;
        const FileOps ops = FileOps::real(Bench::index);
        QCOMPARE(swapOne(bench.journal, 0, ops), FileProblem::None);
        QCOMPARE(swapOne(bench.journal, 1, ops), FileProblem::None);
        Journal again;
        again.id = QStringLiteral("run-2");
        again.dir = bench.dir.filePath(QStringLiteral("runs/run-2"));
        SwapStep step = bench.journal.steps.at(0);
        step.oldName = QStringLiteral("sodium-0.6.5.jar");
        step.newName = QStringLiteral("sodium-0.7.0.jar");
        step.staged = QDir(again.newDir()).filePath(step.newName);
        write(step.staged, "newest sodium");
        step.state = QStringLiteral("staged");
        step.slot = -1;
        again.steps.append(step);
        QCOMPARE(swapOne(again, 0, ops), FileProblem::None);

        const QStringList sodium{ QStringLiteral("sodium*") };
        QStringList problems;
        QVERIFY(!undo(bench.journal, ops, &problems));
        QCOMPARE(problems.join(' '), QStringLiteral("sodium:newer"));
        QCOMPARE(QDir(bench.mods).entryList(sodium, QDir::Files).join(' '), QStringLiteral("sodium-0.7.0.jar"));
        QVERIFY(read(bench.mods + "/.index/sodium.pw.toml").contains("sodium-0.7.0.jar"));
        // The other mod of that run is back as it was, and once the later update is undone the first one can be as well.
        QVERIFY(QDir(bench.mods).exists("lithium-0.13.jar.disabled"));
        problems.clear();
        QVERIFY(undo(again, ops, &problems));
        QVERIFY(undo(bench.journal, ops, &problems));
        QVERIFY(problems.isEmpty());
        QCOMPARE(QDir(bench.mods).entryList(sodium, QDir::Files).join(' '), QStringLiteral("sodium-0.6.0.jar"));
    }

    void undoTakesAModSwitchedOffSinceAlongToo()
    {
        Bench bench;
        const auto before = snapshot(bench.mods);
        const FileOps ops = FileOps::real(Bench::index);
        QCOMPARE(swapOne(bench.journal, 0, ops), FileProblem::None);
        QVERIFY(QFile::rename(bench.mods + "/sodium-0.6.5.jar", bench.mods + "/sodium-0.6.5.jar.disabled"));
        QVERIFY(undo(bench.journal, ops));
        QCOMPARE(snapshot(bench.mods), before);
    }

    // Switched off or on in the list after the update was found: it is updated the way it is now, and stays that way.
    void aModSwitchedSinceTheLookIsUpdatedAsItIs()
    {
        Bench bench;
        const FileOps ops = FileOps::real(Bench::index);
        QVERIFY(QFile::rename(bench.mods + "/sodium-0.6.0.jar", bench.mods + "/sodium-0.6.0.jar.disabled"));
        QVERIFY(QFile::rename(bench.mods + "/lithium-0.13.jar.disabled", bench.mods + "/lithium-0.13.jar"));
        const auto before = snapshot(bench.mods);
        QCOMPARE(swapOne(bench.journal, 0, ops), FileProblem::None);
        QCOMPARE(swapOne(bench.journal, 1, ops), FileProblem::None);
        QVERIFY(QDir(bench.mods).exists("sodium-0.6.5.jar.disabled"));
        QVERIFY(!QDir(bench.mods).exists("sodium-0.6.5.jar"));
        QVERIFY(QDir(bench.mods).exists("lithium-0.14.jar"));
        QVERIFY(undo(bench.journal, ops));
        QCOMPARE(snapshot(bench.mods), before);
    }

    void aRunCutOffHalfwayIsPutRightAtTheNextStart()
    {
        Bench bench;
        const auto before = snapshot(bench.mods);
        // The launcher stopped with the old file set aside and the new one not in yet...
        const QString kept = QDir(bench.journal.keptDir()).filePath(QStringLiteral("0/sodium-0.6.0.jar"));
        QDir().mkpath(QFileInfo(kept).absolutePath());
        QVERIFY(QFile::rename(bench.mods + "/sodium-0.6.0.jar", kept));
        bench.journal.steps[0].state = QStringLiteral("out");
        // ...and with the second mod's new file in but its index entry not written.
        const QString keptTwo = QDir(bench.journal.keptDir()).filePath(QStringLiteral("1/lithium-0.13.jar.disabled"));
        QDir().mkpath(QFileInfo(keptTwo).absolutePath());
        QVERIFY(QFile::rename(bench.mods + "/lithium-0.13.jar.disabled", keptTwo));
        QVERIFY(QFile::rename(bench.journal.steps[1].staged, bench.mods + "/lithium-0.14.jar.disabled"));
        bench.journal.steps[1].state = QStringLiteral("in");
        bench.journal.save();

        std::optional<Journal> found = Journal::load(bench.journal.dir, bench.home());
        QVERIFY(found.has_value());
        QCOMPARE(repair(*found, FileOps::real(Bench::index)), 2);
        QCOMPARE(snapshot(bench.mods), before);
        // Both are offered again, and their fetched files wait for that.
        QCOMPARE(found->unfinishedCount(), 2);
        QCOMPARE(found->steps.at(1).state, QStringLiteral("staged"));
        QVERIFY(QFileInfo::exists(found->steps.at(1).staged));
        // Finishing it then works as any run does.
        QCOMPARE(swapOne(*found, 1, FileOps::real(Bench::index)), FileProblem::None);
        QVERIFY(QDir(bench.mods).exists("lithium-0.14.jar.disabled"));
    }

    // Every place the launcher can stop at while it swaps one file, with what the run had written down by then: a move
    // is noted after it is made, so the note can be one behind.
    void aStopBetweenAnyTwoMovesIsPutRight_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("noted");
        QTest::addColumn<bool>("oldOut");
        QTest::addColumn<bool>("newIn");
        QTest::addColumn<bool>("indexed");
        for (const char* kind : { "replaced", "same name", "switched on", "added" }) {
            const QString name = QString::fromLatin1(kind);
            const bool added = name == QLatin1String("added");
            auto row = [&name](const char* where, const char* noted, bool oldOut, bool newIn, bool indexed) {
                QTest::newRow(qPrintable(name + QStringLiteral(": ") + QString::fromLatin1(where))) << name << QString::fromLatin1(noted) << oldOut << newIn << indexed;
            };
            row("nothing moved yet", "staged", false, false, false);
            if (!added) {
                row("old one out, not noted", "staged", true, false, false);
                row("old one out", "out", true, false, false);
            } else {
                row("about to go in", "out", false, false, false);
            }
            row("new one in, not noted", "out", !added, true, false);
            row("new one in", "in", !added, true, false);
            if (name != QLatin1String("switched on")) {
                row("index entry written", "in", !added, true, true);
                row("on the way back, new one out again", "in", !added, false, true);
                row("on the way back, old one home", "in", false, false, true);
            }
        }
        // A disk so full that not even the notes were written.
        QTest::newRow("replaced: new one in, nothing noted") << "replaced" << "staged" << true << true << false;
    }

    void aStopBetweenAnyTwoMovesIsPutRight()
    {
        QFETCH(QString, kind);
        QFETCH(QString, noted);
        QFETCH(bool, oldOut);
        QFETCH(bool, newIn);
        QFETCH(bool, indexed);
        Bench bench;
        SwapStep& step = bench.journal.steps[0];
        if (kind == QLatin1String("same name")) {
            step.newName = step.oldName;
        } else if (kind == QLatin1String("switched on")) {
            QVERIFY(QFile::rename(bench.mods + "/sodium-0.6.0.jar", bench.mods + "/sodium-0.6.0.jar.disabled"));
            step.oldName = QStringLiteral("sodium-0.6.0.jar.disabled");
            step.newName = QStringLiteral("sodium-0.6.0.jar");
            step.install.insert(QStringLiteral("wake"), true);
        } else if (kind == QLatin1String("added")) {
            step.key = QStringLiteral("yacl");
            step.oldName.clear();
            step.newName = QStringLiteral("yacl-3.6.jar");
        }
        const auto before = snapshot(bench.mods);

        // What a swap does up to there, by hand.
        const QString kept = QDir(bench.journal.keptDir()).filePath(QStringLiteral("0/") + step.oldName);
        step.slot = 0;
        if (!step.oldName.isEmpty()) {
            step.indexBefore = QStringList{ QStringLiteral("sodium.pw.toml") };
            write(QDir(bench.journal.indexDir()).filePath(QStringLiteral("0-sodium.pw.toml")), read(bench.mods + "/.index/sodium.pw.toml"));
        }
        if (oldOut) {
            QVERIFY(QDir().mkpath(QFileInfo(kept).absolutePath()));
            QVERIFY(QFile::rename(QDir(bench.mods).filePath(step.oldName), kept));
        }
        if (newIn)
            QVERIFY(QFile::rename(step.staged, QDir(bench.mods).filePath(step.newName)));
        if (indexed)
            QVERIFY(Bench::index(step));
        step.state = noted;
        QVERIFY(bench.journal.save());

        std::optional<Journal> found = Journal::load(bench.journal.dir, bench.home());
        QVERIFY(found.has_value());
        const FileOps ops = FileOps::real([](const SwapStep& one) { return one.woken() || Bench::index(one); });
        QCOMPARE(repair(*found, ops), noted == QLatin1String("staged") && !oldOut ? 0 : 1);
        QCOMPARE(snapshot(bench.mods), before);
        QVERIFY(!keepsOldFile(*found));
        QCOMPARE(found->steps.at(0).state, QStringLiteral("staged"));
        QCOMPARE(read(found->steps.at(0).staged), QByteArray("new sodium"));
        // A second start finds nothing more to do, and finishing it and taking it back work as ever.
        found = Journal::load(bench.journal.dir, bench.home());
        QVERIFY(found.has_value());
        QCOMPARE(repair(*found, ops), 0);
        QCOMPARE(swapOne(*found, 0, ops), FileProblem::None);
        QCOMPARE(read(QDir(bench.mods).filePath(found->steps.at(0).newName)), QByteArray("new sodium"));
        QVERIFY(undo(*found, ops));
        QCOMPARE(snapshot(bench.mods), before);
    }

    // The old file is out and another program holds it, so it cannot be put back: nothing throws it away meanwhile.
    void anOldFileThatCannotGoBackYetIsNeverLetGo()
    {
        Bench bench;
        const auto before = snapshot(bench.mods);
        const QString kept = QDir(bench.journal.keptDir()).filePath(QStringLiteral("0/sodium-0.6.0.jar"));
        QVERIFY(QDir().mkpath(QFileInfo(kept).absolutePath()));
        QVERIFY(QFile::rename(bench.mods + "/sodium-0.6.0.jar", kept));
        bench.journal.steps[0].slot = 0;
        bench.journal.save();
        const FileOps real = FileOps::real(Bench::index);
        FileOps held = real;
        held.move = [real](const QString& from, const QString& to) { return from.contains("/kept/") ? FileProblem::InUse : real.move(from, to); };
        QCOMPARE(repair(bench.journal, held), 0);
        QVERIFY(keepsOldFile(bench.journal));
        QCOMPARE(int(swapOne(bench.journal, 0, held)), int(FileProblem::InUse));

        // The rest is finished as a run of its own...
        Journal next = carryUnfinished(bench.journal);
        QCOMPARE(next.steps.size(), 1);
        QCOMPARE(next.steps.at(0).key, QStringLiteral("lithium"));
        // ...or let go, and it is still there for the next start.
        dropUnfinished(bench.journal);
        QCOMPARE(read(kept), QByteArray("old sodium"));
        std::optional<Journal> later = Journal::load(bench.journal.dir, bench.home());
        QVERIFY(later.has_value());
        QCOMPARE(later->state, QStringLiteral("running"));
        QCOMPARE(repair(*later, real), 1);
        QCOMPARE(snapshot(bench.mods), before);
        dropUnfinished(*later);
        QVERIFY(!QFileInfo::exists(bench.journal.dir));
    }

    // The run is long over, and the mod was put in again by hand since: the old one does not come back beside it.
    void anOldFileStaysOutBesideWhatTookItsPlace()
    {
        Bench bench;
        const QString kept = QDir(bench.journal.keptDir()).filePath(QStringLiteral("0/sodium-0.6.0.jar"));
        QVERIFY(QDir().mkpath(QFileInfo(kept).absolutePath()));
        QVERIFY(QFile::rename(bench.mods + "/sodium-0.6.0.jar", kept));
        write(bench.mods + "/sodium-0.7.0.jar", "newest sodium");
        write(bench.mods + "/.index/sodium.pw.toml", toml(QStringLiteral("sodium-0.7.0.jar"), QStringLiteral("0.7.0")).toUtf8() + "\n[update.modrinth]\nmod-id = 'sodium'\n");
        bench.journal.steps[0].slot = 0;
        bench.journal.steps[0].state = QStringLiteral("out");
        bench.journal.ended = 1;
        const auto before = snapshot(bench.mods);
        repair(bench.journal, FileOps::real(Bench::index));
        QCOMPARE(snapshot(bench.mods), before);
        QVERIFY(!keepsOldFile(bench.journal));
    }

    void anUndoThatWasCutOffIsDoneToTheEnd_data()
    {
        QTest::addColumn<bool>("sameName");
        QTest::addColumn<bool>("oldHome");
        QTest::newRow("new one aside") << false << false;
        QTest::newRow("old one home") << false << true;
        QTest::newRow("same name: new one aside") << true << false;
        QTest::newRow("same name: old one home") << true << true;
    }

    void anUndoThatWasCutOffIsDoneToTheEnd()
    {
        QFETCH(bool, sameName);
        QFETCH(bool, oldHome);
        Bench bench;
        SwapStep& step = bench.journal.steps[0];
        if (sameName)
            step.newName = step.oldName;
        const auto before = snapshot(bench.mods);
        const FileOps ops = FileOps::real(Bench::index);
        QCOMPARE(swapOne(bench.journal, 0, ops), FileProblem::None);
        QCOMPARE(swapOne(bench.journal, 1, ops), FileProblem::None);
        const QDir kept(QDir(bench.journal.keptDir()).filePath(QStringLiteral("0")));
        QVERIFY(QFile::rename(QDir(bench.mods).filePath(step.newName), kept.filePath(QStringLiteral("undone-") + step.newName)));
        if (oldHome)
            QVERIFY(QFile::rename(kept.filePath(step.oldName), QDir(bench.mods).filePath(step.oldName)));
        bench.journal.state = QStringLiteral("undoing");
        QVERIFY(bench.journal.save());

        std::optional<Journal> found = Journal::load(bench.journal.dir, bench.home());
        QVERIFY(found.has_value());
        QStringList problems;
        QVERIFY(undo(*found, ops, &problems));
        QVERIFY(problems.isEmpty());
        QCOMPARE(found->state, QStringLiteral("undone"));
        QCOMPARE(snapshot(bench.mods), before);
    }

   private:
    // A run that was cut off with the old file set aside, as 2.2.0 writes it, in an instance folder called `name`.
    // `edit` changes what the file on disk says.
    struct CutOff {
        QTemporaryDir dir;
        QString root;
        QString mods;
        QString run;
        explicit CutOff(const std::function<void(QJsonObject& journal, QJsonObject& step)>& edit = {})
        {
            root = dir.filePath(QStringLiteral("instances/Before"));
            place();
            write(run + QStringLiteral("/kept/0/sodium-0.6.0.jar"), "old sodium");
            write(run + QStringLiteral("/new/0-sodium-0.6.5.jar"), "new sodium");
            write(mods + QStringLiteral("/keep-me.jar"), "untouched");
            write(mods + QStringLiteral("/.index/sodium.pw.toml"), toml(QStringLiteral("sodium-0.6.0.jar"), QStringLiteral("0.6.0")).toUtf8());
            QJsonObject step{ { "key", "sodium" },   { "title", "Sodium" },
                              { "folder", mods },    { "indexDir", mods + QStringLiteral("/.index") },
                              { "oldName", "sodium-0.6.0.jar" }, { "newName", "sodium-0.6.5.jar" },
                              { "staged", run + QStringLiteral("/new/0-sodium-0.6.5.jar") },
                              { "state", "out" } };
            QJsonObject journal{ { "formatVersion", 1 }, { "id", "run-1" }, { "instanceId", "Before" }, { "state", "running" } };
            if (edit)
                edit(journal, step);
            journal.insert(QStringLiteral("steps"), QJsonArray{ step });
            write(run + QStringLiteral("/run.json"), QJsonDocument(journal).toJson());
        }
        void place()
        {
            mods = root + QStringLiteral("/minecraft/mods");
            run = root + QStringLiteral("/.portal-updates/run-1");
        }
        Home home() const { return { QFileInfo(root).fileName(), root, { mods } }; }
    };

   private slots:
    void aRunFollowsItsInstanceToAnotherFolder()
    {
        CutOff cut;
        const QString was = cut.root;
        cut.root = cut.dir.filePath(QStringLiteral("instances/Renamed since"));
        cut.place();
        QVERIFY(QDir().rename(was, cut.root));
        std::optional<Journal> found = Journal::load(cut.run, cut.home());
        QVERIFY(found.has_value());
        QCOMPARE(found->instanceId, QStringLiteral("Renamed since"));
        QCOMPARE(repair(*found, FileOps::real(Bench::index)), 1);
        QCOMPARE(read(cut.mods + "/sodium-0.6.0.jar"), QByteArray("old sodium"));
        QVERIFY(QFileInfo::exists(found->steps.at(0).staged));
        QVERIFY(found->steps.at(0).staged.startsWith(cut.root));
        // Nothing appears where the instance used to be
        QVERIFY(!QFileInfo::exists(was));
    }

    void aCopiedInstanceNeverTouchesTheOneItWasCopiedFrom()
    {
        CutOff cut;
        const QString from = cut.root;
        cut.root = cut.dir.filePath(QStringLiteral("instances/Copy"));
        cut.place();
        for (const QString& file : { QStringLiteral("/.portal-updates/run-1/run.json"), QStringLiteral("/.portal-updates/run-1/kept/0/sodium-0.6.0.jar"),
                                     QStringLiteral("/minecraft/mods/keep-me.jar") })
            write(cut.root + file, read(from + file));
        const auto before = snapshot(from);
        std::optional<Journal> found = Journal::load(cut.run, cut.home());
        QVERIFY(found.has_value());
        QCOMPARE(repair(*found, FileOps::real(Bench::index)), 1);
        QCOMPARE(read(cut.mods + "/sodium-0.6.0.jar"), QByteArray("old sodium"));
        QCOMPARE(snapshot(from), before);
    }

    void aRunIsOnlyReadForItsOwnFolders_data()
    {
        QTest::addColumn<QString>("field");
        QTest::addColumn<QString>("value");
        QTest::newRow("another folder") << "folder" << "%1/elsewhere";
        QTest::newRow("a folder beside it") << "folder" << "%2/minecraft/mods/../../../../elsewhere";
        QTest::newRow("the instance itself, where its settings are") << "folder" << "%2";
        QTest::newRow("a folder that only starts the same") << "folder" << "%2/minecraft/mods-other";
        QTest::newRow("no folder") << "folder" << "";
        QTest::newRow("a relative folder") << "folder" << "elsewhere";
        QTest::newRow("old name leads out") << "oldName" << "../../../../elsewhere/a.jar";
        QTest::newRow("new name leads out") << "newName" << "../../../../elsewhere/a.jar";
        QTest::newRow("back slashes") << "newName" << "..\\..\\a.jar";
        QTest::newRow("no new name") << "newName" << "";
        QTest::newRow("only dots") << "oldName" << "..";
        QTest::newRow("saved index entry leads out") << "indexBefore" << "../../a.pw.toml";
        QTest::newRow("written index entry leads out") << "indexAfter" << "../../a.pw.toml";
        QTest::newRow("an index entry that is another file") << "indexAfter" << "keep-me.jar";
#ifdef Q_OS_WIN32
        QTest::newRow("a stream") << "newName" << "a.jar:hidden";
        QTest::newRow("a drive") << "newName" << "C:a.jar";
#endif
    }

    void aRunIsOnlyReadForItsOwnFolders()
    {
        QFETCH(QString, field);
        QFETCH(QString, value);
        QString base;
        CutOff cut([&](QJsonObject&, QJsonObject& step) {
            if (field.startsWith(QLatin1String("index")))
                step.insert(field, QJsonArray{ value });
            else
                step.insert(field, value);
        });
        if (value.contains(QLatin1Char('%'))) {
            QJsonObject journal = QJsonDocument::fromJson(read(cut.run + "/run.json")).object();
            QJsonObject step = journal.value("steps").toArray().at(0).toObject();
            step.insert(field, QString(value).replace("%1", cut.dir.path()).replace("%2", cut.root));
            journal.insert("steps", QJsonArray{ step });
            write(cut.run + "/run.json", QJsonDocument(journal).toJson());
        }
        QDir().mkpath(cut.dir.filePath("elsewhere"));
        const auto before = snapshot(cut.dir.path());
        bool foreign = false;
        QVERIFY(!Journal::load(cut.run, cut.home(), &foreign).has_value());
        QVERIFY(foreign);
        QCOMPARE(snapshot(cut.dir.path()), before);
    }

    void aFetchedFileIsOnlyEverTheRunsOwn()
    {
        // The rest is in order; the fetched file is said to be somebody's document.
        CutOff cut([](QJsonObject&, QJsonObject& step) { step.insert("staged", "C:/Users/somebody/Documents/letter.txt"); });
        std::optional<Journal> found = Journal::load(cut.run, cut.home());
        QVERIFY(found.has_value());
        QCOMPARE(found->steps.at(0).staged, cut.run + "/new/letter.txt");
    }

    void aLinkOutOfTheInstanceIsNotItsOwn()
    {
        CutOff cut;
        const QString outside = cut.dir.filePath("elsewhere");
        QDir().mkpath(outside);
        const QString link = cut.root + "/linked";
#ifdef Q_OS_WIN32
        QProcess make;
        make.start("cmd.exe", { "/c", "mklink", "/J", QDir::toNativeSeparators(link), QDir::toNativeSeparators(outside) });
        QVERIFY(make.waitForFinished() && make.exitCode() == 0);
#else
        QVERIFY(QFile::link(outside, link));
#endif
        QVERIFY(SafeNames::isInside(cut.root, cut.root + "/minecraft/not/there/yet"));
        QVERIFY(!SafeNames::isInside(cut.root, link));
        QVERIFY(!SafeNames::isInside(cut.root, link + "/not/there/yet"));
        QVERIFY(SafeNames::sameFolder(link, outside));
        // Mods that a person keeps on another disk are still this instance's mods.
        const Home home{ "Before", cut.root, { link } };
        QJsonObject journal = QJsonDocument::fromJson(read(cut.run + "/run.json")).object();
        QJsonObject step = journal.value("steps").toArray().at(0).toObject();
        step.insert("folder", link);
        journal.insert("steps", QJsonArray{ step });
        write(cut.run + "/run.json", QJsonDocument(journal).toJson());
        QVERIFY(Journal::load(cut.run, home).has_value());
        QVERIFY(!Journal::load(cut.run, cut.home()).has_value());
        QDir().rmdir(link);
        QFile::remove(link);
    }

    void aNameFromASiteStaysInItsFolder_data()
    {
        QTest::addColumn<QString>("given");
        QTest::addColumn<QString>("kept");
        QTest::newRow("as it is") << "sodium-fabric-0.6.5+mc1.21.1.jar" << "sodium-fabric-0.6.5+mc1.21.1.jar";
        QTest::newRow("spaces and brackets") << "[Fabric] My Mod (1.0).jar" << "[Fabric] My Mod (1.0).jar";
        QTest::newRow("another language") << QString::fromUtf8("\u5149\u5f71 v2.zip") << QString::fromUtf8("\u5149\u5f71 v2.zip");
        QTest::newRow("up and out") << "../../Startup/a.bat" << "..-..-Startup-a.bat";
        QTest::newRow("back slashes") << "..\\..\\a.jar" << "..-..-a.jar";
        QTest::newRow("a drive") << "C:\\a.jar" << "C--a.jar";
        QTest::newRow("a device") << "nul.jar" << "_nul.jar";
        QTest::newRow("dots at the end") << "a.jar. ." << "a.jar";
        QTest::newRow("read backwards") << QString::fromUtf8("a\u202egpj.exe") << "a-gpj.exe";
        QTest::newRow("nothing left") << ".." << "unnamed";
    }

    void aNameFromASiteStaysInItsFolder()
    {
        QFETCH(QString, given);
        QFETCH(QString, kept);
        QCOMPARE(SafeNames::plain(given), kept);
        QVERIFY(kept.isEmpty() || SafeNames::isPlain(kept));
        const Build modrinth = modrinthBuild({ { "id", "v1" }, { "project_id", "p1" }, { "version_number", "1" },
                                               { "files", QJsonArray{ QJsonObject{ { "filename", given }, { "url", "https://cdn.modrinth.com/a" }, { "primary", true } } } } });
        QCOMPARE(modrinth.fileName, kept);
        QCOMPARE(flameBuild({ { "id", 1 }, { "modId", 2 }, { "fileName", given } }).fileName, kept);
    }

    void anArchivesEntriesStayInTheirFolder()
    {
        QCOMPARE(SafeNames::inArchive("config/a b.json"), std::optional<QString>("config/a b.json"));
        QCOMPARE(SafeNames::inArchive("./mods//a.jar"), std::optional<QString>("mods/a.jar"));
        QCOMPARE(SafeNames::inArchive("/etc/x"), std::optional<QString>("etc/x"));
        QCOMPARE(SafeNames::inArchive("config/"), std::optional<QString>("config/"));
        QCOMPARE(SafeNames::inArchive(""), std::optional<QString>(""));
        QVERIFY(!SafeNames::inArchive("../x"));
        QVERIFY(!SafeNames::inArchive("mods/../../x"));
#ifdef Q_OS_WIN32
        // a part of another file, a device, and a name Windows would shorten into another one
        QCOMPARE(SafeNames::inArchive("mods/a.jar:b"), std::optional<QString>("mods/a.jar-b"));
        QCOMPARE(SafeNames::inArchive("C:/a"), std::optional<QString>("C-/a"));
        QCOMPARE(SafeNames::inArchive("nul.txt/a."), std::optional<QString>("_nul.txt/a"));
#endif
    }

    void whatTheLauncherWasDoingStaysOutOfAnImport()
    {
        CutOff cut;
        write(cut.root + "/.portal-hunt.json", "{}");
        write(cut.root + "/portal-pack-back.json", "{}");
        write(cut.root + "/portal-pins.json", "{}");
        write(cut.root + "/instance.cfg", "name=x");
        // Plans for files that go in together lie in the game folder, whichever of its two names it has.
        write(cut.root + "/.minecraft/.portal-swap/plan.json", "{}");
        write(cut.root + "/minecraft/.portal-swap/plan.json", "{}");
        write(cut.root + "/minecraft/options.txt", "lang:en");
        QStringList found;
        QVERIFY(SafeNames::removeOwnWorkFiles(cut.root, &found));
        found.sort();
        QCOMPARE(found, QStringList({ ".portal-hunt.json", ".portal-swap", ".portal-swap", ".portal-updates", "portal-pack-back.json" }));
        QVERIFY(!QFileInfo::exists(cut.root + "/.portal-updates"));
        QVERIFY(!QFileInfo::exists(cut.root + "/.minecraft/.portal-swap"));
        QVERIFY(!QFileInfo::exists(cut.root + "/minecraft/.portal-swap"));
        QCOMPARE(read(cut.root + "/minecraft/options.txt"), QByteArray("lang:en"));
        // What a person set, and the pack itself, come along.
        QVERIFY(QFileInfo::exists(cut.root + "/portal-pins.json"));
        QVERIFY(QFileInfo::exists(cut.root + "/instance.cfg"));
        QCOMPARE(read(cut.mods + "/keep-me.jar"), QByteArray("untouched"));
        found.clear();
        QVERIFY(SafeNames::removeOwnWorkFiles(cut.root, &found));
        QVERIFY(found.isEmpty());
    }

    // The old mods of a run lie in its folder. Only a folder with no note at all may be cleared away.
    void aRunThatCannotBeReadIsLeftAlone()
    {
        Bench bench;
        bool leave = false;
        QVERIFY(bench.journal.save());
        QVERIFY(Journal::load(bench.journal.dir, bench.home(), &leave).has_value());
        QVERIFY(!leave);
        const QString note = QDir(bench.journal.dir).filePath("run.json");
        for (const QByteArray& bytes : { QByteArray("{\"formatVersion\":1,\"ste"), QByteArray("{\"formatVersion\":2}"), QByteArray() }) {
            QFile file(note);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(bytes);
            file.close();
            QVERIFY(!Journal::load(bench.journal.dir, bench.home(), &leave));
            QVERIFY(leave);
        }
        QVERIFY(QFile::remove(note));
        QVERIFY(!Journal::load(bench.journal.dir, bench.home(), &leave));
        QVERIFY(!leave);
    }

    // What an update of a pack takes away is read from notes in the instance.
    void aPackOnlyRemovesFilesOfItsInstance()
    {
        struct Removes : InstanceTask {
            QStringList of(const QDir& game, const QStringList& paths)
            {
                for (const QString& path : paths)
                    scheduleToDelete(nullptr, game, path, true);
                return m_filesToRemove;
            }
            void executeTask() override {}
        } task;
        const QDir game(QDir::tempPath() + "/game");
        QCOMPARE(task.of(game, { "mods/a.jar", "../../outside.txt", "mods/../../outside.txt", kElsewhere, "/outside.txt", "..", ".", "",
                                 "./config/b.toml" }),
                 QStringList({ game.absoluteFilePath("mods/a.jar"), game.absoluteFilePath("mods/a.jar.disabled"),
                               game.absoluteFilePath("./config/b.toml"), game.absoluteFilePath("./config/b.toml.disabled") }));
    }

    // A shared pack's files are taken away by the names in its notes, so only names of files in the game folder are read.
    void aSharedPacksNotesOnlyNameFilesInTheGameFolder()
    {
        QTemporaryDir dir;
        ModrinthShared::Attachment pack;
        pack.id = "Q8w2Lx7c";
        pack.role = "member";
        for (const char* rel : { "mods/a.jar", "../../outside.txt", kElsewhere, "/outside.txt", "mods/../../outside.txt", "" })
            pack.managedFiles.append({ rel, {}, 1, "external", {} });
        QVERIFY(pack.save(dir.path()));
        const auto read = ModrinthShared::Attachment::load(dir.path());
        QVERIFY(read.has_value());
        QCOMPARE(read->managedFiles.size(), 1);
        QCOMPARE(read->managedFiles.first().rel, QString("mods/a.jar"));
    }

    void finishingACutOffRunKeepsWhatItHadFetched()
    {
        Bench bench;
        const QString oldDir = bench.journal.dir;
        // Nothing was in yet: the old run is let go, but not the files it fetched.
        const Journal next = carryUnfinished(bench.journal);
        QCOMPARE(next.steps.size(), 2);
        QVERIFY(next.dir != oldDir);
        QVERIFY(!QFileInfo::exists(oldDir));
        for (const SwapStep& step : next.steps) {
            QCOMPARE(step.state, QStringLiteral("staged"));
            QVERIFY(step.staged.startsWith(next.newDir() + QLatin1Char('/')));
            QCOMPARE(read(step.staged), QByteArray("new " + step.key.toUtf8()));
        }
        std::optional<Journal> saved = Journal::load(next.dir, bench.home());
        QVERIFY(saved.has_value());
        QCOMPARE(saved->state, QStringLiteral("running"));
        QCOMPARE(saved->unfinishedCount(), 2);
        // And it goes through from there without fetching anything again.
        QCOMPARE(swapOne(*saved, 0, FileOps::real(Bench::index)), FileProblem::None);
        QVERIFY(QDir(bench.mods).exists("sodium-0.6.5.jar"));
    }

    void finishingACutOffRunLeavesWhatItFinishedInItsUndo()
    {
        Bench bench;
        QCOMPARE(swapOne(bench.journal, 0, FileOps::real(Bench::index)), FileProblem::None);
        const Journal next = carryUnfinished(bench.journal);
        QCOMPARE(next.steps.size(), 1);
        QCOMPARE(next.steps.at(0).key, QStringLiteral("lithium"));
        QCOMPARE(next.steps.at(0).state, QStringLiteral("staged"));
        QVERIFY(QFileInfo::exists(next.steps.at(0).staged));
        std::optional<Journal> old = Journal::load(bench.journal.dir, bench.home());
        QVERIFY(old.has_value());
        QCOMPARE(old->state, QStringLiteral("done"));
        QCOMPARE(old->steps.size(), 1);
        QCOMPARE(old->doneCount(), 1);
    }

    void aRunThatWasFinishedLaterIsStillUndone_data()
    {
        QTest::addColumn<bool>("noted");
        QTest::newRow("as it is written now") << true;
        QTest::newRow("as 2.3.0 wrote it, with only the place in the list to go by") << false;
    }

    // The site of a library gave no answer, so there is no file for it yet: the rest of the run is undone all the same.
    void aRunWithSomethingNobodyAnsweredForIsStillUndone()
    {
        Bench bench;
        const auto before = snapshot(bench.mods);
        SwapStep library;
        library.key = QStringLiteral("cf:306612");
        library.folder = bench.mods;
        library.indexDir = bench.mods + QStringLiteral("/.index");
        library.newName = nameUntilKnown(library.key);
        QVERIFY(SafeNames::isPlain(library.newName));
        bench.journal.steps.append(library);
        const FileOps ops = FileOps::real(Bench::index);
        QCOMPARE(swapOne(bench.journal, 1, ops), FileProblem::None);
        std::optional<Journal> loaded = Journal::load(bench.journal.dir, bench.home());
        QVERIFY(loaded.has_value());
        QCOMPARE(loaded->doneCount(), 1);
        QCOMPARE(loaded->unfinishedCount(), 2);
        QVERIFY(undo(*loaded, ops));
        QCOMPARE(snapshot(bench.mods), before);
    }

    // A new version is only put in after the library it needs, and not at all without it.
    void anUpdateWaitsForWhatItNeeds()
    {
        Bench bench;
        Journal& journal = bench.journal;
        journal.steps[0].install.insert(QStringLiteral("needs"), QJsonArray{ QStringLiteral("library") });
        SwapStep library;
        library.key = QStringLiteral("library");
        library.newName = QStringLiteral("library-1.0.jar");
        journal.steps.append(library);
        QCOMPARE(placeable(journal, { 0, 1, 2 }), (QList<int>{ 1, 2, 0 }));
        // The library is not here (its site gave no answer, it waits for the browser): the mod stays as it was.
        QCOMPARE(placeable(journal, { 0, 1 }), QList<int>{ 1 });
        QCOMPARE(placeable(journal, { 0 }), QList<int>());
        QCOMPARE(placeable(journal, { 0, 1 }, { QStringLiteral("library") }), (QList<int>{ 0, 1 }));
        journal.steps[2].state = QStringLiteral("done");
        QCOMPARE(placeable(journal, { 0, 1 }), (QList<int>{ 0, 1 }));
        // It is no part of the run any more, since the folder had it.
        journal.steps.removeLast();
        QCOMPARE(placeable(journal, { 0, 1 }), (QList<int>{ 0, 1 }));
        // Two that need each other go in together, and what needs one that is not here takes the others along.
        journal.steps[1].install.insert(QStringLiteral("needs"), QJsonArray{ QStringLiteral("sodium") });
        journal.steps[0].install.insert(QStringLiteral("needs"), QJsonArray{ QStringLiteral("lithium") });
        QCOMPARE(placeable(journal, { 0, 1 }).size(), 2);
        QCOMPARE(placeable(journal, { 1 }), QList<int>());
    }

    // A library that is there and switched off is switched on, which Undo takes back.
    // Its site did not answer for the mod, or the mod was let go: what came along for it stays out.
    void whatComesAlongOnlyGoesInWithAModThatNeedsIt()
    {
        Bench bench;
        Journal& journal = bench.journal;
        journal.steps[0].install.insert(QStringLiteral("needs"), QJsonArray{ QStringLiteral("library") });
        SwapStep library;
        library.key = QStringLiteral("library");
        library.newName = QStringLiteral("library-1.0.jar");
        library.install.insert(QStringLiteral("along"), true);
        library.install.insert(QStringLiteral("needs"), QJsonArray{ QStringLiteral("base") });
        SwapStep base;
        base.key = QStringLiteral("base");
        base.newName = QStringLiteral("base-1.0.jar");
        base.install.insert(QStringLiteral("wake"), true);
        base.install.insert(QStringLiteral("needs"), QJsonArray{ QStringLiteral("library") });
        journal.steps.append(library);
        journal.steps.append(base);
        QCOMPARE(placeable(journal, { 0, 1, 2, 3 }).size(), 4);
        QCOMPARE(placeable(journal, { 1, 2, 3 }), QList<int>{ 1 });
        QCOMPARE(placeable(journal, { 2, 3 }), QList<int>());
        journal.steps[0].state = QStringLiteral("done");
        QCOMPARE(placeable(journal, { 2, 3 }).size(), 2);
    }

    // Lithium is updated while it is off, and the new Sodium needs it on.
    void aLibraryUpdatedWhileOffIsSwitchedOnForTheModThatNeedsIt()
    {
        Bench bench;
        const auto before = snapshot(bench.mods);
        Journal& journal = bench.journal;
        journal.steps[0].install.insert(QStringLiteral("needs"), QJsonArray{ QStringLiteral("lithium") });
        journal.steps[1].install.insert(QStringLiteral("switchOn"), true);
        const FileOps ops = FileOps::real(Bench::index);
        const QDir mods(bench.mods);
        QCOMPARE(swapOne(journal, 1, ops), FileProblem::None);
        QVERIFY(mods.exists("lithium-0.14.jar.disabled"));
        QList<int> on;
        QCOMPARE(switchOnFor(journal, 0, ops, &on), FileProblem::None);
        QCOMPARE(on, QList<int>{ 1 });
        QVERIFY(mods.exists("lithium-0.14.jar"));
        // Sodium did not go in: Lithium is off again.
        switchBack(journal, on, ops);
        QVERIFY(mods.exists("lithium-0.14.jar.disabled"));
        QVERIFY(!mods.exists("lithium-0.14.jar"));
        on.clear();
        QCOMPARE(switchOnFor(journal, 0, ops, &on), FileProblem::None);
        QCOMPARE(swapOne(journal, 0, ops), FileProblem::None);
        QVERIFY(mods.exists("lithium-0.14.jar"));
        std::optional<Journal> loaded = Journal::load(journal.dir, bench.home());
        QVERIFY(loaded.has_value());
        QVERIFY(undo(*loaded, ops));
        QCOMPARE(snapshot(bench.mods), before);
    }

    // A library that comes along is in the folder already, under another name and out of any list.
    void aTwinInTheFolderIsUsedAsItIsThere()
    {
        const auto jar = [](const QString& path, const QString& id, const QString& version, const QByteArray& needs = {}) {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile::remove(path);
            MMCZip::ArchiveWriter zip(path);
            QVERIFY(zip.open().has_value());
            QVERIFY(zip.addFile(QStringLiteral("fabric.mod.json"), QByteArray("{\"schemaVersion\":1,\"id\":\"") + id.toUtf8() + "\",\"version\":\"" + version.toUtf8()
                                                                      + "\",\"depends\":{" + needs + "}}")
                        .has_value());
            QVERIFY(zip.close().has_value());
        };
        Bench bench;
        Journal& journal = bench.journal;
        journal.steps[0].install.insert(QStringLiteral("needs"), QJsonArray{ QStringLiteral("library") });
        jar(journal.steps.at(0).staged, QStringLiteral("sodium"), QStringLiteral("0.6.5"), "\"library\":\">=1.5.0\"");
        SwapStep library;
        library.key = QStringLiteral("library");
        library.folder = bench.mods;
        library.indexDir = bench.mods + QStringLiteral("/.index");
        library.newName = QStringLiteral("library-2.0.jar");
        library.staged = QDir(journal.newDir()).filePath(library.newName);
        library.state = QStringLiteral("staged");
        library.install.insert(QStringLiteral("along"), true);
        jar(library.staged, QStringLiteral("library"), QStringLiteral("2.0.0"));
        journal.steps.append(library);
        const QString loader = QStringLiteral("fabric");
        const QStringList held{ QStringLiteral("lib-by-hand.jar") };

        // Too old and pinned: nothing is touched, and it is said.
        const QString off = bench.mods + QStringLiteral("/lib-by-hand.jar.disabled");
        jar(off, QStringLiteral("library"), QStringLiteral("1.4.0"));
        bool isHeld = false;
        QVERIFY(!alreadyThere(journal, 2, loader, held, &isHeld));
        QVERIFY(isHeld);
        QVERIFY(journal.steps.at(2).oldName.isEmpty());

        // New enough: it is switched on, pinned or not, and undo switches it off again.
        QVERIFY(QFile::remove(off));
        jar(off, QStringLiteral("library"), QStringLiteral("1.60.0"));
        const auto before = snapshot(bench.mods);
        isHeld = false;
        QVERIFY(!alreadyThere(journal, 2, loader, held, &isHeld));
        QVERIFY(!isHeld);
        QVERIFY(journal.steps.at(2).woken());
        const FileOps ops = FileOps::real([](const SwapStep&) { return true; });
        QCOMPARE(swapOne(journal, 2, ops), FileProblem::None);
        QCOMPARE(read(bench.mods + QStringLiteral("/lib-by-hand.jar")), before.value(QStringLiteral("lib-by-hand.jar.disabled")));
        QVERIFY(!QFileInfo::exists(off));
        QVERIFY(!QFileInfo::exists(bench.mods + QStringLiteral("/library-2.0.jar")));
        QVERIFY(undo(journal, ops));
        QCOMPARE(snapshot(bench.mods), before);
    }

    void aSleepingLibraryIsWokenAndPutBackToSleep()
    {
        Bench bench;
        SwapStep& step = bench.journal.steps[1];
        step.newName = QStringLiteral("lithium-0.13.jar");
        step.install.insert(QStringLiteral("wake"), true);
        write(step.staged, "old lithium");
        const FileOps ops = FileOps::real([](const SwapStep&) { return true; });
        QCOMPARE(swapOne(bench.journal, 1, ops), FileProblem::None);
        QVERIFY(QFileInfo::exists(bench.mods + QStringLiteral("/lithium-0.13.jar")));
        QVERIFY(!QFileInfo::exists(bench.mods + QStringLiteral("/lithium-0.13.jar.disabled")));
        QVERIFY(undo(bench.journal, ops));
        QVERIFY(QFileInfo::exists(bench.mods + QStringLiteral("/lithium-0.13.jar.disabled")));
        QVERIFY(!QFileInfo::exists(bench.mods + QStringLiteral("/lithium-0.13.jar")));
        QVERIFY(QFileInfo::exists(bench.mods + QStringLiteral("/.index/lithium.pw.toml")));
    }

    void aLibraryThatIsThereUnderAnotherNameIsNotPutInTwice()
    {
        const auto jar = [](const QString& id, const QString& version, const QString& needs = {}) {
            Runtime::ModSays mod;
            mod.id = id;
            mod.version = version;
            if (!needs.isEmpty())
                mod.needs.append(Runtime::LoaderNeeds::Need{ QStringLiteral("library"), QStringList{ needs } });
            Runtime::JarSays out;
            out.mods.insert(QStringLiteral("fabric.mod.json"), QList<Runtime::ModSays>{ mod });
            return out;
        };
        const QString fabricLoader = QStringLiteral("fabric");
        const QString added = QStringLiteral("library-2.0.jar");
        const Runtime::JarSays library = jar(QStringLiteral("library"), QStringLiteral("2.0.0"));
        const QList<Runtime::JarSays> askers{ jar(QStringLiteral("mod"), QStringLiteral("5.0.0"), QStringLiteral(">=1.5.0")) };
        QList<Runtime::ModFile> there;
        there.append(Runtime::ModFile{ QStringLiteral("other.jar"), true, jar(QStringLiteral("other"), QStringLiteral("1.0.0")) });
        QVERIFY(!twinOf(there, added, library, askers, fabricLoader));

        there.append(Runtime::ModFile{ QStringLiteral("lib-from-elsewhere.jar"), true, jar(QStringLiteral("library"), QStringLiteral("1.6.0")) });
        auto twin = twinOf(there, added, library, askers, fabricLoader);
        QVERIFY(twin.has_value());
        QVERIFY(twin->enough);

        // Older than the new version asks for: it is replaced.
        there[1].says = jar(QStringLiteral("library"), QStringLiteral("1.4.0"));
        twin = twinOf(there, added, library, askers, fabricLoader);
        QVERIFY(twin.has_value());
        QVERIFY(!twin->enough);
        QCOMPARE(twin->fileName, QStringLiteral("lib-from-elsewhere.jar"));
        QCOMPARE(twin->version, QStringLiteral("1.4.0"));

        // Switched off it only has to be switched on, where it is new enough: what would come in can even be older.
        there[1].says = jar(QStringLiteral("library"), QStringLiteral("1.6.0"));
        there[1].on = false;
        twin = twinOf(there, added, library, askers, fabricLoader);
        QVERIFY(twin.has_value());
        QVERIFY(twin->enough);
        QVERIFY(!twin->on);
        QCOMPARE(twin->fileName, QStringLiteral("lib-from-elsewhere.jar.disabled"));
        // Of two that are off the one that will do is taken, and one that is on comes before both.
        there.insert(1, Runtime::ModFile{ QStringLiteral("lib-old.jar"), false, jar(QStringLiteral("library"), QStringLiteral("1.4.0")) });
        QCOMPARE(twinOf(there, added, library, askers, fabricLoader)->fileName, QStringLiteral("lib-from-elsewhere.jar.disabled"));
        there.append(Runtime::ModFile{ QStringLiteral("lib-on.jar"), true, jar(QStringLiteral("library"), QStringLiteral("1.4.0")) });
        twin = twinOf(there, added, library, askers, fabricLoader);
        QCOMPARE(twin->fileName, QStringLiteral("lib-on.jar"));
        QVERIFY(!twin->enough);
    }

    // A mod with a hundred newer builds for other games: the ones for this game are what the list is for.
    void versionsThatFitComeBeforeNewerOnes()
    {
        QList<Build> builds;
        for (int i = 0; i < 100; i++) {
            Build build;
            build.key = QStringLiteral("jei");
            build.id = QString::number(i);
            build.published = i;
            build.gameVersions = QStringList{ i < 10 ? QStringLiteral("1.18.2") : QStringLiteral("1.21.1") };
            builds.append(build);
        }
        const QList<Build> shown = versionsToShow(builds, QStringLiteral("1.18.2"), QStringLiteral("12"), 20);
        QCOMPARE(shown.size(), 20);
        QCOMPARE(shown.at(0).id, QStringLiteral("9"));
        QCOMPARE(shown.at(9).id, QStringLiteral("0"));
        QCOMPARE(shown.at(10).id, QStringLiteral("99"));
        // The installed one is for another game and old, and it is there all the same.
        QCOMPARE(shown.last().id, QStringLiteral("12"));
        QCOMPARE(versionsToShow(builds, QStringLiteral("1.18.2"), QStringLiteral("5"), 20).last().id, QStringLiteral("90"));
        QVERIFY(versionsToShow({}, QStringLiteral("1.18.2"), QStringLiteral("5")).isEmpty());
    }

    void aNeededLibraryIsTheOneForThisLoader()
    {
        const QString fabricApi = QStringLiteral("P7dR8mSH");
        const QString quiltedApi = QStringLiteral("qvIfYCYJ");
        QCOMPARE(needOn(fabricApi, QStringLiteral("quilt")), quiltedApi);
        QCOMPARE(needOn(fabricApi, QStringLiteral("fabric")), fabricApi);
        QCOMPARE(needOn(quiltedApi, QStringLiteral("fabric")), fabricApi);
        QCOMPARE(needOn(fabricApi, QStringLiteral("neoforge")), fabricApi);
        QCOMPARE(needOn(QStringLiteral("cf:306612"), QStringLiteral("quilt")), QStringLiteral("cf:634179"));
        // Quilt runs Fabric's own as well, so the one that is there counts. Fabric does not run Quilt's.
        QCOMPARE(needOn(fabricApi, QStringLiteral("quilt"), { fabricApi }), fabricApi);
        QCOMPARE(needOn(quiltedApi, QStringLiteral("quilt"), { fabricApi }), fabricApi);
        QCOMPARE(needOn(fabricApi, QStringLiteral("quilt"), { fabricApi, quiltedApi }), quiltedApi);
        QCOMPARE(needOn(fabricApi, QStringLiteral("fabric"), { quiltedApi }), fabricApi);
        QCOMPARE(needsOn(fabricApi, QStringLiteral("quilt")).join(' '), quiltedApi + ' ' + fabricApi);

        PlanInput input;
        input.target = fabric();
        input.target.loader = QStringLiteral("quilt");
        input.haves = { have("zoomify", "z1", "2.13", "z"), have(fabricApi, "f1", "0.100", "f") };
        Offer zoom;
        zoom.have = input.haves.at(0);
        zoom.to = modrinthBuild(modrinthVersion("zoomify", "z2", "2.14", "zz", "release", "2026-11-20T10:00:00Z", { need(fabricApi) }));
        input.offers = { { "zoomify", zoom } };
        input.chosen = { "zoomify" };
        QVERIFY(plan(input).adds.isEmpty());
        input.haves.removeLast();
        QCOMPARE(plan(input).adds, QStringList{ quiltedApi });

        const QStringList released{ QStringLiteral("release") };
        Build old = modrinthBuild(modrinthVersion("library", "l1", "1.0", "a", "release", "2026-01-01T00:00:00Z"));
        Build beta = modrinthBuild(modrinthVersion("library", "l2", "2.0-beta", "b", "beta", "2026-05-01T00:00:00Z"));
        Build forge = modrinthBuild(modrinthVersion("library", "l3", "3.0", "c", "release", "2026-06-01T00:00:00Z"));
        old.loaders = beta.loaders = QStringList{ QStringLiteral("fabric") };
        forge.loaders = QStringList{ QStringLiteral("forge") };
        const QStringList loaders{ QStringLiteral("quilt"), QStringLiteral("fabric") };
        QCOMPARE(buildForNeed({ old, beta, forge }, QString(), loaders, released).id, QStringLiteral("l1"));
        QCOMPARE(buildForNeed({ old, beta, forge }, QStringLiteral("l2"), loaders, released).id, QStringLiteral("l2"));
        // A beta when there is nothing else: the mod does not start without it.
        QCOMPARE(buildForNeed({ beta, forge }, QString(), loaders, released).id, QStringLiteral("l2"));
        QVERIFY(!buildForNeed({ forge }, QString(), loaders, released).valid());
        // One that does not say what it is for can be for another loader.
        Build silent = forge;
        silent.id = QStringLiteral("l4");
        silent.loaders.clear();
        QCOMPARE(buildForNeed({ silent, beta }, QString(), loaders, released).id, QStringLiteral("l2"));
        QCOMPARE(buildForNeed({ silent }, QString(), loaders, released).id, QStringLiteral("l4"));
    }

    // The first mod did not go in, so finishing the rest later takes it out of the list, and the others move up.
    void aRunThatWasFinishedLaterIsStillUndone()
    {
        QFETCH(bool, noted);
        Bench bench;
        const auto before = snapshot(bench.mods);
        const FileOps ops = FileOps::real(Bench::index);
        QCOMPARE(swapOne(bench.journal, 1, ops), FileProblem::None);
        QCOMPARE(bench.journal.steps.at(1).slot, 1);
        Journal next = carryUnfinished(bench.journal);
        if (!noted) {
            bench.journal.steps[0].slot = -1;
            bench.journal.save();
        }
        QCOMPARE(swapOne(next, 0, ops), FileProblem::None);

        std::optional<Journal> later = Journal::load(next.dir, bench.home());
        std::optional<Journal> first = Journal::load(bench.journal.dir, bench.home());
        QVERIFY(later.has_value() && first.has_value());
        QStringList problems;
        QVERIFY(undo(*later, ops, &problems));
        QVERIFY(undo(*first, ops, &problems));
        QVERIFY(problems.isEmpty());
        QCOMPARE(snapshot(bench.mods), before);
    }

    void somethingNewIsAddedAndUndoneAsWell()
    {
        Bench bench;
        const auto before = snapshot(bench.mods);
        SwapStep step;
        step.key = QStringLiteral("yacl");
        step.title = QStringLiteral("YetAnotherConfigLib");
        step.folder = bench.mods;
        step.indexDir = bench.mods + "/.index";
        step.newName = QStringLiteral("yacl-3.6.jar");
        step.staged = QDir(bench.journal.newDir()).filePath(step.newName);
        write(step.staged, "yacl");
        step.state = QStringLiteral("staged");
        bench.journal.steps.append(step);
        const FileOps ops = FileOps::real(Bench::index);
        QCOMPARE(swapOne(bench.journal, 2, ops), FileProblem::None);
        QVERIFY(QDir(bench.mods).exists("yacl-3.6.jar"));
        QVERIFY(undo(bench.journal, ops));
        QCOMPARE(snapshot(bench.mods), before);
    }

    // ---- hiding what an instance has ----

    void hidingInstalledRefillsAThinPage()
    {
        QList<QVariantMap> page;
        for (int i = 0; i < 30; i++)
            page.append({ { "id", QString::number(i) } });
        // Twenty of the thirty are installed.
        auto installed = [](const QVariantMap& row) { return row.value("id").toInt() < 20; };
        Discovery::Thinned first = Discovery::thinPage(page, installed, true, 0, 30, 0, true);
        QCOMPARE(first.shown.size(), 10);
        QCOMPARE(first.hidden, 20);
        QVERIFY(first.askAgain);
        // The next page fills it, and then no more is asked for.
        Discovery::Thinned second = Discovery::thinPage(page.mid(20), installed, true, 10, 30, 1, true);
        QCOMPARE(second.shown.size(), 10);
        QVERIFY(second.askAgain);
        Discovery::Thinned full = Discovery::thinPage(page.mid(20), installed, true, 25, 30, 1, true);
        QVERIFY(!full.askAgain);
        // A search where everything is installed stops after a few pages, and at the end of the results.
        QVERIFY(!Discovery::thinPage(page, [](const QVariantMap&) { return true; }, true, 0, 30, Discovery::kMostRefills, true).askAgain);
        QVERIFY(!Discovery::thinPage(page, installed, true, 0, 30, 0, false).askAgain);
        // Switched off, nothing is hidden and nothing more is asked for.
        Discovery::Thinned off = Discovery::thinPage(page, installed, false, 0, 30, 0, true);
        QCOMPARE(off.shown.size(), 30);
        QCOMPARE(off.hidden, 0);
        QVERIFY(!off.askAgain);
    }

    // ---- saying a version change ----

    void aVersionChangeSaysWhatChanged()
    {
        auto pair = [](const QString& from, const QString& to, const QString& title) {
            const Updates::Told told = Updates::tellApart(from, to, title);
            return told.from + QStringLiteral(" > ") + told.to;
        };
        // CurseForge display names that repeat the mod, the loader and the game.
        QCOMPARE(pair("Bakery - 2.1.11 - NEOFORGE - 1.21.1", "Bakery - 2.1.12 - NEOFORGE - 1.21.1", "[Let's Do] Bakery - Farm&Charm Compat"),
                 QStringLiteral("2.1.11 > 2.1.12"));
        QCOMPARE(pair("Croptopia Delight 1.21.1 v1.0.1 NeoForge", "Croptopia Delight 1.21.1 v1.0.2 NeoForge", "Croptopia Delight"),
                 QStringLiteral("v1.0.1 > v1.0.2"));
        QCOMPARE(pair("Farm&Charm - 1.1.29 - NEOFORGE - 1.21.1", "Farm&Charm - 1.1.30 - NEOFORGE - 1.21.1", "[Let's Do] Farm & Charm"),
                 QStringLiteral("1.1.29 > 1.1.30"));
        // A mark in the name is not a version either.
        QCOMPARE(pair("Create Slice & Dice - 3.0.13 - NEOFORGE - 1.21.1", "Create Slice & Dice - 3.0.14 - NEOFORGE - 1.21.1", "Create Slice & Dice"),
                 QStringLiteral("3.0.13 > 3.0.14"));
        // Modrinth numbers with the loader and the game in them.
        QCOMPARE(pair("3.3.12-neoforge-1.21", "3.3.13-neoforge-1.21", "[EMF] Entity Model Features [Fabric & Forge]"), QStringLiteral("3.3.12 > 3.3.13"));
        QCOMPARE(pair("mc1.21.1-0.6.13+build.4", "mc1.21.1-0.6.14+build.7", "Sodium Extra"), QStringLiteral("0.6.13+build.4 > 0.6.14+build.7"));
        // One side clean, the other a whole file name: still the two numbers.
        QCOMPARE(pair("2.1.11", "bakery-neoforge-1.21.1-2.1.12.jar", "Bakery"), QStringLiteral("2.1.11 > 2.1.12"));
        // Tidy ones are left alone, and so are the ones where only the game changed.
        QCOMPARE(pair("5.2.4", "5.2.5", "Bobby"), QStringLiteral("5.2.4 > 5.2.5"));
        QCOMPARE(pair("Mod 1.20.1", "Mod 1.21.1", "Mod"), QStringLiteral("Mod 1.20.1 > Mod 1.21.1"));
        QCOMPARE(pair("1.20", "1.21", "Tiny"), QStringLiteral("1.20 > 1.21"));
        QCOMPARE(pair("", "1.0", "New"), QStringLiteral(" > 1.0"));
        // A CurseForge build is named by its display name; a Modrinth one by its number.
        Updates::Build flame;
        flame.site = QStringLiteral("curseforge");
        flame.number = QStringLiteral("1.21.1");
        flame.raw = QJsonObject{ { "displayName", "Croptopia Delight 1.21.1 v1.0.2 NeoForge" } };
        QCOMPARE(Updates::shownName(flame), QStringLiteral("Croptopia Delight 1.21.1 v1.0.2 NeoForge"));
        Updates::Build modrinth;
        modrinth.site = QStringLiteral("modrinth");
        modrinth.number = QStringLiteral("7.2.7-neoforge-1.21");
        QCOMPARE(Updates::shownName(modrinth), QStringLiteral("7.2.7-neoforge-1.21"));
    }

    void aVersionAloneSaysOnlyWhatIsItsOwn()
    {
        // The Content tab's version column, where a name stands with nothing to compare it to: the mod's own name, the
        // loader and the game are left out the way the review leaves them out.
        QCOMPARE(Updates::shownVersion("create-1.21.1-6.0.6", "Create"), QStringLiteral("6.0.6"));
        QCOMPARE(Updates::shownVersion("v2.1.11+mc1.21.1-neoforge", "Supplementaries"), QStringLiteral("v2.1.11"));
        QCOMPARE(Updates::shownVersion("Bakery - 2.1.11 - NEOFORGE - 1.21.1", "[Let's Do] Bakery - Farm&Charm Compat"), QStringLiteral("2.1.11"));
        QCOMPARE(Updates::shownVersion("Croptopia Delight 1.21.1 v1.0.1 NeoForge", "Croptopia Delight"), QStringLiteral("v1.0.1"));
        QCOMPARE(Updates::shownVersion("mc1.21.1-0.6.13+build.4", "Sodium Extra"), QStringLiteral("0.6.13+build.4"));
        QCOMPARE(Updates::shownVersion("3.3.12-neoforge-1.21", "[EMF] Entity Model Features [Fabric & Forge]"), QStringLiteral("3.3.12"));
        // A mark in the name the file cannot carry: Biomes O' Plenty's files say biomes-o-plenty.
        QCOMPARE(Updates::shownVersion("biomes-o-plenty-neoforge-1.21.1-2.2.10", "Biomes O' Plenty"), QStringLiteral("2.2.10"));
        QCOMPARE(Updates::tellApart("biomes-o-plenty-neoforge-1.21.1-2.2.10", "biomes-o-plenty-neoforge-1.21.1-2.2.11", "Biomes O' Plenty").from, QStringLiteral("2.2.10"));
        // Tidy ones are left alone, and one that is nothing but a game version stays whole rather than empty.
        QCOMPARE(Updates::shownVersion("5.2.4", "Bobby"), QStringLiteral("5.2.4"));
        QCOMPARE(Updates::shownVersion("1.21.1", "Tiny"), QStringLiteral("1.21.1"));
        QCOMPARE(Updates::shownVersion("", "Nothing"), QString());
        // Minecraft counts by the year now. With "mc" in front it is always the game; without, only when the file is for it,
        // since a mod can be at a 31.0.2 of its own.
        QCOMPARE(Updates::shownVersion("mc26.1-0.8.0-fabric", "Sodium"), QStringLiteral("0.8.0"));
        QCOMPARE(Updates::shownVersion("mc26.1.2-0.8.0", "Sodium"), QStringLiteral("0.8.0"));
        QCOMPARE(Updates::shownVersion("31.0.2+beta-mc26.1", "JourneyMap"), QStringLiteral("31.0.2+beta"));
        QCOMPARE(Updates::shownVersion("26.1-7.2.1", "Botania"), QStringLiteral("26.1-7.2.1"));
        QCOMPARE(Updates::shownVersion("26.1-7.2.1", "Botania", { "26.1", "26.1.1" }), QStringLiteral("7.2.1"));
        QCOMPARE(Updates::shownVersion("26.1", "Botania", { "26.1" }), QStringLiteral("26.1"));
        // The same words as the review gives the older side of a change.
        QCOMPARE(Updates::shownVersion("Farm&Charm - 1.1.29 - NEOFORGE - 1.21.1", "[Let's Do] Farm & Charm"),
                 Updates::tellApart("Farm&Charm - 1.1.29 - NEOFORGE - 1.21.1", "Farm&Charm - 1.1.30 - NEOFORGE - 1.21.1", "[Let's Do] Farm & Charm").from);
    }
};

QTEST_GUILESS_MAIN(UpdatesTest)

#include "Updates_test.moc"
