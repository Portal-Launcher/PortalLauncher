// SPDX-License-Identifier: GPL-3.0-only
/*
 *  An update of a pack is there or it is not. The power goes out before every single step, and the folder has to be
 *  the old version or the new one afterwards, to the last byte.
 */
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QTemporaryDir>
#include <QJsonObject>
#include <QTest>
#include <filesystem>
#include <memory>

#include "FileSystem.h"
#include "minecraft/FolderSwap.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

using Tree = QMap<QString, QByteArray>;

void put(const QString& path, const QByteArray& data)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(data), data.size());
}

Tree treeOf(const QString& root)
{
    Tree tree;
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile file(it.next());
        tree.insert(QDir(root).relativeFilePath(file.fileName()), file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(held)"));
    }
    return tree;
}

QStringList foldersOf(const QString& root)
{
    QStringList folders;
    QDirIterator it(root, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext())
        folders.append(QDir(root).relativeFilePath(it.next()));
    folders.sort();
    return folders;
}

// A pack in version 1 that somebody has played, and version 2 of it, ready to go in.
struct Pack {
    QTemporaryDir dir;
    QString live = dir.filePath("instances/pack");
    QString staged = dir.filePath("instances/.tmp/abc");
    Tree before;
    Tree after;

    Pack()
    {
        const QString deep = QString(60, QLatin1Char('d')) + '/' + QString(60, QLatin1Char('e')) + '/' + QString(60, QLatin1Char('f')) + '/' +
                             QString(60, QLatin1Char('g')) + QStringLiteral("/long.json");
        put(live + "/instance.cfg", "[General]\nname=Mine\nnotes=mine\ntotalTimePlayed=7200\n");
        put(live + "/mmc-pack.json", "v1");
        put(live + "/mrpack/modrinth.index.json", "index 1");
        put(live + "/minecraft/options.txt", "fov:0.5");
        put(live + "/minecraft/saves/Home/level.dat", "my world");
        put(live + "/minecraft/mods/kept.jar", "kept");
        put(live + "/minecraft/mods/changed.jar", "changed 1");
        put(live + "/minecraft/mods/old-1.0.jar", "old");
        put(live + "/minecraft/mods/off.jar.disabled", "switched off");
        put(live + "/minecraft/mods/own.jar", "added by the player");
        put(live + "/minecraft/config/a.toml", "a 1");
        put(live + "/minecraft/config/gone.toml", "gone");
        put(live + "/minecraft/config/" + deep, "long 1");
        before = treeOf(live);

        put(staged + "/instance.cfg", "[General]\nname=Pack 2\n");
        put(staged + "/mmc-pack.json", "v2");
        put(staged + "/mrpack/modrinth.index.json", "index 2");
        put(staged + "/minecraft/mods/changed.jar", "changed 2");
        put(staged + "/minecraft/mods/new-2.0.jar", "new");
        put(staged + "/minecraft/config/a.toml", "a 2");
        put(staged + "/minecraft/config/" + deep, "long 2");
        put(staged + QString::fromUtf8("/minecraft/config/new folder/größe & 日本.toml"), "odd name");
        put(staged + "/minecraft/saves/Home/level.dat", "the pack's world");
        put(staged + "/minecraft/saves/Pack World/level.dat", "new world");

        after = before;
        for (const auto& [path, data] : treeOf(staged).asKeyValueRange()) {
            if (path != "instance.cfg" && !path.startsWith("minecraft/saves/Home/"))
                after.insert(path, data);
        }
        for (const char* gone : { "minecraft/mods/old-1.0.jar", "minecraft/mods/off.jar.disabled", "minecraft/config/gone.toml" })
            after.remove(QLatin1String(gone));
    }

    FolderSwap::Plan plan() const
    {
        FolderSwap::Plan plan;
        plan.live = live;
        plan.staged = staged;
        // As the update tasks list them: with names that are not there, and with ones the new version brings again.
        plan.gone = QStringList{ "minecraft/mods/old-1.0.jar", "minecraft/mods/old-1.0.jar.disabled", "minecraft/mods/off.jar",
                                 "minecraft/mods/off.jar.disabled", "minecraft/config/a.toml", "minecraft/config/gone.toml",
                                 "minecraft/config/gone.toml", "minecraft/" };
        plan.leaveOut = [](const QString& path) { return path == "instance.cfg" || path.startsWith("minecraft/saves/Home/"); };
        plan.after = QJsonObject{ { "versionName", "2" } };
        return plan;
    }
};

}  // namespace

class FolderSwapTest : public QObject {
    Q_OBJECT

   private slots:
    void theNewVersionGoesIn()
    {
        const Pack pack;
        QCOMPARE(FolderSwap::swap(pack.plan()), QString());
        const auto after = FolderSwap::after(pack.live);
        QVERIFY(after.has_value());
        QCOMPARE(after->value("versionName").toString(), QStringLiteral("2"));
        // Asking whether the folder is whole does not lose what is still to be done.
        QCOMPARE(FolderSwap::settle(pack.live), QString());
        QVERIFY(FolderSwap::after(pack.live).has_value());
        FolderSwap::finish(pack.live);
        QVERIFY(!FolderSwap::after(pack.live).has_value());
        QCOMPARE(treeOf(pack.live), pack.after);
        QVERIFY(!QFileInfo::exists(pack.live + "/.portal-swap"));
    }

    void thePowerGoesOutBeforeEveryStep()
    {
        int steps = 0;
        for (int stop = 0;; stop++) {
            const Pack pack;
            const QStringList folders = foldersOf(pack.live);
            FolderSwap::Plan plan = pack.plan();
            plan.stopBefore = stop;
            const QString why = FolderSwap::swap(plan);
            if (why.isEmpty()) {
                steps = stop;
                break;
            }
            // The next start of the launcher.
            bool putBack = false;
            QCOMPARE(FolderSwap::settle(pack.live, &putBack), QString());
            QCOMPARE(putBack, stop > 0);
            QCOMPARE(treeOf(pack.live), pack.before);
            QCOMPARE(foldersOf(pack.live), folders);
            // And the update can be done after all.
            QCOMPARE(FolderSwap::swap(pack.plan()), QString());
            FolderSwap::finish(pack.live);
            QCOMPARE(treeOf(pack.live), pack.after);
        }
        QVERIFY(steps > 20);
    }

    // Putting back is stopped in the middle, again and again.
    void puttingBackCanBeStoppedToo()
    {
        const Pack pack;
        FolderSwap::Plan plan = pack.plan();
        plan.stopBefore = 15;
        QVERIFY(!FolderSwap::swap(plan).isEmpty());
        // One file that is home already, as after a stop right behind its rename.
        const QString kept = pack.live + "/.portal-swap/kept/minecraft/config/gone.toml";
        QVERIFY(QFileInfo::exists(kept));
        QVERIFY(QFile::rename(kept, pack.live + "/minecraft/config/gone.toml"));
        QCOMPARE(FolderSwap::settle(pack.live), QString());
        QCOMPARE(treeOf(pack.live), pack.before);
    }

    // Between two drives a file is copied and then deleted, and the PC went off between the two.
    void aFileThatIsInBothPlacesIsNobodysChange()
    {
        const Pack pack;
        FolderSwap::Plan plan = pack.plan();
        plan.stopBefore = 15;
        QVERIFY(!FolderSwap::swap(plan).isEmpty());
        const QString kept = pack.live + "/.portal-swap/kept/minecraft/config/gone.toml";
        QVERIFY(QFileInfo::exists(kept));
        QVERIFY(QFile::copy(kept, pack.live + "/minecraft/config/gone.toml"));
        QCOMPARE(FolderSwap::settle(pack.live), QString());
        QCOMPARE(treeOf(pack.live), pack.before);
    }

    // An older version of the launcher started the game in between, and it wrote a file of the new version.
    void whatWasChangedMeanwhileIsKept()
    {
        const Pack pack;
        FolderSwap::Plan plan = pack.plan();
        plan.stopBefore = 1000;
        QCOMPARE(FolderSwap::swap(plan), QString());
        QVERIFY(QFile::rename(pack.live + "/.portal-swap/done.json", pack.live + "/.portal-swap/swap.json"));
        QVERIFY(QFile::remove(pack.live + "/minecraft/config/a.toml"));
        put(pack.live + "/minecraft/config/a.toml", "a 2, and what somebody set");
        QCOMPARE(FolderSwap::settle(pack.live), QString());
        Tree now = treeOf(pack.live);
        QCOMPARE(now.take("minecraft/config/a.toml.changed"), QByteArray("a 2, and what somebody set"));
        QCOMPARE(now, pack.before);
    }

    void aFileInUsePutsEverythingBack()
    {
#ifndef Q_OS_WIN
        QSKIP("Files can be renamed while they are open here");
#else
        const Pack pack;
        // As the game holds a mod: others may read it, nobody may move it.
        const QString jar = QDir::toNativeSeparators(pack.live + "/minecraft/mods/changed.jar");
        HANDLE held = CreateFileW(reinterpret_cast<const wchar_t*>(jar.utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(held != INVALID_HANDLE_VALUE);
        const QString why = FolderSwap::swap(pack.plan());
        QVERIFY2(why.contains("changed.jar"), qPrintable(why));
        QCOMPARE(treeOf(pack.live), pack.before);
        QVERIFY(!QFileInfo::exists(pack.live + "/.portal-swap"));
        CloseHandle(held);
        QCOMPARE(FolderSwap::swap(pack.plan()), QString());
#endif
    }

    void anOldFileThatCannotGoBackYetIsTriedAgain()
    {
#ifndef Q_OS_WIN
        QSKIP("Files can be renamed while they are open here");
#else
        const Pack pack;
        FolderSwap::Plan plan = pack.plan();
        plan.stopBefore = 15;
        QVERIFY(!FolderSwap::swap(plan).isEmpty());
        const QString old = QDir::toNativeSeparators(pack.live + "/.portal-swap/kept/minecraft/config/gone.toml");
        HANDLE held = CreateFileW(reinterpret_cast<const wchar_t*>(old.utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(held != INVALID_HANDLE_VALUE);
        QVERIFY(!FolderSwap::settle(pack.live).isEmpty());
        QVERIFY(!FolderSwap::settle(pack.live).isEmpty());
        CloseHandle(held);
        QCOMPARE(FolderSwap::settle(pack.live), QString());
        QCOMPARE(treeOf(pack.live), pack.before);
#endif
    }

    void nothingStartsWhereItCannotEnd()
    {
        const Pack pack;
        put(pack.staged + "/minecraft/mods/own.jar/oops.txt", "a folder where a file is");
        const QString why = FolderSwap::swap(pack.plan());
        QVERIFY(why.contains("own.jar"));
        QCOMPARE(treeOf(pack.live), pack.before);

        QVERIFY(QDir(pack.live).removeRecursively());
        QVERIFY(!FolderSwap::swap(pack.plan()).isEmpty());
        // A deleted instance does not come back as half a one.
        QVERIFY(!QFileInfo::exists(pack.live));
    }

    void aSecondUpdateNeverStartsOverAnUnfinishedOne()
    {
        const Pack pack;
        QCOMPARE(FolderSwap::swap(pack.plan()), QString());
        QVERIFY(!FolderSwap::swap(pack.plan()).isEmpty());
        QVERIFY(FolderSwap::after(pack.live).has_value());
        FolderSwap::finish(pack.live);

        // One that stopped is put back first.
        const Pack stopped;
        FolderSwap::Plan plan = stopped.plan();
        plan.stopBefore = 18;
        QVERIFY(!FolderSwap::swap(plan).isEmpty());
        QCOMPARE(FolderSwap::swap(stopped.plan()), QString());
        FolderSwap::finish(stopped.live);
        QCOMPARE(treeOf(stopped.live), stopped.after);
    }

    // A journal somebody made up, or a damaged one.
    void aJournalNeverReachesOutOfTheFolder()
    {
        const Pack pack;
        const QString outside = pack.dir.filePath("instances/outside.txt");
        put(outside, "not yours");
        const QByteArray time = QByteArray::number(QFileInfo(outside).lastModified().toMSecsSinceEpoch());
        for (const QByteArray& path : { QByteArray("../outside.txt"), QByteArray("minecraft/../../outside.txt"), outside.toUtf8() }) {
            put(pack.live + "/.portal-swap/swap.json",
                "{\"formatVersion\":1,\"put\":[[\"" + path + "\",9," + time + ",true]],\"gone\":[\"" + path + "\"],\"folders\":[\"..\"]}");
            QCOMPARE(FolderSwap::settle(pack.live), QString());
            QVERIFY(QFileInfo::exists(outside));
            QCOMPARE(treeOf(pack.live), pack.before);
        }
        FolderSwap::Plan plan = pack.plan();
        plan.gone.append("../outside.txt");
        QCOMPARE(FolderSwap::swap(plan), QString());
        FolderSwap::finish(pack.live);
        QVERIFY(QFileInfo::exists(outside));
        QCOMPARE(treeOf(pack.live), pack.after);
    }

    void aDamagedJournalStillGivesTheOldFilesBack()
    {
        const Pack pack;
        FolderSwap::Plan plan = pack.plan();
        plan.stopBefore = 14;
        QVERIFY(!FolderSwap::swap(plan).isEmpty());
        put(pack.live + "/.portal-swap/swap.json", "{ \"put\": [[");
        QCOMPARE(FolderSwap::settle(pack.live), QString());
        const Tree now = treeOf(pack.live);
        for (const auto& [path, data] : pack.before.asKeyValueRange())
            QCOMPARE(now.value(path), data);
    }

    void aPackCannotBringAJournal()
    {
        const Pack pack;
        put(pack.staged + "/.portal-swap/swap.json", "{}");
        put(pack.staged + "/.portal-swap/kept/minecraft/options.txt", "theirs");
        QCOMPARE(FolderSwap::swap(pack.plan()), QString());
        FolderSwap::finish(pack.live);
        QCOMPARE(treeOf(pack.live), pack.after);
    }

    void aFolderThatIsALink()
    {
        const Pack pack;
        const QString real = pack.dir.filePath("elsewhere/mods");
        QVERIFY(QDir().mkpath(pack.dir.filePath("elsewhere")));
        QVERIFY(QDir().rename(pack.live + "/minecraft/mods", real));
        std::error_code failed;
        std::filesystem::create_directory_symlink(std::filesystem::path(real.toStdU16String()), std::filesystem::path((pack.live + "/minecraft/mods").toStdU16String()), failed);
        if (failed)
            QSKIP("Links cannot be made here");
        FolderSwap::Plan plan = pack.plan();
        plan.stopBefore = 18;
        QVERIFY(!FolderSwap::swap(plan).isEmpty());
        QCOMPARE(FolderSwap::settle(pack.live), QString());
        QVERIFY(QFileInfo(pack.live + "/minecraft/mods").isSymLink());
        QVERIFY(QFileInfo::exists(real + "/old-1.0.jar"));
        QCOMPARE(FolderSwap::swap(pack.plan()), QString());
        FolderSwap::finish(pack.live);
        QVERIFY(QFileInfo(pack.live + "/minecraft/mods").isSymLink());
        QVERIFY(QFileInfo::exists(real + "/new-2.0.jar"));
        QVERIFY(!QFileInfo::exists(real + "/old-1.0.jar"));
    }

    void whileItRunsNobodyElsePutsAnythingBack()
    {
        const Pack pack;
        FolderSwap::Plan plan = pack.plan();
        plan.stopBefore = 15;
        QVERIFY(!FolderSwap::swap(plan).isEmpty());
        const Tree halfway = treeOf(pack.live);
        QVERIFY(FolderSwap::claim(pack.live));
        QVERIFY(!FolderSwap::claim(pack.live));
        QVERIFY(FolderSwap::underWay(pack.live + "/"));
        QVERIFY(!FolderSwap::settle(pack.live).isEmpty());
        QCOMPARE(treeOf(pack.live), halfway);
        FolderSwap::release(pack.live);
        QCOMPARE(FolderSwap::settle(pack.live), QString());
        QCOMPARE(treeOf(pack.live), pack.before);
    }

    void aBigPack()
    {
        const Pack pack;
        for (int i = 0; i < 3000; i++) {
            const QString path = QStringLiteral("/minecraft/config/big/%1/%2.json").arg(i % 40).arg(i);
            put(pack.live + path, "old");
            put(pack.staged + path, "new");
        }
        QElapsedTimer timer;
        timer.start();
        int last = 0;
        FolderSwap::Plan plan = pack.plan();
        plan.progress = [&last](int done, int total) {
            QVERIFY(done > last && done <= total);
            last = done;
        };
        QCOMPARE(FolderSwap::swap(plan), QString());
        qInfo() << "3000 files in" << timer.elapsed() << "ms";
        QVERIFY(last > 6000);
        QVERIFY(timer.elapsed() < 60000);
        FolderSwap::finish(pack.live);
    }
};

QTEST_GUILESS_MAIN(FolderSwapTest)

#include "FolderSwap_test.moc"
