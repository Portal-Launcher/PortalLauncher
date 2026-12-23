// SPDX-License-Identifier: GPL-3.0-only
#include <QAbstractItemModelTester>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "PlayStats.h"
#include "archive/ArchiveReader.h"
#include "archive/ExportToZipTask.h"
#include "archive/ExportTree.h"
#include "palette/ExportRules.h"
#include "ui/dialogs/ExportInstanceDialog.h"
#include "ui/shell/InstanceExportFiles.h"

using Portal::InstanceExportFiles;
using State = ExportTree::State;

namespace {

void put(const QDir& root, const QString& path, int bytes)
{
    QVERIFY(root.mkpath(QFileInfo(path).path()));
    QFile file(root.filePath(path));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QByteArray(bytes, 'x'));
}

void fill(const QDir& root)
{
    put(root, "instance.cfg", 10);
    put(root, "mmc-pack.json", 10);
    put(root, "shared-instance.json", 5);
    put(root, "backups/worlds/a.zip", 50);
    put(root, "backups/options/options-1.txt", 5);
    put(root, "minecraft/options.txt", 20);
    put(root, "minecraft/logs/latest.log", 500);
    put(root, "minecraft/mods/10.jar", 100);
    put(root, "minecraft/mods/2.jar", 200);
    put(root, "minecraft/saves/One/level.dat", 30);
    put(root, "minecraft/saves/Two/level.dat", 40);
    put(root, "minecraft/saves/Two/region/r.0.0.mca", 60);
    root.mkpath("minecraft/empty/deeper");
}

Portal::Export::Rules everything()
{
    Portal::Export::Rules rules;
    rules.screenshots = rules.backups = true;
    return rules;
}

bool zipSkips(const QString& path)
{
    return Portal::Export::excluded(path, "minecraft", everything());
}

ExportTree scan(const QDir& root)
{
    return ExportTree::scan(root.path(), zipSkips, { "instance.cfg", "mmc-pack.json" });
}

QStringList names(const InstanceExportFiles& files)
{
    QStringList out;
    for (int row = 0; row < files.rowCount(); row++)
        out.append(files.data(files.index(row), InstanceExportFiles::PathRole).toString());
    return out;
}

}  // namespace

class ExportFilesTest : public QObject {
    Q_OBJECT

   private slots:
    void treeHasWhatAnExportTakes()
    {
        QTemporaryDir dir;
        fill(QDir(dir.path()));
        const ExportTree tree = scan(QDir(dir.path()));
        QCOMPARE(tree.at(0).files, 9);
        QCOMPARE(tree.at(0).bytes, 10 + 10 + 50 + 20 + 100 + 200 + 30 + 40 + 60);
        QCOMPARE(tree.at(tree.find("minecraft/saves/Two")).bytes, 100);
        QCOMPARE(tree.path(tree.find("minecraft/saves/Two/region")), QStringLiteral("minecraft/saves/Two/region"));
        for (const char* gone : { "shared-instance.json", "minecraft/logs", "minecraft/empty", "backups/options" })
            QVERIFY2(tree.find(gone) < 0, gone);
        // Counted as a person does.
        const auto& mods = tree.at(tree.find("minecraft/mods"));
        QCOMPARE(tree.at(mods.children.at(0)).name, QStringLiteral("2.jar"));
        // Folders come first.
        QVERIFY(tree.at(tree.at(0).children.first()).folder);
        QVERIFY(!tree.at(tree.at(0).children.last()).folder);
        QVERIFY(ExportTree::scan(dir.filePath("nowhere"), {}, {}).isEmpty());
    }

    void choosingAddsUp()
    {
        QTemporaryDir dir;
        fill(QDir(dir.path()));
        ExportTree tree = scan(QDir(dir.path()));
        QVERIFY(tree.leftOut().isEmpty());

        tree.choose(tree.find("minecraft/saves/Two/region"), false);
        QCOMPARE(tree.state(tree.find("minecraft/saves/Two")), State::Some);
        QCOMPARE(tree.state(tree.find("minecraft/saves/One")), State::All);
        QCOMPARE(tree.state(0), State::Some);
        QCOMPARE(tree.leftOut(), QStringList{ "minecraft/saves/Two/region" });

        // A folder with nothing left in it stands for all of it.
        tree.choose(tree.find("minecraft/saves/Two/level.dat"), false);
        QCOMPARE(tree.leftOut(), QStringList{ "minecraft/saves/Two" });
        tree.choose(tree.find("minecraft/saves"), true);
        QVERIFY(tree.leftOut().isEmpty());
        QCOMPARE(tree.at(0).chosenBytes, tree.at(0).bytes);

        // What an instance cannot do without stays.
        tree.choose(0, false);
        QCOMPARE(tree.at(0).chosenFiles, 2);
        tree.choose(tree.find("instance.cfg"), false);
        QCOMPARE(tree.state(tree.find("instance.cfg")), State::All);
        QCOMPARE(tree.leftOut(), (QStringList{ "backups", "minecraft" }));
    }

    void pathsAreCovered()
    {
        const QSet<QString> out{ "minecraft/saves/Two", "a.txt" };
        QVERIFY(ExportTree::covers(out, "minecraft/saves/Two"));
        QVERIFY(ExportTree::covers(out, "minecraft/saves/Two/region/r.mca"));
        QVERIFY(ExportTree::covers(out, "a.txt"));
        QVERIFY(!ExportTree::covers(out, "minecraft/saves/Two Towers/level.dat"));
        QVERIFY(!ExportTree::covers(out, "minecraft/saves"));
        QVERIFY(!ExportTree::covers(out, "minecraft/a.txt"));
        QVERIFY(!ExportTree::covers({}, "a.txt"));
    }

    void rowsOpenAndClose()
    {
        QTemporaryDir dir;
        fill(QDir(dir.path()));
        InstanceExportFiles files;
        QAbstractItemModelTester tester(&files, QAbstractItemModelTester::FailureReportingMode::QtTest);
        files.setTree(scan(QDir(dir.path())));
        QVERIFY(files.ready());
        QCOMPARE(names(files), (QStringList{ "backups", "minecraft", "instance.cfg", "mmc-pack.json" }));
        files.setOpen(1, true);
        files.setOpen(3, true);
        QCOMPARE(names(files), (QStringList{ "backups", "minecraft", "minecraft/mods", "minecraft/saves", "minecraft/saves/One",
                                             "minecraft/saves/Two",
                                             "minecraft/options.txt", "instance.cfg", "mmc-pack.json" }));
        QCOMPARE(files.data(files.index(4), InstanceExportFiles::DepthRole).toInt(), 2);
        files.toggle(4);
        QCOMPARE(files.data(files.index(4), InstanceExportFiles::StateRole).toInt(), int(Qt::Unchecked));
        QCOMPARE(files.data(files.index(1), InstanceExportFiles::StateRole).toInt(), int(Qt::PartiallyChecked));
        QCOMPARE(files.leftOutCount(), 1);
        // Closing the outer folder takes the open one in it along, and forgets no tick.
        files.setOpen(1, false);
        QCOMPARE(names(files).size(), 4);
        files.setOpen(1, true);
        QCOMPARE(names(files).size(), 7);
        QCOMPARE(files.leftOut(), QStringList{ "minecraft/saves/One" });
        // Opening a file, or a row that is not there, does nothing.
        files.setOpen(6, true);
        files.setOpen(99, true);
        files.toggle(-1);
        QCOMPARE(names(files).size(), 7);
        files.toggle(5);
        QCOMPARE(files.leftOut(), QStringList{ "minecraft/saves/One" });
    }

    void copiesOfSettingsGoWithTheSettings()
    {
        QTemporaryDir dir;
        fill(QDir(dir.path()));
        QVERIFY(QFile::copy(dir.filePath("minecraft/options.txt"), dir.filePath("minecraft/options.txt.changed")));
        QVERIFY(QFile::copy(dir.filePath("minecraft/options.txt"), dir.filePath("minecraft/servers.dat.bad")));
        InstanceExportFiles files;
        files.look(dir.path(), "minecraft", zipSkips, { "instance.cfg" });
        QTRY_VERIFY(files.ready());
        files.setGroup("settings", false);
        QStringList out = files.leftOut();
        out.sort();
        QCOMPARE(out, QStringList({ "minecraft/options.txt", "minecraft/options.txt.changed", "minecraft/servers.dat.bad" }));
        for (const QString& path : { QStringLiteral("options.txt.changed"), QStringLiteral("servers.dat.bad") }) {
            Portal::Export::Rules rules = everything();
            QVERIFY(!Portal::Export::excluded("minecraft/" + path, "minecraft", rules));
            rules.settings = false;
            QVERIFY(Portal::Export::excluded("minecraft/" + path, "minecraft", rules));
            rules.format = "mrpack";
            QVERIFY(Portal::Export::excluded("minecraft/" + path, "minecraft", rules));
        }
        QVERIFY(Portal::Export::isSettings("Options.txt"));
        QVERIFY(Portal::Export::isSettings("servers.dat_old"));
        QVERIFY(!Portal::Export::isSettings("config/options.txt"));
    }

    void groupsFollowTheTicks()
    {
        QTemporaryDir dir;
        fill(QDir(dir.path()));
        InstanceExportFiles files;
        QSignalSpy ready(&files, &InstanceExportFiles::readyChanged);
        files.look(dir.path(), "minecraft", zipSkips, { "instance.cfg" });
        // Asked before the files are known, done once they are.
        files.setGroup("worlds", false);
        QVERIFY(!files.ready());
        QTRY_VERIFY(files.ready());
        QCOMPARE(files.leftOut(), QStringList{ "minecraft/saves" });
        QCOMPARE(files.groups().value("worlds").toString(), QStringLiteral("none"));
        QCOMPARE(files.groups().value("settings").toString(), QStringLiteral("all"));
        QCOMPARE(files.groups().value("backups").toString(), QStringLiteral("all"));
        // None were ever taken.
        QVERIFY(!files.groups().contains("screenshots"));
        files.setOpen(1, true);
        files.setOpen(3, true);
        files.toggle(5);
        QCOMPARE(files.groups().value("worlds").toString(), QStringLiteral("some"));
        files.setGroup("worlds", true);
        QVERIFY(files.leftOut().isEmpty());
        files.forget();
        QVERIFY(!files.ready());
        QCOMPARE(files.rowCount(), 0);
    }

    void zipRulesKeepTheirMeaning()
    {
        for (const char* notes : { "shared-instance.json", "portal-shots.json", ".portal-hunt.json", ".portal-swap", ".portal-swap/kept/minecraft/mods/a.jar",
                                   "instance.cfg.bad", "instance.cfg.0123456789abcdef0123456789abcdef.part" })
            QVERIFY(zipSkips(notes));
        QVERIFY(zipSkips("minecraft/.portal-swap"));
        QVERIFY(zipSkips("minecraft/.portal-swap/in/mods/a.jar"));
        QVERIFY(!zipSkips("minecraft/.portal-swapped"));
        QVERIFY(!zipSkips(".portal-swapped"));
        QVERIFY(!zipSkips("instance.cfg"));
        QVERIFY(zipSkips("backups/good-sets/a"));
        QVERIFY(zipSkips("backups/mod-updates/a"));
        QVERIFY(zipSkips("backups/options/a"));
        QVERIFY(zipSkips("backups/servers/servers-1.dat"));
        QVERIFY(!zipSkips("backups/worlds/a.zip"));
        QVERIFY(!zipSkips("minecraft/options.txt"));
        QVERIFY(!zipSkips("minecraft/screenshots/a.png"));
    }

    void portalsNotesStayHere()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        FileIgnoreProxy proxy(dir.path(), nullptr);
        ExportInstanceDialog::leaveOut(&proxy, "minecraft");
        const auto classicSkips = proxy.filter();
        for (const char* note : { "shared-instance.json", "portal-share.json", "portal-shots.json", ".portal-hunt.json", "friend-world.json",
                                  "portal-pack-back.json", ".portal-updates", "portal-test.json", "shared-worlds" }) {
            for (const char* ending : { "", ".bad", ".20261222-101500.bad", ".20261222-101500-1.bad" }) {
                const QString path = QString::fromLatin1(note) + QLatin1String(ending);
                QVERIFY2(zipSkips(path), qPrintable(path));
                QVERIFY2(classicSkips(QFileInfo(root.filePath(path))), qPrintable(path));
                QVERIFY2(proxy.filterFile(QFileInfo(root.filePath(path))), qPrintable(path));
            }
        }
        for (const char* path : { "instance.cfg", "mmc-pack.json", "portal-shots.jsonx", "minecraft/config/portal-share.json", "minecraft/options.txt" }) {
            QVERIFY2(!zipSkips(path), path);
            QVERIFY2(!classicSkips(QFileInfo(root.filePath(path))), path);
        }
        QVERIFY(zipSkips(".portal-updates/run.json"));
        QVERIFY(zipSkips("shared-worlds/skyhold.json"));
        QVERIFY(classicSkips(QFileInfo(root.filePath("shared-worlds/skyhold.json"))));
        QVERIFY(classicSkips(QFileInfo(root.filePath(".portal-updates/run.json"))));
        QVERIFY(classicSkips(QFileInfo(root.filePath("minecraft/logs/latest.log"))));
        QVERIFY(classicSkips(QFileInfo(root.filePath("backups/servers/servers-1.dat"))));
        QVERIFY(classicSkips(QFileInfo(root.filePath("minecraft/.portal-swap/in/mods/a.jar"))));
    }

    void playTimeTravels()
    {
        const qint64 now = 1790000000000;
        PlayStats stats;
        stats.totalSeconds = 123456;
        stats.lastSeconds = 600;
        stats.lastLaunch = now - 5000;
        QTemporaryDir dir;
        {
            QFile file(dir.filePath(PlayStats::FileName));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(stats.toJson());
        }
        const auto back = PlayStats::take(dir.path(), now);
        QVERIFY(back.has_value());
        QCOMPARE(back->totalSeconds, stats.totalSeconds);
        QCOMPARE(back->lastSeconds, stats.lastSeconds);
        QCOMPARE(back->lastLaunch, stats.lastLaunch);
        // Read once; the instance does not keep it.
        QVERIFY(!QFile::exists(dir.filePath(PlayStats::FileName)));
        QVERIFY(!PlayStats::take(dir.path(), now).has_value());
    }

    void playTimeIsChecked()
    {
        const qint64 now = 1790000000000;
        QVERIFY(!PlayStats::fromJson("", now).has_value());
        QVERIFY(!PlayStats::fromJson("[1]", now).has_value());
        QVERIFY(!PlayStats::fromJson("{\"format\":2,\"totalSeconds\":5}", now).has_value());
        const auto wild = PlayStats::fromJson("{\"format\":1,\"totalSeconds\":1e300,\"lastSeconds\":-4,\"lastLaunch\":9990000000000}", now);
        QVERIFY(wild.has_value());
        QCOMPARE(wild->totalSeconds, qint64(0));
        QCOMPARE(wild->lastSeconds, qint64(0));
        QCOMPARE(wild->lastLaunch, now);
        // Nobody played longer than there has been a game.
        const auto long_ = PlayStats::fromJson("{\"format\":1,\"totalSeconds\":8000000000000,\"lastSeconds\":\"x\",\"lastLaunch\":5}", now);
        QCOMPARE(long_->totalSeconds, (now - 1242259200000) / 1000);
        QCOMPARE(long_->lastLaunch, qint64(0));
    }

    void playTimeCanStayHome()
    {
        const QByteArray cfg = "[General]\r\nConfigVersion=1.3\r\nlastLaunchTime=5\r\nname=lastTimePlayed=x\r\ncountedSession=5\r\ntotalTimePlayed=9\r\nlastTimePlayed=3";
        QCOMPARE(PlayStats::without(cfg), QByteArray("[General]\r\nConfigVersion=1.3\r\nname=lastTimePlayed=x\r\n"));
        QCOMPARE(PlayStats::without(""), QByteArray());
    }

    void zipCarriesTheReplacement()
    {
        QTemporaryDir dir;
        const QDir root(dir.filePath("instance"));
        put(root, "instance.cfg", 10);
        put(root, "minecraft/options.txt", 20);
        const QString zip = dir.filePath("out.zip");
        const QFileInfoList list{ QFileInfo(root.filePath("instance.cfg")), QFileInfo(root.filePath("minecraft/options.txt")) };
        MMCZip::ExportToZipTask task(zip, root, list, QString(), true);
        task.setExcludeFiles({ "instance.cfg" });
        task.addExtraFile("instance.cfg", "name=A\n");
        QSignalSpy done(&task, &Task::finished);
        task.start();
        QTRY_COMPARE(done.size(), 1);
        QVERIFY2(task.wasSuccessful(), qPrintable(task.failReason()));
        MMCZip::ArchiveReader reader(zip);
        QVERIFY(reader.collectFiles());
        QStringList files = reader.getFiles();
        files.sort();
        QCOMPARE(files, (QStringList{ "instance.cfg", "minecraft/options.txt" }));
        const auto cfg = reader.readFile("instance.cfg");
        QVERIFY(cfg);
        QCOMPARE(*cfg, QByteArray("name=A\n"));
    }
};

QTEST_GUILESS_MAIN(ExportFilesTest)

#include "ExportFiles_test.moc"
