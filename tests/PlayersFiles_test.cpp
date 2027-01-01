// SPDX-License-Identifier: GPL-3.0-only
/*
 *  An update of a pack and the files the player changed: key bindings, servers, a mod switched off, a config edited.
 */
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QTemporaryDir>
#include <QTest>

#include "minecraft/PlayersFiles.h"
#include "minecraft/SettingsMerge.h"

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

    void changedByBothIsPutTogether()
    {
        QTemporaryDir dir;
        const QString live = dir.filePath("live");
        const QString staged = dir.filePath("staged");
        const QString file = "/minecraft/config/both.toml";
        put(live + file, "# ours\n[mobs]\n\tcap = 10\n\tspawn = true\n");
        PlayersFiles::record(live, kGame);
        // The game has written it anew, and the player has set one value.
        put(live + file, "[mobs]\ncap=70\nspawn=true\nextra=0.50\n");
        put(staged + file, "# ours, better\n[mobs]\n\tcap = 10 # at most\n\tspawn = false\n");
        const auto decision = PlayersFiles::decide(live, staged, kGame, {});
        QVERIFY(decision.stays.isEmpty() && decision.keepOld.isEmpty());
        QCOMPARE(bytesOf(staged + file), QByteArray("# ours, better\n[mobs]\n\tcap = 70 # at most\n\tspawn = false\n\textra=0.50\n"));
    }

    void valuesOfEveryKind_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QByteArray>("before");
        QTest::addColumn<QByteArray>("mine");
        QTest::addColumn<QByteArray>("theirs");
        QTest::addColumn<QByteArray>("merged");  // nothing when it is not to be touched
        QTest::addColumn<bool>("whole");
        const auto row = [](const char* name, const char* path, const QByteArray& before, const QByteArray& mine, const QByteArray& theirs, const QByteArray& merged, bool whole = true) {
            QTest::newRow(name) << QString::fromLatin1(path) << before << mine << theirs << merged << whole;
        };
        row("only written anew", "a.toml", "a = 1.0\nb = [1, 2]\n", "b = [\n  1,\n  2,\n]\na = 1\n", "a = 1.0\nb = [1, 2, 3]\n", "a = 1.0\nb = [1, 2, 3]\n");
        row("the same value", "a.toml", "a = 1\nb = 1\n", "a = 2\nb = 2\n", "a = 3\nb = 1\n", "a = 3\nb = 2\n", false);
        row("names in quotes", "a.toml", "[\"x.y\".z]\nk = \"#1\"\n", "[\"x.y\".z]\nk = \"#2\"\n", "[\"x.y\".z]\nnew = 1\nk = \"#1\"", "[\"x.y\".z]\nnew = 1\nk = \"#2\"");
        row("a list of sections", "a.toml", "[[x]]\na = 1\n", "[[x]]\na = 2\n", "[[x]]\na = 1\nb = 1\n", "");
        row("gone from the pack", "a.toml", "a = 1\nb = 1\n", "a = 1\nb = 2\n", "a = 1\n", "a = 1\n");
        row("json", "a.json", "{\"o\": {\"a\": 1, \"l\": [1]}, \"s\": \"x\"}", "{\n  \"s\": \"y\",\n  \"o\": {\n    \"a\": 1,\n    \"l\": [ 1 ],\n    \"more\": true\n  }\n}",
            "{\n  \"o\": {\n    \"a\": 5,\n    \"l\": [1, 2]\n  },\n  \"s\": \"x\"\n}", "{\n  \"o\": {\n    \"a\": 5,\n    \"l\": [1, 2],\n    \"more\": true\n  },\n  \"s\": \"y\"\n}");
        row("json with remarks", "a.json5", "{ a: 1, /* b */ b: 'x', }", "{ a: 2, b: \"x\" }", "{\n // one\n a: 1, // here\n b: 'z',\n}", "{\n // one\n a: 2, // here\n b: 'z',\n}");
        row("its own version", "a.json", "{\"configVersion\": 1, \"a\": 1}", "{\"configVersion\": 2, \"a\": 2}", "{\"configVersion\": 1, \"a\": 1, \"b\": 1}", "{\"configVersion\": 1, \"a\": 2, \"b\": 1}");
        row("json cut off", "a.json", "{\"a\": 1}", "{\"a\": 2", "{\"a\": 3}", "");
        row("forge", "a.cfg", "general {\n    I:a=1\n    S:\"b c\" <\n        one\n     >\n}\n", "general {\n    I:a=2\n    S:\"b c\" <\n        one\n        two\n     >\n}\n",
            "# new\ngeneral {\n    I:a=1\n    S:\"b c\" <\n        one\n     >\n    B:d=true\n}\n", "# new\ngeneral {\n    I:a=2\n    S:\"b c\" <\n        one\n        two\n     >\n    B:d=true\n}\n");
        row("lines", "a.properties", "#x\na=1\nb=1\n", "a=1\nb=2\n", "#y\na=3\nb=1\n", "#y\na=3\nb=2\n");
        row("only words", "a.txt", "hello there\n", "hello you\n", "hello all\n", "");
    }

    void valuesOfEveryKind()
    {
        QFETCH(QString, path);
        QFETCH(QByteArray, before);
        QFETCH(QByteArray, mine);
        QFETCH(QByteArray, theirs);
        QFETCH(QByteArray, merged);
        QFETCH(bool, whole);
        const auto out = SettingsMerge::merge(path, before, mine, theirs);
        QCOMPARE(out.has_value(), !merged.isEmpty());
        if (out) {
            QCOMPARE(out->text, merged);
            QCOMPARE(out->whole, whole);
        }
    }

    // PORTAL_CONFIGS=<folder>: how many real files can be followed. Only reads them.
    void realFiles()
    {
        const QString folder = qEnvironmentVariable("PORTAL_CONFIGS");
        if (folder.isEmpty())
            QSKIP("no folder given");
        QMap<QString, std::pair<int, int>> kinds;
        QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QFileInfo file(it.next());
            if (!file.filePath().contains("/config/") || !SettingsMerge::reads(file.fileName(), file.size()) || file.size() == 0)
                continue;
            const QByteArray bytes = bytesOf(file.filePath());
            const auto out = SettingsMerge::merge(file.fileName(), bytes, bytes, bytes);
            auto& [good, all] = kinds[file.suffix().toLower()];
            all++;
            if (!out) {
                if (all - good < 12)
                    qInfo() << "not followed:" << file.filePath();
                continue;
            }
            good++;
            QCOMPARE(out->text, bytes);
        }
        for (auto kind = kinds.cbegin(); kind != kinds.cend(); ++kind)
            qInfo() << kind.key() << kind->first << "of" << kind->second;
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
