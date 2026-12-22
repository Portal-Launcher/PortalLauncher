// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <filesystem>

#include "portalsettings/AppearanceValues.h"
#include "portalsettings/CreditsParser.h"
#include "portalsettings/DiskScan.h"
#include "portalsettings/InstanceArchive.h"
#include "portalsettings/MemoryAdvice.h"
#include "portalsettings/StorageMath.h"
#include "portalsettings/UpdateProbe.h"

using namespace PortalSettings;

namespace {

constexpr qint64 dayMs = 86400000;

void writeFile(const QString& path, qint64 bytes, char fill = 'x')
{
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(QByteArray(static_cast<int>(bytes), fill)), bytes);
}

bool hardLink(const QString& existing, const QString& link)
{
    QDir().mkpath(QFileInfo(link).absolutePath());
    std::error_code error;
    std::filesystem::create_hard_link(std::filesystem::path(existing.toStdWString()), std::filesystem::path(link.toStdWString()), error);
    return !error;
}

}  // namespace

class SettingsBackendTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- memory advice

    void memoryAdviceFollowsTheRam_data()
    {
        QTest::addColumn<int>("ramMb");
        QTest::addColumn<int>("minMb");
        QTest::addColumn<int>("maxMb");
        QTest::addColumn<int>("defaultMb");
        QTest::addColumn<int>("ceilingMb");

        QTest::newRow("nothing known") << 0 << 2048 << 3072 << 3072 << 0;
        QTest::newRow("4 GB") << 4096 << 2048 << 3072 << 3072 << 3072;
        QTest::newRow("8 GB") << 8192 << 2048 << 3072 << 3072 << 6144;
        QTest::newRow("16 GB") << 16384 << 2048 << 4096 << 3072 << 12288;
        QTest::newRow("32 GB") << 32768 << 4096 << 8192 << 6144 << 24576;
        // A PC that reports a little under its nominal size, as they all do.
        QTest::newRow("31.9 GB") << 32690 << 4096 << 8192 << 6144 << 24576;
        QTest::newRow("128 GB") << 131072 << 4096 << 8192 << 6144 << 98304;
    }

    void memoryAdviceFollowsTheRam()
    {
        QFETCH(int, ramMb);
        const MemoryPlan plan = memoryAdvice(ramMb);
        QTEST(plan.minMb, "minMb");
        QTEST(plan.maxMb, "maxMb");
        QTEST(plan.defaultMb, "defaultMb");
        QTEST(plan.ceilingMb, "ceilingMb");
        QCOMPARE(plan.floorMb, 2048);
        // The default always sits inside the range it is advice for.
        QVERIFY(plan.defaultMb >= plan.minMb && plan.defaultMb <= plan.maxMb);
    }

    void memoryAdviceSurvivesNonsense()
    {
        const MemoryPlan plan = memoryAdvice(-5);
        QCOMPARE(plan.minMb, 2048);
        QCOMPARE(plan.ceilingMb, 0);
    }

    // ---- storage totals

    void partsKeepTheirOrderAndAddUp()
    {
        const QList<Part> none = partsInOrder(100, 20, 3, 40, 5, 0);
        QStringList keys;
        for (const Part& part : none)
            keys.append(part.key);
        // Archives only show up once there are any.
        QCOMPARE(keys, QStringList({ "instances", "pool", "caches", "java", "backups" }));
        QCOMPARE(totalOf(none), qint64(168));

        const QList<Part> some = partsInOrder(100, 20, 3, 40, 5, 7);
        QCOMPARE(some.size(), 6);
        QCOMPARE(some.last().key, QString("archives"));
        QCOMPARE(totalOf(some), qint64(175));
        // Sizes past four gigabytes must not wrap.
        QCOMPARE(totalOf(partsInOrder(60'000'000'000, 14'000'000'000, 0, 0, 0, 0)), qint64(74'000'000'000));
    }

    void idleTimeCountsFromTheLastStartOrFromWhenItWasAdded()
    {
        const qint64 now = QDateTime(QDate(2026, 10, 1), QTime(12, 0)).toMSecsSinceEpoch();
        InstanceUse played{ "a", 10, now - 3 * dayMs - 1000, now - 400 * dayMs };
        QCOMPARE(idleDays(played, now), 3);
        // Never started: judged by when it was added.
        InstanceUse fresh{ "b", 10, 0, now - 12 * dayMs };
        QCOMPARE(idleDays(fresh, now), 12);
        // A clock that went backwards does not give a negative number.
        InstanceUse future{ "c", 10, now + dayMs, now };
        QCOMPARE(idleDays(future, now), 0);
    }

    void staleMeansNothingStartedItForThatManyMonths()
    {
        const qint64 now = QDateTime(QDate(2026, 10, 1), QTime(12, 0)).toMSecsSinceEpoch();
        const qint64 sixMonths = static_cast<qint64>(6 * 30.44 * dayMs);
        InstanceUse justInside{ "a", 100, now - sixMonths + 1000, 0 };
        InstanceUse justOutside{ "b", 200, now - sixMonths - 1000, 0 };
        InstanceUse neverPlayedOld{ "c", 400, 0, now - sixMonths - dayMs };
        InstanceUse neverPlayedNew{ "d", 800, 0, now - dayMs };
        QVERIFY(!isStale(justInside, now, 6));
        QVERIFY(isStale(justOutside, now, 6));
        QVERIFY(isStale(neverPlayedOld, now, 6));
        QVERIFY(!isStale(neverPlayedNew, now, 6));
        QCOMPARE(staleBytes({ justInside, justOutside, neverPlayedOld, neverPlayedNew }, now, 6), qint64(600));
        // A file system that keeps no birth time: never started and no known time it was added.
        InstanceUse unknown{ "e", 1600, 0, 0 };
        QVERIFY(!isStale(unknown, now, 6));
        QCOMPARE(idleDays(unknown, now), 0);
        QCOMPARE(staleBytes({ justOutside, unknown }, now, 6), qint64(200));
    }

    void biggestFirstKeepsTheOrderOfEqualSizes()
    {
        QList<InstanceUse> uses = { { "a", 0, 0, 0 }, { "b", 50, 0, 0 }, { "c", 0, 0, 0 }, { "d", 90, 0, 0 }, { "e", 50, 0, 0 } };
        sortBiggestFirst(uses);
        QStringList order;
        for (const InstanceUse& use : uses)
            order.append(use.id);
        // While sizes are still coming in most are zero; those must not shuffle.
        QCOMPARE(order, QStringList({ "d", "b", "e", "a", "c" }));
    }

    // ---- the appearance values that reach the window

    void themeReadsBackAsOneOfThree()
    {
        QCOMPARE(cleanTheme("dark"), QString("dark"));
        QCOMPARE(cleanTheme("light"), QString("light"));
        QCOMPARE(cleanTheme(" System "), QString("system"));
        QCOMPARE(cleanTheme(""), QString("dark"));
        QCOMPARE(cleanTheme("solarized"), QString("dark"));
    }

    void systemThemeFollowsTheSystemAndTheOthersDoNot()
    {
        QVERIFY(themeIsDark("dark", false));
        QVERIFY(themeIsDark("dark", true));
        QVERIFY(!themeIsDark("light", true));
        QVERIFY(!themeIsDark("light", false));
        QVERIFY(themeIsDark("system", true));
        QVERIFY(!themeIsDark("system", false));
        // Something unreadable in the file is the dark look, whatever the system says.
        QVERIFY(themeIsDark("???", false));
    }

    void accentIsAlwaysAColourTheWindowCanDraw()
    {
        QCOMPARE(cleanAccent("#49d6bd").name(), QString("#49d6bd"));
        QCOMPARE(cleanAccent("  #49D6BD ").name(), QString("#49d6bd"));
        QCOMPARE(cleanAccent("49d6bd").name(), QString("#49d6bd"));
        QCOMPARE(cleanAccent("").name(), defaultAccent());
        QCOMPARE(cleanAccent("not a colour").name(), defaultAccent());
        QCOMPARE(cleanAccent("#12").name(), defaultAccent());
        // A see-through accent would leave buttons unreadable.
        const QColor solid = cleanAccent("#8049d6bd");
        QCOMPARE(solid.alpha(), 255);
        QCOMPARE(solid.name(), QString("#49d6bd"));
    }

    void scaleStaysInTheRangeThePageOffers()
    {
        QCOMPARE(cleanScale(100), 100);
        QCOMPARE(cleanScale(0), 90);
        QCOMPARE(cleanScale(89), 90);
        QCOMPARE(cleanScale(90), 90);
        QCOMPARE(cleanScale(125), 125);
        QCOMPARE(cleanScale(175), 175);
        QCOMPARE(cleanScale(200), 200);
        QCOMPARE(cleanScale(400), 200);
        // Between two steps it goes to the nearer one.
        QCOMPARE(cleanScale(97), 95);
        QCOMPARE(cleanScale(98), 100);
        QCOMPARE(cleanScale(112), 110);
        QCOMPARE(cleanScale(113), 115);
    }

    void libraryViewIsGridUnlessItSaysListOrCompact()
    {
        QCOMPARE(cleanLibraryView("list"), QString("list"));
        QCOMPARE(cleanLibraryView("LIST"), QString("list"));
        QCOMPARE(cleanLibraryView("grid"), QString("grid"));
        QCOMPARE(cleanLibraryView("tiles"), QString("grid"));
        QCOMPARE(cleanLibraryView(" Compact"), QString("compact"));
    }

    void classicDialogsGetAThemeThatMatchesTheLook()
    {
        // Already matching: nothing to change.
        QCOMPARE(widgetThemeFor(true, "portal"), QString());
        QCOMPARE(widgetThemeFor(true, "dark"), QString());
        QCOMPARE(widgetThemeFor(false, "bright"), QString());
        // The other look, the system's, or one somebody made: replaced.
        QCOMPARE(widgetThemeFor(true, "bright"), QString("portal"));
        QCOMPARE(widgetThemeFor(false, "portal"), QString("bright"));
        QCOMPARE(widgetThemeFor(false, "dark"), QString("bright"));
        QCOMPARE(widgetThemeFor(true, "system"), QString("portal"));
        QCOMPARE(widgetThemeFor(false, ""), QString("bright"));
    }

    // ---- the update check

    void updaterAnswersAreReadByExitCode()
    {
        const UpdateAnswer current = parseUpdateAnswer(0, "anything", "");
        QCOMPARE(current.kind, UpdateAnswer::Kind::Current);

        const UpdateAnswer found = parseUpdateAnswer(
            100, "Version Name: Portal 2.0.1\nVersion Tag: 2.0.1\nRelease Timestamp: 2026-09-28T10:00:00Z\nFixes a crash.\n\nAnd a second paragraph.\n", "");
        QCOMPARE(found.kind, UpdateAnswer::Kind::Available);
        QCOMPARE(found.versionName, QString("Portal 2.0.1"));
        QCOMPARE(found.versionTag, QString("2.0.1"));
        QCOMPARE(found.notes, QString("Fixes a crash.\n\nAnd a second paragraph."));

        // A release without a name is called by its tag.
        const UpdateAnswer unnamed = parseUpdateAnswer(100, "Version Name: \nVersion Tag: 3.1\nRelease Timestamp: x\n", "");
        QCOMPARE(unnamed.versionName, QString("3.1"));

        const UpdateAnswer failed = parseUpdateAnswer(1, "", "could not reach the server\n");
        QCOMPARE(failed.kind, UpdateAnswer::Kind::Failed);
        QCOMPARE(failed.error, QString("could not reach the server"));

        const UpdateAnswer odd = parseUpdateAnswer(7, "", "");
        QCOMPARE(odd.kind, UpdateAnswer::Kind::Failed);
        QVERIFY(odd.error.contains("7"));
    }

#ifdef Q_OS_WIN
    // The probe runs the updater program and reads its answer. A small script stands in for the program.
    void theProbeRunsTheUpdaterAndReportsWhatItSaid()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto script = [&dir](const QString& name, const QByteArray& body) {
            const QString path = dir.path() + "/" + name;
            QFile file(path);
            if (file.open(QIODevice::WriteOnly))
                file.write(body);
            return path;
        };
        const QString found = script("found.cmd",
                                     "@echo off\r\necho Version Name: 3.2.1\r\necho Version Tag: 3.2.1\r\n"
                                     "echo Release Timestamp: 2026-01-01T00:00:00Z\r\necho Notes here\r\nexit /b 100\r\n");
        const QString current = script("current.cmd", "@echo off\r\nexit /b 0\r\n");
        const QString broken = script("broken.cmd", "@echo off\r\necho no network 1>&2\r\nexit /b 1\r\n");
        // Two seconds are plenty to outlast the wait below, and short enough that the leftover is gone at once.
        const QString slow = script("slow.cmd", "@echo off\r\nping -n 3 127.0.0.1 >nul\r\nexit /b 0\r\n");

        auto ask = [&dir](const QString& program, int timeoutMs = 20000) {
            UpdateProbe probe;
            UpdateAnswer answer;
            bool done = false;
            QObject::connect(&probe, &UpdateProbe::finished, &probe, [&](const UpdateAnswer& got) {
                answer = got;
                done = true;
            });
            probe.start(program, dir.path(), false, timeoutMs);
            if (!QTest::qWaitFor([&] { return done; }, 30000))
                answer.error = QStringLiteral("the probe never answered");
            return answer;
        };

        const UpdateAnswer a = ask(found);
        QCOMPARE(a.kind, UpdateAnswer::Kind::Available);
        QCOMPARE(a.versionName, QString("3.2.1"));
        QCOMPARE(a.versionTag, QString("3.2.1"));
        QCOMPARE(a.notes, QString("Notes here"));

        QCOMPARE(ask(current).kind, UpdateAnswer::Kind::Current);

        const UpdateAnswer b = ask(broken);
        QCOMPARE(b.kind, UpdateAnswer::Kind::Failed);
        QVERIFY2(b.error.contains("no network"), qPrintable(b.error));

        // A program that is not there, and one that never answers.
        const UpdateAnswer missing = ask(dir.path() + "/not-there.exe");
        QCOMPARE(missing.kind, UpdateAnswer::Kind::Failed);
        QVERIFY(!missing.error.isEmpty());
        const UpdateAnswer late = ask(slow, 400);
        QCOMPARE(late.kind, UpdateAnswer::Kind::Failed);
        QVERIFY(!late.error.isEmpty());
    }
#endif

    // ---- credits

    void creditsKeepNamesAndDropLinksAndSentences()
    {
        const QString html = QStringLiteral(
            "<center>\n<h3>Portal Launcher</h3>\n"
            "<p>Tinsley Devers &lt;<a href=\"https://tinsley.dev\">Website</a>&gt;</p>\n<br />\n"
            "<h3>MultiMC Developers</h3>\n"
            "<p>Petr Mr\u00e1zek &lt;<a href=\"mailto:someone@example.com\">someone@example.com</a>&gt;</p>\n"
            "<p>Pankakes</p>\n"
            "<p>Everyone who helped establish our branding!</p>\n"
            "<p>And everyone else who <a href=\"https://example.com\">contributed</a>!</p>\n"
            "<h3>Empty group</h3>\n</center>");
        const QList<CreditSection> sections = parseCredits(html);
        QCOMPARE(sections.size(), 2);
        QCOMPARE(sections[0].title, QString("Portal Launcher"));
        QCOMPARE(sections[0].names, QStringList({ "Tinsley Devers" }));
        QCOMPARE(sections[1].title, QString("MultiMC Developers"));
        QCOMPARE(sections[1].names, QStringList({ QStringLiteral("Petr Mr\u00e1zek"), "Pankakes" }));
        // Nobody's address ends up on the page.
        for (const CreditSection& section : sections)
            QVERIFY(!section.names.join(' ').contains('@'));
    }

    // ---- measuring the disk

    void sizeOfAddsUpEveryFileAndSkipsWhatItIsToldTo()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        writeFile(root + "/instance.cfg", 100);
        writeFile(root + "/minecraft/mods/a.jar", 1000);
        writeFile(root + "/minecraft/saves/world/region/r.0.0.mca", 5000);
        writeFile(root + "/backups/worlds/world/one.zip", 700);

        QCOMPARE(sizeOf(root), qint64(6800));
        ScanOptions options;
        options.skipFolders = { "backups" };
        QCOMPARE(sizeOf(root, options), qint64(6100));
        // Only a folder at the top is skipped, not one of the same name further down.
        writeFile(root + "/minecraft/backups/keep.txt", 11);
        QCOMPARE(sizeOf(root, options), qint64(6111));
        QCOMPARE(sizeOf(root + "/not-there"), qint64(0));
        QCOMPARE(filesOf(root, options).size(), 4);
    }

    void onlyOldFilesCountWhenAskedForOldOnes()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        writeFile(dir.path() + "/logs/old.log", 300);
        writeFile(dir.path() + "/logs/new.log", 50);
        QFile old(dir.path() + "/logs/old.log");
        QVERIFY(old.open(QIODevice::ReadWrite));
        QVERIFY(old.setFileTime(QDateTime::currentDateTime().addDays(-45), QFileDevice::FileModificationTime));
        old.close();

        ScanOptions options;
        options.olderThan = QDateTime::currentDateTime().addDays(-30);
        QCOMPARE(sizeOf(dir.path(), options), qint64(300));
        const QStringList files = filesOf(dir.path(), options);
        QCOMPARE(files.size(), 1);
        QVERIFY(files.first().endsWith("old.log"));
    }

    void aFileWithSeveralNamesIsCountedOnce()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString pool = dir.path() + "/pool";
        const QString one = dir.path() + "/one";
        const QString two = dir.path() + "/two";
        writeFile(pool + "/abc.jar", 4000);
        writeFile(one + "/minecraft/mods/own.jar", 500);
        writeFile(two + "/minecraft/mods/twin.jar", 900);
        if (!hardLink(pool + "/abc.jar", one + "/minecraft/mods/shared.jar"))
            QSKIP("This file system does not make hard links.");
        QVERIFY(hardLink(pool + "/abc.jar", two + "/minecraft/mods/shared.jar"));
        // Linked between the two instances only, not through the pool.
        QVERIFY(hardLink(two + "/minecraft/mods/twin.jar", one + "/minecraft/mods/twin.jar"));

        const auto identity = identityOf(pool + "/abc.jar");
        QVERIFY(identity.has_value());
        QCOMPARE(identity->links, quint32(3));
        QCOMPARE(identityOf(one + "/minecraft/mods/shared.jar")->key, identity->key);
        QVERIFY(!identityOf(dir.path() + "/missing").has_value());

        // Measured blindly, every name counts in full.
        QCOMPARE(sizeOf(one), qint64(500 + 4000 + 900));

        const QSet<FileKey> pooled = { identity->key };
        QSet<FileKey> seen;
        ScanOptions options;
        options.alreadyCounted = &pooled;
        options.seen = &seen;
        options.linkedFolders = { "mods" };
        // The pooled file belongs to the pool; the twin is counted with the first instance that has it.
        const qint64 first = sizeOf(one, options);
        const qint64 second = sizeOf(two, options);
        QCOMPARE(first, qint64(500 + 900));
        QCOMPARE(second, qint64(0));
        // Together with the pool that is every byte on the disk, once.
        QCOMPARE(sizeOf(pool) + first + second, qint64(4000 + 500 + 900));
    }

    void aStoppedScanGivesUpEarly()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        writeFile(dir.path() + "/a", 10);
        writeFile(dir.path() + "/b", 10);
        std::atomic_bool cancel{ true };
        ScanOptions options;
        options.cancel = &cancel;
        QCOMPARE(sizeOf(dir.path(), options), qint64(0));
    }

    void drivesSayHowMuchRoomTheyHave()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const DriveInfo info = driveOf(dir.path());
        QVERIFY(info.valid);
        QVERIFY(info.totalBytes > 0);
        QVERIFY(info.freeBytes >= 0 && info.freeBytes <= info.totalBytes);
        QVERIFY(!info.drive.isEmpty());
#ifdef Q_OS_WIN
        // "C:", not "C:\".
        QVERIFY(!info.drive.endsWith('\\'));
#endif
    }

    // ---- archives

    void anArchivedInstanceComesBackAsItWas()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString instances = dir.path() + "/instances";
        const QString root = instances + "/My pack";
        writeFile(root + "/instance.cfg", 120, 'c');
        writeFile(root + "/minecraft/mods/a.jar", 3000, 'j');
        writeFile(root + "/minecraft/saves/world/level.dat", 800, 'w');
        writeFile(root + "/minecraft/saves/world/session.lock", 8, 'l');

        ArchiveInfo info;
        info.archiveId = archiveIdFor("My pack");
        QCOMPARE(info.archiveId, QString("ar-My pack"));
        info.name = "My pack, renamed";
        info.iconKey = "grass";
        info.loader = "Fabric";
        info.mcVersion = "1.21.1";
        info.group = "Modded";
        info.folderName = "My pack";
        info.instancesDir = instances;
        info.archivedAtMs = 1'700'000'000'000;
        info.zipPath = archiveFolder(dir.path()) + "/My pack-20260101-120000.zip";

        qint64 lastDone = 0;
        qint64 total = 0;
        QString error;
        QVERIFY2(writeArchive(
                     root, info.zipPath,
                     [&](qint64 done, qint64 all) {
                         QVERIFY(done >= lastDone);
                         lastDone = done;
                         total = all;
                     },
                     nullptr, &error),
                 qPrintable(error));
        // The lock file of an open world is left out.
        QCOMPARE(total, qint64(120 + 3000 + 800));
        QCOMPARE(lastDone, total);
        QVERIFY(QFileInfo(info.zipPath).size() > 0);
        QVERIFY(!QFileInfo::exists(info.zipPath + ".part"));

        info.originalBytes = total;
        QVERIFY2(saveInfo(info, &error), qPrintable(error));
        const QList<ArchiveInfo> listed = listArchives(archiveFolder(dir.path()));
        QCOMPARE(listed.size(), 1);
        QCOMPARE(listed[0].archiveId, info.archiveId);
        QCOMPARE(listed[0].name, info.name);
        QCOMPARE(listed[0].group, QString("Modded"));
        QCOMPARE(listed[0].originalBytes, total);
        QCOMPARE(listed[0].bytes, QFileInfo(info.zipPath).size());
        QCOMPARE(QFileInfo(listed[0].zipPath).fileName(), QFileInfo(info.zipPath).fileName());

        // While the instance is still there, nothing is unpacked over it.
        QVERIFY(!restoreArchive(listed[0], &error));
        QVERIFY(QFileInfo::exists(info.zipPath));

        QVERIFY(QDir(root).removeRecursively());
        QVERIFY2(restoreArchive(listed[0], &error), qPrintable(error));
        QFile mod(root + "/minecraft/mods/a.jar");
        QVERIFY(mod.open(QIODevice::ReadOnly));
        QCOMPARE(mod.readAll(), QByteArray(3000, 'j'));
        // Windows deletes nothing that is open.
        mod.close();
        QCOMPARE(QFileInfo(root + "/instance.cfg").size(), qint64(120));
        QCOMPARE(QFileInfo(root + "/minecraft/saves/world/level.dat").size(), qint64(800));
        // The archive is there until the one who asked lets go of it.
        QVERIFY(QFileInfo::exists(info.zipPath));

        // A file that got smaller after it was counted, or a wrong count, is no reason to keep it.
        QVERIFY(QDir(root).removeRecursively());
        ArchiveInfo counted = listed[0];
        counted.originalBytes += 5000;
        QVERIFY2(restoreArchive(counted, &error), qPrintable(error));
        QCOMPARE(QFileInfo(root + "/minecraft/mods/a.jar").size(), qint64(3000));

        // One that lost its end is not a restored instance, and stays as it is.
        QVERIFY(QDir(root).removeRecursively());
        QVERIFY(QFile::resize(info.zipPath, QFileInfo(info.zipPath).size() - 1));
        QVERIFY(!restoreArchive(listed[0], &error));
        QVERIFY(!QFileInfo::exists(root));
        QVERIFY(QFileInfo::exists(info.zipPath));
    }

    // A path that Windows just takes gets too long for it in the work folder, where the archive is unpacked first.
    void anInstanceWithVeryLongPathsComesBack()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString instances = dir.path() + "/instances";
        const QString root = instances + "/pack";
        const QString folder = QDir(root).absolutePath() + "/minecraft/";
        const qsizetype room = 255 - folder.size();
        QVERIFY(room > 20);
        const QString longest = folder + QString(std::min<qsizetype>(room, 200), QLatin1Char('n'));
        writeFile(root + "/instance.cfg", 120);
        writeFile(longest, 5000, 'n');

        ArchiveInfo info;
        info.folderName = "pack";
        info.instancesDir = instances;
        info.zipPath = archiveFolder(dir.path()) + "/pack-20260101-120000.zip";
        QString error;
        QVERIFY2(writeArchive(
                     root, info.zipPath, [&](qint64, qint64 all) { info.originalBytes = all; }, nullptr, &error),
                 qPrintable(error));
        QCOMPARE(info.originalBytes, qint64(5120));
        QVERIFY(QDir(root).removeRecursively());
        QVERIFY2(restoreArchive(info, &error), qPrintable(error));
        QFile file(longest);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray(5000, 'n'));
    }

    // As when the drive it is on is pulled out. Half an instance is no archive.
    void aFileThatIsGoneWhilePackingFailsTheArchive()
    {
        for (const bool mod : { true, false }) {
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            const QString root = dir.path() + "/instances/pack";
            // the settings on their way to instance.cfg, which are nobody's a moment later
            const QString gone = root + (mod ? "/minecraft/mods/a.jar" : "/instance.cfg.0123456789abcdef0123456789abcdef.part");
            writeFile(root + "/a.txt", 10);
            writeFile(root + "/instance.cfg", 120);
            writeFile(gone, 3000);
            const QString zip = archiveFolder(dir.path()) + "/pack-20260101-120000.zip";
            QString error;
            const bool ok = writeArchive(root, zip, [&](qint64, qint64) { QFile::remove(gone); }, nullptr, &error);
            QCOMPARE(ok, !mod);
            QCOMPARE(error.contains("a.jar"), mod);
            QCOMPARE(QFileInfo::exists(zip), !mod);
            QVERIFY(!QFileInfo::exists(zip + ".part"));
        }
    }

    void aFolderThatIsNotThereIsNoArchive()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path() + "/instances/pack";
        const QString zip = archiveFolder(dir.path()) + "/pack-20260101-120000.zip";
        QString error;
        QVERIFY(!writeArchive(root, zip, {}, nullptr, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!QFileInfo::exists(zip));
        // Something is there, but it is no instance.
        writeFile(root + "/minecraft/instance.cfg", 10);
        QVERIFY(!writeArchive(root, zip, {}, nullptr, &error));
        QVERIFY(!QFileInfo::exists(zip));
        writeFile(root + "/instance.cfg", 10);
        QVERIFY2(writeArchive(root, zip, {}, nullptr, &error), qPrintable(error));
    }

    // Longer than Windows takes by default.
    void aFileWithATooLongPathIsArchivedToo()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path() + "/instances/pack";
        const QString longest = root + "/" + QString(130, QLatin1Char('a')) + "/" + QString(130, QLatin1Char('b'));
        writeFile(root + "/instance.cfg", 120);
        writeFile(longest, 5000, 'n');

        ArchiveInfo info;
        info.folderName = "pack";
        info.instancesDir = dir.path() + "/instances";
        info.zipPath = archiveFolder(dir.path()) + "/pack-20260101-120000.zip";
        QString error;
        QVERIFY2(writeArchive(root, info.zipPath, {}, nullptr, &error), qPrintable(error));
        QVERIFY(QDir(root).removeRecursively());
        QVERIFY2(restoreArchive(info, &error), qPrintable(error));
        QCOMPARE(QFileInfo(longest).size(), qint64(5000));
    }

    // Qt gives the size of what a shortcut opens, and that is somewhere else or gone by the time the archive is unpacked.
    void anInstanceWithShortcutsComesBack()
    {
#ifndef Q_OS_WIN
        QSKIP("Shortcuts (.lnk) are of Windows.");
#else
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString instances = dir.path() + "/instances";
        const QString root = instances + "/pack";
        const QString inside = root + "/minecraft/mods/big.jar";
        const QString gone = dir.path() + "/gone.txt";
        const QString outside = dir.path() + "/outside.bin";
        writeFile(root + "/instance.cfg", 120);
        writeFile(inside, 300000);
        writeFile(gone, 200000);
        writeFile(outside, 100000);
        QVERIFY(QDir().mkpath(dir.path() + "/folder"));
        const QStringList names{ "inside.lnk", "gone.lnk", "outside.lnk", "folder.lnk" };
        QVERIFY(QFile::link(inside, root + "/inside.lnk"));
        QVERIFY(QFile::link(gone, root + "/gone.lnk"));
        QVERIFY(QFile::link(outside, root + "/outside.lnk"));
        QVERIFY(QFile::link(dir.path() + "/folder", root + "/folder.lnk"));
        QVERIFY(QFile::remove(gone));

        QHash<QString, QByteArray> before;
        qint64 expected = 120 + 300000;
        for (const QString& name : names) {
            QFile file(root + '/' + name);
            QVERIFY(file.open(QIODevice::ReadOnly));
            before[name] = file.readAll();
            QVERIFY(!before[name].isEmpty());
            expected += before[name].size();
        }

        ArchiveInfo info;
        info.folderName = "pack";
        info.instancesDir = instances;
        info.zipPath = archiveFolder(dir.path()) + "/pack-20260101-120000.zip";
        QString error;
        qint64 lastDone = 0;
        QVERIFY2(writeArchive(
                     root, info.zipPath,
                     [&](qint64 done, qint64 all) {
                         lastDone = done;
                         info.originalBytes = all;
                     },
                     nullptr, &error),
                 qPrintable(error));
        QCOMPARE(info.originalBytes, expected);
        QCOMPARE(lastDone, expected);

        QVERIFY(QDir(root).removeRecursively());
        QVERIFY(QFile::resize(outside, 5));
        QVERIFY2(restoreArchive(info, &error), qPrintable(error));
        QVERIFY(QDir(instances).entryList(QDir::Files).isEmpty());
        for (const QString& name : names) {
            QFile file(root + '/' + name);
            QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(name));
            QCOMPARE(file.readAll(), before[name]);
        }
#endif
    }

    // The instance is in the recycle bin by then: an archive the page does not show is one the player believes lost.
    void anArchiveIsListedWithoutItsDescription()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString folder = archiveFolder(dir.path());
        const QString instances = dir.path() + "/instances";
        writeFile(folder + "/My pack-20260101-120000.zip", 100);
        writeFile(folder + "/My pack-20260101-120000.json", 5);  // not json
        writeFile(folder + "/Other-20260102-120000-2.zip", 100);
        writeFile(folder + "/holiday.zip", 100);  // nothing the launcher made

        const QList<ArchiveInfo> listed = listArchives(folder, instances);
        QCOMPARE(listed.size(), 2);
        QCOMPARE(listed[0].folderName, QString("Other"));
        QCOMPARE(listed[1].folderName, QString("My pack"));
        QCOMPARE(listed[1].name, QString("My pack"));
        QCOMPARE(listed[1].instancesDir, instances);
        QCOMPARE(QFileInfo(listed[1].zipPath).fileName(), QString("My pack-20260101-120000.zip"));
        QVERIFY(listed[1].archivedAtMs > 0);
        QVERIFY(listed[0].archiveId != listed[1].archiveId);
    }

    void aDescriptionThatCannotBeWrittenIsAnError()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString folder = archiveFolder(dir.path());
        ArchiveInfo info;
        info.archiveId = archiveIdFor("pack");
        info.zipPath = folder + "/pack-20260101-120000.zip";
        writeFile(info.zipPath, 100);
        // a folder where the file goes
        for (const QString& path : filesOfArchive(info)) {
            if (path != info.zipPath)
                QVERIFY(QDir().mkpath(path));
        }
        QString error;
        QVERIFY(!saveInfo(info, &error));
        QVERIFY(!error.isEmpty());
    }

    void aStoppedArchiveLeavesNothingBehind()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path() + "/instances/pack";
        writeFile(root + "/instance.cfg", 10);
        writeFile(root + "/a.bin", 2000);
        const QString zip = archiveFolder(dir.path()) + "/pack.zip";
        std::atomic_bool cancel{ true };
        QString error;
        QVERIFY(!writeArchive(root, zip, {}, &cancel, &error));
        QVERIFY(!QFileInfo::exists(zip));
        QVERIFY(!QFileInfo::exists(zip + ".part"));
        QVERIFY(QFileInfo::exists(root + "/a.bin"));
    }

    void anArchiveThatDoesNotSayWhereItBelongsIsRefused()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        ArchiveInfo info;
        info.folderName = "../outside";
        info.instancesDir = dir.path();
        info.zipPath = dir.path() + "/x.zip";
        QString error;
        QVERIFY(!restoreArchive(info, &error));
        QVERIFY(!error.isEmpty());
        info.folderName.clear();
        QVERIFY(!restoreArchive(info, &error));
    }
};

QTEST_GUILESS_MAIN(SettingsBackendTest)

#include "SettingsBackend_test.moc"
