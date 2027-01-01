// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <algorithm>

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

#include "worldspace/Nbt.h"
#include "worldspace/WorldIds.h"
#include "worldtest/TrialFiles.h"
#include "worldtest/TrialLog.h"
#include "worldtest/TrialVerdict.h"

using namespace WorldTest;
using WorldSpace::KnownIds;
using WorldSpace::Nbt;
using WorldSpace::WorldIds;

namespace {

void write(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
}

QByteArray read(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArrayLiteral("(not there)");
}

// A folder with nothing but links in it still counts as one with something in it.
QStringList everything(const QString& folder)
{
    QStringList out;
    QDirIterator it(folder, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext())
        out.append(QDir(folder).relativeFilePath(it.next()));
    out.sort();
    return out;
}

class Tags {
   public:
    QByteArray out;
    Tags() { tag(Nbt::Compound, ""); }
    void end() { out.append('\0'); }
    void tag(Nbt::Type type, const char* name)
    {
        out.append(static_cast<char>(type));
        text(name);
    }
    void text(const char* value)
    {
        const auto size = static_cast<qsizetype>(qstrlen(value));
        big(static_cast<quint16>(size));
        out.append(value, size);
    }
    void string(const char* name, const char* value)
    {
        tag(Nbt::String, name);
        text(value);
    }
    void byte(const char* name, int value)
    {
        tag(Nbt::Byte, name);
        out.append(static_cast<char>(value));
    }
    void list(const char* name, qint32 many)
    {
        tag(Nbt::List, name);
        out.append(static_cast<char>(Nbt::Compound));
        big(many);
    }
    template <typename T>
    void big(T value)
    {
        char bytes[sizeof(T)];
        qToBigEndian(value, bytes);
        out.append(bytes, sizeof(T));
    }
};

quint32 crcOf(const QByteArray& bytes)
{
    quint32 crc = 0xffffffffU;
    for (const char c : bytes) {
        crc ^= static_cast<uchar>(c);
        for (int i = 0; i < 8; i++)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320U : 0U);
    }
    return ~crc;
}

// A jar with these files in it, stored as they are.
QByteArray jar(const QList<QPair<QByteArray, QByteArray>>& files)
{
    QByteArray body;
    QByteArray list;
    const auto two = [](QByteArray* to, quint32 value) {
        char bytes[2];
        qToLittleEndian(static_cast<quint16>(value), bytes);
        to->append(bytes, 2);
    };
    const auto four = [](QByteArray* to, quint32 value) {
        char bytes[4];
        qToLittleEndian(value, bytes);
        to->append(bytes, 4);
    };
    for (const auto& [name, inside] : files) {
        QByteArray common;
        two(&common, 20);
        two(&common, 0);
        two(&common, 0);
        two(&common, 0);
        two(&common, 33);
        four(&common, crcOf(inside));
        four(&common, static_cast<quint32>(inside.size()));
        four(&common, static_cast<quint32>(inside.size()));
        two(&common, static_cast<quint32>(name.size()));
        two(&common, 0);
        const auto at = static_cast<quint32>(body.size());
        body += QByteArray("PK\x03\x04", 4) + common + name + inside;
        list += QByteArray("PK\x01\x02", 4);
        two(&list, 20);
        list += common;
        two(&list, 0);
        two(&list, 0);
        two(&list, 0);
        four(&list, 0);
        four(&list, at);
        list += name;
    }
    QByteArray end("PK\x05\x06", 4);
    two(&end, 0);
    two(&end, 0);
    two(&end, static_cast<quint32>(files.size()));
    two(&end, static_cast<quint32>(files.size()));
    four(&end, static_cast<quint32>(list.size()));
    four(&end, static_cast<quint32>(body.size()));
    two(&end, 0);
    return body + list + end;
}

QStringList tones(const Verdict& verdict)
{
    QStringList out;
    for (const Line& line : verdict.lines)
        out.append(line.tone);
    return out;
}

QString words(const Verdict& verdict)
{
    QString out = verdict.title + QLatin1Char('\n') + verdict.detail;
    for (const Line& line : verdict.lines)
        out += QLatin1Char('\n') + line.title + QLatin1String(" | ") + line.detail;
    return out;
}

// A world with something of Create in it, a player who carries things, and a game that opened and saved it.
Facts opened()
{
    Facts facts;
    facts.version = QStringLiteral("Minecraft 1.21.8");
    facts.world.chunks = 900;
    facts.world.whole = true;
    facts.world.blocks = { { "create:shaft", 12 }, { "create:cogwheel", 40 } };
    facts.world.things = { { "create:wrench", 1 } };
    facts.world.carried = { { "minecraft:stone", 3 }, { "create:wrench", 1 } };
    facts.had.spaces = { { "create", QStringLiteral("create-1.jar") } };
    facts.had.blocks = { "create:shaft", "create:cogwheel" };
    facts.had.things = { "create:wrench" };
    facts.has = facts.had;
    facts.has.spaces = { { "create", QStringLiteral("create-2.jar") } };
    facts.titles = { { QStringLiteral("create-1.jar"), QStringLiteral("Create") }, { QStringLiteral("create-2.jar"), QStringLiteral("Create") } };
    facts.end = Facts::End::Entered;
    facts.saved = true;
    facts.after.carried = facts.world.carried;
    facts.visited = 200;
    return facts;
}

}  // namespace

class WorldTrialTest : public QObject {
    Q_OBJECT

   private slots:
    void theLogSaysWhereItIs()
    {
        TrialLog log;
        log.add(QStringLiteral("[Render thread/INFO]: Sound engine started"));
        QVERIFY(log.up() && !log.opening() && !log.entered());
        log.add(QStringLiteral("[Render thread/INFO]: [CHAT] <Sam> logged in with entity id 7"));
        QVERIFY(!log.entered());
        log.add(QStringLiteral("[Server thread/INFO]: Starting integrated minecraft server version 1.21.8"));
        QVERIFY(log.opening() && !log.entered());
        log.add(QStringLiteral("[Server thread/WARN]: Skipping BlockEntity with id create:shaft"));
        log.add(QStringLiteral("[Server thread/WARN]: Unknown item minecraft:thing"));
        log.add(QStringLiteral("[Server thread/ERROR]: Couldn't load chunk [3, 4]"));
        log.add(QStringLiteral("[Server thread/INFO]: Alex[local:E:1234] logged in with entity id 212 at (1.0, 64.0, 1.0)"));
        QVERIFY(log.entered() && !log.saved());
        log.add(QStringLiteral("[Server thread/INFO]: ThreadedAnvilChunkStorage: All dimensions are saved"));
        QVERIFY(log.saved());
        QCOMPARE(log.badLand(), 1);
        QCOMPARE(log.unknown().keys(), QList<QByteArray>{ "create:shaft" });
    }

    void whatSurvivesAndWhatDoesNot()
    {
        {
            const Verdict fine = judge(opened());
            QCOMPARE(fine.outcome, QStringLiteral("works"));
            QVERIFY2(!tones(fine).contains(QStringLiteral("loss")), qPrintable(words(fine)));
            // However well it went, what nobody can tell is said.
            QVERIFY(tones(fine).contains(QStringLiteral("unknown")));
            QCOMPARE(Verdict::fromJson(fine.toJson()).toJson(), fine.toJson());
        }
        {
            Facts gone = opened();
            gone.has = {};
            gone.without = { QStringLiteral("Create"), QStringLiteral("Mod Menu") };
            gone.after.carried.remove("create:wrench");
            const Verdict verdict = judge(gone);
            QCOMPARE(verdict.outcome, QStringLiteral("loses"));
            QVERIFY2(words(verdict).contains(QStringLiteral("Create is not in Minecraft 1.21.8")), qPrintable(words(verdict)));
            QVERIFY2(words(verdict).contains(QStringLiteral("Mod Menu has no version for it")), qPrintable(words(verdict)));
            QVERIFY2(words(verdict).contains(QRegularExpression(QStringLiteral("1 stacks? (is|are) missing from your inventory"))), qPrintable(words(verdict)));
        }
        {
            Facts part = opened();
            part.has.blocks.remove("create:shaft");
            const Verdict verdict = judge(part);
            QCOMPARE(verdict.outcome, QStringLiteral("loses"));
            QVERIFY2(words(verdict).contains(QStringLiteral("Shaft")), qPrintable(words(verdict)));
        }
        {
            // The world is built with it and it was not in the test: that is no loss, and never an all-clear.
            Facts held = opened();
            held.has = {};
            held.byHand = { { QStringLiteral("Create"), QStringLiteral("create-1.jar"), QStringLiteral("https://example.org/create") } };
            held.after.carried.remove("create:wrench");
            const Verdict verdict = judge(held);
            QCOMPARE(verdict.outcome, QStringLiteral("part"));
            QVERIFY2(!tones(verdict).contains(QStringLiteral("loss")), qPrintable(words(verdict)));
            QVERIFY2(!words(verdict).contains(QStringLiteral("Every block")), qPrintable(words(verdict)));
            QCOMPARE(verdict.lines.constFirst().tone, QStringLiteral("fetch"));
            QVERIFY2(verdict.lines.constFirst().detail.contains(QStringLiteral("Cogwheel")), qPrintable(words(verdict)));
            QCOMPARE(verdict.lines.constFirst().page, QStringLiteral("https://example.org/create"));
            QCOMPARE(Verdict::fromJson(verdict.toJson()).toJson(), verdict.toJson());
            // Another mod's recipe for it is not the mod.
            held.has.spaces = { { "create", QStringLiteral("addon-2.jar") } };
            held.titles.insert(QStringLiteral("addon-2.jar"), QStringLiteral("Addon"));
            QCOMPARE(judge(held).outcome, QStringLiteral("part"));
        }
        {
            // The same mod, and nothing of it in the world.
            Facts held = opened();
            held.world.blocks = {};
            held.world.things = {};
            held.world.carried = { { "minecraft:stone", 3 } };
            held.after.carried = held.world.carried;
            held.has = {};
            held.byHand = { { QStringLiteral("Create"), QStringLiteral("create-1.jar"), {} } };
            QCOMPARE(judge(held).outcome, QStringLiteral("works"));
            QVERIFY2(words(judge(held)).contains(QStringLiteral("found nothing from it")), qPrintable(words(judge(held))));
            held.world.unread = 1;
            QVERIFY2(!words(judge(held)).contains(QStringLiteral("found nothing from it")), qPrintable(words(judge(held))));
        }
        {
            // Land of a mod without a block of its own in it, and a creature: both are the mod's.
            Facts land = opened();
            land.world.blocks = {};
            land.world.things = {};
            land.world.carried = {};
            land.after.carried = {};
            land.has = {};
            land.without = { QStringLiteral("Create") };
            QCOMPARE(judge(land).outcome, QStringLiteral("works"));
            land.world.places = { { "create:rusty_woods", 30 } };
            QCOMPARE(judge(land).outcome, QStringLiteral("loses"));
            QVERIFY2(words(judge(land)).contains(QStringLiteral("Rusty woods")), qPrintable(words(judge(land))));
            land.world.places = {};
            land.world.creatures = { { "create:contraption", 2 } };
            land.has.spaces = { { "create", QStringLiteral("addon-2.jar") } };
            land.titles.insert(QStringLiteral("addon-2.jar"), QStringLiteral("Addon"));
            QCOMPARE(judge(land).outcome, QStringLiteral("loses"));
        }
        {
            // Nobody knows whose it is, so nobody says it was lost before or that all of it survives.
            Facts odd = opened();
            odd.world.blocks.insert("mystery:stone", 4);
            QVERIFY2(!words(judge(odd)).contains(QStringLiteral("Every block")), qPrintable(words(judge(odd))));
            QVERIFY2(words(judge(odd)).contains(QStringLiteral("Mystery")), qPrintable(words(judge(odd))));
        }
        {
            Facts land = opened();
            land.vanished = 5;
            QCOMPARE(judge(land).outcome, QStringLiteral("loses"));
        }
        {
            Facts killed = opened();
            killed.saved = false;
            killed.after = {};
            const Verdict verdict = judge(killed);
            QVERIFY2(!words(verdict).contains(QStringLiteral("missing from your inventory")), qPrintable(words(verdict)));
            QVERIFY2(words(verdict).contains(QStringLiteral("did not finish saving")), qPrintable(words(verdict)));
        }
        {
            Facts crash = opened();
            crash.end = Facts::End::Crashed;
            const Verdict before = judge(crash);
            QCOMPARE(before.outcome, QStringLiteral("fails"));
            QVERIFY(before.title.contains(QStringLiteral("before you are in the world")));
            crash.log.add(QStringLiteral("[Server thread/INFO]: Alex logged in with entity id 212 at (1.0, 64.0, 1.0)"));
            QCOMPARE(judge(crash).title, QStringLiteral("It opens, and then the game stops"));
        }
    }

    void namesAreReadFromLandAndPlayers()
    {
        Tags land;
        land.list("sections", 1);
        land.byte("Y", 0);
        land.tag(Nbt::Compound, "block_states");
        land.list("palette", 3);
        land.string("Name", "minecraft:stone");
        land.end();
        land.string("Name", "create:shaft");
        land.end();
        land.string("Name", "create:cogwheel");
        land.end();
        land.end();
        land.tag(Nbt::Compound, "biomes");
        land.tag(Nbt::List, "palette");
        land.out.append(static_cast<char>(Nbt::String));
        land.big(qint32(2));
        land.text("minecraft:plains");
        land.text("create:rusty_woods");
        land.end();
        land.end();
        land.tag(Nbt::Compound, "structures");
        land.tag(Nbt::Compound, "starts");
        land.tag(Nbt::Compound, "create:mine");
        land.string("id", "create:mine");
        land.end();
        land.tag(Nbt::Compound, "minecraft:village_plains");
        land.string("id", "INVALID");
        land.end();
        land.end();
        land.end();
        land.list("block_entities", 1);
        land.string("id", "create:vault");
        land.list("Items", 2);
        land.byte("Slot", 0);
        land.string("id", "create:wrench");
        land.byte("Count", 1);
        land.end();
        land.byte("Slot", 1);
        land.string("id", "minecraft:dirt");
        land.byte("Count", 64);
        land.end();
        land.end();
        land.end();
        WorldIds ids;
        QVERIFY(WorldSpace::addChunk(land.out, &ids));
        QCOMPARE(ids.blocks, (QHash<QByteArray, int>{ { "create:shaft", 1 }, { "create:cogwheel", 1 } }));
        QCOMPARE(ids.things, (QHash<QByteArray, int>{ { "create:wrench", 1 } }));
        QCOMPARE(ids.places, (QHash<QByteArray, int>{ { "create:rusty_woods", 1 }, { "create:mine", 1 } }));

        Tags player;
        player.list("Inventory", 1);
        player.byte("Slot", 0);
        player.string("id", "minecraft:dirt");
        player.byte("count", 3);
        player.end();
        player.end();
        WorldIds carried;
        QVERIFY(WorldSpace::addPlayer(player.out, &carried));
        QCOMPARE(carried.carried, (QHash<QByteArray, int>{ { "minecraft:dirt", 1 } }));
        QVERIFY(!WorldSpace::addPlayer(player.out.first(player.out.size() / 2), &carried));
    }

    void modsKnowWhatIsInTheirJars()
    {
        const QTemporaryDir dir;
        const QByteArray library = jar({ { "assets/flywheel/blockstates/wheel.json", "{}" } });
        write(dir.filePath("create.jar"), jar({ { "assets/create/blockstates/shaft.json", "{}" }, { "assets/create/models/item/wrench.json", "{}" }, { "data/create/worldgen/biome/rusty_woods.json", "{}" }, { "META-INF/jarjar/flywheel.jar", library } }));
        write(dir.filePath("broken.jar"), QByteArrayLiteral("this is no jar"));
        // Read first, and with a recipe in the other one's name.
        write(dir.filePath("addon.jar"), jar({ { "data/create/recipes/gear.json", "{}" } }));
        const KnownIds known = WorldSpace::idsIn({ dir.filePath("addon.jar"), dir.filePath("create.jar"), dir.filePath("broken.jar") });
        QCOMPARE(known.spaces.value("create"), QStringLiteral("create.jar"));
        QVERIFY(known.places.contains("create:rusty_woods"));
        QCOMPARE(known.blocks, (QSet<QByteArray>{ "create:shaft", "flywheel:wheel" }));
        QVERIFY(known.things.contains("create:wrench"));
        QCOMPARE(known.spaces.value("flywheel"), QStringLiteral("create.jar"));
        QCOMPARE(known.unread, QStringList{ QStringLiteral("broken.jar") });
    }

    void whatAWorldLosesWithTheModsThatGo()
    {
        WorldIds ids;
        ids.blocks = { { "create:shaft", 12 }, { "minecraft:stone", 400 }, { "quark:trowel", 2 } };
        ids.carried = { { "create:wrench", 1 } };
        ids.creatures = { { "naturalist:bear", 3 } };
        const auto lines = WorldTest::lossesOf(ids, { { "create", "Create" }, { "naturalist", "Naturalist" }, { "sodium", "Sodium" } });
        QCOMPARE(lines.size(), 2);
        QStringList names;
        for (const auto& line : lines) {
            names.append(line.title);
            QVERIFY(!line.detail.isEmpty());
        }
        names.sort();
        QCOMPARE(names, QStringList({ "Create", "Naturalist" }));
        QVERIFY(WorldTest::lossesOf(ids, {}).isEmpty());
    }

    void theCopyIsOnItsOwn()
    {
        const QTemporaryDir dir;
        const QString from = dir.filePath("instances/Mine/minecraft/saves/Home");
        write(from + "/level.dat", "level");
        write(from + "/region/r.0.0.mca", "land");
        write(from + "/session.lock", "lock");
        write(dir.filePath("instances/Mine/minecraft/mods/a.jar"), "mod");
        write(dir.filePath("instances/Mine/minecraft/screenshots/me.png"), "picture");
        QVERIFY(QFile::setPermissions(from + "/region/r.0.0.mca", QFileDevice::ReadOwner));
        const QStringList before = everything(dir.filePath("instances/Mine"));

        const QString copyRoot = dir.filePath("instances/.tmp/abc");
        CopyPlan plan = planWorld(from, copyRoot + "/minecraft/saves/Home");
        plan += planGame(dir.filePath("instances/Mine/minecraft"), copyRoot + "/minecraft");
        QVERIFY(plan.link.isEmpty() && plan.whole);
        QString error;
        qint64 done = 0;
        QVERIFY2(WorldTest::copy(plan, nullptr, [&done](qint64 bytes) { done = bytes; }, &error), qPrintable(error));
        QCOMPARE(done, plan.bytes);
        QVERIFY(!QFile::exists(copyRoot + "/minecraft/saves/Home/session.lock"));
        QVERIFY(!QFile::exists(copyRoot + "/minecraft/screenshots"));
        QCOMPARE(read(copyRoot + "/minecraft/mods/a.jar"), QByteArrayLiteral("mod"));

        // Whatever the game does to the copy stays in it.
        write(copyRoot + "/minecraft/saves/Home/region/r.0.0.mca", "new land");
        write(copyRoot + "/minecraft/mods/a.jar", "other mod");
        QCOMPARE(read(from + "/region/r.0.0.mca"), QByteArrayLiteral("land"));
        QCOMPARE(read(dir.filePath("instances/Mine/minecraft/mods/a.jar")), QByteArrayLiteral("mod"));

        QVERIFY(removeCopy(copyRoot, dir.filePath("instances/.tmp")));
        QVERIFY(!QFileInfo::exists(copyRoot));
        QCOMPARE(everything(dir.filePath("instances/Mine")), before);
        QCOMPARE(read(from + "/session.lock"), QByteArrayLiteral("lock"));
        QFile::setPermissions(from + "/region/r.0.0.mca", QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }

    // Only a folder directly in the place for copies is ever taken away.
    void nothingElseIsTakenAway()
    {
        const QTemporaryDir dir;
        write(dir.filePath("instances/Mine/minecraft/saves/Home/level.dat"), "level");
        QDir().mkpath(dir.filePath("instances/.tmp/abc"));
        QVERIFY(!removeCopy(dir.filePath("instances/Mine"), dir.filePath("instances/.tmp")));
        QVERIFY(!removeCopy(dir.filePath("instances/.tmp/../Mine"), dir.filePath("instances/.tmp")));
        QVERIFY(!removeCopy(dir.filePath("instances/.tmp"), dir.filePath("instances/.tmp")));
        QVERIFY(!removeCopy(dir.filePath("instances/.tmp/abc/.."), dir.filePath("instances/.tmp")));
        QCOMPARE(read(dir.filePath("instances/Mine/minecraft/saves/Home/level.dat")), QByteArrayLiteral("level"));
        QVERIFY(removeCopy(dir.filePath("instances/.tmp/gone"), dir.filePath("instances/.tmp")));
    }

    void linksAreNotFollowed()
    {
        const QTemporaryDir dir;
        write(dir.filePath("elsewhere/precious.txt"), "mine");
        const QString world = dir.filePath("Home");
        write(world + "/level.dat", "level");
        QDir().mkpath(dir.filePath("tmp/abc"));
        write(dir.filePath("tmp/abc/file"), "x");
        const auto link = [&](const QString& at) {
#ifdef Q_OS_WIN
            QProcess make;
            make.start(QStringLiteral("cmd"), { QStringLiteral("/c"), QStringLiteral("mklink"), QStringLiteral("/J"), QDir::toNativeSeparators(at), QDir::toNativeSeparators(dir.filePath("elsewhere")) });
            return make.waitForFinished() && make.exitCode() == 0;
#else
            return ::symlink(QFile::encodeName(dir.filePath("elsewhere")).constData(), QFile::encodeName(at).constData()) == 0;
#endif
        };
        QVERIFY(link(world + "/datapacks"));
        QVERIFY(link(dir.filePath("tmp/abc/linked")));
        QCOMPARE(planWorld(world, dir.filePath("tmp/abc/world")).link, QStringLiteral("datapacks"));
        QVERIFY(removeCopy(dir.filePath("tmp/abc"), dir.filePath("tmp")));
        QVERIFY(!QFileInfo::exists(dir.filePath("tmp/abc")));
        QCOMPARE(read(dir.filePath("elsewhere/precious.txt")), QByteArrayLiteral("mine"));
    }

    void theCopyIsQuiet()
    {
        const QByteArray out = quietOptions("version:4440\r\nsoundCategory_master:1.0\nkey_key.attack:key.mouse.left\nfullscreen:true\n");
        QVERIFY(out.contains("version:4440\n"));
        QVERIFY(out.contains("key_key.attack:key.mouse.left\n"));
        QVERIFY(out.contains("soundCategory_master:0.0\n") && !out.contains("soundCategory_master:1.0"));
        QVERIFY(out.contains("fullscreen:false\n") && !out.contains("fullscreen:true"));
        QVERIFY(quietOptions({}).contains("pauseOnLostFocus:false\n"));
    }

    void landThatWasThrownAwayIsSeen()
    {
        const Heads before{ { "minecraft:overworld/r.0.0.mca", { 10, 0, 30, 40 } }, { "minecraft:the_nether/r.0.0.mca", { 5 } } };
        const Heads after{ { "minecraft:overworld/r.0.0.mca", { 10, 99, 31, 0 } } };
        const Changed changed = changedSince(before, after);
        QCOMPARE(changed.saved, 1);
        QCOMPARE(changed.vanished, 2);
    }
};

QTEST_GUILESS_MAIN(WorldTrialTest)

#include "WorldTrial_test.moc"
