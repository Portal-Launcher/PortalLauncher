// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Files going into an instance: all of them with the notes of where they came from, or none. Every file here is on
 *  this PC already, so nothing is asked of a site.
 */
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

#include "archive/ArchiveWriter.h"
#include "discover/DiscoverByHand.h"
#include "discover/DiscoverContent.h"
#include "discover/DiscoverInstall.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/mod/MetadataHandler.h"
#include "net/SizeValidator.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#include "store/ContentSwap.h"

using Discovery::FilesTask;
using Discovery::InstallStep;

class DiscoverInstallTest : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_temp;

    QString root() const { return m_temp->filePath("instance"); }
    QString game() const { return root() + "/minecraft"; }
    QString mods() const { return game() + "/mods"; }

    // A mod's file as Fabric reads it.
    static void jar(const QString& path, const QByteArray& id, const QByteArray& version)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        MMCZip::ArchiveWriter zip(path);
        QVERIFY(zip.open().has_value());
        const QByteArray says = "{\"schemaVersion\":1,\"id\":\"" + id + "\",\"version\":\"" + version + "\"}";
        QVERIFY(zip.addFile("fabric.mod.json", says).has_value());
        QVERIFY(zip.close().has_value());
    }

    static QByteArray bytesOf(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(not there)");
    }

    // Everything in the game folder, with its bytes.
    QMap<QString, QByteArray> all() const
    {
        QMap<QString, QByteArray> out;
        QDirIterator it(game(), QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            out.insert(QDir(game()).relativeFilePath(path), bytesOf(path));
        }
        return out;
    }

    static QString sha1Of(const QByteArray& bytes) { return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex()); }

    // One file of a project, fetched by hand to the folder beside the instance.
    InstallStep step(const QString& project, const QString& version)
    {
        InstallStep out;
        out.pack.addonId = QString("id-" + project);
        out.pack.name = project;
        out.pack.slug = project;
        out.pack.provider = ModPlatform::ResourceProvider::MODRINTH;
        out.version.addonId = out.pack.addonId;
        out.version.fileId = QString(project + "-" + version);
        out.version.version = version;
        out.version.fileName = project + "-" + version + ".jar";
        out.folder = mods();
        out.indexDir = mods() + "/.index";
        out.title = project;
        out.local = m_temp->filePath("got/" + out.version.fileName);
        jar(out.local, project.toUtf8(), version.toUtf8());
        return out;
    }

    std::unique_ptr<FilesTask> task(const QList<InstallStep>& steps) const
    {
        auto out = std::make_unique<FilesTask>(steps, "1.21.1", "fabric");
        out->setInstance(root(), game());
        return out;
    }

    // Empty when it went in, else what it said.
    static QString run(FilesTask& task)
    {
        QSignalSpy finished(&task, &Task::finished);
        task.start();
        if (finished.isEmpty() && !finished.wait(20000))
            return "it never ended";
        return task.wasSuccessful() ? QString() : (task.failReason().isEmpty() ? QString("stopped") : task.failReason());
    }

    QString install(const QList<InstallStep>& steps)
    {
        auto one = task(steps);
        return run(*one);
    }

    QString noted(const QString& slug) const { return Metadata::get(QDir(mods() + "/.index"), slug).filename; }

   private slots:
    void init()
    {
        m_temp = std::make_unique<QTemporaryDir>();
        QVERIFY(m_temp->isValid());
        QVERIFY(QDir().mkpath(mods()));
    }
    void cleanup() { ContentSwap::s_cutAfter = -1; }

    void filesArriveWithTheirNotes()
    {
        QCOMPARE(install({ step("lantern", "1"), step("compass", "4") }), QString());
        QCOMPARE(bytesOf(mods() + "/lantern-1.jar"), bytesOf(m_temp->filePath("got/lantern-1.jar")));
        QCOMPARE(noted("lantern"), "lantern-1.jar");
        QCOMPARE(noted("compass"), "compass-4.jar");
        // Two files and two notes, and nothing left over from the work.
        QCOMPARE(all().size(), 4);
        // What was fetched by hand is still where the player saved it.
        QVERIFY(QFile::exists(m_temp->filePath("got/lantern-1.jar")));
    }

    // The game reads data packs out of a world's own folder, and nowhere else.
    void dataPacksGoIntoAWorld()
    {
        const QString saves = game() + "/saves";
        QVERIFY(QDir().mkpath(saves + "/Not a world"));
        for (const char* name : { "/Home", "/Second" }) {
            QVERIFY(QDir().mkpath(saves + name));
            QFile level(saves + name + "/level.dat");
            QVERIFY(level.open(QIODevice::WriteOnly) && level.write("x") == 1);
        }
        QVERIFY(Discovery::worldPacksDir(saves, "Not a world").isEmpty());
        QVERIFY(Discovery::worldPacksDir(saves, "Gone").isEmpty());
        QVERIFY(Discovery::worldPacksDir(saves, "../saves/Home").isEmpty());
        QVERIFY(Discovery::worldPacksDir(saves, "..").isEmpty());
        QVERIFY(Discovery::worldPacksDir(saves, "").isEmpty());

        InstallStep pack = step("terralith", "2");
        pack.folder = Discovery::worldPacksDir(saves, "Home");
        pack.indexDir = pack.folder + "/.index";
        QCOMPARE(QDir::cleanPath(pack.folder), QDir::cleanPath(saves + "/Home/datapacks"));
        QCOMPARE(install({ pack }), QString());
        QVERIFY(QFile::exists(saves + "/Home/datapacks/terralith-2.jar"));

        const QList<Discovery::WorldPacks> worlds = Discovery::readWorlds(saves);
        QCOMPARE(worlds.size(), 2);
        for (const Discovery::WorldPacks& world : worlds) {
            QCOMPARE(world.name, world.folder);
            QCOMPARE(world.set.contains("id-terralith"), world.folder == "Home");
        }
    }

    // A download can take long enough to delete the world meanwhile. Its folder must not come back without it.
    void aWorldThatIsGoneTakesNothing()
    {
        const QString home = game() + "/saves/Home";
        QVERIFY(QDir().mkpath(home));
        QFile level(home + "/level.dat");
        QVERIFY(level.open(QIODevice::WriteOnly) && level.write("x") == 1);
        level.close();
        InstallStep pack = step("terralith", "2");
        pack.folder = Discovery::worldPacksDir(game() + "/saves", "Home");
        pack.indexDir = pack.folder + "/.index";
        pack.world = home;
        QVERIFY(QDir(home).removeRecursively());
        // What goes in with it stays out as well: all of it, or none.
        QVERIFY(!install({ step("lantern", "1"), pack }).isEmpty());
        QVERIFY(!QFile::exists(home));
        QVERIFY(!QFile::exists(mods() + "/lantern-1.jar"));

        QVERIFY(QDir().mkpath(home));
        QVERIFY(level.open(QIODevice::WriteOnly) && level.write("x") == 1);
        level.close();
        QCOMPARE(install({ pack }), QString());
        QVERIFY(QFile::exists(home + "/datapacks/terralith-2.jar"));
    }

    void oneThatIsMissingStopsAllOfThem()
    {
        QCOMPARE(install({ step("lantern", "1") }), QString());
        const auto before = all();
        const InstallStep newer = step("lantern", "2");
        const InstallStep lost = step("compass", "4");
        QVERIFY(QFile::remove(lost.local));
        QVERIFY(install({ newer, lost }).contains("compass-4.jar"));
        QCOMPARE(all(), before);
        // And the next try is not held up by this one.
        QCOMPARE(install({ newer }), QString());
        QVERIFY(!QFile::exists(mods() + "/lantern-1.jar"));
        QCOMPARE(noted("lantern"), "lantern-2.jar");
    }

    void aNameFromASiteStaysInItsFolder()
    {
        const auto before = all();
        InstallStep one = step("lantern", "1");
        one.version.fileName = "../../outside.jar";
        QVERIFY(!install({ one }).isEmpty());
        QCOMPARE(all(), before);
        QVERIFY(!QFile::exists(root() + "/outside.jar"));
    }

    void whatWasSwitchedOffStaysOff()
    {
        QCOMPARE(install({ step("lantern", "1") }), QString());
        QVERIFY(QFile::rename(mods() + "/lantern-1.jar", mods() + "/lantern-1.jar.disabled"));
        InstallStep newer = step("lantern", "2");
        newer.previousFile = "lantern-1.jar";
        QCOMPARE(install({ newer }), QString());
        QCOMPARE(QDir(mods()).entryList(QDir::Files), QStringList{ "lantern-2.jar.disabled" });
        // Asked for as something the instance does not have, it comes in switched on.
        QCOMPARE(install({ step("lantern", "3") }), QString());
        QCOMPARE(QDir(mods()).entryList(QDir::Files), QStringList{ "lantern-3.jar" });
    }

    // Following a friend's world: what the player put there makes room and is kept, what Portal put there goes.
    void ownModsAreSwitchedOffAndNotRemoved()
    {
        QCOMPARE(install({ step("lantern", "1"), step("compass", "1") }), QString());
        const QByteArray mine = bytesOf(mods() + "/lantern-1.jar");
        InstallStep newer = step("lantern", "2");
        newer.previousFile = "lantern-1.jar";
        newer.switchOff = true;
        InstallStep other = step("compass", "2");
        other.previousFile = "compass-1.jar";
        other.switchOff = true;
        other.portalPut = { sha1Of(bytesOf(mods() + "/compass-1.jar")) };
        QCOMPARE(install({ newer, other }), QString());
        QCOMPARE(QDir(mods()).entryList(QDir::Files, QDir::Name), (QStringList{ "compass-2.jar", "lantern-1.jar.disabled", "lantern-2.jar" }));
        QCOMPARE(bytesOf(mods() + "/lantern-1.jar.disabled"), mine);

        // Under the very same name, and with an older copy that was switched off before.
        jar(mods() + "/lantern-2.jar", "lantern", "2-by-hand");
        const QByteArray byHand = bytesOf(mods() + "/lantern-2.jar");
        jar(mods() + "/lantern-2.jar.disabled", "lantern", "2-older");
        InstallStep same = step("lantern", "2");
        same.previousFile = "lantern-2.jar";
        same.switchOff = true;
        QCOMPARE(install({ same }), QString());
        QCOMPARE(bytesOf(mods() + "/lantern-2.jar"), bytesOf(same.local));
        QCOMPARE(bytesOf(mods() + "/lantern-2 (2).jar.disabled"), byHand);
        QVERIFY(QFile::exists(mods() + "/lantern-2.jar.disabled"));

        // A plus sign as links write it stays as it is in the name.
        jar(mods() + "/map-1%2B2.jar", "map", "by-hand");
        jar(mods() + "/map-1%2B2.jar.disabled", "map", "older");
        InstallStep coded = step("map", "1%2B2");
        coded.previousFile = "map-1%2B2.jar";
        coded.switchOff = true;
        QCOMPARE(install({ coded }), QString());
        QVERIFY(QFile::exists(mods() + "/map-1%2B2 (2).jar.disabled"));
    }

    // It was the right file when it was found among the downloads, and is another one by the time it goes in.
    void aFileThatChangedInDownloadsStaysOut()
    {
        InstallStep one = step("lantern", "1");
        one.version.hashType = "sha1";
        one.version.hash = sha1Of(bytesOf(one.local));
        QCOMPARE(install({ one }), QString());
        const auto before = all();
        InstallStep two = step("lantern", "2");
        two.previousFile = "lantern-1.jar";
        two.version.hashType = "sha1";
        two.version.hash = sha1Of(bytesOf(two.local));
        jar(two.local, "lantern", "swapped");
        QVERIFY(!install({ two }).isEmpty());
        QCOMPARE(all(), before);
    }

    void aDownloadStopsAtItsSize()
    {
        Net::SizeValidator size(10);
        size.init();
        size.write(QByteArray(10, 'a'));
        QVERIFY(size.soFar().has_value());
        QVERIFY(size.validate().has_value());
        size.write("b");
        QVERIFY(!size.soFar().has_value());
        // Another try starts from nothing.
        size.init();
        QVERIFY(size.soFar().has_value());
    }

    // A friend's world needs one mod that is switched off here, and cannot have another that is on.
    void modsAreSwitchedInTheSameChange()
    {
        QCOMPARE(install({ step("lantern", "1"), step("minimap", "3") }), QString());
        QVERIFY(QFile::rename(mods() + "/lantern-1.jar", mods() + "/lantern-1.jar.disabled"));
        const auto before = all();
        const auto change = [this](const InstallStep& with) {
            auto one = task({ with });
            one->setWake({ { mods(), "lantern-1.jar", "Lantern" } });
            one->setRest({ { mods(), "minimap-3.jar", "Minimap" } });
            return one;
        };
        // It does not work out: nothing is switched either.
        InstallStep lost = step("compass", "4");
        QVERIFY(QFile::remove(lost.local));
        QVERIFY(!run(*change(lost)).isEmpty());
        QCOMPARE(all(), before);

        auto one = change(step("compass", "4"));
        QCOMPARE(run(*one), QString());
        QCOMPARE(QDir(mods()).entryList(QDir::Files, QDir::Name), (QStringList{ "compass-4.jar", "lantern-1.jar", "minimap-3.jar.disabled" }));
        QCOMPARE(one->woken(), QStringList{ "Lantern" });
    }

    void oneModIsNeverThereTwice()
    {
        // Put in by hand, under a name no site gave it.
        jar(mods() + "/my own lantern.jar", "lantern", "0.9");
        const QByteArray own = bytesOf(mods() + "/my own lantern.jar");
        InstallStep needed = step("lantern", "1");
        needed.dependency = true;
        auto one = task({ needed, step("compass", "4") });
        QCOMPARE(run(*one), QString());
        // Something else only needs it: the player's own stays.
        QCOMPARE(one->alreadyThere(), QStringList{ "lantern" });
        QCOMPARE(bytesOf(mods() + "/my own lantern.jar"), own);
        QVERIFY(!QFile::exists(mods() + "/lantern-1.jar"));
        // Asked for by name: it takes the place of the old one.
        QCOMPARE(install({ step("lantern", "1") }), QString());
        QCOMPARE(QDir(mods()).entryList(QDir::Files, QDir::Name), (QStringList{ "compass-4.jar", "lantern-1.jar" }));
    }

    void aCopyBeingMadeIsWaitedForAndCanBeStopped()
    {
        QCOMPARE(install({ step("lantern", "1") }), QString());
        const auto before = all();
        auto reading = std::make_unique<FolderSwap::Reading>(root());
        auto stopped = task({ step("lantern", "2") });
        QSignalSpy ended(stopped.get(), &Task::finished);
        stopped->start();
        QTRY_VERIFY_WITH_TIMEOUT(stopped->getStatus().contains("copy"), 10000);
        QCOMPARE(ended.size(), 0);
        QCOMPARE(bytesOf(mods() + "/lantern-1.jar"), before.value("mods/lantern-1.jar"));
        QVERIFY(!QFile::exists(mods() + "/lantern-2.jar"));
        QVERIFY(stopped->abort());
        QCOMPARE(ended.size(), 1);
        // Once the copy is done it must not go in after all.
        reading.reset();
        QTest::qWait(1500);
        QCOMPARE(all(), before);

        reading = std::make_unique<FolderSwap::Reading>(root());
        auto waits = task({ step("lantern", "2") });
        QSignalSpy arrived(waits.get(), &Task::finished);
        waits->start();
        QTRY_VERIFY_WITH_TIMEOUT(waits->getStatus().contains("copy"), 10000);
        reading.reset();
        QTRY_COMPARE_WITH_TIMEOUT(arrived.size(), 1, 10000);
        QVERIFY(waits->wasSuccessful());
        QVERIFY(QFile::exists(mods() + "/lantern-2.jar"));
    }

    // A shared pack updates while a friend's mods are on their way: one after the other, never both.
    void itComesAfterTheUpdateOfASharedPack()
    {
        auto update = std::make_unique<QObject>();
        QVERIFY(!ModrinthShared::PackTurn::get()->take(root(), update.get(), [] {}));
        auto one = task({ step("lantern", "1") });
        QSignalSpy ended(one.get(), &Task::finished);
        one->start();
        QTest::qWait(300);
        QCOMPARE(ended.size(), 0);
        QVERIFY(all().isEmpty());
        ModrinthShared::PackTurn::get()->done(update.get());
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 10000);
        QVERIFY(one->wasSuccessful());
        QVERIFY(!ModrinthShared::PackTurn::get()->busy(root()));
    }

    void aDeletedInstanceDoesNotComeBack()
    {
        const InstallStep one = step("lantern", "1");
        QVERIFY(QDir(root()).removeRecursively());
        QVERIFY(!install({ one }).isEmpty());
        QVERIFY(!QDir(root()).exists());
    }

    void aPowerCutLeavesTheOldOrTheNew()
    {
        QCOMPARE(install({ step("lantern", "1"), step("compass", "4") }), QString());
        const auto before = all();
        int whole = 0;
        for (int cut = 0; cut < 40 && whole == 0; cut++) {
            ContentSwap::s_cutAfter = cut;
            auto one = task({ step("lantern", "2"), step("compass", "5") });
            QSignalSpy ended(one.get(), &Task::finished);
            one->start();
            if (ended.isEmpty())
                ended.wait(5000);
            ContentSwap::s_cutAfter = -1;
            // The next start of the launcher.
            QVERIFY(ContentSwap::recover(game()) != ContentSwap::Recovered::Stuck);
            const QStringList files = QDir(mods()).entryList(QDir::Files, QDir::Name);
            if (files.contains("lantern-2.jar")) {
                QCOMPARE(files, (QStringList{ "compass-5.jar", "lantern-2.jar" }));
                QCOMPARE(noted("lantern"), "lantern-2.jar");
                QCOMPARE(noted("compass"), "compass-5.jar");
                whole++;
            } else {
                QCOMPARE(all(), before);
            }
        }
        QCOMPARE(whole, 1);
    }

    // Files a person downloads in the browser: found by what is in them, under whatever name the browser gave.
    void aFileFetchedByHandIsKnownByItsHash()
    {
        const QString downloads = m_temp->filePath("Downloads");
        const QString shared = m_temp->filePath("shared mods");
        QVERIFY(QDir().mkpath(downloads + "/Mods"));
        QVERIFY(QDir().mkpath(shared));
        const auto put = [](const QString& path, const QByteArray& bytes) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
        };
        const auto wanted = [&](const QString& name, qint64 size, const QByteArray& bytes) {
            return QList<Discovery::HandFile>{ { "0", name, size, "sha1", bytes.isEmpty() ? QString() : sha1Of(bytes) } };
        };
        const QList<Discovery::HandFolder> flat{ { downloads, false, false }, { shared, true, true } };
        const QList<Discovery::HandFolder> deep{ { downloads, true, false }, { shared, true, true } };

        // The one of an older version lies there under the name; the right one is the second copy.
        QVERIFY(put(downloads + "/lantern+1.jar", "old lantern"));
        QVERIFY(put(downloads + "/lantern+1 (1).jar", "the lantern"));
        Discovery::HandLook look = Discovery::findByHand(wanted("lantern+1.jar", 11, "the lantern"), flat, {}, {});
        QCOMPARE(look.found.size(), 1);
        QCOMPARE(look.found.first().path, QFileInfo(downloads + "/lantern+1 (1).jar").absoluteFilePath());
        QVERIFY(!look.found.first().keep);
        // A pack does not say how big it is; then the name has to be nearly the one.
        QCOMPARE(Discovery::findByHand(wanted("lantern+1.jar", 0, "the lantern"), flat, {}, look.sums).found.size(), 1);
        QCOMPARE(Discovery::findByHand(wanted("compass.jar", 0, "the lantern"), flat, {}, {}).found.size(), 0);

        // Without a hash only its own name counts, never the size by itself.
        QCOMPARE(Discovery::findByHand(wanted("compass.jar", 11, {}), flat, {}, {}).found.size(), 0);
        QCOMPARE(Discovery::findByHand(wanted("lantern+1.jar", 500, {}), flat, {}, {}).found.size(), 0);
        QCOMPARE(Discovery::findByHand(wanted("lantern+1.jar", 11, {}), flat, {}, {}).found.size(), 1);

        // Folders inside it only when asked to, and the shared folder always.
        QVERIFY(put(downloads + "/Mods/compass.jar", "the compass"));
        QCOMPARE(Discovery::findByHand(wanted("compass.jar", 11, "the compass"), flat, {}, {}).found.size(), 0);
        QCOMPARE(Discovery::findByHand(wanted("compass.jar", 11, "the compass"), deep, {}, {}).found.size(), 1);
        QVERIFY(put(shared + "/compass.jar", "the compass"));
        look = Discovery::findByHand(wanted("compass.jar", 11, "the compass"), flat, {}, {});
        QCOMPARE(look.found.size(), 1);
        QVERIFY(look.found.first().keep);
        // What an instance uses stays too when its folder is somewhere below the downloads.
        QVERIFY(QFile::remove(shared + "/compass.jar"));
        look = Discovery::findByHand(wanted("compass.jar", 11, "the compass"), deep, { m_temp->filePath("elsewhere") }, {});
        QCOMPARE(look.found.size(), 1);
        QVERIFY(!look.found.first().keep);
        look = Discovery::findByHand(wanted("compass.jar", 11, "the compass"), deep, { downloads + "/Mods" }, {});
        QCOMPARE(look.found.size(), 1);
        QVERIFY(look.found.first().keep);

        // A file that is not there yet, a folder that is gone, and one that is still being written.
        QVERIFY(put(downloads + "/map.jar", {}));
        QCOMPARE(Discovery::findByHand(wanted("map.jar", 0, {}), { { downloads, false, false }, { m_temp->filePath("gone"), true, false }, { QString(), true, false } }, {}, {}).found.size(), 0);
        QVERIFY(put(downloads + "/map.jar", "the"));
        look = Discovery::findByHand(wanted("map.jar", 7, "the map"), flat, {}, {});
        QCOMPARE(look.found.size(), 0);
        QVERIFY(put(downloads + "/map.jar", "the map"));
        QCOMPARE(Discovery::findByHand(wanted("map.jar", 7, "the map"), flat, {}, look.sums).found.size(), 1);
    }

#ifdef Q_OS_WIN32
    void aModTheGameHoldsStopsAllOfIt()
    {
        QCOMPARE(install({ step("lantern", "1"), step("compass", "4") }), QString());
        const auto before = all();
        QFile held(mods() + "/lantern-1.jar");
        QVERIFY(held.open(QIODevice::ReadOnly));
        QVERIFY(install({ step("compass", "5"), step("lantern", "2") }).contains("lantern-1.jar"));
        held.close();
        QCOMPARE(all(), before);
    }
#endif
};

QTEST_GUILESS_MAIN(DiscoverInstallTest)

#include "DiscoverInstall_test.moc"
