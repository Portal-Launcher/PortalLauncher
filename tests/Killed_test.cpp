// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal closed by force, for real: this program starts itself as a helper that does nothing but save, back up, restore
 *  or update, and ends it at some moment or other. What is on the disk then has to be the one version or the other, whole,
 *  and the next helper has to be able to go on from there.
 */
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>

#include "FileSystem.h"
#include "KeptFile.h"
#include "MMCZip.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/WorldBackup.h"
#include "settings/INIFile.h"
#include "updates/PackChange.h"

namespace {

using Tree = QMap<QString, QByteArray>;

bool put(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

Tree treeOf(const QString& root)
{
    Tree tree;
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile file(it.next());
        tree.insert(QDir(root).relativeFilePath(file.fileName()), file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(held)"));
    }
    return tree;
}

// Version `n` of anything: long enough that half of it would show.
QByteArray version(int n, int size = 40000)
{
    const QByteArray one = QByteArray::number(n) + '\n';
    return one.repeated(size / one.size());
}

// Every file of version `n` of a pack. Each version has one that the next does not.
Tree pack(int n)
{
    Tree files;
    for (int i = 0; i < 12; i++)
        files.insert(QString("minecraft/mods/%1.jar").arg(i), version(n, 3000));
    files.insert("mmc-pack.json", version(n, 500));
    files.insert(QString("minecraft/config/only %1.toml").arg(n % 2), version(n, 500));
    return files;
}

// ---- the helper: each of these goes on until it is ended

// Says that it has been round once, so nobody waits for a program that is still starting.
void wentRound()
{
    static bool said = false;
    if (!said) {
        std::fputs("going\n", stdout);
        std::fflush(stdout);
    }
    said = true;
}

int saving(const QDir& dir)
{
    for (int n = 0;; n++) {
        INIFile settings;
        for (int i = 0; i < 200; i++)
            settings.set(QString("key%1").arg(i), n);
        // Not saved is no harm here: the test itself may be looking at the file.
        (void)settings.saveFile(dir.filePath("settings.cfg"));
        (void)KeptFile::save(dir.filePath("groups.json"), version(n));
        wentRound();
    }
}

int backingUp(const QDir& dir)
{
    for (;;) {
        QString error;
        if (!WorldBackup::backupOneWorld(dir.path(), dir.filePath("saves/Home"), 4, &error))
            continue;
        wentRound();
    }
}

int restoring(const QDir& dir)
{
    for (;;) {
        for (const char* zip : { "one.zip", "two.zip" }) {
            QString error;
            WorldBackup::restoreBackup(dir.path(), dir.filePath("saves"), "Home", dir.filePath(zip), &error);
        }
        wentRound();
    }
}

int updating(const QDir& dir, int n)
{
    const QString live = dir.filePath("pack");
    for (;; n++) {
        // A virus scanner may be at a file: then once more, as the launcher does.
        if (!FolderSwap::settle(live).isEmpty())
            continue;
        if (FolderSwap::after(live))
            FolderSwap::finish(live);
        FolderSwap::Plan plan;
        plan.live = live;
        plan.staged = dir.filePath("staged");
        QDir(plan.staged).removeRecursively();
        for (const auto& [path, data] : pack(n).asKeyValueRange())
            put(plan.staged + '/' + path, data);
        plan.gone = QStringList{ QString("minecraft/config/only %1.toml").arg((n + 1) % 2) };
        plan.after = QJsonObject{ { "version", n } };
        if (!FolderSwap::swap(plan).isEmpty())
            continue;
        FolderSwap::finish(live);
        wentRound();
    }
}

// What a start of Portal does with a change that was cut off. False while something holds a file.
bool startAgain(const QString& live)
{
    if (!FolderSwap::settle(live).isEmpty())
        return false;
    if (const auto after = FolderSwap::after(live)) {
        if (!Updates::PackChange::taken(live, *after))
            return false;
        FolderSwap::finish(live);
    }
    Updates::PackChange::clean(live);
    return true;
}

int changing(const QDir& dir, int n)
{
    using Updates::PackChange;
    const QString live = dir.filePath("pack");
    const auto grounds = PackChange::Grounds::of(live, live + "/minecraft");
    const QString inGame = QStringLiteral("minecraft/");
    for (;; n++) {
        if (!startAgain(live))
            continue;
        const QString coming = dir.filePath("coming");
        QDir(coming).removeRecursively();
        PackChange::Want want;
        for (const auto& [path, data] : pack(n).asKeyValueRange()) {
            put(coming + '/' + path, data);
            want.files.append({ path.startsWith(inGame) ? path.mid(inGame.size()) : path, coming + '/' + path, QString(), std::nullopt });
        }
        want.files.append({ QString("config/only %1.toml").arg((n + 1) % 2), QString(), QString(), std::nullopt });
        const auto ready = PackChange::prepare(grounds, want);
        if (!ready.ok() || !PackChange::putIn(grounds, ready.id).ok())
            continue;
        (void)startAgain(live);
        wentRound();
    }
}

int help(const QStringList& arguments)
{
    const QString what = arguments.value(2);
    const QDir dir(arguments.value(3));
    if (what == "saving")
        return saving(dir);
    if (what == "backing up")
        return backingUp(dir);
    if (what == "restoring")
        return restoring(dir);
    if (what == "changing")
        return changing(dir, arguments.value(4).toInt());
    return updating(dir, arguments.value(4).toInt());
}

}  // namespace

class KilledTest : public QObject {
    Q_OBJECT

    static constexpr int Rounds = 20;

    // Lets a helper work until it has been round once, and a little longer each time, and ends it as the task manager does.
    static void workAndKill(const QString& what, const QString& dir, int turn, const QStringList& more = {})
    {
        QProcess helper;
        helper.setStandardErrorFile(QProcess::nullDevice());
        helper.start(QCoreApplication::applicationFilePath(), QStringList{ "help", what, dir } + more);
        QVERIFY2(helper.waitForStarted(30000), qPrintable(helper.errorString()));
        QVERIFY2(helper.waitForReadyRead(60000), "the helper never got round once");
        QTest::qSleep(turn * 7 % 90);
        QCOMPARE(helper.state(), QProcess::Running);
        helper.kill();
        QVERIFY(helper.waitForFinished(30000));
        QCOMPARE(helper.exitStatus(), QProcess::CrashExit);
    }

   private slots:
    void aSettingsFileIsAlwaysWhole()
    {
        QTemporaryDir dir;
        for (int turn = 0; turn < Rounds; turn++) {
            workAndKill("saving", dir.path(), turn);
            if (QTest::currentTestFailed())
                return;
            INIFile settings;
            QVERIFY(settings.loadFile(dir.filePath("settings.cfg")));
            const QString first = settings.get("key0", "none").toString();
            for (int i = 0; i < 200; i++)
                QCOMPARE(settings.get(QString("key%1").arg(i), "none").toString(), first);
            const QByteArray groups = FS::read(dir.filePath("groups.json")).value_or(QByteArray());
            QVERIFY(!groups.isEmpty());
            QCOMPARE(groups, version(groups.left(groups.indexOf('\n')).toInt()));
        }
    }

    void everyBackupInTheListIsWhole()
    {
        QTemporaryDir dir;
        Tree world;
        for (int i = 0; i < 6; i++) {
            world.insert(QString("Home/region/r.%1.mca").arg(i), version(i + 1));
            QVERIFY(put(dir.filePath(QString("saves/Home/region/r.%1.mca").arg(i)), version(i + 1)));
        }
        for (int turn = 0; turn < Rounds; turn++) {
            workAndKill("backing up", dir.path(), turn);
            if (QTest::currentTestFailed())
                return;
            const auto zips = WorldBackup::listBackups(dir.path(), "Home");
            QVERIFY(!zips.isEmpty());
            for (const QFileInfo& zip : zips) {
                QTemporaryDir out;
                QVERIFY2(MMCZip::extractDir(zip.absoluteFilePath(), out.path()), qPrintable(zip.fileName()));
                QCOMPARE(treeOf(out.path()), world);
            }
        }
    }

    void aRestoredWorldIsTheOneOrTheOther()
    {
        QTemporaryDir dir;
        const QString home = dir.filePath("saves/Home");
        QList<Tree> worlds;
        for (int n = 1; n <= 2; n++) {
            for (int i = 0; i < 6; i++)
                QVERIFY(put(home + QString("/region/r.%1.mca").arg(i), version(n)));
            QVERIFY(put(home + QString("/only %1.dat").arg(n), version(n)));
            worlds.append(treeOf(home));
            QString error;
            QVERIFY(WorldBackup::backupOneWorld(dir.path(), home, WorldBackup::KeepAll, &error));
            QVERIFY(QFile::rename(WorldBackup::listBackups(dir.path(), "Home").first().absoluteFilePath(), dir.filePath(n == 1 ? "one.zip" : "two.zip")));
            QVERIFY(QFile::remove(home + QString("/only %1.dat").arg(n)));
        }
        QVERIFY(put(home + "/only 2.dat", version(2)));
        for (int turn = 0; turn < Rounds; turn++) {
            workAndKill("restoring", dir.path(), turn);
            if (QTest::currentTestFailed())
                return;
            // What the list of worlds does before it reads them.
            const auto there = [&dir] {
                const QDir saves(dir.filePath("saves"));
                WorldBackup::settle(saves.path());
                QStringList found = saves.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
                // One without a plan has nothing in it that is needed, and goes a minute later: another Portal may have just made it.
                found.removeIf([&saves](const QString& name) { return name.startsWith(".portal-unpack-") && !saves.exists(name + "/plan.json"); });
                return found;
            };
            QTRY_COMPARE(there(), QStringList{ "Home" });
            QVERIFY(worlds.contains(treeOf(home)));
        }
    }

    void anUpdatedPackIsTheOneVersionOrTheOther()
    {
        QTemporaryDir dir;
        const QString live = dir.filePath("pack");
        const Tree own{ { "instance.cfg", "[General]\nname=Mine\n" }, { "minecraft/saves/Home/level.dat", "my world" } };
        for (const Tree& files : { own, pack(0) }) {
            for (const auto& [path, data] : files.asKeyValueRange())
                QVERIFY(put(live + '/' + path, data));
        }
        int is = 0;
        for (int turn = 0; turn < Rounds; turn++) {
            workAndKill("updating", dir.path(), turn, { QString::number(is + 1) });
            if (QTest::currentTestFailed())
                return;
            QTRY_COMPARE(FolderSwap::settle(live), QString());
            const auto after = FolderSwap::after(live);
            if (after)
                FolderSwap::finish(live);
            is = FS::read(live + "/mmc-pack.json").value_or(QByteArray()).split('\n').first().toInt();
            Tree whole = pack(is);
            whole.insert(own);
            QCOMPARE(treeOf(live), whole);
            // What the settings of the instance take from the update is of the same version.
            if (after)
                QCOMPARE(after->value(QLatin1String("version")).toInt(), is);
        }
        QVERIFY(is > 0);
    }

    // The same with a change that is written down, kept for undo and cleaned up after.
    void aChangedPackIsTheOneVersionOrTheOther()
    {
        QTemporaryDir dir;
        const QString live = dir.filePath("pack");
        const Tree own{ { "instance.cfg", "[General]\nname=Mine\n" }, { "minecraft/saves/Home/level.dat", "my world" } };
        for (const Tree& files : { own, pack(0) }) {
            for (const auto& [path, data] : files.asKeyValueRange())
                QVERIFY(put(live + '/' + path, data));
        }
        int is = 0;
        for (int turn = 0; turn < Rounds; turn++) {
            workAndKill("changing", dir.path(), turn, { QString::number(is + 1) });
            if (QTest::currentTestFailed())
                return;
            QTRY_VERIFY(startAgain(live));
            is = FS::read(live + "/mmc-pack.json").value_or(QByteArray()).split('\n').first().toInt();
            Tree whole = pack(is);
            whole.insert(own);
            Tree now;
            for (const auto& [path, data] : treeOf(live).asKeyValueRange()) {
                if (!path.startsWith(".portal-updates/"))
                    now.insert(path, data);
            }
            QCOMPARE(now, whole);
            const auto changes = Updates::PackChange::all(live);
            // One that was killed between getting a change ready and putting it in leaves it, but never more and more of them.
            int ready = 0;
            for (const auto& change : changes) {
                QVERIFY2(change.state == "done" || change.state == "ready", qPrintable(change.state));
                ready += change.state == "ready";
            }
            QVERIFY(ready <= Updates::PackChange::kReady);
            QVERIFY(changes.size() - ready <= Updates::PackChange::kUndoable);
        }
        QVERIFY(is > 0);
    }
};

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    if (app.arguments().value(1) == "help")
        return help(app.arguments());
    KilledTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "Killed_test.moc"
