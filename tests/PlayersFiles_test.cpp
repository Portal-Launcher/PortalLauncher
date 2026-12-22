// SPDX-License-Identifier: GPL-3.0-only
/*
 *  An update of a pack and the files the player changed: key bindings, servers, a mod switched off, a config edited.
 */
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include "minecraft/PlayersFiles.h"

namespace {

void put(const QString& path, const QByteArray& data)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(data), data.size());
}

QByteArray bytesOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(not there)");
}

const QString kGame = QStringLiteral("minecraft");

}  // namespace

class PlayersFilesTest : public QObject {
    Q_OBJECT

   private slots:
    void whatThePlayerChangedAndThePackDidNotStays()
    {
        QTemporaryDir dir;
        const QString live = dir.filePath("live");
        const QString staged = dir.filePath("staged");
        put(live + "/minecraft/config/mine.toml", "a = 1");
        put(live + "/minecraft/config/pack.toml", "a = 1");
        put(live + "/minecraft/config/both.toml", "a = 1");
        put(live + "/minecraft/config/gone.toml", "a = 1");
        put(live + "/minecraft/config/untouched.toml", "a = 1");
        PlayersFiles::record(live, kGame);

        put(live + "/minecraft/config/mine.toml", "a = 2, by hand");
        put(live + "/minecraft/config/both.toml", "a = 2, by hand");
        put(live + "/minecraft/config/gone.toml", "a = 2, by hand");
        put(staged + "/minecraft/config/mine.toml", "a = 1");
        put(staged + "/minecraft/config/pack.toml", "a = 3");
        put(staged + "/minecraft/config/both.toml", "a = 3");
        put(staged + "/minecraft/config/untouched.toml", "a = 1");

        const auto decision = PlayersFiles::decide(live, staged, kGame, { "minecraft/config/gone.toml", "minecraft/config/both.toml" });
        QCOMPARE(decision.stays, QSet<QString>{ "minecraft/config/mine.toml" });
        auto kept = decision.keepOld;
        kept.sort();
        QCOMPARE(kept, QStringList({ "minecraft/config/both.toml", "minecraft/config/gone.toml" }));

        const auto folder = PlayersFiles::keep(live, kept);
        QVERIFY(folder.has_value());
        QCOMPARE(bytesOf(*folder + "/minecraft/config/both.toml"), QByteArray("a = 2, by hand"));
        QCOMPARE(bytesOf(*folder + "/minecraft/config/gone.toml"), QByteArray("a = 2, by hand"));
    }

    // An instance from before Portal wrote down what a pack brings: nobody can tell, so nothing is lost.
    void withoutAListEveryDifferenceIsKept()
    {
        QTemporaryDir dir;
        const QString live = dir.filePath("live");
        const QString staged = dir.filePath("staged");
        put(live + "/minecraft/config/a.toml", "old");
        put(live + "/minecraft/config/same.toml", "same");
        put(staged + "/minecraft/config/a.toml", "new");
        put(staged + "/minecraft/config/same.toml", "same");
        const auto decision = PlayersFiles::decide(live, staged, kGame, {});
        QVERIFY(decision.stays.isEmpty());
        QCOMPARE(decision.keepOld, QStringList{ "minecraft/config/a.toml" });
    }

    void aDamagedListIsNoList()
    {
        QTemporaryDir dir;
        const QString live = dir.filePath("live");
        put(live + "/pack-files.json", "{ cut off");
        put(live + "/minecraft/config/a.toml", "old");
        put(dir.filePath("staged") + "/minecraft/config/a.toml", "new");
        QCOMPARE(PlayersFiles::decide(live, dir.filePath("staged"), kGame, {}).keepOld, QStringList{ "minecraft/config/a.toml" });
    }

    void theGamesOptionsAreThePlayers()
    {
        QTemporaryDir dir;
        const QString live = dir.filePath("live");
        const QString staged = dir.filePath("staged");
        put(live + "/minecraft/options.txt", "version:3465\nkey_key.jump:key.mouse.4\nfov:0.5\n");
        put(live + "/minecraft/servers.dat", "my servers");
        put(staged + "/minecraft/options.txt", "fov:0.0\nkey_key.newmod:key.keyboard.g\n");
        put(staged + "/minecraft/servers.dat", "the pack's servers");
        const auto decision = PlayersFiles::decide(live, staged, kGame, {});
        QVERIFY(decision.stays.contains("minecraft/servers.dat"));
        QVERIFY(decision.keepOld.isEmpty());
        // The merged one goes in.
        const QByteArray merged = bytesOf(staged + "/minecraft/options.txt");
        QVERIFY(merged.contains("key_key.jump:key.mouse.4"));
        QVERIFY(merged.contains("fov:0.5"));
        QVERIFY(!merged.contains("fov:0.0"));
        QVERIFY(merged.contains("key_key.newmod:key.keyboard.g"));
    }

    void optionsThePackDoesNotBringStay()
    {
        QTemporaryDir dir;
        put(dir.filePath("live/minecraft/options.txt"), "fov:0.5\n");
        QVERIFY(QDir().mkpath(dir.filePath("staged/minecraft")));
        const auto decision = PlayersFiles::decide(dir.filePath("live"), dir.filePath("staged"), kGame, { "minecraft/options.txt" });
        QVERIFY(decision.stays.contains("minecraft/options.txt"));
    }

    void linesEndTheWayThePlayersFileDoes()
    {
        QCOMPARE(PlayersFiles::mergedOptions("a:1\r\nb:2", "b:3\nc:4\n"), QByteArray("a:1\r\nb:2\r\nc:4\r\n"));
        QCOMPARE(PlayersFiles::mergedOptions("a:1\n", "a:2\n"), QByteArray("a:1\n"));
        QCOMPARE(PlayersFiles::mergedOptions("", "a:2\n"), QByteArray("a:2\n"));
    }

    void aModSwitchedOffArrivesSwitchedOff()
    {
        QTemporaryDir dir;
        const QString live = dir.filePath("live");
        const QString staged = dir.filePath("staged");
        put(live + "/minecraft/mods/noisy.jar.disabled", "jar");
        put(live + "/minecraft/mods/on.jar", "jar");
        put(staged + "/minecraft/mods/noisy.jar", "jar");
        put(staged + "/minecraft/mods/on.jar", "jar");
        PlayersFiles::decide(live, staged, kGame, {});
        QVERIFY(QFileInfo::exists(staged + "/minecraft/mods/noisy.jar.disabled"));
        QVERIFY(!QFileInfo::exists(staged + "/minecraft/mods/noisy.jar"));
        QVERIFY(QFileInfo::exists(staged + "/minecraft/mods/on.jar"));
    }

    // One that cannot be copied means that none is, and the update does not go in.
    void keepingIsAllOrNothing()
    {
        QTemporaryDir dir;
        const QString live = dir.filePath("live");
        put(live + "/minecraft/config/a.toml", "a");
        QVERIFY(!PlayersFiles::keep(live, { "minecraft/config/a.toml", "minecraft/config/not there.toml" }).has_value());
        QVERIFY(QDir(live + '/' + PlayersFiles::OldFolder).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
        // Two within one minute do not write over each other.
        const auto first = PlayersFiles::keep(live, { "minecraft/config/a.toml" });
        const auto second = PlayersFiles::keep(live, { "minecraft/config/a.toml" });
        QVERIFY(first && second);
        QVERIFY(*first != *second);
    }
};

QTEST_GUILESS_MAIN(PlayersFilesTest)

#include "PlayersFiles_test.moc"
