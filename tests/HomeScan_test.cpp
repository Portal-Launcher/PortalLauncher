// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include <sstream>

#include <io/stream_writer.h>
#include <tag_compound.h>
#include <tag_list.h>
#include <tag_primitive.h>
#include <tag_string.h>

#include "GZip.h"
#include "home/HomeScan.h"
#include "minecraft/World.h"

using namespace Portal::Home;

namespace {

void writeBytes(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QByteArray serialize(nbt::tag_compound& root)
{
    std::ostringstream out;
    nbt::io::write_tag("", root, out);
    return QByteArray(out.str().data(), static_cast<qsizetype>(out.str().size()));
}

// A world folder with a level.dat the way the game writes one.
void makeWorld(const QString& saves, const QString& folder, const QString& name, qint64 lastPlayed, int gameType, bool hardcore = false, bool since26 = false)
{
    nbt::tag_compound data;
    data.put("LevelName", name.toStdString());
    data.put("LastPlayed", static_cast<int64_t>(lastPlayed));
    data.put("GameType", static_cast<int32_t>(gameType));
    if (since26) {
        nbt::tag_compound difficulty;
        difficulty.put("difficulty", std::string("hard"));
        difficulty.put("hardcore", static_cast<int8_t>(hardcore ? 1 : 0));
        data.put("difficulty_settings", std::move(difficulty));
    } else {
        data.put("Difficulty", static_cast<int8_t>(3));
        data.put("hardcore", static_cast<int8_t>(hardcore ? 1 : 0));
        nbt::tag_compound version;
        version.put("Name", std::string("1.21.1"));
        data.put("Version", std::move(version));
        data.put("DataVersion", static_cast<int32_t>(3955));
        data.put("DayTime", static_cast<int64_t>(24000 * 41 + 500));
    }
    nbt::tag_compound root;
    root.put("Data", std::move(data));
    QByteArray zipped;
    QVERIFY(GZip::zip(serialize(root), zipped));
    writeBytes(saves + "/" + folder + "/level.dat", zipped);
}

struct Server {
    QString name;
    QString ip;
    QByteArray icon;
};

void makeServers(const QString& path, const QList<Server>& servers)
{
    nbt::tag_list list;
    for (const Server& server : servers) {
        nbt::tag_compound entry;
        if (!server.name.isNull())
            entry.put("name", server.name.toStdString());
        if (!server.ip.isNull())
            entry.put("ip", server.ip.toStdString());
        if (!server.icon.isEmpty())
            entry.put("icon", server.icon.toBase64().toStdString());
        list.push_back(std::move(entry));
    }
    nbt::tag_compound root;
    root.put("servers", nbt::value(std::move(list)));
    writeBytes(path, serialize(root));
}

}  // namespace

class HomeScanTest : public QObject {
    Q_OBJECT

   private slots:
    void anInstanceWithNothingInItGivesNothing()
    {
        QTemporaryDir dir;
        const Scan scan = scanInstance(dir.path());
        QVERIFY(scan.worlds.isEmpty());
        QVERIFY(scan.servers.isEmpty());
        QCOMPARE(scan.serversChanged, qint64(0));
        // The same nothing twice gives the same stamp, so it can be recognised as unchanged.
        QCOMPARE(scanInstance(dir.path()).stamp, scan.stamp);
    }

    void worldsComeNewestFirstAndAreCapped()
    {
        QTemporaryDir dir;
        const QString saves = dir.path() + "/saves";
        const qint64 base = 1'750'000'000'000;
        for (int i = 0; i < 6; i++)
            makeWorld(saves, QString("folder%1").arg(i), QString("World %1").arg(i), base + i * 100'000, 0);
        // Not a world: no level.dat.
        QDir().mkpath(saves + "/not-a-world");

        const Scan scan = scanInstance(dir.path());
        QCOMPARE(scan.worlds.size(), worldsPerInstance);
        QCOMPARE(scan.worlds[0].name, QString("World 5"));
        QCOMPARE(scan.worlds[0].folder, QString("folder5"));
        QCOMPARE(scan.worlds[0].lastPlayed, base + 5 * 100'000);
        QCOMPARE(scan.worlds[3].name, QString("World 2"));
    }

    void theDateInTheFileDecidesNotTheFileTime()
    {
        QTemporaryDir dir;
        const QString saves = dir.path() + "/saves";
        const qint64 base = 1'750'000'000'000;
        makeWorld(saves, "played-long-ago", "Old", base, 0);
        makeWorld(saves, "played-lately", "Recent", base + 5'000'000, 0);
        // A backup tool touched the old world's file just now.
        QFile touched(saves + "/played-long-ago/level.dat");
        QVERIFY(touched.open(QIODevice::ReadWrite));
        QVERIFY(touched.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime));
        touched.close();

        const Scan scan = scanInstance(dir.path());
        QCOMPARE(scan.worlds.size(), 2);
        QCOMPARE(scan.worlds[0].name, QString("Recent"));
    }

    void gameModesAndTheHardcoreFlag()
    {
        QTemporaryDir dir;
        const QString saves = dir.path() + "/saves";
        const qint64 base = 1'750'000'000'000;
        makeWorld(saves, "a", "Survival one", base + 4000, 0);
        makeWorld(saves, "b", "Creative one", base + 3000, 1);
        makeWorld(saves, "c", "Adventure one", base + 2000, 2);
        makeWorld(saves, "d", "Hardcore one", base + 1000, 0, true);
        const Scan scan = scanInstance(dir.path());
        QCOMPARE(scan.worlds.size(), 4);
        QCOMPARE(scan.worlds[0].gameMode, QString("survival"));
        QCOMPARE(scan.worlds[1].gameMode, QString("creative"));
        QCOMPARE(scan.worlds[2].gameMode, QString("adventure"));
        QCOMPARE(scan.worlds[3].gameMode, QString("hardcore"));
        makeWorld(saves, "e", "Hardcore since 26.1", base + 5000, 0, true, true);
        for (const char* folder : { "d", "e" }) {
            World world(QFileInfo(saves + "/" + folder));
            world.loadMetadata();
            QVERIFY(world.hardcore());
            QCOMPARE(world.difficulty(), QString("hard"));
            QVERIFY(!world.cheats());
            // The second one says nothing about its version or its day, and nothing is made up for it.
            const bool says = QLatin1String(folder) == QLatin1String("d");
            QCOMPARE(world.savedBy(), says ? QString("1.21.1") : QString());
            QCOMPARE(world.dataVersion(), says ? 3955 : 0);
            QCOMPARE(world.days(), says ? 41 : -1);
        }
        QCOMPARE(scanInstance(dir.path()).worlds[0].gameMode, QString("hardcore"));
    }

    void aWorldIconIsReportedOnlyWhenThereIsOne()
    {
        QTemporaryDir dir;
        const QString saves = dir.path() + "/saves";
        makeWorld(saves, "with", "With icon", 1'750'000'002'000, 0);
        makeWorld(saves, "without", "Without icon", 1'750'000'001'000, 0);
        writeBytes(saves + "/with/icon.png", "not really a png");
        const Scan scan = scanInstance(dir.path());
        QCOMPARE(scan.worlds.size(), 2);
        QCOMPARE(QFileInfo(scan.worlds[0].icon).fileName(), QString("icon.png"));
        QVERIFY(scan.worlds[1].icon.isEmpty());
    }

    void aBrokenWorldIsLeftOut()
    {
        QTemporaryDir dir;
        const QString saves = dir.path() + "/saves";
        makeWorld(saves, "good", "Good", 1'750'000'000'000, 0);
        writeBytes(saves + "/broken/level.dat", "this is not gzip");
        const Scan scan = scanInstance(dir.path());
        QCOMPARE(scan.worlds.size(), 1);
        QCOMPARE(scan.worlds[0].name, QString("Good"));
    }

    void aWorldThatIsKeptFirstIsThereHoweverOldItIs()
    {
        QTemporaryDir dir;
        const QString saves = dir.path() + "/saves";
        const qint64 base = 1'750'000'000'000;
        for (int i = 0; i < 9; i++) {
            makeWorld(saves, QString("folder%1").arg(i), QString("World %1").arg(i), base + i * 100'000, 0);
            QFile level(saves + QString("/folder%1/level.dat").arg(i));
            QVERIFY(level.open(QIODevice::ReadWrite));
            QVERIFY(level.setFileTime(QDateTime::fromMSecsSinceEpoch(base + i * 100'000), QFileDevice::FileModificationTime));
        }

        const Scan plain = scanInstance(dir.path());
        QCOMPARE(plain.worlds.size(), worldsPerInstance);
        // Kept since the last look, with nothing else changed: the old result does not hold.
        const Scan kept = scanInstance(dir.path(), &plain, { "folder0" });
        QCOMPARE(kept.worlds.size(), worldsPerInstance + 1);
        QCOMPARE(kept.worlds.last().folder, QString("folder0"));
        QCOMPARE(kept.worlds.first().folder, QString("folder8"));
    }

    void theCacheIsUsedUntilSomethingChanges()
    {
        QTemporaryDir dir;
        const QString saves = dir.path() + "/saves";
        makeWorld(saves, "w", "Real name", 1'750'000'000'000, 0);
        Scan first = scanInstance(dir.path());
        QCOMPARE(first.worlds.size(), 1);

        // Proof that the old result is handed back: it carries a marker the files do not.
        first.worlds[0].name = "From the cache";
        QCOMPARE(scanInstance(dir.path(), &first).worlds[0].name, QString("From the cache"));

        // The game saved the world again.
        QFile touched(saves + "/w/level.dat");
        QVERIFY(touched.open(QIODevice::ReadWrite));
        QVERIFY(touched.setFileTime(QDateTime::currentDateTime().addDays(1), QFileDevice::FileModificationTime));
        touched.close();
        QCOMPARE(scanInstance(dir.path(), &first).worlds[0].name, QString("Real name"));

        // A server list appearing also counts as a change.
        Scan again = scanInstance(dir.path());
        again.worlds[0].name = "From the cache";
        makeServers(dir.path() + "/servers.dat", { { "Home", "play.example.net", {} } });
        const Scan withServers = scanInstance(dir.path(), &again);
        QCOMPARE(withServers.worlds[0].name, QString("Real name"));
        QCOMPARE(withServers.servers.size(), 1);
        QVERIFY(withServers.serversChanged > 0);
    }

    void theServerListKeepsItsOrderAndIcons()
    {
        QTemporaryDir dir;
        const QString path = dir.path() + "/servers.dat";
        const QByteArray icon("\x89PNG pretend picture");
        makeServers(path, { { "First", "one.example.net", icon },
                            { QString(), "two.example.net:25570", {} },
                            { "No address", QString(), {} },
                            { "  Spaced  ", "  three.example.net  ", {} } });
        const QList<ServerEntry> servers = readServers(path);
        QCOMPARE(servers.size(), 3);
        QCOMPARE(servers[0].name, QString("First"));
        QCOMPARE(servers[0].address, QString("one.example.net"));
        QCOMPARE(servers[0].favicon, icon);
        // No name: the address stands in for it.
        QCOMPARE(servers[1].name, QString("two.example.net:25570"));
        QVERIFY(servers[1].favicon.isEmpty());
        QCOMPARE(servers[2].name, QString("Spaced"));
        QCOMPARE(servers[2].address, QString("three.example.net"));
    }

    void aDamagedServerListIsEmptyNotAnError()
    {
        QTemporaryDir dir;
        QVERIFY(readServers(dir.path() + "/missing.dat").isEmpty());
        writeBytes(dir.path() + "/servers.dat", "garbage");
        QVERIFY(readServers(dir.path() + "/servers.dat").isEmpty());
        QVERIFY(scanInstance(dir.path()).servers.isEmpty());
    }

    void jumpsAreRankedByTimeThenInstanceThenKind()
    {
        auto world = [](qint64 when) {
            WorldEntry entry;
            entry.lastPlayed = when;
            return entry;
        };
        Scan a;
        a.worlds = { world(100), world(50) };
        a.servers.resize(5);
        a.serversChanged = 70;
        Scan b;
        b.worlds = { world(100) };
        b.servers.resize(1);
        b.serversChanged = 70;
        Scan gone;
        gone.worlds = { world(1000) };

        const QHash<QString, Scan> scans{ { "a", a }, { "b", b }, { "gone", gone } };
        // "gone" is no longer in the library, so it is not in the order.
        const QList<Jump> jumps = rankJumps({ "a", "b" }, scans);

        // a's world 100 and b's world 100 tie; a comes first in the order. Then the servers
        // at 70 (a: three of five, b: one), then a's older world.
        QCOMPARE(jumps.size(), 2 + 3 + 1 + 1);
        auto check = [&](int i, const QString& id, bool server, int index) {
            QCOMPARE(jumps[i].instanceId, id);
            QCOMPARE(jumps[i].server, server);
            QCOMPARE(jumps[i].index, index);
        };
        check(0, "a", false, 0);
        check(1, "b", false, 0);
        check(2, "a", true, 0);
        check(3, "a", true, 1);
        check(4, "a", true, 2);
        check(5, "b", true, 0);
        check(6, "a", false, 1);
    }

    void aWorldBeatsAServerListWrittenAtTheSameMoment()
    {
        WorldEntry played;
        played.lastPlayed = 500;
        Scan scan;
        scan.worlds = { played };
        scan.servers.resize(1);
        scan.serversChanged = 500;
        const QList<Jump> jumps = rankJumps({ "a" }, { { "a", scan } });
        QCOMPARE(jumps.size(), 2);
        QVERIFY(!jumps[0].server);
        QVERIFY(jumps[1].server);
    }

    void theWorldOfAVisitIsTheOnlyOneSavedInIt()
    {
        QList<WorldEntry> worlds(3);
        worlds[0].name = "Late";
        worlds[0].lastPlayed = 1'000'000;
        worlds[1].name = "Early";
        worlds[1].lastPlayed = 500'000;
        // Never played: it says nothing about when.
        worlds[2].name = "New";

        QCOMPARE(worldBetween(worlds, 900'000, 1'100'000)->name, QString("Late"));
        // Saved while the game was closing.
        QCOMPARE(worldBetween(worlds, 900'000, 950'000)->name, QString("Late"));
        // Left an hour before the game was closed, for a server say.
        QVERIFY(!worldBetween(worlds, 900'000, 4'700'000));
        // Two in one visit, and a visit that was all on a server.
        QVERIFY(!worldBetween(worlds, 400'000, 1'100'000));
        QVERIFY(!worldBetween(worlds, 5'000'000, 6'000'000));
        QVERIFY(!worldBetween({}, 0, 1));
    }
};

QTEST_GUILESS_MAIN(HomeScanTest)

#include "HomeScan_test.moc"
