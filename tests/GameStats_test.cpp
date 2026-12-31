// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <algorithm>
#include <climits>

#include "home/HomeSessions.h"
#include "stats/GameStats.h"
#include "stats/PlayHistory.h"
#include "shots/ShotBook.h"
#include "ui/shell/Stake.h"

using namespace Portal;

namespace {

const QString kMe = QStringLiteral("0f3c5a1e-9b2d-4c7a-8e11-2a6b4d9c7e01");
const QString kAlt = QStringLiteral("7d21b0aa-4e3f-4b6c-9a0d-55c1e2f3a4b5");
const QString kSomebody = QStringLiteral("11111111-2222-4333-8444-555555555555");

constexpr qint64 kHour = 3600LL * 1000;
constexpr qint64 kDay = 24 * kHour;

void write(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

void writeJson(const QString& path, const QJsonObject& object)
{
    write(path, QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QJsonObject counts(std::initializer_list<std::pair<const char*, double>> list)
{
    QJsonObject out;
    for (const auto& [id, n] : list)
        out.insert(QString::fromLatin1(id), n);
    return out;
}

// A statistics file the way the game has written it since 1.13.
QJsonObject modernFile()
{
    QJsonObject stats;
    stats.insert("minecraft:mined", counts({ { "minecraft:stone", 100 }, { "minecraft:deepslate_diamond_ore", 3 } }));
    stats.insert("minecraft:used", counts({ { "minecraft:cobblestone", 40 }, { "minecraft:diamond_pickaxe", 500 }, { "minecraft:torch", 12 },
                                            { "minecraft:cooked_beef", 9 }, { "create:cogwheel", 6 }, { "create:wrench", 30 } }));
    stats.insert("minecraft:mined_extra_ignored", QJsonValue(QStringLiteral("not a list")));
    stats.insert("minecraft:killed", counts({ { "minecraft:zombie", 7 }, { "minecraft:creeper", 2 } }));
    stats.insert("minecraft:killed_by", counts({ { "minecraft:skeleton", 1 } }));
    stats.insert("minecraft:custom", counts({ { "minecraft:play_time", 72000 }, { "minecraft:walk_one_cm", 150000 }, { "minecraft:fall_one_cm", 9999 },
                                              { "minecraft:aviate_one_cm", 50000 }, { "minecraft:deaths", 2 }, { "create:train_one_cm", 900 } }));
    // create mined its own cogwheel back, so the one it placed counts; its wrench was only used.
    QJsonObject mined = stats.value("minecraft:mined").toObject();
    mined.insert("create:cogwheel", 2);
    stats.insert("minecraft:mined", mined);
    return QJsonObject{ { "stats", stats }, { "DataVersion", 3955 } };
}

QJsonObject advancementsFile(std::initializer_list<std::pair<const char*, const char*>> done)
{
    QJsonObject out{ { "DataVersion", 3955 } };
    for (const auto& [id, when] : done)
        out.insert(QString::fromLatin1(id), QJsonObject{ { "criteria", QJsonObject{ { "it", QString::fromLatin1(when) } } }, { "done", true } });
    // One that is under way, and a recipe: neither is an advancement anybody earned.
    out.insert("minecraft:adventure/adventuring_time", QJsonObject{ { "criteria", QJsonObject{ { "plains", "2026-01-02 10:00:00 +0000" } } }, { "done", false } });
    out.insert("minecraft:recipes/misc/torch", QJsonObject{ { "criteria", QJsonObject{ { "has", "2026-01-01 10:00:00 +0000" } } }, { "done", true } });
    return out;
}

qint64 at(int year, int month, int day, int hour = 0, int minute = 0)
{
    return QDateTime(QDate(year, month, day), QTime(hour, minute), QTimeZone::utc()).toMSecsSinceEpoch();
}

Home::Session session(const char* id, qint64 start, qint64 seconds, const char* ended = "")
{
    Home::Session s{ QString::fromLatin1(id), start, seconds };
    s.ended = QString::fromLatin1(ended);
    return s;
}

}  // namespace

class GameStatsTest : public QObject {
    Q_OBJECT

   private slots:
    void readsAWorldInTheShapeOfNow()
    {
        QTemporaryDir root;
        const QString world = root.filePath("saves/Base");
        writeJson(world + "/stats/" + kMe + ".json", modernFile());

        const GameStats::Place place = GameStats::readWorld(world, { kMe });
        QCOMPARE(place.state, QStringLiteral("ok"));
        QCOMPARE(place.key, QStringLiteral("world/Base"));
        QCOMPARE(place.kind, QStringLiteral("world"));
        // No level.dat: the folder is its name.
        QCOMPARE(place.name, QStringLiteral("Base"));
        QCOMPARE(place.totals.value("mined"), 105.0);
        QCOMPARE(place.top.value("mined").first().id, QStringLiteral("minecraft:stone"));
        // Blocks placed are the blocks among the things used: cobblestone, torches and the cogwheel create mined
        // back. The pickaxe, the beef and the wrench were used, not placed.
        QCOMPARE(place.totals.value("placed"), 58.0);
        QCOMPARE(place.top.value("placed").size(), 3);
        QCOMPARE(place.totals.value("used"), 597.0);
        QCOMPARE(place.custom.value("minecraft:deaths"), 2.0);
        QCOMPARE(GameStats::playedSeconds(place.custom), 3600.0);
        // Distances by way of moving, biggest first, falling left out and a mod's own way kept apart.
        const QList<GameStats::Count> ways = GameStats::distances(place.custom);
        QCOMPARE(ways.size(), 3);
        QCOMPARE(ways.at(0), (GameStats::Count{ "walk", 150000 }));
        QCOMPARE(ways.at(1), (GameStats::Count{ "aviate", 50000 }));
        QCOMPARE(ways.at(2), (GameStats::Count{ "create:train", 900 }));
        QVERIFY(place.entries > 10);
    }

    // Minecraft 26.1 moved the players' files, and a world that is opened there takes them along.
    void readsAWorldOf26AndAfter()
    {
        QTemporaryDir root;
        const QString world = root.filePath("saves/New");
        const QString before = world + "/stats/" + kMe + ".json";
        writeJson(before, modernFile());
        const GameStats::Place old = GameStats::readWorld(world, { kMe });
        QCOMPARE(old.totals.value("mined"), 105.0);

        const QString now = world + "/players/stats/" + kMe + ".json";
        QVERIFY(QDir().mkpath(world + "/players/stats"));
        QVERIFY(QFile::rename(before, now));
        writeJson(world + "/players/advancements/" + kMe + ".json",
                  advancementsFile({ { "minecraft:story/mine_diamond", "2026-04-20 12:00:00 +0000" } }));
        const GameStats::Place place = GameStats::readWorld(world, { kMe }, &old);
        QCOMPARE(place.state, QStringLiteral("ok"));
        QCOMPARE(place.totals.value("mined"), 105.0);
        QCOMPARE(place.advancements.size(), 1);

        // Both are there: the one the game wrote last counts, whichever it is.
        writeJson(before, QJsonObject{ { "stats", QJsonObject{ { "minecraft:mined", counts({ { "minecraft:dirt", 7 } }) } } } });
        const auto date = [](const QString& path, int hoursAgo) {
            QFile file(path);
            return file.open(QIODevice::ReadWrite) &&
                   file.setFileTime(QDateTime::currentDateTime().addSecs(-3600 * hoursAgo), QFileDevice::FileModificationTime);
        };
        QVERIFY(date(before, 5));
        QVERIFY(date(now, 1));
        QCOMPARE(GameStats::readWorld(world, { kMe }).totals.value("mined"), 105.0);
        QVERIFY(date(now, 9));
        QCOMPARE(GameStats::readWorld(world, { kMe }).totals.value("mined"), 7.0);
    }

    void readsTheFlatFileOfBefore113()
    {
        QTemporaryDir root;
        const QString world = root.filePath("saves/Old");
        QJsonObject flat;
        flat.insert("stat.mineBlock.minecraft.stone", 12);
        flat.insert("stat.playOneMinute", 2400);
        flat.insert("stat.killEntity.Zombie", 3);
        flat.insert("achievement.openInventory", 1);
        writeJson(world + "/stats/" + kMe + ".json", flat);

        bool ok = false;
        const QJsonObject modern = GameStats::modernOf(flat, &ok);
        QVERIFY(ok);
        QCOMPARE(modern.value("minecraft:mined").toObject().value("minecraft:stone").toDouble(), 12.0);

        const GameStats::Place place = GameStats::readWorld(world, { kMe });
        QCOMPARE(place.state, QStringLiteral("ok"));
        QCOMPARE(place.totals.value("mined"), 12.0);
        QCOMPARE(place.totals.value("killed"), 3.0);
        QCOMPARE(place.top.value("killed").first().id, QStringLiteral("minecraft:zombie"));
        QCOMPARE(GameStats::playedSeconds(place.custom), 120.0);

        // Something that is neither shape is not a statistics file.
        GameStats::modernOf(QJsonObject{ { "hello", 1 } }, &ok);
        QVERIFY(!ok);
        GameStats::modernOf(QJsonObject{ { "stats", 3 } }, &ok);
        QVERIFY(!ok);
    }

    void aDamagedFileSaysSoAndKeepsTheWorld()
    {
        QTemporaryDir root;
        const QString world = root.filePath("saves/Broken");
        write(world + "/stats/" + kMe + ".json", "{\"stats\": {\"minecraft:mined\": {\"minecraft:sto");
        // A level.dat that is not one leaves the folder as the name; it does not stop the read.
        write(world + "/level.dat", "not a level");
        const GameStats::Place place = GameStats::readWorld(world, { kMe });
        QCOMPARE(place.state, QStringLiteral("unreadable"));
        QCOMPARE(place.name, QStringLiteral("Broken"));
        QVERIFY(place.totals.isEmpty());

        // A damaged advancements file does the same.
        const QString other = root.filePath("saves/Other");
        writeJson(other + "/stats/" + kMe + ".json", modernFile());
        write(other + "/advancements/" + kMe + ".json", "[1, 2");
        QCOMPARE(GameStats::readWorld(other, { kMe }).state, QStringLiteral("unreadable"));

        // A world nobody of this PC played has nothing to say, and is not damaged.
        const QString empty = root.filePath("saves/Empty");
        writeJson(empty + "/stats/" + kSomebody + ".json", modernFile());
        QCOMPARE(GameStats::readWorld(empty, { kMe }).state, QStringLiteral("none"));

        // readGame finds the worlds by their level.dat.
        const QList<GameStats::Place> all = GameStats::readGame(root.path(), { kMe });
        QCOMPARE(all.size(), 1);
        QCOMPARE(all.first().key, QStringLiteral("world/Broken"));
    }

    void aLargePackCannotDisplaceVanillaAdvancements()
    {
        QTemporaryDir root;
        const QString world = root.filePath("saves/Pack");
        QJsonObject file = advancementsFile({ { "minecraft:story/mine_diamond", "2026-01-01 10:00:00 +0000" } });
        const auto candle = advancementsFile({ { "decor:candle", "2026-03-01 10:00:00 +0000" } }).value("decor:candle");
        for (int i = 0; i < 2500; ++i)
            file.insert(QStringLiteral("decor:candle_holder_%1").arg(i), candle);
        writeJson(world + "/advancements/" + kMe + ".json", file);
        const auto place = GameStats::readWorld(world, { kMe });
        QCOMPARE(place.advancements.size(), 1);
        QCOMPARE(place.advancements.first().id, QStringLiteral("minecraft:story/mine_diamond"));
    }

    void twoAccountsOfThisPcCountTogether()
    {
        QTemporaryDir root;
        const QString world = root.filePath("saves/Shared");
        writeJson(world + "/stats/" + kMe + ".json", modernFile());
        writeJson(world + "/stats/" + kAlt + ".json", QJsonObject{ { "stats", QJsonObject{ { "minecraft:mined", counts({ { "minecraft:stone", 5 } }) } } } });
        writeJson(world + "/advancements/" + kMe + ".json",
                  advancementsFile({ { "minecraft:story/mine_diamond", "2026-02-01 12:00:00 +0000" }, { "minecraft:story/root", "2026-01-01 09:00:00 +0000" } }));
        writeJson(world + "/advancements/" + kAlt + ".json", advancementsFile({ { "minecraft:story/mine_diamond", "2026-01-20 12:00:00 +0100" } }));

        const GameStats::Place place = GameStats::readWorld(world, { kMe, kAlt });
        QCOMPARE(place.totals.value("mined"), 110.0);
        // An advancement both earned counts once, from the first time; recipes and ones under way are not there.
        QCOMPARE(place.advancements.size(), 2);
        QCOMPARE(place.advancements.first().id, QStringLiteral("minecraft:story/mine_diamond"));
        QCOMPARE(place.advancements.first().at, at(2026, 1, 20, 11));
        QVERIFY(GameStats::rootAdvancement(place.advancements.last().id));
    }

    void aSecondReadOfTheSameFilesIsTheFirst()
    {
        QTemporaryDir root;
        const QString world = root.filePath("saves/Cached");
        const QString file = world + "/stats/" + kMe + ".json";
        writeJson(file, modernFile());

        GameStats::Place first = GameStats::readWorld(world, { kMe });
        QVERIFY(!first.signature.isEmpty());
        // A mark only the cached copy has: given back as it is while nothing changed on disk.
        first.name = QStringLiteral("from the cache");
        QCOMPARE(GameStats::readWorld(world, { kMe }, &first).name, QStringLiteral("from the cache"));

        // A file that changed (another size) is read again.
        QJsonObject grown = modernFile();
        QJsonObject stats = grown.value("stats").toObject();
        stats.insert("minecraft:crafted", counts({ { "minecraft:crafting_table", 1 } }));
        grown.insert("stats", stats);
        writeJson(file, grown);
        const GameStats::Place second = GameStats::readWorld(world, { kMe }, &first);
        QCOMPARE(second.name, QStringLiteral("Cached"));
        QCOMPARE(second.totals.value("crafted"), 1.0);

        // Another player of this PC is a different set of files.
        QVERIFY(GameStats::worldSignature(world, { kMe }) != GameStats::worldSignature(world, { kMe, kAlt }));
    }

    void listsAreCutAndReadWholeOnRequest()
    {
        QTemporaryDir root;
        const QString world = root.filePath("saves/Big");
        QJsonObject mined;
        for (int i = 0; i < 300; i++)
            mined.insert(QStringLiteral("bigpack:ore_%1").arg(i, 3, 10, QLatin1Char('0')), i + 1);
        writeJson(world + "/stats/" + kMe + ".json", QJsonObject{ { "stats", QJsonObject{ { "minecraft:mined", mined } } } });

        const GameStats::Place kept = GameStats::readWorld(world, { kMe });
        QCOMPARE(kept.top.value("mined").size(), GameStats::kTopKept);
        QCOMPARE(kept.top.value("mined").first().id, QStringLiteral("bigpack:ore_299"));
        // The total is of everything, not of what was kept.
        QCOMPARE(kept.totals.value("mined"), 300.0 * 301 / 2);
        const GameStats::Place whole = GameStats::readWorld(world, { kMe }, nullptr, INT_MAX);
        QCOMPARE(whole.top.value("mined").size(), 300);
    }

    void serversAreTheAgentsFilesOfThisPlayer()
    {
        QTemporaryDir root;
        QJsonObject stats{ { "minecraft:mined", counts({ { "minecraft:dirt", 64 } }) }, { "minecraft:custom", counts({ { "minecraft:play_time", 2400 } }) } };
        writeJson(root.filePath(".portal/stats/server-a1b2c3.json"),
                  QJsonObject{ { "v", 1 }, { "kind", "server" }, { "uuid", QString(kMe).remove(QLatin1Char('-')) }, { "host", "play.example.net:25565" },
                               { "at", static_cast<double>(at(2026, 3, 1)) }, { "stats", stats },
                               { "advancements", QJsonObject{ { "minecraft:story/smelt_iron", static_cast<double>(at(2026, 2, 1)) },
                                                              { "decor:crafting/candle_holder_cyan", static_cast<double>(at(2026, 2, 1)) },
                                                              { "minecraft:story/candle_holder_lime_dye", static_cast<double>(at(2026, 2, 1)) },
                                                              { "minecraft:recipes/misc/x", static_cast<double>(at(2026, 2, 1)) } } } });
        // Another player's file is not ours to show.
        writeJson(root.filePath(".portal/stats/server-ffff.json"), QJsonObject{ { "v", 1 }, { "kind", "server" }, { "uuid", kSomebody }, { "stats", stats } });
        // A file of a newer agent is said, not guessed at.
        writeJson(root.filePath(".portal/stats/realms-77.json"), QJsonObject{ { "v", 2 }, { "kind", "realms" }, { "uuid", kMe }, { "stats", stats } });
        // A file named some other way is not the agent's.
        writeJson(root.filePath(".portal/stats/notes.json"), QJsonObject{ { "v", 1 } });

        const QList<GameStats::Place> servers = GameStats::readServers(root.path(), { kMe });
        QCOMPARE(servers.size(), 2);
        const GameStats::Place& realm = servers.at(0).kind == "realms" ? servers.at(0) : servers.at(1);
        const GameStats::Place& server = servers.at(0).kind == "server" ? servers.at(0) : servers.at(1);
        QCOMPARE(realm.state, QStringLiteral("unreadable"));
        QCOMPARE(server.state, QStringLiteral("ok"));
        QCOMPARE(server.key, QStringLiteral("server/a1b2c3"));
        QCOMPARE(server.name, QStringLiteral("play.example.net"));
        QCOMPARE(server.lastPlayed, at(2026, 3, 1));
        QCOMPARE(server.totals.value("mined"), 64.0);
        QCOMPARE(server.advancements.size(), 1);
        QCOMPARE(GameStats::playedSeconds(server.custom), 120.0);

        // Read before for this player: given back as it is. For somebody else who plays here it is not theirs, however
        // it was read before: an account that was removed takes its servers along.
        QHash<QString, GameStats::Place> cached{ { server.key, server } };
        cached[server.key].name = "as it was";
        const auto named = [&](const QStringList& players) {
            const QList<GameStats::Place> read = GameStats::readServers(root.path(), players, cached);
            const auto found = std::find_if(read.cbegin(), read.cend(), [&](const GameStats::Place& place) { return place.key == server.key; });
            return found == read.cend() ? QStringLiteral("not there") : found->name;
        };
        QCOMPARE(named({ kMe }), QStringLiteral("as it was"));
        QCOMPARE(named({ kAlt }), QStringLiteral("not there"));
        QCOMPARE(named({ kAlt, kMe }), QStringLiteral("play.example.net"));
    }

    // Up to 1.12.2 the agent writes the names the game had then, and leaves `stats` empty.
    void serversOfOldGamesAreReadToo()
    {
        QTemporaryDir root;
        writeJson(root.filePath(".portal/stats/server-0ld.json"),
                  QJsonObject{ { "v", 1 }, { "kind", "server" }, { "uuid", kMe }, { "host", "old.example.net" }, { "stats", QJsonObject() },
                               { "flat", counts({ { "stat.mineBlock.minecraft.stone", 12 }, { "stat.playOneMinute", 2400 } }) } });
        const QList<GameStats::Place> servers = GameStats::readServers(root.path(), { kMe });
        QCOMPARE(servers.size(), 1);
        QCOMPARE(servers.first().state, QStringLiteral("ok"));
        QCOMPARE(servers.first().totals.value("mined"), 12.0);
        QCOMPARE(GameStats::playedSeconds(servers.first().custom), 120.0);

        // Read by a launcher that saw nothing in it, and not played on since: it is read once more.
        GameStats::Place empty = servers.first();
        empty.signature = empty.signature.section(QLatin1Char('|'), 0, 0);
        empty.totals.clear();
        QCOMPARE(GameStats::readServers(root.path(), { kMe }, { { empty.key, empty } }).first().totals.value("mined"), 12.0);
    }

    void placesAddUp()
    {
        GameStats::Place a;
        a.state = "ok";
        a.totals = { { "mined", 10 } };
        a.custom = { { "minecraft:deaths", 1 } };
        a.top = { { "mined", { { "minecraft:stone", 6 }, { "minecraft:dirt", 4 } } } };
        a.advancements = { { "minecraft:story/root", at(2026, 1, 1) } };
        GameStats::Place b = a;
        b.top = { { "mined", { { "minecraft:dirt", 9 } } } };
        b.advancements = { { "minecraft:nether/root", at(2026, 2, 1) } };
        GameStats::Place broken;
        broken.state = "unreadable";
        broken.totals = { { "mined", 1000 } };

        const GameStats::Place all = GameStats::sum({ &a, &b, &broken });
        QCOMPARE(all.totals.value("mined"), 20.0);
        QCOMPARE(all.custom.value("minecraft:deaths"), 2.0);
        QCOMPARE(all.top.value("mined").first(), (GameStats::Count{ "minecraft:dirt", 13 }));
        QCOMPARE(all.advancements.size(), 2);
        QCOMPARE(all.advancements.first().id, QStringLiteral("minecraft:nether/root"));
        QCOMPARE(GameStats::sum({ &broken }).state, QStringLiteral("none"));
    }

    void timePlayedAddsUpAcrossOldAndNewWorlds()
    {
        GameStats::Place before;
        before.state = "ok";
        before.custom = { { "minecraft:play_one_minute", 72000 } };
        GameStats::Place now;
        now.state = "ok";
        now.custom = { { "minecraft:play_time", 36000 } };
        QCOMPARE(GameStats::playedSeconds(GameStats::sum({ &before, &now }).custom), 5400.0);
        QCOMPARE(GameStats::playedSeconds(GameStats::sum({ &before }).custom), 3600.0);
        // A world that carries both counts once, by the name of today.
        GameStats::Place moved;
        moved.state = "ok";
        moved.custom = { { "minecraft:play_time", 2000 }, { "minecraft:play_one_minute", 1000 } };
        QCOMPARE(GameStats::playedSeconds(GameStats::sum({ &moved, &now }).custom), 1900.0);
    }

    void aThingFarDownInEveryWorldCanBeFirstInAll()
    {
        QTemporaryDir root;
        QList<GameStats::Place> read;
        for (int world = 0; world < 3; world++) {
            // Thirty things of its own, and below them the one that is in all three.
            QJsonObject mined{ { "minecraft:stone", 100 } };
            for (int i = 0; i < 30; i++)
                mined.insert(QStringLiteral("pack%1:ore_%2").arg(world).arg(i), 110);
            const QString folder = root.filePath(QStringLiteral("saves/%1").arg(world));
            writeJson(folder + "/stats/" + kMe + ".json", QJsonObject{ { "stats", QJsonObject{ { "minecraft:mined", mined } } } });
            read.append(GameStats::readWorld(folder, { kMe }));
        }
        const GameStats::Place all = GameStats::sum({ &read.at(0), &read.at(1), &read.at(2) });
        QCOMPARE(all.top.value("mined").first(), (GameStats::Count{ "minecraft:stone", 300 }));
    }

    void namesPeopleCanRead()
    {
        QCOMPARE(GameStats::readableName("minecraft:deepslate_diamond_ore"), QStringLiteral("Deepslate diamond ore"));
        QCOMPARE(GameStats::readableName("minecraft:tnt"), QStringLiteral("TNT"));
        QCOMPARE(GameStats::readableName("create:mechanical_press"), QStringLiteral("Mechanical press"));
        QCOMPARE(GameStats::readableName("minecraft:story/mine_diamond"), QStringLiteral("Mine diamond"));
        QCOMPARE(GameStats::readableName("stone"), QStringLiteral("Stone"));
        QCOMPARE(GameStats::spaceOf("create:mechanical_press"), QStringLiteral("create"));
        QCOMPARE(GameStats::spaceOf("stone"), QStringLiteral("minecraft"));
        QCOMPARE(GameStats::advancementGroup("minecraft:husbandry/balanced_diet"), QStringLiteral("husbandry"));
        QCOMPARE(GameStats::advancementGroup("mymod:first_steps"), QStringLiteral("mymod"));
        QVERIFY(GameStats::rootAdvancement("minecraft:end/root"));
        QVERIFY(!GameStats::rootAdvancement("minecraft:end/kill_dragon"));
        QCOMPARE(GameStats::dashedUuid(QString(kMe).remove(QLatin1Char('-')).toUpper()), kMe);
        QCOMPARE(GameStats::dashedUuid("not one"), QString());
        // A mod's own block counts as placed only when it was mined too.
        QVERIFY(GameStats::placeable("minecraft:oak_planks", {}));
        QVERIFY(!GameStats::placeable("minecraft:netherite_sword", {}));
        QVERIFY(!GameStats::placeable("minecraft:music_disc_cat", {}));
        QVERIFY(!GameStats::placeable("mymod:gadget", {}));
        QVERIFY(GameStats::placeable("mymod:gadget", { { "mymod:gadget", 1 } }));
    }

    void historyByDayWeekAndHour()
    {
        const QTimeZone utc = QTimeZone::utc();
        // Wednesday 2026-03-11, noon.
        const qint64 now = at(2026, 3, 11, 12);
        const QList<Home::Session> sessions{
            // Over midnight into today: half an hour yesterday, half an hour today.
            session("a", at(2026, 3, 10, 23, 30), 3600, "closed"),
            session("a", at(2026, 3, 9, 20), 1800, "crashed"),
            session("b", at(2026, 3, 8, 20), 7200, "crashed"),
            session("a", at(2026, 3, 1, 10), 600),
            // Long ago: in the calendar only up to a year back, and in no week shown.
            session("b", at(2025, 1, 1, 10), 600),
        };
        const PlayHistory::Report r = PlayHistory::report(sessions, now, utc, {}, Qt::Monday);
        QCOMPARE(r.sessions, 5);
        QCOMPARE(r.seconds, qint64(3600 + 1800 + 7200 + 600 + 600));
        QCOMPARE(r.days.size(), 30);
        QCOMPARE(r.days.last().seconds, qint64(1800));
        QCOMPARE(r.days.at(28).seconds, qint64(1800));
        QCOMPARE(r.days.last().by.value("a"), qint64(1800));
        // Days in a row up to today: the 8th, 9th, 10th and 11th.
        QCOMPARE(r.streak, 4);
        QCOMPARE(r.bestStreak, 4);
        QCOMPARE(r.daysPlayed, 6);
        // b crashed and never closed cleanly after; a crashed and closed cleanly the day after.
        QCOMPARE(r.crashes, 2);
        QCOMPARE(r.recovered, 1);
        QCOMPARE(r.closed, 1);
        // Each crash with its time, oldest first.
        QCOMPARE(r.crashList.size(), 2);
        QCOMPARE(r.crashList.at(0).at, at(2026, 3, 8, 20));
        QCOMPARE(r.crashList.at(0).recovered, false);
        QCOMPARE(r.crashList.at(1).at, at(2026, 3, 9, 20));
        QCOMPARE(r.crashList.at(1).recovered, true);
        // The week starts on Monday the 9th.
        QCOMPARE(r.weeks.size(), 12);
        QCOMPARE(r.weeks.last().start, at(2026, 3, 9));
        QCOMPARE(r.weeks.last().seconds, qint64(3600 + 1800));
        // Sunday the 8th ends the week before; Sunday the 1st the one before that.
        QCOMPARE(r.weeks.at(10).seconds, qint64(7200));
        QCOMPARE(r.weeks.at(9).seconds, qint64(600));
        QCOMPARE(r.months.last().seconds, qint64(3600 + 1800 + 7200 + 600));
        // Sunday 20:00 is day 6, hour 20; Tuesday 23:30 is half in Tuesday 23 and half in Wednesday 0.
        QCOMPARE(r.hours.at(6 * 24 + 20), qint64(3600));
        QCOMPARE(r.hours.at(1 * 24 + 23), qint64(1800));
        QCOMPARE(r.hours.at(2 * 24 + 0), qint64(1800));
        QCOMPARE(r.calendar.last(), qint64(1800));
        QCOMPARE(r.longest, qint64(7200));
        QCOMPARE(r.first, at(2025, 1, 1, 10));
        QCOMPARE(r.lastStart, at(2026, 3, 10, 23, 30));

        // One instance only.
        const PlayHistory::Report a = PlayHistory::report(sessions, now, utc, QStringLiteral("a"));
        QCOMPARE(a.sessions, 3);
        QCOMPARE(a.streak, 3);
        QCOMPARE(a.crashes, 1);
        QCOMPARE(a.recovered, 1);

        // A week that starts on Sunday puts the 8th in this week.
        const PlayHistory::Report sunday = PlayHistory::report(sessions, now, utc, {}, Qt::Sunday);
        QCOMPARE(sunday.weeks.last().start, at(2026, 3, 8));
        QCOMPARE(sunday.weeks.last().seconds, qint64(3600 + 1800 + 7200));

        // The leaders of a chart, most first: in these twelve weeks b played two hours, a an hour and forty minutes.
        QCOMPARE(PlayHistory::leaders(r.weeks, 4), (QStringList{ "b", "a" }));
        QCOMPARE(PlayHistory::leaders(r.weeks, 1), (QStringList{ "b" }));
    }

    void aStreakWaitsForToday()
    {
        const QTimeZone utc = QTimeZone::utc();
        const qint64 now = at(2026, 3, 11, 9);
        // Played the two days before, not yet today: still two in a row.
        const QList<Home::Session> sessions{ session("a", at(2026, 3, 9, 20), 600), session("a", at(2026, 3, 10, 20), 600) };
        QCOMPARE(PlayHistory::report(sessions, now, utc).streak, 2);
        // A day missed ends it.
        QCOMPARE(PlayHistory::report(sessions, at(2026, 3, 12, 9), utc).streak, 0);
        QCOMPARE(PlayHistory::report(sessions, at(2026, 3, 12, 9), utc).bestStreak, 2);
        // Under a minute is not a day played.
        const QList<Home::Session> short_{ session("a", at(2026, 3, 11, 8), 30) };
        QCOMPARE(PlayHistory::report(short_, now, utc).daysPlayed, 0);
    }

    void versionsOnlyAsTheSessionNotedThem()
    {
        Home::Session noted = session("a", at(2026, 3, 1, 10), 600);
        noted.mc = "1.20.1";
        noted.loader = "forge";
        Home::Session vanilla = session("a", at(2026, 3, 1, 14), 120);
        vanilla.mc = "1.21.1";
        const QList<Home::Session> sessions{ noted, vanilla, session("a", at(2026, 3, 2, 10), 300) };
        const PlayHistory::Report r = PlayHistory::report(sessions, at(2026, 3, 3), QTimeZone::utc(), {}, Qt::Monday);
        QCOMPARE(r.byVersion.value("1.20.1"), qint64(600));
        QCOMPARE(r.byVersion.value("1.21.1"), qint64(120));
        QCOMPARE(r.byVersion.size(), 2);
        QCOMPARE(r.byLoader.value("forge"), qint64(600));
        QCOMPARE(r.byLoader.value("vanilla"), qint64(120));
        // The older session is not filed under what the instance is now.
        QCOMPARE(r.versionUnrecorded, qint64(300));
    }

    void recentDaysPerInstance()
    {
        const qint64 now = at(2026, 3, 11, 12);
        const QList<Home::Session> sessions{ session("a", at(2026, 3, 11, 10), 600), session("a", at(2026, 3, 9, 10), 1200), session("b", at(2026, 1, 1), 60) };
        const auto days = PlayHistory::recentDays(sessions, now, QTimeZone::utc(), 7);
        QVERIFY(!days.contains("b"));
        QCOMPARE(days.value("a"), (QList<qint64>{ 0, 0, 0, 0, 1200, 0, 600 }));
    }

    void theHistoryFileKeepsHowAGameEnded()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-sessions.json");
        {
            Home::SessionLog log(path);
            QVERIFY(log.load());
            Home::Session one = session("a", at(2026, 3, 1, 10), 600, "crashed");
            one.mc = "1.21.1";
            one.loader = "fabric";
            QVERIFY(log.append(one, at(2026, 3, 2)));
            QVERIFY(log.append(session("b", at(2026, 3, 1, 12), 60), at(2026, 3, 2)));
        }
        Home::SessionLog again(path);
        QVERIFY(again.load());
        QCOMPARE(again.sessions().size(), 2);
        QCOMPARE(again.sessions().at(0).ended, QStringLiteral("crashed"));
        QCOMPARE(again.sessions().at(0).mc, QStringLiteral("1.21.1"));
        QCOMPARE(again.sessions().at(0).loader, QStringLiteral("fabric"));
        QCOMPARE(again.sessions().at(1).ended, QString());

        // A file from before has none of it and still reads.
        QJsonArray list{ QJsonObject{ { "id", "c" }, { "start", static_cast<double>(at(2026, 3, 1)) }, { "seconds", 90 } } };
        writeJson(path, QJsonObject{ { "formatVersion", 1 }, { "sessions", list } });
        Home::SessionLog old(path);
        QVERIFY(old.load());
        QCOMPARE(old.sessions().size(), 1);
        QCOMPARE(old.sessions().first().ended, QString());
    }

    void theGamesOwnNamesWhenThereAreAny()
    {
        const QByteArray lang = R"({
            "block.minecraft.deepslate_diamond_ore": "Deepslate Diamond Ore",
            "block.minecraft.bed.occupied": "This bed is occupied",
            "item.minecraft.torch": "Torch item",
            "block.minecraft.torch": "Torch",
            "item.minecraft.diamond_pickaxe": "Diamond Pickaxe",
            "entity.minecraft.zombie": "Zombie",
            "advancements.story.mine_stone.title": "Stone Age",
            "advancements.story.mine_stone.description": "Mine Stone with your new Pickaxe",
            "menu.quit": "Quit Game"
        })";
        const GameStats::Names names = GameStats::namesFromLang(lang);
        QCOMPARE(names.size(), 7);
        QVERIFY(!names.contains("menu.quit"));
        QVERIFY(!names.contains("block.minecraft.bed.occupied"));
        QCOMPARE(GameStats::nameIn(names, "minecraft:story/mine_stone", "advancementAbout"), QStringLiteral("Mine Stone with your new Pickaxe"));

        QCOMPARE(GameStats::nameIn(names, "minecraft:deepslate_diamond_ore", "mined"), QStringLiteral("Deepslate Diamond Ore"));
        // A block's name before its item's.
        QCOMPARE(GameStats::nameIn(names, "minecraft:torch", "used"), QStringLiteral("Torch"));
        QCOMPARE(GameStats::nameIn(names, "minecraft:diamond_pickaxe", "crafted"), QStringLiteral("Diamond Pickaxe"));
        QCOMPARE(GameStats::nameIn(names, "minecraft:zombie", "killed"), QStringLiteral("Zombie"));
        QCOMPARE(GameStats::nameIn(names, "minecraft:story/mine_stone", "advancement"), QStringLiteral("Stone Age"));
        // A mod's own things, or anything the file does not name, fall back to the id read out.
        QCOMPARE(GameStats::nameOf(&names, "create:mechanical_press", "placed"), QStringLiteral("Mechanical press"));
        QCOMPARE(GameStats::nameOf(nullptr, "minecraft:story/mine_stone", "advancement"), GameStats::readableName("minecraft:story/mine_stone"));

        // No jar, or a jar that is not there, is no names and no error.
        QVERIFY(GameStats::gameNames(QString())->isEmpty());
        QTemporaryDir root;
        QVERIFY(GameStats::gameNames(QDir(root.path()).filePath("nowhere/minecraft-1.21.4-client.jar"))->isEmpty());
        QVERIFY(GameStats::namesFromLang("not json").isEmpty());
    }

    // What is asked about before an instance goes: evenings and favorites, never an ordinary try-out.
    void whatAnInstanceWouldBeMissedFor()
    {
        QTemporaryDir root;
        const QDir game(QDir(root.path()).filePath("minecraft"));
        const auto world = [&](const char* folder, double hours, const QString& who, const char* where) {
            const QDir dir(game.filePath(QStringLiteral("saves/%1").arg(QLatin1String(folder))));
            write(dir.filePath("level.dat"), "x");
            QJsonObject stats;
            stats.insert("minecraft:custom", counts({ { "minecraft:play_time", hours * 3600 * 20 } }));
            writeJson(dir.filePath(QStringLiteral("%1/%2.json").arg(QLatin1String(where), who)), QJsonObject{ { "stats", stats }, { "DataVersion", 4000 } });
        };
        QVERIFY(Stake::look(root.path(), game.path()).nothing());
        world("Tryout", 2, kMe, "stats");
        QVERIFY(Stake::look(root.path(), game.path()).nothing());
        QVERIFY(Stake::said({}).isEmpty());

        world("Riverside", 40, kMe, "stats");
        world("Newer", 12, kAlt, "players/stats");
        // A friend who came along: the same evenings, not more of them.
        world("Riverside", 30, kSomebody, "stats");
        write(game.filePath("screenshots/a.png"), "x");
        Shots::Book book(root.path());
        book.load();
        book.star({ "a.png", "gone.png" }, true);
        QCOMPARE(book.save(), QString());

        const Stake::Inside inside = Stake::look(root.path(), game.path());
        QCOMPARE(inside.worlds.size(), 2);
        QCOMPARE(inside.worlds.first().name, QStringLiteral("Riverside"));
        QCOMPARE(inside.worlds.first().hours, 40);
        QCOMPARE(inside.worlds.last().hours, 12);
        QCOMPARE(inside.pictures, 1);
        const QString said = Stake::said(inside);
        QVERIFY(said.contains("Riverside") && said.contains("Newer") && !said.contains("Tryout"));
    }
};

QTEST_GUILESS_MAIN(GameStatsTest)

#include "GameStats_test.moc"
