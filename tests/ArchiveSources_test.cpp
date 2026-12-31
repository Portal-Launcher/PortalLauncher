// SPDX-License-Identifier: GPL-3.0-only
// Archives that leave out what a site still has: what may be left out, that the archive says so, that it comes back whole or
// says what is missing, and that a Portal from before this neither restores such an archive half nor loses it.
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "FileSystem.h"
#include "net/ContentCache.h"
#include "portalsettings/InstanceArchive.h"

using namespace PortalSettings;

class ArchiveSourcesTest : public QObject {
    Q_OBJECT

    static bool write(const QString& path, const QByteArray& data)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }
    static QByteArray read(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    static QString sha1(const QByteArray& data) { return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex()); }
    static QString sha512(const QByteArray& data) { return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha512).toHex()); }

    static bool index(const QString& mods, const QString& slug, const QString& fileName, const QString& hash)
    {
        const QString text = QStringLiteral("name = \"%1 mod\"\nfilename = \"%2\"\nside = \"both\"\n[download]\nmode = \"url\"\nurl = \"https://cdn.modrinth.com/%2\"\n"
                                            "hash-format = \"sha512\"\nhash = \"%3\"\n[update.modrinth]\nmod-id = \"AAAA\"\nversion = \"BBBB\"\n")
                                 .arg(slug, fileName, hash);
        return write(mods + "/.index/" + slug + ".pw.toml", text.toUtf8());
    }
    static QByteArray modrinthAnswer(const QString& hash, qsizetype size, const QString& url)
    {
        const QJsonObject file{ { "hashes", QJsonObject{ { "sha1", hash } } }, { "size", static_cast<double>(size) }, { "url", url } };
        return QJsonDocument(QJsonObject{ { hash, QJsonObject{ { "files", QJsonArray{ file } } } } }).toJson();
    }

    const QByteArray m_big = QByteArray(300 * 1024, 'b');
    const QByteArray m_off = QByteArray(400 * 1024, 'o');

    // An instance with a mod in use, one switched off, one somebody changed, a small one, and a world.
    struct Setup {
        QTemporaryDir dir;
        QString instances;
        QString root;
        ArchiveInfo info;
        QString error;
    };
    void make(Setup& at)
    {
        QVERIFY(at.dir.isValid());
        at.instances = at.dir.path() + "/instances";
        at.root = at.instances + "/My pack";
        const QString mods = at.root + "/minecraft/mods";
        QVERIFY(write(at.root + "/instance.cfg", "name=My pack\n"));
        QVERIFY(write(mods + "/big.jar", m_big));
        QVERIFY(write(mods + "/off.jar.disabled", m_off));
        QVERIFY(write(mods + "/changed.jar", QByteArray(300 * 1024, 'x')));
        QVERIFY(write(mods + "/small.jar", "small"));
        QVERIFY(write(mods + "/mine.jar", QByteArray(300 * 1024, 'm')));
        QVERIFY(write(at.root + "/minecraft/saves/world/level.dat", "level"));
        QVERIFY(index(mods, "big", "big.jar", sha512(m_big)));
        QVERIFY(index(mods, "off", "off.jar", sha512(m_off)));
        QVERIFY(index(mods, "changed", "changed.jar", sha512("what it was")));
        QVERIFY(index(mods, "small", "small.jar", sha512("small")));

        ArchiveInfo& info = at.info;
        info.archiveId = QStringLiteral("ar-My pack-20261223-120000");
        info.name = QStringLiteral("My pack");
        info.folderName = QStringLiteral("My pack");
        info.instancesDir = at.instances;
        info.archivedAtMs = 1'700'000'000'000;
        info.madeBy = QStringLiteral("2.4.0");
        info.zipPath = zipPathFor(archiveFolder(at.dir.path()), info.archiveId);
        info.elsewhere = filesFromSites(at.root);
    }
    // Packed, described and gone, as Portal does it.
    void putAway(Setup& at)
    {
        takeModrinthAnswer(at.info.elsewhere, modrinthAnswer(sha1(m_big), m_big.size(), "https://cdn.modrinth.com/big.jar"));
        takeModrinthAnswer(at.info.elsewhere, modrinthAnswer(sha1(m_off), m_off.size(), "https://cdn.modrinth.com/off.jar"));
        QVERIFY2(packInstance(at.root, at.info, {}, nullptr, &at.error), qPrintable(at.error));
        QVERIFY2(saveInfo(at.info, &at.error), qPrintable(at.error));
        QVERIFY(QDir(at.root).removeRecursively());
    }

   private slots:
    void initTestCase()
    {
        QVERIFY(m_store.isValid());
        ContentCache::setFolder(m_store.filePath("content"));
    }
    void cleanupTestCase() { ContentCache::setFolder({}); }

    void onlyFilesAsTheyWereInstalledAreAskedAbout()
    {
        Setup at;
        make(at);
        QStringList paths;
        for (const ElsewhereFile& file : at.info.elsewhere)
            paths.append(file.path);
        paths.sort();
        QCOMPARE(paths, (QStringList{ "minecraft/mods/big.jar", "minecraft/mods/off.jar.disabled" }));
        QVERIFY(!modrinthQuestion(at.info.elsewhere).isEmpty());
        QVERIFY(curseforgeQuestion(at.info.elsewhere).isEmpty());
        // Nobody was asked yet, so nobody is said to have them.
        QVERIFY(confirmed(at.info.elsewhere).isEmpty());
    }

    void aSiteHasToNameTheSameFile()
    {
        ElsewhereFile file;
        file.path = QStringLiteral("minecraft/mods/a.jar");
        file.size = 300000;
        file.sha1 = QString(40, 'a');
        file.source = QStringLiteral("curseforge");
        file.version = QStringLiteral("55");
        const auto modrinth = [&file](const QByteArray& answer) {
            QList<ElsewhereFile> files{ file };
            takeModrinthAnswer(files, answer);
            return confirmed(files).size();
        };
        QCOMPARE(modrinth(modrinthAnswer(file.sha1, 300000, "https://cdn.modrinth.com/a.jar")), 1);
        QCOMPARE(modrinth(modrinthAnswer(file.sha1, 299999, "https://cdn.modrinth.com/a.jar")), 0);
        QCOMPARE(modrinth(modrinthAnswer(file.sha1, 300000, "http://cdn.modrinth.com/a.jar")), 0);
        QCOMPARE(modrinth(modrinthAnswer(QString(40, 'b'), 300000, "https://cdn.modrinth.com/a.jar")), 0);
        QCOMPARE(modrinth("{}"), 0);
        QCOMPARE(modrinth("<html>"), 0);

        const auto curseforge = [&file](const QJsonObject& change) {
            QJsonObject one{ { "id", 55 },
                             { "isAvailable", true },
                             { "fileLength", 300000 },
                             { "downloadUrl", "https://edge.forgecdn.net/a.jar" },
                             { "hashes", QJsonArray{ QJsonObject{ { "algo", 1 }, { "value", file.sha1 } } } } };
            for (auto it = change.begin(); it != change.end(); ++it)
                one.insert(it.key(), it.value());
            QList<ElsewhereFile> files{ file };
            takeCurseforgeAnswer(files, QJsonDocument(QJsonObject{ { "data", QJsonArray{ one } } }).toJson());
            return confirmed(files).size();
        };
        QCOMPARE(curseforge({}), 1);
        // The author wants it fetched by hand.
        QCOMPARE(curseforge({ { "downloadUrl", QJsonValue::Null } }), 0);
        QCOMPARE(curseforge({ { "isAvailable", false } }), 0);
        QCOMPARE(curseforge({ { "hashes", QJsonArray{ QJsonObject{ { "algo", 1 }, { "value", QString(40, 'c') } } } } }), 0);
        QCOMPARE(curseforge({ { "id", 56 } }), 0);
    }

    void withoutAnAnswerEverythingIsPackedAsBefore()
    {
        Setup at;
        make(at);
        QVERIFY2(packInstance(at.root, at.info, {}, nullptr, &at.error), qPrintable(at.error));
        QCOMPARE(at.info.format, 1);
        QVERIFY(at.info.elsewhere.isEmpty());
        QVERIFY2(saveInfo(at.info, &at.error), qPrintable(at.error));
        // Exactly what a Portal from before this wrote, so that one can restore it too.
        const QJsonObject json = QJsonDocument::fromJson(read(QDir(archiveFolder(at.dir.path())).filePath(at.info.archiveId + ".json"))).object();
        QVERIFY(!json.contains("format"));
        QCOMPARE(json.value("folderName").toString(), QStringLiteral("My pack"));

        QVERIFY(QDir(at.root).removeRecursively());
        const auto listed = listArchives(archiveFolder(at.dir.path()));
        QCOMPARE(listed.size(), 1);
        QVERIFY2(restoreArchive(listed.at(0), &at.error), qPrintable(at.error));
        QCOMPARE(read(at.root + "/minecraft/mods/big.jar"), m_big);
    }

    void whatASiteHasComesBackFromItsStore()
    {
        Setup at;
        make(at);
        // Another instance still uses the one that is on.
        const QString other = at.dir.path() + "/other/big.jar";
        QVERIFY(write(other, m_big));
        ContentCache::store("sha1", sha1(m_big), other);
        putAway(at);
        QCOMPARE(at.info.format, 2);
        QCOMPARE(at.info.elsewhere.size(), 2);
        QVERIFY(at.info.originalBytes > at.info.bytes);

        const auto listed = listArchives(archiveFolder(at.dir.path()));
        QCOMPARE(listed.size(), 1);
        QCOMPARE(listed.at(0).name, QStringLiteral("My pack"));
        QCOMPARE(listed.at(0).folderName, QStringLiteral("My pack"));
        QCOMPARE(listed.at(0).elsewhere.size(), 2);

        ArchiveRestore work(listed.at(0));
        QVERIFY2(work.unpack(&at.error), qPrintable(at.error));
        QCOMPARE(work.missing().size(), 1);
        QCOMPARE(work.missing().at(0).path, QStringLiteral("minecraft/mods/off.jar.disabled"));
        // Half of it is never seen.
        QVERIFY(!QFileInfo::exists(at.root));
        // What a download brought, here the right thing.
        QVERIFY(write(work.placeOf(work.missing().at(0)), m_off));
        QVERIFY2(work.finish(&at.error), qPrintable(at.error));
        QVERIFY(work.missing().isEmpty());
        QCOMPARE(read(at.root + "/minecraft/mods/big.jar"), m_big);
        QCOMPARE(read(at.root + "/minecraft/mods/off.jar.disabled"), m_off);
        QCOMPARE(read(at.root + "/minecraft/mods/mine.jar"), QByteArray(300 * 1024, 'm'));
        QCOMPARE(read(at.root + "/minecraft/saves/world/level.dat"), QByteArray("level"));
        QVERIFY(!QFileInfo::exists(at.root + "/" + MissingFiles::fileName()));
        QFile::remove(other);
    }

    void whatNobodyHasIsNamedAndTheInstanceOpensAllTheSame()
    {
        Setup at;
        make(at);
        // Two bytes nobody else has, so the store has neither.
        const QString mods = at.root + "/minecraft/mods";
        const QByteArray lonely(310 * 1024, 'z');
        QVERIFY(write(mods + "/off.jar.disabled", lonely));
        QVERIFY(index(mods, "off", "off.jar", sha512(lonely)));
        at.info.elsewhere = filesFromSites(at.root);
        takeModrinthAnswer(at.info.elsewhere, modrinthAnswer(sha1(lonely), lonely.size(), "https://cdn.modrinth.com/off.jar"));
        putAway(at);
        const auto listed = listArchives(archiveFolder(at.dir.path()));
        QCOMPARE(listed.size(), 1);

        ArchiveRestore work(listed.at(0));
        QVERIFY2(work.unpack(&at.error), qPrintable(at.error));
        ElsewhereFile left;
        for (const ElsewhereFile& file : work.missing()) {
            if (file.path.contains("off"))
                left = file;
            else
                QVERIFY(write(work.placeOf(file), m_big));
        }
        QVERIFY(!left.path.isEmpty());
        // Something else came in its place.
        QVERIFY(write(work.placeOf(left), "<html>Not found</html>"));
        QVERIFY2(work.finish(&at.error), qPrintable(at.error));
        QCOMPARE(work.missing().size(), 1);
        QVERIFY(QFileInfo::exists(at.root + "/instance.cfg"));
        QVERIFY(!QFileInfo::exists(at.root + "/minecraft/mods/off.jar.disabled"));

        // It is known the next day as well.
        const auto noted = MissingFiles::read(at.root);
        QCOMPARE(noted.size(), 1);
        QCOMPARE(noted.at(0).title(), QStringLiteral("off mod"));
        QVERIFY(!noted.at(0).urls.isEmpty());
        // Portal drops the index of a mod that is not there. It comes back with the mod.
        const QString entry = at.root + "/minecraft/mods/.index/off.pw.toml";
        const QByteArray was = read(entry);
        QVERIFY(!was.isEmpty());
        QVERIFY(QFile::remove(entry));
        MissingFiles::giveIndexBack(at.root, noted.at(0));
        QCOMPARE(read(entry), was);
        // Put there by hand and switched on: it is not missing any more.
        QVERIFY(write(at.root + "/minecraft/mods/off.jar", lonely));
        QVERIFY(MissingFiles::read(at.root).isEmpty());
        QVERIFY(MissingFiles::write(at.root, {}).isEmpty());
        QVERIFY(!QFileInfo::exists(at.root + "/" + MissingFiles::fileName()));
    }

    void aFileThatChangedAfterTheQuestionIsPacked()
    {
        Setup at;
        make(at);
        takeModrinthAnswer(at.info.elsewhere, modrinthAnswer(sha1(m_big), m_big.size(), "https://cdn.modrinth.com/big.jar"));
        const QByteArray newer(300 * 1024 + 7, 'n');
        QVERIFY(write(at.root + "/minecraft/mods/big.jar", newer));
        QVERIFY2(packInstance(at.root, at.info, {}, nullptr, &at.error), qPrintable(at.error));
        QCOMPARE(at.info.format, 1);
        QVERIFY2(saveInfo(at.info, &at.error), qPrintable(at.error));
        QVERIFY(QDir(at.root).removeRecursively());
        QVERIFY2(restoreArchive(listArchives(archiveFolder(at.dir.path())).at(0), &at.error), qPrintable(at.error));
        QCOMPARE(read(at.root + "/minecraft/mods/big.jar"), newer);
    }

    void anOlderPortalLeavesItAlone()
    {
        Setup at;
        make(at);
        putAway(at);
        // What a Portal from before this reads: name, folder and zip. Without a folder it refuses, and it says which one can.
        const QJsonObject json = QJsonDocument::fromJson(read(QDir(archiveFolder(at.dir.path())).filePath(at.info.archiveId + ".json"))).object();
        QCOMPARE(json.value("folderName").toString(), QString());
        QVERIFY(json.value("name").toString().contains(QStringLiteral("2.4.0")));
        QVERIFY(json.value("name").toString().contains(QStringLiteral("My pack")));
        ArchiveInfo older = at.info;
        older.format = 1;
        older.elsewhere.clear();
        older.folderName.clear();
        QVERIFY(!restoreArchive(older, &at.error));
        // Even one that lost the description and took the folder from the zip's name.
        older.folderName = QStringLiteral("My pack");
        QVERIFY(!restoreArchive(older, &at.error));
        QVERIFY(!QFileInfo::exists(at.root));
        QVERIFY(QFileInfo::exists(at.info.zipPath));
        // Nothing is left behind of the try.
        QCOMPARE(QDir(at.instances).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList());

        // And this one leaves alone what a newer one made.
        ArchiveInfo newer = at.info;
        newer.format = NewestArchiveFormat + 1;
        QVERIFY(!restoreArchive(newer, &at.error));
    }

    void theZipAloneIsEnough()
    {
        Setup at;
        make(at);
        putAway(at);
        QVERIFY(QFile::remove(QDir(archiveFolder(at.dir.path())).filePath(at.info.archiveId + ".json")));
        const auto listed = listArchives(archiveFolder(at.dir.path()), at.instances);
        QCOMPARE(listed.size(), 1);
        QCOMPARE(listed.at(0).name, QStringLiteral("My pack"));
        QCOMPARE(listed.at(0).folderName, QStringLiteral("My pack"));
        QCOMPARE(listed.at(0).elsewhere.size(), 2);
        QVERIFY2(restoreArchive(listed.at(0), &at.error), qPrintable(at.error));
        QVERIFY(QFileInfo::exists(at.root + "/instance.cfg"));
        QVERIFY(!MissingFiles::read(at.root).isEmpty());
    }

    void anArchiveOnADriveThatIsGoneStaysInTheList()
    {
        Setup at;
        make(at);
        const QString drive = at.dir.path() + "/drive";
        const QString main = archiveFolder(at.dir.path());
        at.info.zipPath = zipPathFor(drive + "/archives", at.info.archiveId);
        at.info.infoFile = QDir(main).filePath(at.info.archiveId + ".json");
        putAway(at);
        QCOMPARE(listArchives(main).size(), 1);
        QVERIFY(!listArchives(main).at(0).away);

        QVERIFY(QDir().rename(drive, at.dir.path() + "/unplugged"));
        const auto listed = listArchives(main);
        QCOMPARE(listed.size(), 1);
        QVERIFY(listed.at(0).away);
        QCOMPARE(listed.at(0).name, QStringLiteral("My pack"));
        QVERIFY(!restoreArchive(listed.at(0), &at.error));
        QCOMPARE(filesOfArchive(listed.at(0)), QStringList{ at.info.infoFile });

        QVERIFY(QDir().rename(at.dir.path() + "/unplugged", drive));
        QVERIFY2(restoreArchive(listArchives(main).at(0), &at.error), qPrintable(at.error));
        QVERIFY(QFileInfo::exists(at.root + "/instance.cfg"));
    }

    void aStoppedArchiveLeavesNothing()
    {
        Setup at;
        make(at);
        std::atomic_bool stop{ true };
        QVERIFY(!packInstance(at.root, at.info, {}, &stop, &at.error));
        QVERIFY(!QFileInfo::exists(at.info.zipPath));
        QVERIFY(QFileInfo::exists(at.root + "/minecraft/mods/big.jar"));
        QVERIFY(QDir(archiveFolder(at.dir.path())).entryList(QDir::Files).isEmpty());
    }

    void aDeleteThatWasCutOffIsFinishedLater()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path() + "/pack";
        QVERIFY(write(root + "/instance.cfg", "a"));
        QVERIFY(write(root + "/minecraft/options.txt", "b"));
        QVERIFY(FS::deleteWhole(root));
        QCOMPARE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList());

        // Cut off after the first step: out of the library at once, and cleared the next time.
        QVERIFY(write(root + "/instance.cfg", "a"));
        QVERIFY(QDir().rename(root, dir.path() + "/.moved-12345678"));
        QVERIFY(write(dir.path() + "/other/instance.cfg", "c"));
        FS::clearDeleted(dir.path());
        QCOMPARE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{ "other" });
    }

   private:
    QTemporaryDir m_store;
};

QTEST_GUILESS_MAIN(ArchiveSourcesTest)

#include "ArchiveSources_test.moc"
