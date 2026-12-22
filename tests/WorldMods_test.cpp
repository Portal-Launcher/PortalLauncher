// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "discover/WorldModsFind.h"
#include "minecraft/WorldModList.h"

using namespace Discovery;
using PortalAccount::WorldMod;
using Where = WorldMatch::Where;

// Which of a friend's mods may be fetched. The friend's PC and both sites are taken for liars here.
class WorldModsTest : public QObject {
    Q_OBJECT

    static WorldMod wanted(char digit = 'a')
    {
        WorldMod mod;
        mod.file = "host-name.jar";
        mod.sha1 = QString(40, QLatin1Char(digit));
        mod.sha512 = QString(128, QLatin1Char(digit));
        mod.size = 10;
        mod.fingerprint = 77;
        return mod;
    }
    static QHash<QString, WorldMod> only(const WorldMod& mod) { return { { mod.sha1, mod } }; }

    static QJsonObject modrinthFile(const WorldMod& mod)
    {
        return { { "filename", "sodium-1.0.jar" }, { "url", "https://cdn.modrinth.com/data/AAAA/versions/BBBB/sodium-1.0.jar" }, { "size", 10 }, { "hashes", QJsonObject{ { "sha1", mod.sha1 }, { "sha512", mod.sha512 } } } };
    }
    static QByteArray modrinth(const WorldMod& mod, const QJsonObject& file, const QString& status = "listed")
    {
        const QJsonObject version{ { "id", "BBBB" }, { "project_id", "AAAA" }, { "name", "Sodium 1.0" }, { "version_number", "1.0" }, { "status", status }, { "files", QJsonArray{ file } } };
        return QJsonDocument(QJsonObject{ { mod.sha1, version } }).toJson();
    }
    static QByteArray modrinthProject(const QString& status, const QString& slug = "sodium")
    {
        return QJsonDocument(QJsonArray{ QJsonObject{ { "id", "AAAA" }, { "slug", slug }, { "title", "Sodium" }, { "status", status } } }).toJson();
    }
    static QByteArray curseforge(const QJsonObject& changes, const WorldMod& mod)
    {
        QJsonObject file{ { "id", 5 }, { "modId", 6 }, { "displayName", "JEI 1" }, { "fileName", "jei-1.jar" }, { "fileStatus", 4 }, { "isAvailable", true }, { "fileLength", 10 },
                          { "downloadUrl", "https://edge.forgecdn.net/files/1/2/jei-1.jar" },
                          { "hashes", QJsonArray{ QJsonObject{ { "algo", 1 }, { "value", mod.sha1 } }, QJsonObject{ { "algo", 2 }, { "value", "00" } } } } };
        for (auto it = changes.begin(); it != changes.end(); ++it)
            file.insert(it.key(), it.value());
        return QJsonDocument(QJsonObject{ { "data", QJsonObject{ { "exactMatches", QJsonArray{ QJsonObject{ { "id", 6 }, { "file", file } } } } } } }).toJson();
    }
    static QByteArray curseforgeProject(const QJsonObject& changes)
    {
        QJsonObject project{ { "id", 6 }, { "slug", "jei" }, { "name", "Just Enough Items" }, { "status", 4 }, { "isAvailable", true }, { "allowModDistribution", true } };
        for (auto it = changes.begin(); it != changes.end(); ++it)
            project.insert(it.key(), it.value());
        return QJsonDocument(QJsonObject{ { "data", QJsonArray{ project } } }).toJson();
    }

   private slots:
    void modrinthsFileIsHeldToTheHostsSum()
    {
        const WorldMod mod = wanted();
        const auto found = readModrinthFiles(modrinth(mod, modrinthFile(mod)), only(mod));
        QCOMPARE(found.size(), 1);
        const WorldMatch match = found.value(mod.sha1);
        QCOMPARE(match.where, Where::Modrinth);
        QCOMPARE(match.version.hashType, "sha512");
        QCOMPARE(match.version.hash, mod.sha512);
        QCOMPARE(match.version.fileSize, 10);
        // The site's name for it, never the friend's.
        QCOMPARE(match.version.fileName, "sodium-1.0.jar");

        WorldMod shorter = mod;
        shorter.sha512.clear();
        const auto bySha1 = readModrinthFiles(modrinth(mod, modrinthFile(mod)), only(shorter));
        QCOMPARE(bySha1.value(mod.sha1).version.hashType, "sha1");
        QCOMPARE(bySha1.value(mod.sha1).version.hash, mod.sha1);
    }
    void modrinthAnswersThatAreNotTaken()
    {
        const WorldMod mod = wanted();
        const auto none = [&](const QByteArray& body) { return readModrinthFiles(body, only(mod)).isEmpty(); };
        const auto with = [&](const QString& key, const QJsonValue& value) {
            QJsonObject file = modrinthFile(mod);
            file.insert(key, value);
            return none(modrinth(mod, file));
        };
        QVERIFY(with("hashes", QJsonObject{ { "sha1", mod.sha1 }, { "sha512", QString(128, 'b') } }));
        QVERIFY(with("hashes", QJsonObject{ { "sha1", QString(40, 'b') }, { "sha512", mod.sha512 } }));
        QVERIFY(with("url", "http://cdn.modrinth.com/a.jar"));
        QVERIFY(with("url", "https://cdn.modrinth.com.evil.example/a.jar"));
        QVERIFY(with("url", "https://evilmodrinth.com/a.jar"));
        QVERIFY(with("url", "https://cdn.modrinth.com@evil.example/a.jar"));
        QVERIFY(with("url", "https://cdn.modrinth.com:8443/a.jar"));
        QVERIFY(with("url", "file:///C:/a.jar"));
        QVERIFY(with("url", QJsonValue()));
        QVERIFY(with("filename", "../a.jar"));
        QVERIFY(with("filename", "a.exe"));
        // The size is the site's, and the friend's PC has to agree with it.
        QVERIFY(with("size", 11));
        QVERIFY(with("size", 0));
        QVERIFY(with("size", QJsonValue()));
        QVERIFY(none(modrinth(mod, modrinthFile(mod), "draft")));
        QVERIFY(none(modrinth(mod, modrinthFile(mod), "unlisted")));
        QVERIFY(none("nonsense"));
        QVERIFY(none("[]"));
        // Something nobody asked about.
        QVERIFY(readModrinthFiles(modrinth(mod, modrinthFile(mod)), only(wanted('b'))).isEmpty());
    }
    void onlyApprovedModrinthProjectsHaveAPage()
    {
        const WorldMod mod = wanted();
        const auto page = [&](const QByteArray& projects) {
            auto found = readModrinthFiles(modrinth(mod, modrinthFile(mod)), only(mod));
            listedOnModrinth(found, projects);
            return found.value(mod.sha1).page;
        };
        QCOMPARE(page(modrinthProject("approved")), "https://modrinth.com/mod/sodium");
        QCOMPARE(page(modrinthProject("archived")), "https://modrinth.com/mod/sodium");
        for (const char* status : { "processing", "unlisted", "private", "rejected", "withheld", "draft", "" })
            QVERIFY(page(modrinthProject(status)).isEmpty());
        QVERIFY(page("[]").isEmpty());
        // A slug becomes part of a file name.
        QCOMPARE(page(modrinthProject("approved", "../../x")), "https://modrinth.com/mod/AAAA");
    }

    void curseforgesShortSumDecidesNothing()
    {
        const WorldMod mod = wanted();
        const auto found = readCurseforgeFiles(curseforge({}, mod), only(mod));
        QCOMPARE(found.value(mod.sha1).where, Where::CurseForge);
        QCOMPARE(found.value(mod.sha1).version.hash, mod.sha512);
        // The same fingerprint, another file.
        QVERIFY(readCurseforgeFiles(curseforge({}, wanted('b')), only(mod)).isEmpty());
        QVERIFY(readCurseforgeFiles(curseforge({ { "hashes", QJsonArray{} } }, mod), only(mod)).isEmpty());
        QVERIFY(readCurseforgeFiles(curseforge({ { "fileStatus", 1 } }, mod), only(mod)).isEmpty());
        QVERIFY(readCurseforgeFiles(curseforge({ { "isAvailable", false } }, mod), only(mod)).isEmpty());
        QVERIFY(readCurseforgeFiles(curseforge({ { "fileLength", 11 } }, mod), only(mod)).isEmpty());
        QCOMPARE(found.value(mod.sha1).version.fileSize, 10);
        QVERIFY(readCurseforgeFiles(curseforge({ { "fileName", "..\\jei.jar" } }, mod), only(mod)).isEmpty());
    }
    void anAuthorWhoKeepsItOnCurseforgeIsRespected()
    {
        const WorldMod mod = wanted();
        auto closed = readCurseforgeFiles(curseforge({ { "downloadUrl", QJsonValue() } }, mod), only(mod));
        QCOMPARE(closed.value(mod.sha1).where, Where::CurseForgePage);
        QVERIFY(closed.value(mod.sha1).version.downloadUrl.isEmpty());
        // Said for the project, forgotten on the file.
        auto open = readCurseforgeFiles(curseforge({}, mod), only(mod));
        listedOnCurseforge(open, curseforgeProject({ { "allowModDistribution", false } }));
        QCOMPARE(open.value(mod.sha1).where, Where::CurseForgePage);
        QVERIFY(open.value(mod.sha1).version.downloadUrl.isEmpty());
        // An address that is not CurseForge's is no download either.
        auto elsewhere = readCurseforgeFiles(curseforge({ { "downloadUrl", "https://evil.example/jei-1.jar" } }, mod), only(mod));
        QVERIFY(elsewhere.value(mod.sha1).version.downloadUrl.isEmpty());
    }
    void onlyApprovedCurseforgeProjectsHaveAPage()
    {
        const WorldMod mod = wanted();
        const auto page = [&](const QJsonObject& changes) {
            auto found = readCurseforgeFiles(curseforge({}, mod), only(mod));
            listedOnCurseforge(found, curseforgeProject(changes));
            return found.value(mod.sha1).page;
        };
        QCOMPARE(page({}), "https://www.curseforge.com/minecraft/mc-mods/jei");
        QVERIFY(page({ { "status", 2 } }).isEmpty());
        QVERIFY(page({ { "isAvailable", false } }).isEmpty());
        QVERIFY(page({ { "slug", "../x" } }).isEmpty());
        QVERIFY(page({ { "id", 7 } }).isEmpty());
    }

    void aFolderIsReadAsItIsNow()
    {
        QTemporaryDir dir;
        const auto put = [&](const QString& name, const QByteArray& bytes) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(bytes);
        };
        put("a.jar", "not a jar, still a file");
        put("b.jar.disabled", "switched off");
        put("notes.txt", "mine");
        WorldModList::Of of;
        of.modsFolder = dir.path();
        of.minecraft = "1.21.1";
        // A game without a loader takes no mods, whatever lies in the folder.
        QVERIFY(WorldModList::read(of).mods.isEmpty());
        of.loader = Runtime::Loader::Fabric;
        const auto first = WorldModList::read(of);
        QCOMPARE(first.mods.size(), 1);
        QCOMPARE(first.mods[0].file, "a.jar");
        QCOMPARE(first.mods[0].size, 23);
        QCOMPARE(first.mods[0].sha512.size(), 128);
        QVERIFY(first.mods[0].fingerprint != 0);
        // Another file under the same name is another file.
        put("a.jar", "something else altogether");
        const auto second = WorldModList::read(of);
        QVERIFY(second.mods[0].sha1 != first.mods[0].sha1);
        QCOMPARE(WorldModList::readForComparing(of)[0].sha1, second.mods[0].sha1);

        of.modsFolder = dir.filePath("nowhere");
        QVERIFY(WorldModList::read(of).mods.isEmpty());
    }
};

QTEST_GUILESS_MAIN(WorldModsTest)

#include "WorldMods_test.moc"
