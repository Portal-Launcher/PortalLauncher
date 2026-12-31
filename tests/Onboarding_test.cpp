// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <filesystem>

#include "onboarding/FirstRun.h"
#include "onboarding/FirstRunDefaults.h"
#include "onboarding/ImportCopy.h"
#include "onboarding/ImportSources.h"
#include "onboarding/MemoryAdvice.h"

using namespace Onboarding;

namespace {

void put(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

LauncherImport::FoundInstance found(LauncherImport::Source source, const QString& name, const QString& dir)
{
    LauncherImport::FoundInstance inst;
    inst.source = source;
    inst.name = name;
    inst.gameDir = dir;
    inst.mcVersion = "1.21.1";
    return inst;
}

}  // namespace

class OnboardingTest : public QObject {
    Q_OBJECT

   private slots:
    // The first-run decision

    void freshFolderGetsTheFullFlow()
    {
        QCOMPARE(decide({ QString(), 0, 0 }), Variant::Fresh);
    }

    void instancesMeanReturning()
    {
        QCOMPARE(decide({ QString(), 25, 2 }), Variant::Returning);
        QCOMPARE(decide({ QString(), 1, 0 }), Variant::Returning);
    }

    void anAccountAloneIsStillNew()
    {
        QCOMPARE(decide({ QString(), 0, 1 }), Variant::Fresh);
    }

    void aFlowThatWasShownIsNotShownAgain()
    {
        QCOMPARE(decide({ "fresh", 0, 0 }), Variant::None);
        QCOMPARE(decide({ "returning", 3, 1 }), Variant::None);
        // Instances made since then change nothing.
        QCOMPARE(decide({ "fresh", 12, 1 }), Variant::None);
    }

    void aFlowLeftHalfwayComesBack()
    {
        // An instance may exist by then; it is still the full flow that was interrupted.
        QCOMPARE(decide({ kStarted, 0, 0 }), Variant::Fresh);
        QCOMPARE(decide({ kStarted, 1, 1 }), Variant::Fresh);
    }

    void anUnknownMarkIsTreatedAsNothingShown()
    {
        QCOMPARE(decide({ "something else", 0, 0 }), Variant::Fresh);
        QCOMPARE(fromName(nameOf(Variant::Fresh)), Variant::Fresh);
        QCOMPARE(fromName(nameOf(Variant::Returning)), Variant::Returning);
        QVERIFY(nameOf(Variant::None).isEmpty());
    }

    // The memory recommendation

    void memoryOnCommonMachines_data()
    {
        QTest::addColumn<qint64>("ramMb");
        QTest::addColumn<int>("stockMb");
        QTest::addColumn<int>("written");
        // The stock setting is 4 GB from 6 GB of memory up, and two thirds of it below.
        QTest::newRow("4 GB") << qint64(4096) << 2730 << 3072;
        QTest::newRow("8 GB") << qint64(8192) << 4096 << 3072;
        QTest::newRow("16 GB") << qint64(16384) << 4096 << 3072;
        QTest::newRow("32 GB") << qint64(32768) << 4096 << 6144;
        QTest::newRow("64 GB") << qint64(65536) << 4096 << 6144;
    }

    void memoryOnCommonMachines()
    {
        QFETCH(qint64, ramMb);
        QFETCH(int, stockMb);
        QFETCH(int, written);
        QCOMPARE(firstRunMemory(ramMb, stockMb, stockMb), written);
    }

    void memoryNeverAsksForMoreThanThePcCanGive()
    {
        for (qint64 ram = 1024; ram <= 131072; ram += 256) {
            const int stock = 4096;
            const int wanted = firstRunMemory(ram, stock, stock);
            if (wanted == 0)
                continue;
            QVERIFY2(wanted >= 1024, qPrintable(QString::number(ram)));
            // A quarter of the memory stays with the system, except on a PC too small for that.
            QVERIFY2(wanted <= std::max<qint64>(1024, ram * 3 / 4 + 256), qPrintable(QString::number(ram)));
            QCOMPARE(wanted % 512, 0);
        }
    }

    void aSmallPcGetsLessThanTheUsualAdvice()
    {
        // The usual advice for 2 GB is 3 GB, which the PC does not have.
        QCOMPARE(firstRunMemory(2048, 1365, 1365), 1536);
    }

    void aChosenMemorySettingStays()
    {
        QCOMPARE(firstRunMemory(32768, 12288, 4096), 0);
        QCOMPARE(firstRunMemory(32768, 2048, 4096), 0);
    }

    // What Portal sets by itself is no limit of the player's; what they set is.
    void whoeverSetTheMemoryIsKnown()
    {
        QVERIFY(!memoryWasChosen(4096, 4096, 0));
        QVERIFY(!memoryWasChosen(6144, 4096, 6144));
        QVERIFY(memoryWasChosen(3072, 4096, 6144));
        QVERIFY(memoryWasChosen(12288, 4096, 6144));
        // Moved by hand to the very value Portal had picked.
        QVERIFY(memoryWasChosen(6144, 4096, 0));
    }

    // An older Portal did not write down that it was the one, and the PC may have had other memory then.
    void whatAnOlderPortalWroteIsNoLimitOfThePlayers()
    {
        for (const qint64 ram : { 8192, 12288, 16384, 24576, 32768, 65536, 131072 }) {
            const int wrote = firstRunMemory(ram, 1, 1);
            QVERIFY2(!memoryWasChosen(wrote, 4096, NotNoted), qPrintable(QString::number(wrote)));
        }
        QVERIFY(memoryWasChosen(8192, 4096, NotNoted));
        QVERIFY(memoryWasChosen(2048, 4096, NotNoted));
    }

    void unknownMemoryWritesNothing()
    {
        QCOMPARE(firstRunMemory(0, 4096, 4096), 0);
        QCOMPARE(firstRunMemory(512, 341, 341), 0);
    }

    void adviceThatMatchesTheSettingWritesNothing()
    {
        QCOMPARE(firstRunMemory(32768, 6144, 6144), 0);
    }

    // What replaces the widget wizard

    void nothingToChangeOnAnOrdinaryStart()
    {
        DefaultsFacts facts;
        facts.javaDownloader = true;
        facts.autoJavaDownload = true;
        facts.userAskedAboutJava = true;
        facts.hostName = facts.lastHostName = "pc";
        QVERIFY(defaultSettings(facts).isEmpty());
    }

    void withoutJavaItIsManaged()
    {
        DefaultsFacts facts;
        facts.javaDownloader = true;
        facts.autoJavaDownload = false;
        facts.javaUsable = false;
        facts.userAskedAboutJava = true;
        facts.hostName = facts.lastHostName = "pc";
        const QVariantMap out = defaultSettings(facts);
        QCOMPARE(out.value("AutomaticJavaDownload"), QVariant(true));
        QCOMPARE(out.value("AutomaticJavaSwitch"), QVariant(true));
    }

    void aWorkingJavaIsLeftAlone()
    {
        DefaultsFacts facts;
        facts.javaDownloader = true;
        facts.javaUsable = true;
        facts.userAskedAboutJava = false;
        facts.hostName = facts.lastHostName = "pc";
        const QVariantMap out = defaultSettings(facts);
        QVERIFY(!out.contains("AutomaticJavaDownload"));
        // but nobody asks about it later
        QCOMPARE(out.value("UserAskedAboutAutomaticJavaDownload"), QVariant(true));
    }

    void noJavaDownloaderMeansNoPromise()
    {
        DefaultsFacts facts;
        facts.javaDownloader = false;
        facts.hostName = facts.lastHostName = "pc";
        facts.userAskedAboutJava = true;
        QVERIFY(!defaultSettings(facts).contains("AutomaticJavaDownload"));
    }

    void invalidWidgetThemesGetTheSystemOnes()
    {
        DefaultsFacts facts;
        facts.appThemeValid = false;
        facts.iconThemeValid = false;
        facts.systemAppTheme = "dark";
        facts.userAskedAboutJava = true;
        facts.javaUsable = true;
        facts.hostName = facts.lastHostName = "pc";
        const QVariantMap out = defaultSettings(facts);
        QCOMPARE(out.value("ApplicationTheme"), QVariant("dark"));
        QCOMPARE(out.value("IconTheme"), QVariant("pe_colored"));
    }

    void aMovedPcIsNoted()
    {
        DefaultsFacts facts;
        facts.userAskedAboutJava = true;
        facts.javaUsable = true;
        facts.hostName = "new-pc";
        facts.lastHostName = "old-pc";
        QCOMPARE(defaultSettings(facts).value("LastHostname"), QVariant("new-pc"));
    }

    // Grouping what the scanner found

    void launchersAreGroupedByNameAndOrdered()
    {
        QList<LauncherImport::FoundInstance> list;
        list << found(LauncherImport::Source::CurseForge, "RLCraft", "C:/cf/Instances/RLCraft");
        list << found(LauncherImport::Source::Prism, "Zed", "C:/p/instances/Zed");
        list << found(LauncherImport::Source::Prism, "alpha", "C:/p/instances/alpha");
        list << found(LauncherImport::Source::GDLauncherLegacy, "Old", "C:/gd/Old");
        const QList<ImportGroup> groups = groupFound(list);
        QCOMPARE(groups.size(), 3);
        QCOMPARE(groups[0].id, QString("prism"));
        QCOMPARE(groups[0].instances[0].found.name, QString("alpha"));
        QCOMPARE(groups[0].instances[1].found.name, QString("Zed"));
        QCOMPARE(groups[1].id, QString("curseforge"));
        QCOMPARE(groups[2].id, QString("gdlauncher"));
        QCOMPARE(groups[2].name, QString("GDLauncher"));
        QVERIFY(groups[0].folder.endsWith("instances"));
    }

    void launchersNotFoundListsTheRest()
    {
        QList<LauncherImport::FoundInstance> list;
        list << found(LauncherImport::Source::Prism, "A", "C:/p/instances/A");
        const QStringList missing = launchersNotFound(groupFound(list));
        QVERIFY(!missing.contains("Prism Launcher"));
        QVERIFY(missing.contains("CurseForge"));
        QCOMPARE(missing.size(), launchersLookedFor().size() - 1);
    }

    void ownLibraryIsNotOffered()
    {
        QTemporaryDir dir;
        const QString own = dir.filePath("mine/instances");
        QDir().mkpath(own + "/a");
        QDir().mkpath(dir.filePath("other/x"));
        QList<LauncherImport::FoundInstance> list;
        list << found(LauncherImport::Source::Prism, "a", own + "/a");
        list << found(LauncherImport::Source::Prism, "x", dir.filePath("other/x"));
        const auto kept = withoutInside(list, { own });
        QCOMPARE(kept.size(), 1);
        QCOMPARE(kept[0].name, QString("x"));
    }

    // Looking in one more folder finds everything again: the ticks and what came in already stay.
    void anotherLookKeepsWhatWasChosen()
    {
        QTemporaryDir dir;
        const QString kept = dir.filePath("p/instances/Kept");
        const QString unticked = dir.filePath("p/instances/Unticked");
        const QString finished = dir.filePath("p/instances/Finished");
        const QString game = dir.filePath("minecraft");
        const auto prism = LauncherImport::Source::Prism;
        const auto vanilla = LauncherImport::Source::Vanilla;
        QList<LauncherImport::FoundInstance> list{ found(prism, "Kept", kept), found(prism, "Unticked", unticked), found(prism, "Finished", finished),
                                                   found(vanilla, "Latest", game) };
        QList<ImportCandidate> before;
        for (const ImportGroup& group : groupFound(list))
            before += group.instances;
        for (ImportCandidate& candidate : before) {
            QVERIFY(candidate.selected && !candidate.done);
            if (candidate.found.name == "Unticked" || candidate.found.name == "Latest")
                candidate.selected = false;
            if (candidate.found.name == "Finished") {
                candidate.selected = false;
                candidate.done = true;
                candidate.madeId = "Finished-1";
            }
        }

        // The second time one folder is spelled another way, and there are two that are new: one
        // of them a profile in a game folder that was there before.
        list[2].gameDir = dir.filePath("p/instances/../instances/Finished/");
        list << found(LauncherImport::Source::CurseForge, "New", dir.filePath("cf/New")) << found(vanilla, "Snapshot", game);
        QList<ImportGroup> groups = groupFound(list);
        keepChoices(groups, before);
        QHash<QString, ImportCandidate> now;
        for (const ImportGroup& group : std::as_const(groups)) {
            for (const ImportCandidate& candidate : group.instances)
                now.insert(candidate.found.name, candidate);
        }
        QCOMPARE(now.size(), 6);
        QVERIFY(now.value("Kept").selected && !now.value("Kept").done);
        QVERIFY(!now.value("Unticked").selected && !now.value("Unticked").done);
        QVERIFY(!now.value("Finished").selected && now.value("Finished").done);
        QCOMPARE(now.value("Finished").madeId, QString("Finished-1"));
        QVERIFY(!now.value("Latest").selected);
        QVERIFY(now.value("New").selected && !now.value("New").done);
        QVERIFY(now.value("Snapshot").selected);
    }

    void loaderNames()
    {
        QCOMPARE(loaderLabel(""), QString("Vanilla"));
        QCOMPARE(loaderLabel("net.fabricmc.fabric-loader"), QString("Fabric"));
        QCOMPARE(loaderLabel("net.neoforged"), QString("NeoForge"));
        QCOMPARE(loaderLabel("net.minecraftforge"), QString("Forge"));
        QCOMPARE(loaderLabel("org.quiltmc.quilt-loader"), QString("Quilt"));
    }

    void eachImportedIconKeepsItsOwnKey()
    {
        QTemporaryDir dir;
        put(dir.filePath("a.png"), QByteArray("first picture"));
        put(dir.filePath("b.png"), QByteArray("second picture"));
        put(dir.filePath("c.png"), QByteArray("first picture"));

        auto withIcon = [&dir](const QString& name, const QString& icon) {
            LauncherImport::FoundInstance inst = found(LauncherImport::Source::Prism, name, dir.filePath(name));
            inst.iconPath = dir.filePath(icon);
            return inst;
        };
        const QString russianA = QString::fromUtf16(u"\u0412\u044B\u0436\u0438\u0432\u0430\u043D\u0438\u0435");
        const QString russianB = QString::fromUtf16(u"\u0422\u0432\u043E\u0440\u0447\u0435\u0441\u0442\u0432\u043E");

        // Names not in Latin letters, and names that differ only in punctuation, are kept apart by the picture.
        QVERIFY(iconKeyFor(withIcon(russianA, "a.png")) != iconKeyFor(withIcon(russianB, "b.png")));
        QVERIFY(iconKeyFor(withIcon("Survival 1", "a.png")) != iconKeyFor(withIcon("survival-1", "b.png")));
        // The same picture under a name that reads the same gives the same key, wherever it is.
        QCOMPARE(iconKeyFor(withIcon("Survival 1", "a.png")), iconKeyFor(withIcon("survival-1", "c.png")));

        const QString key = iconKeyFor(withIcon("Survival 1", "a.png"));
        QVERIFY(key.startsWith("import_survival_1_"));
        QCOMPARE(key.size(), QString("import_survival_1_").size() + 8);
        const QString bare = iconKeyFor(withIcon(russianA, "a.png"));
        QVERIFY(bare.startsWith("import_"));
        QVERIFY(!bare.startsWith("import__"));
        QVERIFY(QRegularExpression("^[a-z0-9_]+$").match(bare).hasMatch());
        // A picture that cannot be read still gets a key of its own.
        QVERIFY(iconKeyFor(withIcon("Gone", "missing1.png")) != iconKeyFor(withIcon("Gone", "missing2.png")));
    }

    // Copying, with and without links

    void sharedPaths()
    {
        QVERIFY(isSharedPath("mods/a.jar", false));
        QVERIFY(isSharedPath("Mods/sub/a.jar", false));
#ifdef Q_OS_WIN
        // A path written the Windows way is the same path there...
        QVERIFY(isSharedPath("Mods\\sub\\a.jar", false));
#else
        // ...but elsewhere a backslash is part of a file name: this is a file called that, not a mods folder.
        QVERIFY(!isSharedPath("Mods\\sub\\a.jar", false));
#endif
        QVERIFY(isSharedPath("resourcepacks/p.zip", false));
        QVERIFY(isSharedPath("shaderpacks/s.zip", false));
        QVERIFY(!isSharedPath("saves/World/level.dat", false));
        QVERIFY(!isSharedPath("config/a.toml", false));
        QVERIFY(!isSharedPath("mods", false));
        QVERIFY(isSharedPath("minecraft/mods/a.jar", true));
        QVERIFY(isSharedPath(".minecraft/mods/a.jar", true));
        QVERIFY(!isSharedPath("mods/a.jar", true));
        QVERIFY(!isSharedPath("minecraft/saves/w/level.dat", true));
        QVERIFY(!isSharedPath("instance.cfg", true));
    }

    void measuringSkipsWhatIsNotCopied()
    {
        QTemporaryDir dir;
        put(dir.filePath("g/mods/a.jar"), QByteArray(1000, 'a'));
        put(dir.filePath("g/saves/w/level.dat"), QByteArray(300, 'b'));
        put(dir.filePath("g/options.txt"), QByteArray(20, 'c'));
        put(dir.filePath("g/libraries/big.jar"), QByteArray(5000, 'd'));
        const TreeSize size = measureTree(dir.filePath("g"), { "libraries" }, false);
        QCOMPARE(size.bytes, qint64(1320));
        QCOMPARE(size.shared, qint64(1000));
        QCOMPARE(size.files, 3);
    }

    void copyKeepsTheSourceAndSkipsExcludes()
    {
        QTemporaryDir dir;
        put(dir.filePath("src/mods/a.jar"), "jar");
        put(dir.filePath("src/saves/w/level.dat"), "level");
        put(dir.filePath("src/versions/1.21/1.21.jar"), "old launcher stuff");
        CopyOptions options;
        options.excludedTopLevel = { "versions" };
        std::atomic<bool> cancel{ false };
        qint64 last = 0;
        const CopyReport report = copyTree(dir.filePath("src"), dir.filePath("dst"), options, [&last](qint64 done) { last = done; }, cancel);
        QVERIFY2(report.ok, qPrintable(report.error));
        QCOMPARE(report.copiedFiles, 2);
        QCOMPARE(report.linkedFiles, 0);
        QVERIFY(QFileInfo::exists(dir.filePath("dst/mods/a.jar")));
        QVERIFY(QFileInfo::exists(dir.filePath("dst/saves/w/level.dat")));
        QVERIFY(!QFileInfo::exists(dir.filePath("dst/versions")));
        QVERIFY(QFileInfo::exists(dir.filePath("src/versions/1.21/1.21.jar")));
        QCOMPARE(last, qint64(3 + 5));
    }

    void linkingOnlyTouchesTheSharedFolders()
    {
        QTemporaryDir dir;
        put(dir.filePath("src/mods/a.jar"), QByteArray(2048, 'm'));
        put(dir.filePath("src/saves/w/level.dat"), QByteArray(512, 'l'));
        CopyOptions options;
        options.linkShared = true;
        std::atomic<bool> cancel{ false };
        const CopyReport report = copyTree(dir.filePath("src"), dir.filePath("dst"), options, nullptr, cancel);
        QVERIFY2(report.ok, qPrintable(report.error));
        // Both sides are in the same temporary folder, so the link works here; where it does
        // not, the file is copied and the report says so.
        QCOMPARE(report.linkedFiles + report.copiedFiles, 2);
        QVERIFY(report.copiedFiles >= 1);
        QCOMPARE(QFileInfo(dir.filePath("dst/mods/a.jar")).size(), qint64(2048));
        QCOMPARE(QFileInfo(dir.filePath("dst/saves/w/level.dat")).size(), qint64(512));
        // The save is never linked.
        QVERIFY(report.copiedBytes >= 512);
    }

    // Prism can make a copy of an instance whose worlds, or whole game folder, are links to the original's. Importing one
    // brought nothing over and said that it had worked.
    void whatIsOnlyLinkedToComesAlong()
    {
        namespace fs = std::filesystem;
        QTemporaryDir dir;
        put(dir.filePath("original/minecraft/saves/w/level.dat"), "level");
        put(dir.filePath("original/minecraft/options.txt"), "fov:1");
        put(dir.filePath("src/instance.cfg"), "name=Copy");
        const auto path = [&dir](const char* name) { return fs::path(dir.filePath(QLatin1String(name)).toStdU16String()); };
        std::error_code error;
        fs::create_directory_symlink(path("original/minecraft"), path("src/minecraft"), error);
        if (error)
            QSKIP("This account cannot make links here.");
        // One that leads back in, which would never end.
        fs::create_directory_symlink(path("original"), path("original/minecraft/saves/w/round"), error);
        QVERIFY(!error);

        QCOMPARE(measureTree(dir.filePath("src"), {}, true).files, 3);
        std::atomic<bool> cancel{ false };
        CopyOptions options;
        options.multiMCFormat = true;
        const CopyReport report = copyTree(dir.filePath("src"), dir.filePath("dst"), options, nullptr, cancel);
        QVERIFY2(report.ok, qPrintable(report.error));
        QCOMPARE(report.copiedFiles, 3);
        QCOMPARE(QFileInfo(dir.filePath("dst/minecraft/saves/w/level.dat")).size(), qint64(5));
        QVERIFY(!QFileInfo(dir.filePath("dst/minecraft")).isSymLink());
        QVERIFY(!QFileInfo::exists(dir.filePath("dst/minecraft/saves/w/round")));
        QVERIFY(QFileInfo::exists(dir.filePath("original/minecraft/saves/w/level.dat")));
    }

    void cancelStopsBetweenFiles()
    {
        QTemporaryDir dir;
        for (int i = 0; i < 20; i++)
            put(dir.filePath(QString("src/f%1.txt").arg(i)), "x");
        std::atomic<bool> cancel{ false };
        int files = 0;
        const CopyReport report = copyTree(dir.filePath("src"), dir.filePath("dst"), {}, [&](qint64) {
            if (++files == 3)
                cancel = true;
        }, cancel);
        QVERIFY(report.cancelled);
        QVERIFY(!report.ok);
        QCOMPARE(report.copiedFiles, 3);
    }

    void aMissingSourceFailsWithASentence()
    {
        QTemporaryDir dir;
        std::atomic<bool> cancel{ false };
        const CopyReport report = copyTree(dir.filePath("gone"), dir.filePath("dst"), {}, nullptr, cancel);
        QVERIFY(!report.ok);
        QVERIFY(!report.error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(OnboardingTest)

#include "Onboarding_test.moc"
