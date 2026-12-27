// SPDX-License-Identifier: GPL-3.0-only
/*
 *  A change of a whole pack is in or it is not, and it can be taken back. The power goes out before every single step,
 *  of the change and of its undo, and the pack has to be the old one or the new one after the next start, to the last byte.
 */
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QTemporaryDir>
#include <QTest>
#include <filesystem>
#include <system_error>

#include "minecraft/FolderSwap.h"
#include "updates/PackChange.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

using Updates::PackChange;
using Trouble = Updates::PackChange::Trouble;

namespace {

using Tree = QMap<QString, QByteArray>;

void put(const QString& path, const QByteArray& data)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(data), data.size());
}

// Written by somebody else since: a new file under the old name, as programs save one.
void rewrite(const QString& path, const QByteArray& data)
{
    QFile::remove(path);
    put(path, data);
}

// What the player has, without Portal's own notes about it.
Tree treeOf(const QString& root)
{
    Tree tree;
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile file(it.next());
        const QString path = QDir(root).relativeFilePath(file.fileName());
        if (!path.startsWith(".portal-updates/"))
            tree.insert(path, file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(held)"));
    }
    return tree;
}

QByteArray entry(const QByteArray& jar)
{
    return "filename = '" + jar + "'\nname = 'Thing'\n";
}

struct Pack {
    QTemporaryDir dir;
    QString live = QDir(dir.path()).canonicalPath() + "/instances/pack";
    QString coming = QDir(dir.path()).canonicalPath() + "/coming";
    Tree before;
    Tree after;

    Pack()
    {
        put(live + "/instance.cfg", "[General]\nname=Mine\n");
        put(live + "/mmc-pack.json", R"({"components":[{"uid":"net.minecraft","version":"1.21.1"},{"uid":"net.fabricmc.fabric-loader","version":"0.16.1"}],"formatVersion":1})");
        put(live + "/minecraft/options.txt", "fov:0.5\n");
        put(live + "/minecraft/saves/Home/level.dat", "my world");
        put(live + "/minecraft/saves/Home/datapacks/mine.zip", "in the world");
        put(live + "/minecraft/mods/sodium-1.jar", "sodium 1");
        put(live + "/minecraft/mods/.index/sodium.pw.toml", entry("sodium-1.jar"));
        put(live + "/minecraft/mods/gone.jar", "gone");
        put(live + "/minecraft/mods/own.jar", "added by the player");
        put(live + "/minecraft/config/a.toml", "a 1");
        put(live + "/minecraft/config/b.toml", "b 1");
        before = treeOf(live);

        put(coming + "/sodium-2.jar", "sodium 2");
        put(coming + "/sodium.pw.toml", entry("sodium-2.jar"));
        put(coming + "/lithium.jar", "lithium");
        put(coming + "/a.toml", "a 2");
        put(coming + "/deep.js", "script");
        put(coming + "/mmc-pack.json", R"({"components":[{"uid":"net.minecraft","version":"1.21.1"},{"uid":"net.fabricmc.fabric-loader","version":"0.17.0"}],"formatVersion":1})");
        after = before;
        after.remove("minecraft/mods/sodium-1.jar");
        after.remove("minecraft/mods/gone.jar");
        after.insert("minecraft/mods/sodium-2.jar", "sodium 2");
        after.insert("minecraft/mods/.index/sodium.pw.toml", entry("sodium-2.jar"));
        after.insert("minecraft/mods/lithium.jar", "lithium");
        after.insert("minecraft/config/a.toml", "a 2");
        after.insert("minecraft/kubejs/server_scripts/deep.js", "script");
        after.insert("mmc-pack.json", treeOf(coming).value("mmc-pack.json"));
    }

    PackChange::Grounds grounds() const { return PackChange::Grounds::of(live, live + "/minecraft", live + "/minecraft/datapacks"); }
    QString game(const char* path) const { return live + "/minecraft/" + QLatin1String(path); }

    static PackChange::Incoming goes(const QString& path) { return { path, QString(), QString(), std::nullopt }; }
    PackChange::Incoming comes(const QString& path, const QString& file) const { return { path, coming + '/' + file, QString(), std::nullopt }; }

    PackChange::Want want() const
    {
        PackChange::Want want;
        want.title = "Three mods";
        want.about = QJsonObject{ { "why", "a test" } };
        want.files = { goes("mods/sodium-1.jar"),
                       comes("mods/sodium-2.jar", "sodium-2.jar"),
                       comes("mods/.index/sodium.pw.toml", "sodium.pw.toml"),
                       goes("mods/gone.jar"),
                       comes("mods/lithium.jar", "lithium.jar"),
                       comes("config/a.toml", "a.toml"),
                       comes("kubejs/server_scripts/deep.js", "deep.js"),
                       comes("mmc-pack.json", "mmc-pack.json"),
                       // There is none, and none is wanted: that is no change.
                       goes("mods/never.jar") };
        want.after = QJsonObject{ { "versionName", "2" } };
        want.before = QJsonObject{ { "versionName", "1" } };
        return want;
    }
};

// What the next start does, as InstanceList and InstanceReady do it.
void nextStart(const QString& live)
{
    PackChange::s_stopBefore = -1;
    QCOMPARE(FolderSwap::settle(live), QString());
    if (const auto after = FolderSwap::after(live)) {
        QVERIFY(PackChange::taken(live, *after));
        FolderSwap::finish(live);
    }
    PackChange::clean(live);
    QVERIFY(!QFileInfo::exists(live + "/.portal-swap"));
}

// The change as a whole, and what is due after it.
PackChange::Answer change(const PackChange::Grounds& grounds, const PackChange::Want& want)
{
    const PackChange::Answer ready = PackChange::prepare(grounds, want);
    if (!ready.ok())
        return ready;
    const PackChange::Answer in = PackChange::putIn(grounds, ready.id);
    if (in.ok() && PackChange::s_stopBefore < 0)
        FolderSwap::finish(grounds.root);
    return in;
}

PackChange::Answer undo(const PackChange::Grounds& grounds, const QString& id)
{
    const PackChange::Answer ready = PackChange::prepareUndo(grounds, id);
    if (!ready.ok())
        return ready;
    const PackChange::Answer in = PackChange::putIn(grounds, ready.id);
    if (in.ok() && PackChange::s_stopBefore < 0)
        FolderSwap::finish(grounds.root);
    return in;
}

QStringList foldersOfChanges(const QString& live)
{
    return QDir(live + "/.portal-updates").entryList({ "change-*" }, QDir::Dirs | QDir::NoDotAndDotDot);
}

}  // namespace

class PackChangeTest : public QObject {
    Q_OBJECT

   private slots:
    void init()
    {
        PackChange::s_stopBefore = -1;
        PackChange::s_room = -1;
    }
    void cleanup() { init(); }

    void aChangeGoesInAndBack()
    {
        const Pack pack;
        const auto ready = PackChange::prepare(pack.grounds(), pack.want());
        QVERIFY(ready.ok());
        // Nothing of the instance is touched before it is put in.
        QCOMPARE(treeOf(pack.live), pack.before);
        auto all = PackChange::all(pack.live);
        QCOMPARE(all.size(), 1);
        QCOMPARE(all.first().state, QStringLiteral("ready"));
        QCOMPARE(all.first().files.size(), 8);
        QVERIFY(!PackChange::canUndo(all, ready.id));

        const auto in = PackChange::putIn(pack.grounds(), ready.id);
        QVERIFY2(in.ok(), qPrintable(in.why));
        // The settings of the instance are told by whoever has them.
        const auto after = FolderSwap::after(pack.live);
        QVERIFY(after.has_value());
        QCOMPARE(after->value("versionName").toString(), QStringLiteral("2"));
        nextStart(pack.live);
        QCOMPARE(treeOf(pack.live), pack.after);
        all = PackChange::all(pack.live);
        QCOMPARE(all.first().state, QStringLiteral("done"));
        QCOMPARE(all.first().title, QStringLiteral("Three mods"));
        QCOMPARE(all.first().about.value("why").toString(), QStringLiteral("a test"));

        const auto back = PackChange::prepareUndo(pack.grounds(), ready.id);
        QVERIFY(back.ok());
        QVERIFY(PackChange::putIn(pack.grounds(), back.id).ok());
        QCOMPARE(FolderSwap::after(pack.live)->value("versionName").toString(), QStringLiteral("1"));
        nextStart(pack.live);
        QCOMPARE(treeOf(pack.live), pack.before);
        QVERIFY(back.kept.isEmpty());
        // Both stand in History, and neither can be undone.
        all = PackChange::all(pack.live);
        QCOMPARE(all.size(), 2);
        QCOMPARE(all.at(0).undoOf, ready.id);
        QCOMPARE(all.at(1).state, QStringLiteral("undone"));
        QVERIFY(!PackChange::canUndo(all, all.at(0).id));
        QVERIFY(!PackChange::canUndo(all, all.at(1).id));
    }

    void thePowerGoesOutBeforeEveryStep()
    {
        int steps = 0;
        bool wasIn = false;
        for (int stop = 0; stop < 200; stop++) {
            const Pack pack;
            PackChange::s_stopBefore = stop;
            const auto answer = change(pack.grounds(), pack.want());
            const bool through = answer.ok() && PackChange::s_stopBefore > 0;
            nextStart(pack.live);
            if (QTest::currentTestFailed())
                return;
            const Tree now = treeOf(pack.live);
            const bool in = now == pack.after;
            QVERIFY2(in || now == pack.before, qPrintable(QString("half of each before step %1").arg(stop)));
            // Once it is in, a later stop does not take it out.
            QVERIFY(in || !wasIn);
            wasIn = in;
            // What is left behind is of use, or nothing is.
            for (const PackChange& one : PackChange::all(pack.live))
                QCOMPARE(one.state, in ? QStringLiteral("done") : QStringLiteral("ready"));
            QCOMPARE(foldersOfChanges(pack.live).size(), PackChange::all(pack.live).size());
            if (!in) {
                // And the change can be made after all.
                QVERIFY(change(pack.grounds(), pack.want()).ok());
                QCOMPARE(treeOf(pack.live), pack.after);
            }
            // It can be taken back wherever it was cut off.
            const QString id = PackChange::all(pack.live).first().id;
            QVERIFY(undo(pack.grounds(), id).ok());
            QCOMPARE(treeOf(pack.live), pack.before);
            if (through) {
                steps = stop;
                break;
            }
        }
        QVERIFY(steps > 20);
        QVERIFY(wasIn);
    }

    void thePowerGoesOutBeforeEveryStepOfAnUndo()
    {
        int steps = 0;
        bool wasBack = false;
        for (int stop = 0; stop < 200; stop++) {
            const Pack pack;
            const auto made = change(pack.grounds(), pack.want());
            QVERIFY(made.ok());
            rewrite(pack.game("config/a.toml"), "a 2, and what somebody set");
            Tree changed = pack.after;
            changed.insert("minecraft/config/a.toml", "a 2, and what somebody set");
            Tree back = pack.before;
            back.insert("minecraft/config/a.toml.changed", "a 2, and what somebody set");

            PackChange::s_stopBefore = stop;
            const auto answer = undo(pack.grounds(), made.id);
            const bool through = answer.ok() && PackChange::s_stopBefore > 0;
            nextStart(pack.live);
            if (QTest::currentTestFailed())
                return;
            const Tree now = treeOf(pack.live);
            const bool isBack = now == back;
            QVERIFY2(isBack || now == changed, qPrintable(QString("half of each before step %1").arg(stop)));
            QVERIFY(isBack || !wasBack);
            wasBack = isBack;
            QCOMPARE(PackChange::canUndo(PackChange::all(pack.live), made.id), !isBack);
            if (!isBack) {
                QVERIFY(undo(pack.grounds(), made.id).ok());
                QCOMPARE(treeOf(pack.live), back);
            }
            if (through) {
                steps = stop;
                break;
            }
        }
        QVERIFY(steps > 20);
        QVERIFY(wasBack);
    }

    // The start after a power cut is cut off too, and the one after that.
    void finishingCanBeStoppedToo()
    {
        const Pack pack;
        const auto ready = PackChange::prepare(pack.grounds(), pack.want());
        QVERIFY(ready.ok());
        // Right behind the last file: 6 come, 2 go.
        PackChange::s_stopBefore = 1 + 6 * 2 + 2 + 2;
        QCOMPARE(PackChange::putIn(pack.grounds(), ready.id).trouble, Trouble::Stopped);
        // Before the old files are taken, before that is written down, and before the new ones are let go.
        for (const int stop : { 0, 1, 1 }) {
            QCOMPARE(FolderSwap::settle(pack.live), QString());
            const auto after = FolderSwap::after(pack.live);
            QVERIFY(after.has_value());
            PackChange::s_stopBefore = stop;
            QVERIFY(!PackChange::taken(pack.live, *after));
            QCOMPARE(treeOf(pack.live).value("minecraft/mods/sodium-2.jar"), QByteArray("sodium 2"));
        }
        nextStart(pack.live);
        QCOMPARE(treeOf(pack.live), pack.after);
        QVERIFY(undo(pack.grounds(), ready.id).ok());
        QCOMPARE(treeOf(pack.live), pack.before);
    }

    void aFileChangedMeanwhileStopsEverything()
    {
        const Pack pack;
        const auto ready = PackChange::prepare(pack.grounds(), pack.want());
        QVERIFY(ready.ok());
        rewrite(pack.game("config/a.toml"), "a, by hand");
        const Tree now = treeOf(pack.live);
        auto answer = PackChange::putIn(pack.grounds(), ready.id);
        QCOMPARE(answer.trouble, Trouble::Changed);
        QCOMPARE(answer.file, QStringLiteral("config/a.toml"));
        QCOMPARE(treeOf(pack.live), now);

        // And when it was thought out on files that are others by now: the test of an update takes a while.
        PackChange::Want want = pack.want();
        want.files[5].was = PackChange::sumOf(pack.coming + "/a.toml", "config/a.toml");
        answer = PackChange::prepare(pack.grounds(), want);
        QCOMPARE(answer.trouble, Trouble::Changed);
        QCOMPARE(answer.file, QStringLiteral("config/a.toml"));
        QCOMPARE(treeOf(pack.live), now);
    }

    void aNewFileThatIsGoneOrAnotherStopsEverything()
    {
        const Pack pack;
        PackChange::Want want = pack.want();
        want.files[4].sum = "0123456789012345678901234567890123456789";
        QCOMPARE(PackChange::prepare(pack.grounds(), want).trouble, Trouble::Missing);
        want = pack.want();
        want.files[4].source += ".not-there";
        QCOMPARE(PackChange::prepare(pack.grounds(), want).trouble, Trouble::Missing);
        QVERIFY(foldersOfChanges(pack.live).isEmpty());

        // A virus scanner took it out of the ones that were ready.
        const auto ready = PackChange::prepare(pack.grounds(), pack.want());
        QVERIFY(ready.ok());
        QVERIFY(QFile::remove(pack.live + "/.portal-updates/" + ready.id + "/new/minecraft/mods/lithium.jar"));
        const auto answer = PackChange::putIn(pack.grounds(), ready.id);
        QCOMPARE(answer.trouble, Trouble::Missing);
        QCOMPARE(answer.file, QStringLiteral("mods/lithium.jar"));
        QCOMPARE(treeOf(pack.live), pack.before);
    }

    void aFullDriveIsSaidBeforeAnythingIsWritten()
    {
        const Pack pack;
        PackChange::s_room = 3;
        const auto answer = PackChange::prepare(pack.grounds(), pack.want());
        QCOMPARE(answer.trouble, Trouble::NoRoom);
        QVERIFY(answer.needs > 3);
        QCOMPARE(answer.left, qint64(3));
        QVERIFY(foldersOfChanges(pack.live).isEmpty());
        QCOMPARE(treeOf(pack.live), pack.before);
    }

    void aFileInUsePutsEverythingBack()
    {
#ifndef Q_OS_WIN
        QSKIP("Files can be renamed while they are open here");
#else
        const Pack pack;
        const auto ready = PackChange::prepare(pack.grounds(), pack.want());
        QVERIFY(ready.ok());
        // As another program holds a mod: others may read it, nobody may move it.
        const QString jar = QDir::toNativeSeparators(pack.game("mods/gone.jar"));
        HANDLE held = CreateFileW(reinterpret_cast<const wchar_t*>(jar.utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(held != INVALID_HANDLE_VALUE);
        const auto answer = PackChange::putIn(pack.grounds(), ready.id);
        QCOMPARE(answer.trouble, Trouble::NotPlaced);
        QVERIFY2(answer.why.contains("gone.jar"), qPrintable(answer.why));
        QCOMPARE(treeOf(pack.live), pack.before);
        CloseHandle(held);
        // The same change goes in once the file is free.
        QVERIFY(PackChange::putIn(pack.grounds(), ready.id).ok());
        nextStart(pack.live);
        QCOMPARE(treeOf(pack.live), pack.after);
#endif
    }

    void onlyWhatIsAPacksBusinessCanBeChanged_data()
    {
        QTest::addColumn<QString>("path");
        for (const char* path : { "saves/Home/level.dat", "../pack2/mods/a.jar", "mods/../saves/Home/level.dat", "mods/../../instance.cfg", "/etc/passwd", "C:/a.jar",
                                  "mods\\..\\saves\\a", "mods//a.jar", "mods/", "", "mods", "instance.cfg", "screenshots/a.png", "logs/latest.log", "options.txt/a",
                                  "Saves/Home/level.dat", ".portal-swap/swap.json", "mods/.portal-swap/a", "mods/a.jar.portal-part", ".portal-updates/a", "config/a:b",
                                  "minecraft/mods/a.jar", "mmc-pack.json.bad", "mods/a\nb.jar" })
            QTest::addRow("%s", path) << QString::fromLatin1(path);
    }
    void onlyWhatIsAPacksBusinessCanBeChanged()
    {
        QFETCH(QString, path);
        const Pack pack;
        PackChange::Want want;
        want.files = { pack.comes("mods/lithium.jar", "lithium.jar"), pack.comes(path, "lithium.jar") };
        QCOMPARE(PackChange::prepare(pack.grounds(), want).trouble, Trouble::NotOurs);
        want.files = { pack.goes(path) };
        QCOMPARE(PackChange::prepare(pack.grounds(), want).trouble, Trouble::NotOurs);
        QVERIFY(foldersOfChanges(pack.live).isEmpty());
        QCOMPARE(treeOf(pack.live), pack.before);
    }

    // The note lies in the instance, so it may be somebody else's.
    void aNoteNeverReachesOutOfTheInstance()
    {
        const Pack pack;
        const auto ready = PackChange::prepare(pack.grounds(), pack.want());
        QVERIFY(ready.ok());
        const QString note = pack.live + "/.portal-updates/" + ready.id + "/change.json";
        QFile file(note);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray said = file.readAll();
        file.close();
        for (const char* path : { "saves/Home/level.dat", "../../coming/lithium.jar" }) {
            rewrite(note, QByteArray(said).replace("mods/gone.jar", path));
            QCOMPARE(PackChange::putIn(pack.grounds(), ready.id).trouble, Trouble::NotOurs);
            QCOMPARE(treeOf(pack.live), pack.before);
        }
        QCOMPARE(PackChange::putIn(pack.grounds(), "../" + ready.id).trouble, Trouble::Missing);
    }

    void aFolderThatIsALink()
    {
        const auto link = [](const QString& to, const QString& at) {
            std::error_code failed;
            std::filesystem::create_directory_symlink(std::filesystem::path(to.toStdU16String()), std::filesystem::path(at.toStdU16String()), failed);
            return !failed;
        };
        // The mods lie elsewhere, as somebody with two drives has it.
        const Pack pack;
        const QString real = pack.coming + "/mods of mine";
        QVERIFY(QDir().rename(pack.game("mods"), real));
        if (!link(real, pack.game("mods")))
            QSKIP("Links cannot be made here");
        const auto made = change(pack.grounds(), pack.want());
        QVERIFY(made.ok());
        QVERIFY(QFileInfo(pack.game("mods")).isSymLink());
        QVERIFY(QFileInfo::exists(real + "/sodium-2.jar"));
        QVERIFY(!QFileInfo::exists(real + "/gone.jar"));
        QVERIFY(undo(pack.grounds(), made.id).ok());
        QVERIFY(QFileInfo::exists(real + "/gone.jar"));
        QVERIFY(!QFileInfo::exists(real + "/sodium-2.jar"));

        // A link further in, or one to the worlds, is no way there.
        const Pack other;
        QVERIFY(link(other.coming, other.game("config/away")));
        QVERIFY(link(other.game("saves"), other.game("resourcepacks")));
        for (const char* path : { "config/away/a.toml", "resourcepacks/Home/level.dat", "resourcepacks/new.zip" }) {
            PackChange::Want want;
            want.files = { other.comes(path, "lithium.jar") };
            QCOMPARE(PackChange::prepare(other.grounds(), want).trouble, Trouble::NotOurs);
        }
        QCOMPARE(treeOf(other.live).value("minecraft/saves/Home/level.dat"), QByteArray("my world"));
    }

    // Everything the player can do to the files between the change and its undo.
    void whatThePlayerChangedIsKeptAndNamed()
    {
        const Pack pack;
        const auto made = change(pack.grounds(), pack.want());
        QVERIFY(made.ok());
        rewrite(pack.game("config/a.toml"), "a, by hand");
        put(pack.game("config/a.toml.changed"), "from an earlier time");
        // One switched off, one brought to yet another version by hand.
        QVERIFY(QFile::rename(pack.game("mods/lithium.jar"), pack.game("mods/lithium.jar.disabled")));
        QVERIFY(QFile::remove(pack.game("mods/sodium-2.jar")));
        put(pack.game("mods/sodium-3.jar"), "sodium 3");
        rewrite(pack.game("mods/.index/sodium.pw.toml"), entry("sodium-3.jar"));
        // One that the change took away and that the player got again, in another version.
        put(pack.game("mods/gone.jar"), "gone, and back");
        // Portal's own notes in the list of parts are nobody's change.
        rewrite(pack.live + "/mmc-pack.json",
                R"({"components":[{"cachedName":"Minecraft","uid":"net.minecraft","version":"1.21.1"},{"dependencyOnly":true,"uid":"org.lwjgl3","version":"3.3.3"},{"uid":"net.fabricmc.fabric-loader","version":"0.17.0"}],"formatVersion":1})");

        const auto back = undo(pack.grounds(), made.id);
        QVERIFY2(back.ok(), qPrintable(back.file + back.why));
        Tree expected = pack.before;
        expected.insert("minecraft/config/a.toml.changed", "from an earlier time");
        expected.insert("minecraft/config/a.toml.changed2", "a, by hand");
        expected.insert("minecraft/mods/sodium-3.jar.disabled", "sodium 3");
        expected.insert("minecraft/mods/.index/sodium.pw.toml.changed", entry("sodium-3.jar"));
        expected.insert("minecraft/mods/gone.jar.changed", "gone, and back");
        QCOMPARE(treeOf(pack.live), expected);
        QMap<QString, QString> kept;
        for (const auto& one : back.kept)
            kept.insert(one.path, one.as);
        QCOMPARE(kept.value("config/a.toml"), QStringLiteral("config/a.toml.changed2"));
        QCOMPARE(kept.value("mods/sodium-3.jar"), QStringLiteral("mods/sodium-3.jar.disabled"));
        QCOMPARE(kept.value("mods/gone.jar"), QStringLiteral("mods/gone.jar.changed"));
        QCOMPARE(kept.size(), 4);
        // It is still known at the next start.
        QCOMPARE(PackChange::all(pack.live).first().kept.size(), qsizetype(4));
    }

    void theyAreUndoneInTheOrderTheyCame()
    {
        const Pack pack;
        const auto first = change(pack.grounds(), pack.want());
        QVERIFY(first.ok());
        put(pack.coming + "/b.toml", "b 2");
        PackChange::Want want;
        want.files = { pack.comes("config/b.toml", "b.toml") };
        const auto second = change(pack.grounds(), want);
        QVERIFY(second.ok());
        QCOMPARE(PackChange::prepareUndo(pack.grounds(), first.id).trouble, Trouble::NotLast);
        QVERIFY(undo(pack.grounds(), second.id).ok());
        QCOMPARE(treeOf(pack.live), pack.after);
        QVERIFY(undo(pack.grounds(), first.id).ok());
        QCOMPARE(treeOf(pack.live), pack.before);
        QCOMPARE(PackChange::prepareUndo(pack.grounds(), first.id).trouble, Trouble::NotLast);
    }

    void nothingToChangeIsNoChange()
    {
        const Pack pack;
        QVERIFY(change(pack.grounds(), pack.want()).ok());
        QCOMPARE(PackChange::prepare(pack.grounds(), pack.want()).trouble, Trouble::Nothing);
        QCOMPARE(foldersOfChanges(pack.live).size(), 1);
    }

    void itCanBeStoppedWhileItIsGathered()
    {
        const Pack pack;
        for (int asked = 0; asked < 12; asked++) {
            int left = asked;
            QCOMPARE(PackChange::prepare(pack.grounds(), pack.want(), [&left] { return left-- <= 0; }).trouble, Trouble::Stopped);
            QVERIFY(foldersOfChanges(pack.live).isEmpty());
        }
        QCOMPARE(treeOf(pack.live), pack.before);
    }

    void onlyTheLastFewAreKept()
    {
        const Pack pack;
        QStringList ids;
        for (int n = 0; n < PackChange::kUndoable + 2; n++) {
            rewrite(pack.coming + "/b.toml", "b number " + QByteArray::number(n));
            PackChange::Want want;
            want.files = { pack.comes("config/b.toml", "b.toml") };
            const auto made = change(pack.grounds(), want);
            QVERIFY(made.ok());
            ids.prepend(made.id);
        }
        // One nobody came back for, one that waits, and one from a Portal that knows more.
        rewrite(pack.coming + "/b.toml", "b at last");
        PackChange::Want want;
        want.files = { pack.comes("config/b.toml", "b.toml") };
        const auto old = PackChange::prepare(pack.grounds(), want);
        const auto waiting = PackChange::prepare(pack.grounds(), want);
        QVERIFY(old.ok() && waiting.ok());
        const QString note = pack.live + "/.portal-updates/" + old.id + "/change.json";
        QFile file(note);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QJsonObject said = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        said.insert("made", static_cast<double>(QDateTime::currentDateTimeUtc().addDays(-PackChange::kReadyDays - 1).toMSecsSinceEpoch()));
        rewrite(note, QJsonDocument(said).toJson());
        put(pack.live + "/.portal-updates/change-newer/change.json", "{\"formatVersion\":9}");

        PackChange::clean(pack.live);
        const QStringList left = foldersOfChanges(pack.live);
        QVERIFY(left.contains("change-newer"));
        QVERIFY(left.contains(waiting.id));
        QVERIFY(!left.contains(old.id));
        for (int n = 0; n < ids.size(); n++)
            QCOMPARE(left.contains(ids.at(n)), n < PackChange::kUndoable);

        // Of those that are ready and were never put in, the newest stay.
        QStringList more;
        for (int n = 0; n < PackChange::kReady + 2; n++) {
            const auto one = PackChange::prepare(pack.grounds(), want);
            QVERIFY(one.ok());
            more.prepend(one.id);
        }
        PackChange::clean(pack.live);
        for (int n = 0; n < more.size(); n++)
            QCOMPARE(QFileInfo::exists(pack.live + "/.portal-updates/" + more.at(n)), n < PackChange::kReady);
    }
};

QTEST_GUILESS_MAIN(PackChangeTest)

#include "PackChange_test.moc"
