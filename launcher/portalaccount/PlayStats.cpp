// SPDX-License-Identifier: GPL-3.0-only
#include "PlayStats.h"

#include <QAbstractItemModel>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHostInfo>
#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>
#include <QUuid>
#include <QtConcurrentRun>

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <tuple>
#include <utility>

#include "AccountStore.h"
#include "BaseInstance.h"
#include "InstallChoice.h"
#include "LaunchController.h"
#include "Later.h"
#include "OldStats.h"
#include "PlayLedger.h"
#include "PrivatePlay.h"
#include "PrivateServers.h"
#include "Service.h"
#include "StatsAgent.h"
#include "crashfix/CrashLadder.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/World.h"
#include "minecraft/WorldFiles.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/ModFolderModel.h"
#include "portalsocial/RunNotes.h"
#include "ui/shell/InstanceSettings.h"
#include "ui/shell/InstanceHealth.h"

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <time.h>
#endif

namespace PortalAccount {

namespace {

const int kWaitingAtMost = 400;
// What the service takes for one world.
const qint64 kStatsFileAtMost = 500 * 1024;
// What the service takes in the statistics of one world, and the advancements kept for one.
constexpr int kStatsEntriesAtMost = 20000;
constexpr int kAdvancementsAtMost = 2000;
// How much longer than the time since the game started a world made in it may have been played, by its own clock.
constexpr double kPlayedSlack = 10 * 60 * 1000;
// A clock that is off by more than this was set; less is drift, or the system keeping time.
constexpr qint64 kClockSet = 5 * 60 * 1000;

QString waitingNote()
{
    return QStringLiteral("stats:waiting");
}

// What the game counted in each world played, by the world's key: the newest reading of a world replaces the one before.
// The last one of an earlier year stays beside it, by the key and that year, until that year has it.
QString worldsNote()
{
    return QStringLiteral("stats:worlds");
}

// What the service last took of each world, by its key: { h: a short hash of its statistics, mode and hardcore,
// a: the newest advancement it has }. A world that did not change since is not sent again, and only the
// advancements after that one are.
QString worldsSentNote()
{
    return QStringLiteral("stats:worldsSent");
}

// Games that are up, by session, as last written down: the session's record so far, its game and the last moment seen,
// and where its worlds are looked for if it goes down with the launcher (`files`: { root, instance }).
QString openNote()
{
    return QStringLiteral("stats:open");
}

// The starts whose game is still up, as they would be sent, by their ID. `left` says the launcher was closed and the
// game played on: how that one ended nobody knows. Of people who help make Portal better, with or without a year.
QString openStartsNote()
{
    return QStringLiteral("help:openStarts");
}

// The last crash of each instance, by the launcher's own ID for it: { id, fix }. When the next game of the instance
// runs, the crash counts as fixed if "Fix it" was used in between.
QString crashesNote()
{
    return QStringLiteral("stats:crashes");
}

// The crashes of a player who keeps no year and helps make Portal better: when and on what, and nothing about what was
// played. Those of a player who keeps both are in their sessions.
QString crashListNote()
{
    return QStringLiteral("help:crashes");
}

// An answer to "Help make Portal better" that the service has not been told yet: under the account that gave it, or
// under this PC while there was none.
QString thisPc()
{
    return QStringLiteral("pc");
}
QString answerNote()
{
    return QStringLiteral("help:answer");
}
// The same for the names of the processor and the graphics cards.
QString namesNote()
{
    return QStringLiteral("names:answer");
}

// A yes given while the account could not be read: the account's own if it turns out to have no answer, and nobody
// else's.
QString offeredNote()
{
    return QStringLiteral("help:offered");
}
QString offeredNamesNote()
{
    return QStringLiteral("names:offered");
}

// A game has loaded and draws by now, and says which graphics card it does that on.
constexpr int kCardAfter = 60 * 1000;
// The agent asks a server for the numbers within a minute and a half of joining: a game shorter than this says nothing
// about whether they come.
constexpr qint64 kServerCounted = 5 * 60 * 1000;

// A choice the service would not take is offered again after this long. Every change of a choice has the account read
// again, and that reading would offer it again at once.
constexpr qint64 kOfferAgainAfter = 10 * 60 * 1000;

// How often a game that is up is written down: what a PC that goes off without warning loses at most.
constexpr int kMarkEvery = 5 * 60 * 1000;

// What the service takes in one round.
constexpr qsizetype kPlaysAtOnce = 500;
constexpr qsizetype kWorldsAtOnce = 200;
constexpr qsizetype kCrashesAtOnce = 50;
constexpr qsizetype kWorldBytesAtOnce = 2 * 1024 * 1024;
constexpr qsizetype kWorldsRemembered = 2000;

// A Realms address comes this soon after Realms itself wrote to the log.
constexpr qint64 kRealmsWithin = 15 * 1000;

QString dashed(const QString& id)
{
    const QUuid uuid = QUuid::fromString(id.contains(QLatin1Char('-')) ? id : QString(id).insert(8, QLatin1Char('-')).insert(13, QLatin1Char('-')).insert(18, QLatin1Char('-')).insert(23, QLatin1Char('-')));
    return uuid.isNull() ? QString() : uuid.toString(QUuid::WithoutBraces);
}

QString plain(const QString& id)
{
    return QString(id).remove(QLatin1Char('-')).toLower();
}

QString shortHash(const QJsonObject& value)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(value).toJson(QJsonDocument::Compact), QCryptographicHash::Sha1).toHex().left(16));
}

// A world as far as "did it change" goes: its statistics, mode, hardcore and old achievements, not when it was read.
QString worldPrint(const QJsonObject& world)
{
    QJsonObject what{ { QStringLiteral("stats"), world.value(QStringLiteral("stats")) },
                      { QStringLiteral("mode"), world.value(QStringLiteral("mode")) },
                      { QStringLiteral("hardcore"), world.value(QStringLiteral("hardcore")) } };
    // Only an old world has any; every other one keeps the print it had before there were these.
    if (world.contains(QStringLiteral("achievements")))
        what.insert(QStringLiteral("achievements"), world.value(QStringLiteral("achievements")));
    return shortHash(what);
}

// Whether a waiting world has a key of its own beside the one it had up to 2.3.0 (see sendWorlds). A server's `from` is
// older than that.
bool changesKey(const QJsonObject& world)
{
    return world.contains(QStringLiteral("from")) && !world.contains(QStringLiteral("kind"));
}

// That world as a launcher up to 2.3.0 sends it, for a service that cannot move it yet.
QJsonObject underOldKey(QJsonObject world)
{
    world.insert(QStringLiteral("key"), world.take(QStringLiteral("from")));
    return world;
}

double newestAdvancement(const QJsonObject& advancements)
{
    double newest = 0;
    for (auto it = advancements.constBegin(); it != advancements.constEnd(); ++it)
        newest = std::max(newest, it.value().toDouble());
    return newest;
}

// The JSON object in a file, whole; nothing when the file is not there, too big, or not JSON from start to end
// (half written while the game saved, say).
std::optional<QJsonObject> readWhole(const QString& path)
{
    QFile file(path);
    if (file.size() > kStatsFileAtMost || !file.open(QIODevice::ReadOnly))
        return std::nullopt;
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return std::nullopt;
    return document.object();
}

int entriesIn(const QJsonObject& stats)
{
    int count = 0;
    for (auto it = stats.constBegin(); it != stats.constEnd(); ++it)
        count += static_cast<int>(it.value().toObject().size());
    return count;
}

QString modeName(const GameType& type)
{
    switch (type.type) {
        case GameType::Survival:
            return QStringLiteral("survival");
        case GameType::Creative:
            return QStringLiteral("creative");
        case GameType::Adventure:
            return QStringLiteral("adventure");
        case GameType::Spectator:
            return QStringLiteral("spectator");
        default:
            return {};
    }
}

// Letters and digits only, lower case: how a crash report's name for a mod is matched against the files.
QString flat(const QString& text)
{
    QString out;
    out.reserve(text.size());
    for (const QChar c : text.toLower()) {
        if (c.isLetterOrNumber())
            out.append(c);
    }
    return out;
}

// The mod a crash is put down to, as `site:project`, when the files of the instance say which one it is and it came
// from Modrinth or CurseForge. The same order of matching the crash notice uses (InstanceHealth::suspectItem).
QString causeOf(const QVariantMap& crash, const QList<ModRef>& mods)
{
    const ModRef* found = nullptr;
    const QString file = crash.value(QStringLiteral("culpritFile")).toString();
    if (!file.isEmpty()) {
        for (const ModRef& mod : mods) {
            if (mod.file.compare(file, Qt::CaseInsensitive) == 0) {
                found = &mod;
                break;
            }
        }
    }
    const QString suspect = crash.value(QStringLiteral("suspect")).toString();
    const QString wanted = flat(suspect);
    if (!found && !wanted.isEmpty()) {
        for (const ModRef& mod : mods) {
            if (flat(mod.modId) == wanted || flat(mod.name) == wanted || (wanted.size() >= 4 && flat(mod.file).contains(wanted))) {
                found = &mod;
                break;
            }
        }
    }
    if (!found && !suspect.isEmpty()) {
        QStringList ids;
        for (const ModRef& mod : mods) {
            if (!mod.modId.isEmpty())
                ids.append(mod.modId);
        }
        const QString owner = flat(CrashLadder::bundledIn(suspect, ids));
        for (const ModRef& mod : mods) {
            if (!owner.isEmpty() && flat(mod.modId) == owner) {
                found = &mod;
                break;
            }
        }
    }
    if (!found || found->site.isEmpty() || found->project.isEmpty())
        return {};
    return found->site + QLatin1Char(':') + found->project;
}

int screenshotsBetween(const QString& root, qint64 from, qint64 to)
{
    int count = 0;
    const QDir folder(QDir(root).filePath(QStringLiteral("screenshots")));
    for (const QFileInfo& file : folder.entryInfoList({ QStringLiteral("*.png"), QStringLiteral("*.jpg") }, QDir::Files)) {
        const QDateTime made = file.birthTime().isValid() ? file.birthTime() : file.lastModified();
        const qint64 at = made.toMSecsSinceEpoch();
        // A little slack each side: file times are coarse, and the last picture is written as the game closes.
        if (at >= from - 2000 && at <= to + 60000)
            ++count;
    }
    return count;
}

// What is found out on a worker once a game is down.
struct Afterwards {
    QJsonArray worlds;
    int shots = -1;
    QString cause;
    // What kind of crash it was, by the launcher's own reading of it (Finding::kind); empty when it did not crash.
    QString kind;
    // How smoothly it ran, when that was measured for long enough to say something.
    int fps = 0;
    int lowFps = 0;
};

// Seconds of play a frame rate is taken from: less is mostly loading a world.
constexpr int kMeasuredAtLeast = 120;

Afterwards lookAfterwards(const QString& root, const QString& instanceFolder, const QString& player, qint64 start, qint64 end, bool crashed, const QList<ModRef>& mods)
{
    Afterwards out;
    if (!player.isEmpty()) {
        out.worlds = worldsPlayed(root, dashed(player), start);
        // What the statistics agent kept of the servers and Realms played on, read the same way.
        for (const auto& server : serversPlayed(root, dashed(player), start))
            out.worlds.append(server);
    }
    out.shots = screenshotsBetween(root, start, end);
    if (crashed) {
        QStringList ids;
        for (const ModRef& mod : mods) {
            if (!mod.modId.isEmpty())
                ids.append(mod.modId);
        }
        const QVariantMap crash = Portal::InstanceHealth::lastCrashOf(root, static_cast<double>(start), ids);
        out.cause = causeOf(crash, mods);
        out.kind = crash.value(QStringLiteral("kind")).toString();
        if (out.kind == QLatin1String("javaBug"))
            out.kind = QStringLiteral("java");
        if (out.kind.isEmpty())
            out.kind = QStringLiteral("unknown");
    }
    // Only read here: the next launch, or a report for a friend, adds the lines up and lets go of them.
    QFile frames(PortalSocial::RunNotes::framesPath(instanceFolder));
    if (!instanceFolder.isEmpty() && QFileInfo(frames).lastModified().toMSecsSinceEpoch() >= start && frames.size() <= 8 * 1024 * 1024 && frames.open(QIODevice::ReadOnly)) {
        const PortalSocial::Run ran = PortalSocial::runOf(frames.readAll());
        if (ran.measured >= kMeasuredAtLeast && ran.fps > 0) {
            out.fps = std::min(ran.fps, 2000);
            out.lowFps = std::min(ran.lowFps, out.fps);
        }
    }
    return out;
}

// The worlds and servers of a game that went down with the launcher, each as of when it was last written: that may be
// well after the last mark.
QJsonArray leftBehind(const QString& root, const QString& player, qint64 start)
{
    QJsonArray out;
    for (const auto& value : worldsPlayed(root, dashed(player), start)) {
        QJsonObject world = value.toObject();
        const QString folder = QDir(root).filePath(QStringLiteral("saves/") + world.value(QStringLiteral("folder")).toString());
        world.insert(QStringLiteral("at"), static_cast<double>(QFileInfo(WorldFiles::stats(folder, dashed(player))).lastModified().toMSecsSinceEpoch()));
        out.append(world);
    }
    for (const auto& server : serversPlayed(root, dashed(player), start))
        out.append(server);
    return out;
}

// Before 1.13: what each kind of count was called, and what it is called now.
const QList<QPair<QString, QString>>& itemKinds()
{
    static const QList<QPair<QString, QString>> kinds{ { QStringLiteral("mineBlock."), QStringLiteral("minecraft:mined") },
                                                       { QStringLiteral("craftItem."), QStringLiteral("minecraft:crafted") },
                                                       { QStringLiteral("useItem."), QStringLiteral("minecraft:used") },
                                                       { QStringLiteral("breakItem."), QStringLiteral("minecraft:broken") },
                                                       { QStringLiteral("pickup."), QStringLiteral("minecraft:picked_up") },
                                                       { QStringLiteral("drop."), QStringLiteral("minecraft:dropped") } };
    return kinds;
}

// The general counts, before 1.13 and now. The ones 1.13 dropped (junk and treasure fished) have no counterpart.
const QHash<QString, QString>& customNames()
{
    static const QHash<QString, QString> names{
        { QStringLiteral("leaveGame"), QStringLiteral("leave_game") },
        { QStringLiteral("playOneMinute"), QStringLiteral("play_time") },
        { QStringLiteral("timeSinceDeath"), QStringLiteral("time_since_death") },
        { QStringLiteral("sneakTime"), QStringLiteral("sneak_time") },
        { QStringLiteral("walkOneCm"), QStringLiteral("walk_one_cm") },
        { QStringLiteral("crouchOneCm"), QStringLiteral("crouch_one_cm") },
        { QStringLiteral("sprintOneCm"), QStringLiteral("sprint_one_cm") },
        // Before 1.13 "swimming" was moving on the surface and "diving" under it; 1.13 gave them these names.
        { QStringLiteral("swimOneCm"), QStringLiteral("walk_on_water_one_cm") },
        { QStringLiteral("diveOneCm"), QStringLiteral("walk_under_water_one_cm") },
        { QStringLiteral("fallOneCm"), QStringLiteral("fall_one_cm") },
        { QStringLiteral("climbOneCm"), QStringLiteral("climb_one_cm") },
        { QStringLiteral("flyOneCm"), QStringLiteral("fly_one_cm") },
        { QStringLiteral("minecartOneCm"), QStringLiteral("minecart_one_cm") },
        { QStringLiteral("boatOneCm"), QStringLiteral("boat_one_cm") },
        { QStringLiteral("pigOneCm"), QStringLiteral("pig_one_cm") },
        { QStringLiteral("horseOneCm"), QStringLiteral("horse_one_cm") },
        { QStringLiteral("aviateOneCm"), QStringLiteral("aviate_one_cm") },
        { QStringLiteral("jump"), QStringLiteral("jump") },
        { QStringLiteral("drop"), QStringLiteral("drop") },
        { QStringLiteral("damageDealt"), QStringLiteral("damage_dealt") },
        { QStringLiteral("damageTaken"), QStringLiteral("damage_taken") },
        { QStringLiteral("deaths"), QStringLiteral("deaths") },
        { QStringLiteral("mobKills"), QStringLiteral("mob_kills") },
        { QStringLiteral("animalsBred"), QStringLiteral("animals_bred") },
        { QStringLiteral("playerKills"), QStringLiteral("player_kills") },
        { QStringLiteral("fishCaught"), QStringLiteral("fish_caught") },
        { QStringLiteral("talkedToVillager"), QStringLiteral("talked_to_villager") },
        { QStringLiteral("tradedWithVillager"), QStringLiteral("traded_with_villager") },
        { QStringLiteral("cakeSlicesEaten"), QStringLiteral("eat_cake_slice") },
        { QStringLiteral("cauldronFilled"), QStringLiteral("fill_cauldron") },
        { QStringLiteral("cauldronUsed"), QStringLiteral("use_cauldron") },
        { QStringLiteral("armorCleaned"), QStringLiteral("clean_armor") },
        { QStringLiteral("bannerCleaned"), QStringLiteral("clean_banner") },
        { QStringLiteral("brewingstandInteraction"), QStringLiteral("interact_with_brewingstand") },
        { QStringLiteral("beaconInteraction"), QStringLiteral("interact_with_beacon") },
        { QStringLiteral("dropperInspected"), QStringLiteral("inspect_dropper") },
        { QStringLiteral("hopperInspected"), QStringLiteral("inspect_hopper") },
        { QStringLiteral("dispenserInspected"), QStringLiteral("inspect_dispenser") },
        { QStringLiteral("noteblockPlayed"), QStringLiteral("play_noteblock") },
        { QStringLiteral("noteblockTuned"), QStringLiteral("tune_noteblock") },
        { QStringLiteral("flowerPotted"), QStringLiteral("pot_flower") },
        { QStringLiteral("trappedChestTriggered"), QStringLiteral("trigger_trapped_chest") },
        { QStringLiteral("enderchestOpened"), QStringLiteral("open_enderchest") },
        { QStringLiteral("itemEnchanted"), QStringLiteral("enchant_item") },
        { QStringLiteral("recordPlayed"), QStringLiteral("play_record") },
        { QStringLiteral("furnaceInteraction"), QStringLiteral("interact_with_furnace") },
        { QStringLiteral("craftingTableInteraction"), QStringLiteral("interact_with_crafting_table") },
        { QStringLiteral("chestOpened"), QStringLiteral("open_chest") },
        { QStringLiteral("sleepInBed"), QStringLiteral("sleep_in_bed") },
        { QStringLiteral("shulkerBoxOpened"), QStringLiteral("open_shulker_box") },
    };
    return names;
}

// Mobs whose old name is not their new one written in another way.
const QHash<QString, QString>& entityNames()
{
    static const QHash<QString, QString> names{
        { QStringLiteral("PigZombie"), QStringLiteral("zombified_piglin") }, { QStringLiteral("LavaSlime"), QStringLiteral("magma_cube") },
        { QStringLiteral("WitherBoss"), QStringLiteral("wither") },          { QStringLiteral("MushroomCow"), QStringLiteral("mooshroom") },
        { QStringLiteral("SnowMan"), QStringLiteral("snow_golem") },         { QStringLiteral("Ozelot"), QStringLiteral("ocelot") },
        { QStringLiteral("VillagerGolem"), QStringLiteral("iron_golem") },   { QStringLiteral("EntityHorse"), QStringLiteral("horse") },
        { QStringLiteral("EvocationIllager"), QStringLiteral("evoker") },    { QStringLiteral("VindicationIllager"), QStringLiteral("vindicator") },
        { QStringLiteral("IllusionIllager"), QStringLiteral("illusioner") }, { QStringLiteral("evocation_illager"), QStringLiteral("evoker") },
        { QStringLiteral("vindication_illager"), QStringLiteral("vindicator") }, { QStringLiteral("illusion_illager"), QStringLiteral("illusioner") },
        { QStringLiteral("zombie_pigman"), QStringLiteral("zombified_piglin") }, { QStringLiteral("snowman"), QStringLiteral("snow_golem") },
        { QStringLiteral("villager_golem"), QStringLiteral("iron_golem") },  { QStringLiteral("ender_crystal"), QStringLiteral("end_crystal") },
    };
    return names;
}

// Blocks and items that 1.13 renamed one for one. One that was split into several (logs, wool, stone slabs) keeps
// its old name: there is no telling which of the new ones it was.
const QHash<QString, QString>& itemNames()
{
    static const QHash<QString, QString> names{
        { QStringLiteral("grass"), QStringLiteral("grass_block") },        { QStringLiteral("tallgrass"), QStringLiteral("short_grass") },
        { QStringLiteral("reeds"), QStringLiteral("sugar_cane") },         { QStringLiteral("lit_furnace"), QStringLiteral("furnace") },
        { QStringLiteral("lit_redstone_ore"), QStringLiteral("redstone_ore") }, { QStringLiteral("lit_pumpkin"), QStringLiteral("jack_o_lantern") },
        { QStringLiteral("waterlily"), QStringLiteral("lily_pad") },       { QStringLiteral("web"), QStringLiteral("cobweb") },
        { QStringLiteral("deadbush"), QStringLiteral("dead_bush") },       { QStringLiteral("snow_layer"), QStringLiteral("snow") },
        { QStringLiteral("snow"), QStringLiteral("snow_block") },          { QStringLiteral("brick_block"), QStringLiteral("bricks") },
        { QStringLiteral("noteblock"), QStringLiteral("note_block") },     { QStringLiteral("mob_spawner"), QStringLiteral("spawner") },
        { QStringLiteral("melon_block"), QStringLiteral("melon") },        { QStringLiteral("golden_rail"), QStringLiteral("powered_rail") },
        { QStringLiteral("stonebrick"), QStringLiteral("stone_bricks") },  { QStringLiteral("nether_brick"), QStringLiteral("nether_bricks") },
        { QStringLiteral("netherbrick"), QStringLiteral("nether_brick") }, { QStringLiteral("quartz_ore"), QStringLiteral("nether_quartz_ore") },
        { QStringLiteral("hardened_clay"), QStringLiteral("terracotta") }, { QStringLiteral("magma"), QStringLiteral("magma_block") },
        { QStringLiteral("speckled_melon"), QStringLiteral("glistering_melon_slice") }, { QStringLiteral("melon"), QStringLiteral("melon_slice") },
        { QStringLiteral("fireworks"), QStringLiteral("firework_rocket") }, { QStringLiteral("boat"), QStringLiteral("oak_boat") },
        { QStringLiteral("wooden_door"), QStringLiteral("oak_door") },     { QStringLiteral("fence"), QStringLiteral("oak_fence") },
        { QStringLiteral("trapdoor"), QStringLiteral("oak_trapdoor") },    { QStringLiteral("reeds"), QStringLiteral("sugar_cane") },
    };
    return names;
}

// "minecraft.stone" (the name after the kind, with a dot where 1.13 has a colon) as an ID of now, or empty.
QString itemId(const QString& old)
{
    const qsizetype dot = old.indexOf(QLatin1Char('.'));
    if (dot <= 0 || dot == old.size() - 1)
        return {};
    const QString space = old.left(dot).toLower();
    QString name = old.mid(dot + 1).toLower();
    if (space == QLatin1String("minecraft"))
        name = itemNames().value(name, name);
    static const QRegularExpression id(QStringLiteral("^[a-z0-9_.-]+:[a-z0-9_./-]+$"));
    const QString out = space + QLatin1Char(':') + name;
    return id.match(out).hasMatch() ? out : QString();
}

// "CaveSpider" and the like as "minecraft:cave_spider".
QString entityId(const QString& old)
{
    QString name = entityNames().value(old);
    if (name.isEmpty()) {
        for (qsizetype i = 0; i < old.size(); ++i) {
            const QChar c = old.at(i);
            if (c.isUpper() && i > 0 && !old.at(i - 1).isUpper() && old.at(i - 1) != QLatin1Char('_'))
                name.append(QLatin1Char('_'));
            name.append(c.toLower());
        }
    }
    static const QRegularExpression id(QStringLiteral("^[a-z0-9_]+$"));
    return id.match(name).hasMatch() ? QStringLiteral("minecraft:") + name : QString();
}

// "2024-01-01 12:00:00 +0100", as an advancement file writes when each criterion was met, in ms; 0 when not one.
qint64 criterionTime(const QString& text)
{
    static const QRegularExpression when(QStringLiteral("^(\\d{4}-\\d{2}-\\d{2} \\d{2}:\\d{2}:\\d{2}) ([+-])(\\d{2})(\\d{2})$"));
    const auto match = when.match(text.trimmed());
    if (!match.hasMatch())
        return 0;
    QDateTime at = QDateTime::fromString(match.captured(1), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    if (!at.isValid())
        return 0;
    const int offset = (match.captured(3).toInt() * 60 + match.captured(4).toInt()) * 60 * (match.captured(2) == QLatin1String("-") ? -1 : 1);
    at.setTimeZone(QTimeZone::fromSecondsAheadOfUtc(offset));
    return at.toMSecsSinceEpoch();
}

}  // namespace

QJsonObject playRecord(const QString& id, qint64 startMs, qint64 endMs, int minutesEastOfUtc, const Game& game, bool crashed)
{
    Session session;
    session.id = id;
    session.start = startMs;
    session.end = endMs;
    session.offset = minutesEastOfUtc;
    session.game = game;
    QJsonObject out = session.record();
    out.insert(QStringLiteral("crashed"), crashed);
    return out;
}

QString worldKey(const QString& accountId, const QString& instanceId, const QString& folder, const QString& seed)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(accountId.toUtf8());
    hash.addData(QByteArrayView("\n"));
    hash.addData(instanceId.toUtf8());
    hash.addData(QByteArrayView("\n"));
    hash.addData(folder.toUtf8());
    if (!seed.isEmpty()) {
        hash.addData(QByteArrayView("\n"));
        hash.addData(seed.toUtf8());
    }
    return QString::fromLatin1(hash.result().toHex().left(40));
}

QJsonObject modernStats(const QJsonObject& flatFile, const QHash<int, QString>& ids)
{
    QHash<QString, QHash<QString, double>> counts;
    for (auto it = flatFile.constBegin(); it != flatFile.constEnd(); ++it) {
        const double count = OldStats::valueOf(it.value());
        if (count <= 0 || !it.key().startsWith(QLatin1String("stat.")))
            continue;
        const QString rest = (ids.isEmpty() ? it.key() : OldStats::named(it.key(), ids)).mid(5);
        QString kind;
        QString id;
        if (rest.startsWith(QLatin1String("killEntity."))) {
            kind = QStringLiteral("minecraft:killed");
            id = entityId(rest.mid(11));
        } else if (rest.startsWith(QLatin1String("entityKilledBy."))) {
            kind = QStringLiteral("minecraft:killed_by");
            id = entityId(rest.mid(15));
        } else if (customNames().contains(rest)) {
            kind = QStringLiteral("minecraft:custom");
            id = QStringLiteral("minecraft:") + customNames().value(rest);
        } else {
            for (const auto& [prefix, modern] : itemKinds()) {
                if (rest.startsWith(prefix)) {
                    kind = modern;
                    id = itemId(rest.mid(prefix.size()));
                    break;
                }
            }
        }
        if (kind.isEmpty() || id.isEmpty())
            continue;
        counts[kind][id] += count;
    }
    QJsonObject out;
    for (auto kind = counts.constBegin(); kind != counts.constEnd(); ++kind) {
        QJsonObject items;
        for (auto item = kind.value().constBegin(); item != kind.value().constEnd(); ++item)
            items.insert(item.key(), item.value());
        out.insert(kind.key(), items);
    }
    return out;
}

QJsonObject agentStats(const QJsonObject& file)
{
    const QJsonObject flat = file.value(QStringLiteral("flat")).toObject();
    return flat.isEmpty() ? file.value(QStringLiteral("stats")).toObject() : modernStats(flat, OldStats::idsFor(flat));
}

QJsonObject advancementsDone(const QJsonObject& file, bool* ok, bool (*include)(const QString&))
{
    QList<QPair<qint64, QString>> done;
    bool fine = true;
    for (auto it = file.constBegin(); it != file.constEnd(); ++it) {
        if (it.key() == QLatin1String("DataVersion") || (include && !include(it.key())))
            continue;
        if (!it.value().isObject()) {
            fine = false;
            break;
        }
        const QJsonObject one = it.value().toObject();
        // Recipes are unlocked as advancements too; they are not achievements of anybody's.
        if (!one.value(QStringLiteral("done")).toBool() || it.key().section(QLatin1Char(':'), -1).startsWith(QLatin1String("recipes/")))
            continue;
        qint64 at = 0;
        const QJsonObject criteria = one.value(QStringLiteral("criteria")).toObject();
        for (auto criterion = criteria.constBegin(); criterion != criteria.constEnd(); ++criterion)
            at = std::max(at, criterionTime(criterion.value().toString()));
        if (at > 0)
            done.append({ at, it.key() });
    }
    if (ok)
        *ok = fine;
    if (!fine)
        return {};
    // The newest first, when there are more than are kept.
    std::sort(done.begin(), done.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    QJsonObject out;
    for (qsizetype i = 0; i < done.size() && i < kAdvancementsAtMost; ++i)
        out.insert(done.at(i).second, static_cast<double>(done.at(i).first));
    return out;
}

namespace {

void readOld(QJsonObject& entry, const QJsonObject& flat)
{
    entry.insert(QStringLiteral("reader"), 2);
    const QStringList earned = OldStats::achievementsIn(flat);
    if (!earned.isEmpty())
        entry.insert(QStringLiteral("achievements"), QJsonArray::fromStringList(earned));
}

}  // namespace

QJsonArray worldsPlayed(const QString& gameRoot, const QString& dashedUuid, qint64 sinceMs)
{
    QJsonArray out;
    if (dashedUuid.isEmpty())
        return out;
    const QDir saves(QDir(gameRoot).filePath(QStringLiteral("saves")));
    const QDateTime since = QDateTime::fromMSecsSinceEpoch(sinceMs);
    // A minute of slack: the game writes while it runs, and clocks of file systems are coarse.
    const auto fresh = [&since](const QFileInfo& file) { return file.isFile() && file.lastModified() >= since.addSecs(-60) && file.size() <= kStatsFileAtMost; };
    for (const QFileInfo& world : saves.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QDir folder(world.filePath());
        const QFileInfo statsFile(WorldFiles::stats(world.filePath(), dashedUuid));
        if (!fresh(statsFile))
            continue;
        const std::optional<QJsonObject> file = readWhole(statsFile.filePath());
        if (!file)
            continue;
        QJsonObject stats = file->value(QStringLiteral("stats")).toObject();
        // Before 1.13 the file is one flat list of counts.
        const bool old = !file->contains(QStringLiteral("stats"));
        if (old)
            stats = modernStats(*file, OldStats::idsFor(*file, folder.filePath(QStringLiteral("level.dat"))));
        if (stats.isEmpty() || entriesIn(stats) > kStatsEntriesAtMost)
            continue;
        QJsonObject entry{ { QStringLiteral("folder"), world.fileName() }, { QStringLiteral("stats"), stats } };
        if (old)
            readOld(entry, *file);

        // The advancements of the same player, when the game wrote them in that time too. A file that is there and
        // cannot be read whole leaves the world out this time, rather than half of it going.
        const QFileInfo advancementsFile(WorldFiles::advancements(world.filePath(), dashedUuid));
        if (advancementsFile.exists() && advancementsFile.lastModified() >= since.addSecs(-60)) {
            const std::optional<QJsonObject> advancements = readWhole(advancementsFile.filePath());
            bool ok = false;
            const QJsonObject done = advancements ? advancementsDone(*advancements, &ok) : QJsonObject();
            if (!ok)
                continue;
            entry.insert(QStringLiteral("advancements"), done);
        }

        // The mode and hardcore, the way the worlds list reads them. A level.dat that is there and cannot be read
        // leaves the world out this time too.
        if (QFileInfo::exists(folder.filePath(QStringLiteral("level.dat")))) {
            World level(world);
            level.loadMetadata();
            if (!level.isValid())
                continue;
            const QString mode = modeName(level.gameType());
            if (!mode.isEmpty())
                entry.insert(QStringLiteral("mode"), mode);
            entry.insert(QStringLiteral("hardcore"), level.hardcore());
            // Since 26.1 the seed is in a file of its own. One that cannot be opened leaves the world out this time, or
            // it would go as another world.
            QFile seeds(folder.filePath(QStringLiteral("data/minecraft/world_gen_settings.dat")));
            if (level.seed() != 0)
                entry.insert(QStringLiteral("seed"), QString::number(static_cast<qlonglong>(level.seed())));
            else if (seeds.exists() && !seeds.open(QIODevice::ReadOnly))
                continue;
        }

        // Made while the game ran, and not a backup that was put back: that one has more on its clock.
        const QDateTime made = world.birthTime();
        const QJsonObject custom = stats.value(QStringLiteral("minecraft:custom")).toObject();
        const double ticks = custom.value(QStringLiteral("minecraft:play_time")).toDouble(custom.value(QStringLiteral("minecraft:play_one_minute")).toDouble());
        const bool fits = ticks * 50 <= static_cast<double>(since.msecsTo(statsFile.lastModified())) + kPlayedSlack;
        entry.insert(QStringLiteral("fresh"), made.isValid() && made >= since && fits);
        out.append(entry);
    }
    return out;
}

QJsonArray serversPlayed(const QString& gameRoot, const QString& dashedUuid, qint64 sinceMs)
{
    QJsonArray out;
    const QString player = plain(dashedUuid);
    if (player.isEmpty())
        return out;
    const QDir folder(QDir(gameRoot).filePath(QStringLiteral(".portal/stats")));
    const QDateTime since = QDateTime::fromMSecsSinceEpoch(sinceMs).addSecs(-60);
    static const QRegularExpression name(QStringLiteral("^(server|realms)-([A-Za-z0-9_-]{1,64})\\.json$"));
    for (const QFileInfo& file : folder.entryInfoList({ QStringLiteral("*.json") }, QDir::Files)) {
        const auto parts = name.match(file.fileName());
        if (!parts.hasMatch() || file.lastModified() < since || file.size() > kStatsFileAtMost)
            continue;
        const std::optional<QJsonObject> read = readWhole(file.filePath());
        if (!read)
            continue;
        const QJsonObject& kept = *read;
        // Written by the agent for the player the game ran as: another player's, or a file that is not one, is left.
        if (kept.value(QStringLiteral("v")).toInt() != 1 || kept.value(QStringLiteral("kind")).toString() != parts.captured(1) ||
            plain(kept.value(QStringLiteral("uuid")).toString()) != player || !kept.value(QStringLiteral("stats")).isObject())
            continue;
        const QJsonObject flat = kept.value(QStringLiteral("flat")).toObject();
        const QJsonObject stats = agentStats(kept);
        bool fine = !stats.isEmpty() && entriesIn(stats) <= kStatsEntriesAtMost;
        for (auto it = stats.constBegin(); fine && it != stats.constEnd(); ++it)
            fine = it.value().isObject();
        // Advancements as {id: doneAt}: the newest that are kept, recipes left out. Anything else in there and the
        // whole file waits for the next time.
        QList<QPair<qint64, QString>> done;
        const QJsonValue advancements = kept.value(QStringLiteral("advancements"));
        if (!advancements.isUndefined() && !advancements.isNull() && !advancements.isObject())
            fine = false;
        const QJsonObject list = advancements.toObject();
        for (auto it = list.constBegin(); fine && it != list.constEnd(); ++it) {
            if (!it.value().isDouble() || it.value().toDouble() <= 0) {
                fine = false;
                break;
            }
            if (!it.key().section(QLatin1Char(':'), -1).startsWith(QLatin1String("recipes/")))
                done.append({ static_cast<qint64>(it.value().toDouble()), it.key() });
        }
        if (!fine)
            continue;
        std::sort(done.begin(), done.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        QJsonObject newest;
        for (qsizetype i = 0; i < done.size() && i < kAdvancementsAtMost; ++i)
            newest.insert(done.at(i).second, static_cast<double>(done.at(i).first));

        QJsonObject entry{ { QStringLiteral("folder"), parts.captured(1) + QLatin1Char(':') + parts.captured(2) },
                           { QStringLiteral("kind"), parts.captured(1) },
                           { QStringLiteral("stats"), stats },
                           { QStringLiteral("fresh"), false } };
        // When the agent read them off the server. Of two games on one server the one that ends last may have the older
        // numbers, and those must not look like the server had started over.
        const double at = kept.value(QStringLiteral("at")).toDouble();
        if (at > 1.2e12)
            entry.insert(QStringLiteral("at"), at);
        if (!flat.isEmpty())
            readOld(entry, flat);
        if (!newest.isEmpty())
            entry.insert(QStringLiteral("advancements"), newest);
        // A host only by a public name, never an address.
        const QString host = publicName(kept.value(QStringLiteral("host")).toString());
        // Nothing at all of a server that is kept private.
        const PrivateServers::Store& hidden = PrivateServers::Store::get();
        if (parts.captured(1) == QLatin1String("server") &&
            (hidden.hidesStatistics(parts.captured(2)) || (!host.isEmpty() && hidden.hidesHost(host))))
            continue;
        if (!host.isEmpty() && parts.captured(1) == QLatin1String("server"))
            entry.insert(QStringLiteral("host"), host);
        out.append(entry);
    }
    return out;
}

QString PlayStats::agentArgument(const QString& playerId, const Game& game, bool instanceOff, int javaMajor, QString* why) const
{
    const QString account = m_service->id();
    // Only for the account's own player, while its statistics are on.
    if (playerId.isEmpty() || plain(playerId) != plain(account) || !wanted(account)) {
        if (why)
            *why = QStringLiteral("statistics are off for this player");
        return {};
    }
    // Then only the jar this launcher shipped, checked against the SHA-256 it was built with (anyone on the PC can
    // write to the folder the launcher is installed in), and only while the service lets it in, the instance does not
    // say no and its Java is one the agent is checked on.
    const QString jar = StatsAgent::jarFor(instanceOff, javaMajor, game, m_agentAllowed(game), why);
    const QString argument = jar.isEmpty() ? QString() : StatsAgent::argument(QDir::toNativeSeparators(jar), game);
    if (!jar.isEmpty() && argument.isEmpty() && why)
        *why = QStringLiteral("Java cannot take it from a folder with = in its name");
    return argument;
}

PlayStats* PlayStats::get()
{
    static PlayStats* stats = [] {
        auto* made = new PlayStats(Service::get(), Later::get());
        made->setFriends([](const QString& id) { return Service::get()->people().find(id) != nullptr; });
        return made;
    }();
    return stats;
}

PlayStats::PlayStats(Account* account, Later* later) : QObject(account), m_service(account), m_later(later)
{
    // It stands still while the PC sleeps: a game left open overnight was not played all night. Qt's own does on Linux
    // alone.
    m_clock = [] {
#if defined(Q_OS_WIN)
        ULONGLONG awake = 0;
        if (QueryUnbiasedInterruptTime(&awake))
            return static_cast<qint64>(awake / 10000);
#elif defined(Q_OS_MACOS)
        if (const quint64 awake = clock_gettime_nsec_np(CLOCK_UPTIME_RAW))
            return static_cast<qint64>(awake / 1000000);
#endif
        static QElapsedTimer since = [] {
            QElapsedTimer timer;
            timer.start();
            return timer;
        }();
        return static_cast<qint64>(since.elapsed());
    };
    m_wall = [] { return QDateTime::currentMSecsSinceEpoch(); };
    // The one that goes on while the PC sleeps: only against it a sleep and a changed clock can be told apart.
    m_passed = [] {
#if defined(Q_OS_WIN)
        return static_cast<qint64>(GetTickCount64());
#else
#if defined(Q_OS_MACOS)
        constexpr clockid_t which = CLOCK_MONOTONIC_RAW;
#elif defined(CLOCK_BOOTTIME)
        constexpr clockid_t which = CLOCK_BOOTTIME;
#else
        constexpr clockid_t which = CLOCK_MONOTONIC;
#endif
        timespec now{};
        clock_gettime(which, &now);
        return static_cast<qint64>(now.tv_sec) * 1000 + static_cast<qint64>(now.tv_nsec) / 1000000;
#endif
    };
    m_isFriend = [](const QString&) { return false; };
    // What the service's last hello said about the agent, kept for this account (StatsAgent::hear)
    m_agentAllowed = [this](const Game& game) { return StatsAgent::allowed(*m_service, game); };
    // A server's name is kept only when every address it has is one anybody can reach. The system answers from
    // what it looked up for the game a moment before; Qt asks it off the window's thread.
    m_resolve = [](const QString& host, QObject* context, std::function<void(bool)> then) {
        QHostInfo::lookupHost(host, context, [then = std::move(then)](const QHostInfo& info) {
            const QList<QHostAddress> addresses = info.addresses();
            then(info.error() == QHostInfo::NoError && !addresses.isEmpty() &&
                 std::none_of(addresses.cbegin(), addresses.cend(), [](const QHostAddress& one) { return privateAddress(one); }));
        });
    };
    m_behindPrivate = behindPrivate;
    m_ledger = new PlayLedger(account, later, [this](const QString& who) { return wanted(who); }, [this](const QString& who) { return helps(who); },
                              [this](const QString& who) { return names(who); }, this);
    // Whether statistics are on is remembered each time the service says; the round itself is planned by Later.
    connect(m_service, &Account::meChanged, this, [this] {
        noteChoice();
        m_later->nudge();
    });
    addSections();

    m_marks.setInterval(kMarkEvery);
    connect(&m_marks, &QTimer::timeout, this, &PlayStats::markSoon);
    // The launcher is closing while a game is up: where it stands is written down now.
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        m_leaving = true;
        mark();
    });
    // Whatever the last run left open is kept, for this account now and for any other once it is chosen.
    connect(m_service, &Account::stateChanged, this, [this] { recover(m_service->id()); });
    recover(m_service->id());
    noteChoice();
}

void PlayStats::noteChoice()
{
    if (!m_service->signedIn() || m_service->me().isEmpty())
        return;
    takeUpAnswer();
    // A signed-in account starts with statistics on; one the player switched off says so.
    const QJsonValue stats = m_service->me().value(QStringLiteral("prefs")).toObject().value(QStringLiteral("stats"));
    bool on = !stats.isBool() || stats.toBool();
    if (stats.isBool())
        m_installOffSent = false;  // the service has answered since: its word is the truth again
    if (InstallChoice::offPending()) {
        // Turned off while installing (tools/dev/INSTALLER.md, "Play statistics"): the account is told once, and
        // until it has been, nothing is kept or sent.
        if (on)
            turnOffForInstall();
        else
            InstallChoice::markDone();
        on = false;
    } else if (stats.isBool()) {
        InstallChoice::follow(on);
    }
    m_service->box().setNote(m_service->id(), QStringLiteral("stats:on"), on);
    // Off: nothing more is recorded, and nothing that waited goes.
    if (!on)
        dropYear(m_service->id());

    if (!InstallChoice::offPending())
        sendAnswer();
    m_service->box().setNote(m_service->id(), QStringLiteral("help:on"), m_service->me().value(QStringLiteral("prefs")).toObject().value(QStringLiteral("help")));
    m_service->box().setNote(m_service->id(), QStringLiteral("names:on"), m_service->me().value(QStringLiteral("prefs")).toObject().value(QStringLiteral("names")));
    // An answer on its way decides about what waits when the account has it.
    if (!helps(m_service->id()) && !waitingAnswer().isBool())
        dropHelp(m_service->id());
    else if (!names(m_service->id()) && !waitingAnswer().isBool() && !waitingNames().isBool())
        m_ledger->clearNames(m_service->id());
    if (!wanted(m_service->id()) && !helps(m_service->id()))
        m_later->forgetGames(m_service->id());
    emit helpChanged();
}

void PlayStats::answerHelp(bool on, bool named)
{
    const QString who = m_service->id();
    // A yes is on unless somebody takes the tick away, so it must not undo a no nobody here knows of yet. While the account
    // has not said what it holds, a yes waits beside it: taken only if it has no answer, and by no other account.
    const bool unread = !who.isEmpty() && on && (!m_service->signedIn() || m_service->me().isEmpty()) && !accountAnswer().isBool();
    const QString whose = who.isEmpty() ? thisPc() : who;
    const QJsonValue alsoNames = on && named ? QJsonValue(true) : QJsonValue();
    m_service->box().setNote(whose, answerNote(), unread ? QJsonValue() : QJsonValue(on));
    m_service->box().setNote(whose, namesNote(), unread ? QJsonValue() : alsoNames);
    m_service->box().setNote(whose, offeredNote(), unread ? QJsonValue(true) : QJsonValue());
    m_service->box().setNote(whose, offeredNamesNote(), unread ? alsoNames : QJsonValue());
    // Newer than one given before anybody was signed in, which is not handed to the next account after this.
    if (whose == who) {
        m_service->box().setNote(thisPc(), answerNote(), QJsonValue());
        m_service->box().setNote(thisPc(), namesNote(), QJsonValue());
        // So are the words: whoever answers has read them, and the next account is told by itself.
        if (m_service->box().note(thisPc(), QStringLiteral("help:shown")).toBool()) {
            m_service->box().setNote(who, QStringLiteral("help:shown"), true);
            m_service->box().setNote(thisPc(), QStringLiteral("help:shown"), QJsonValue());
        }
    }
    m_answerAfter = 0;
    // A no counts from the moment it is given.
    if (!on && !who.isEmpty())
        dropHelp(who);
    if (!InstallChoice::offPending())
        sendAnswer();
    emit helpChanged();
}

void PlayStats::answerNames(bool on)
{
    if (!helpAnswer().toBool(false))
        return;
    const QString who = m_service->id();
    m_service->box().setNote(who.isEmpty() ? thisPc() : who, namesNote(), on);
    m_answerAfter = 0;
    if (!on && !who.isEmpty())
        m_ledger->clearNames(who);
    if (!InstallChoice::offPending())
        sendAnswer();
    emit helpChanged();
}

void PlayStats::takeUpAnswer()
{
    const QJsonValue here = m_service->box().note(thisPc(), answerNote());
    const QJsonObject prefs = m_service->me().value(QStringLiteral("prefs")).toObject();
    // Until the account has said what it holds, the answer stays where it is.
    if (!m_service->signedIn() || !prefs.contains(QStringLiteral("help")))
        return;
    const QString who = m_service->id();
    if (m_service->box().note(who, offeredNote()).isBool()) {
        if (!prefs.value(QStringLiteral("help")).isBool() && !m_service->box().note(who, answerNote()).isBool()) {
            m_service->box().setNote(who, answerNote(), true);
            // Names answered since, in Settings, are the newer word on them.
            if (!m_service->box().note(who, namesNote()).isBool())
                m_service->box().setNote(who, namesNote(), m_service->box().note(who, offeredNamesNote()));
        }
        m_service->box().setNote(who, offeredNote(), QJsonValue());
        m_service->box().setNote(who, offeredNamesNote(), QJsonValue());
    }
    if (!here.isBool())
        return;
    // A no always counts: the service may hold a yes nobody gave, from before this was a question. A yes may have been
    // given by somebody else, so an account that has answered keeps its answer.
    if (!here.toBool() || (!prefs.value(QStringLiteral("help")).isBool() && !m_service->box().note(who, answerNote()).isBool())) {
        m_service->box().setNote(who, answerNote(), here);
        m_service->box().setNote(who, namesNote(), here.toBool() ? m_service->box().note(thisPc(), namesNote()) : QJsonValue());
    }
    m_service->box().setNote(thisPc(), answerNote(), QJsonValue());
    m_service->box().setNote(thisPc(), namesNote(), QJsonValue());
    // Whoever signed in is who read the words: the next account here is told by itself (Together::helpGrown).
    if (m_service->box().note(thisPc(), QStringLiteral("help:shown")).toBool()) {
        m_service->box().setNote(who, QStringLiteral("help:shown"), true);
        m_service->box().setNote(thisPc(), QStringLiteral("help:shown"), QJsonValue());
    }
}

QJsonValue PlayStats::waitingAnswer() const
{
    const QString who = m_service->id();
    const QJsonValue none(QJsonValue::Null);
    const QJsonValue here = m_service->box().note(thisPc(), answerNote());
    // The same rule as takeUpAnswer(): a no is everybody's until the account has it.
    if (who.isEmpty() || (here.isBool() && !here.toBool()))
        return here.isBool() ? here : none;
    const QJsonValue own = m_service->box().note(who, answerNote());
    if (own.isBool())
        return own;
    if (m_service->box().note(who, offeredNote()).isBool() && !accountAnswer().isBool())
        return QJsonValue(true);
    // One given with no account is this account's only as long as the account is not known to have answered.
    return here.isBool() && !accountAnswer().isBool() ? here : none;
}

QJsonValue PlayStats::accountAnswer() const
{
    const QJsonValue help = m_service->signedIn() && !m_service->me().isEmpty()
                                ? m_service->me().value(QStringLiteral("prefs")).toObject().value(QStringLiteral("help"))
                                : m_service->box().note(m_service->id(), QStringLiteral("help:on"));
    return help.isBool() ? help : QJsonValue(QJsonValue::Null);
}

QJsonValue PlayStats::waitingNames() const
{
    const QString who = m_service->id();
    const QJsonValue none(QJsonValue::Null);
    const QJsonValue here = m_service->box().note(thisPc(), namesNote());
    if (who.isEmpty())
        return here.isBool() ? here : none;
    const QJsonValue own = m_service->box().note(who, namesNote());
    if (own.isBool())
        return own;
    if (m_service->box().note(who, offeredNote()).isBool() && !accountAnswer().isBool()) {
        const QJsonValue offered = m_service->box().note(who, offeredNamesNote());
        return offered.isBool() ? offered : none;
    }
    // One given with no account goes along with the answer it was given with, or not at all.
    return here.isBool() && waitingAnswer().isBool() && !m_service->box().note(who, answerNote()).isBool() ? here : none;
}

QJsonValue PlayStats::accountNames() const
{
    const QJsonValue names = m_service->signedIn() && !m_service->me().isEmpty()
                                 ? m_service->me().value(QStringLiteral("prefs")).toObject().value(QStringLiteral("names"))
                                 : m_service->box().note(m_service->id(), QStringLiteral("names:on"));
    return names.isBool() ? names : QJsonValue(QJsonValue::Null);
}

QJsonValue PlayStats::namesAnswer() const
{
    if (!helpAnswer().toBool(false))
        return QJsonValue(QJsonValue::Null);
    const QJsonValue waiting = waitingNames();
    // A yes that waits and says nothing of names was given to words that did not either.
    return waiting.isBool() || waitingAnswer().isBool() ? waiting : accountNames();
}

bool PlayStats::namesUnasked() const
{
    return m_service->signedIn() && m_service->me().value(QStringLiteral("prefs")).toObject().contains(QStringLiteral("names")) &&
           helpAnswer().toBool(false) && !waitingAnswer().isBool() && !namesAnswer().isBool();
}

bool PlayStats::names(const QString& account) const
{
    // One on its way counts once the account has it.
    return helps(account) && !waitingNames().isBool() && accountNames().toBool(false);
}

QJsonValue PlayStats::helpAnswer() const
{
    const QJsonValue waiting = waitingAnswer();
    return waiting.isBool() ? waiting : accountAnswer();
}

bool PlayStats::helpKnown() const
{
    return m_service->id().isEmpty() || (m_service->signedIn() && !m_service->me().isEmpty()) || helpAnswer().isBool();
}

bool PlayStats::helpWaiting() const
{
    // A service that does not know the names yet has nothing to take.
    return !m_answering && (waitingAnswer().isBool() ||
                            (waitingNames().isBool() && helpAnswer().toBool(false) && (!m_service->signedIn() || m_service->me().value(QStringLiteral("prefs")).toObject().contains(QStringLiteral("names")))));
}

bool PlayStats::helps(const QString& account) const
{
    if (account.isEmpty() || account != m_service->id() || m_installOffSent || InstallChoice::offPending())
        return false;
    // One on its way counts once the account has it.
    return !waitingAnswer().isBool() && accountAnswer().toBool(false);
}

void PlayStats::sendAnswer(bool changed)
{
    const QString who = m_service->id();
    const QJsonObject prefs = m_service->me().value(QStringLiteral("prefs")).toObject();
    // A service that does not know the question yet is not told; the answer waits.
    if (who.isEmpty() || m_answering || !m_service->signedIn() || !prefs.contains(QStringLiteral("help")) || (who == m_answerRefused && m_clock() < m_answerAfter))
        return;
    AccountStore& box = m_service->box();
    const QJsonValue help = box.note(who, answerNote());
    QJsonValue named = box.note(who, namesNote());
    const bool helping = (help.isBool() ? help : prefs.value(QStringLiteral("help"))).toBool(false);
    // The names belong to a yes. One said no to since, here or elsewhere, takes them along.
    if (named.isBool() && !helping) {
        box.setNote(who, namesNote(), QJsonValue());
        named = QJsonValue();
    }
    const bool tellHelp = help.isBool() && (changed || prefs.value(QStringLiteral("help")) != help);
    if (help.isBool() && !tellHelp)
        box.setNote(who, answerNote(), QJsonValue());
    // To a service from before the names they wait. A change of the rest drops them there, so they go along with it.
    const bool canName = named.isBool() && prefs.contains(QStringLiteral("names"));
    const bool tellNames = canName && (tellHelp || changed || prefs.value(QStringLiteral("names")) != named);
    if (canName && !tellNames)
        box.setNote(who, namesNote(), QJsonValue());
    if (!tellHelp && !tellNames)
        return;
    QJsonObject body;
    if (tellHelp)
        body.insert(QStringLiteral("help"), help);
    if (tellNames)
        body.insert(QStringLiteral("names"), named);
    m_answering = true;
    auto then = [this, help, named, tellHelp, tellNames, who](const Reply& reply) {
        m_answering = false;
        AccountStore& notes = m_service->box();
        const bool sameHelp = !tellHelp || notes.note(who, answerNote()) == help;
        const bool sameNames = !tellNames || notes.note(who, namesNote()) == named;
        if (reply.ok) {
            // What the account holds now, also for a start with no connection before it is read again.
            if (tellHelp)
                notes.setNote(who, QStringLiteral("help:on"), help);
            notes.setNote(who, QStringLiteral("names:on"), tellNames ? named : QJsonValue());
            if (tellHelp && sameHelp)
                notes.setNote(who, answerNote(), QJsonValue());
            if (tellNames && sameNames)
                notes.setNote(who, namesNote(), QJsonValue());
        }
        const bool same = sameHelp && sameNames;
        if (same && !reply.ok) {
            m_answerRefused = who;
            m_answerAfter = m_clock() + kOfferAgainAfter;
        }
        // Answered the other way while this was out: that one goes now, whatever the account said before. So does
        // one of another account, chosen in the meantime.
        if (!same || who != m_service->id())
            sendAnswer(who == m_service->id());
        emit helpChanged();
    };
    if (auto* service = qobject_cast<Service*>(m_service))
        service->setPrefs(this, body, then);
    else
        m_service->call(this, "PATCH", QStringLiteral("/me"), body, then);
}

void PlayStats::turnOffForInstall()
{
    if (m_installOffAsked || m_clock() < m_installOffAfter)
        return;
    m_installOffAsked = true;
    // The installer asks about play statistics alone. An answer given in this launcher's own setup goes along; with
    // none, whether the account helps make Portal better stays as it is (Service::setPref).
    const QString who = m_service->id();
    QJsonObject body{ { QStringLiteral("stats"), false } };
    const QJsonValue answer = m_service->box().note(who, answerNote());
    const QJsonObject prefs = m_service->me().value(QStringLiteral("prefs")).toObject();
    if (prefs.contains(QStringLiteral("help")))
        body.insert(QStringLiteral("help"), answer.isBool() ? answer : QJsonValue(QJsonValue::Null));
    const QJsonValue named = m_service->box().note(who, namesNote());
    const bool tellNames = answer.toBool(false) && named.isBool() && prefs.contains(QStringLiteral("names"));
    if (tellNames)
        body.insert(QStringLiteral("names"), named);
    auto then = [this, answer, named, tellNames, who](const Reply& reply) {
        m_installOffAsked = false;
        if (!reply.ok) {
            m_installOffAfter = m_clock() + kOfferAgainAfter;  // asked again when the service answers after that
            return;
        }
        InstallChoice::markDone();
        m_installOffSent = true;
        if (answer.isBool() && m_service->box().note(who, answerNote()) == answer)
            m_service->box().setNote(who, answerNote(), QJsonValue());
        if (tellNames && m_service->box().note(who, namesNote()) == named)
            m_service->box().setNote(who, namesNote(), QJsonValue());
    };
    // The real service reads the account again afterwards, so every switch on every screen follows at once.
    if (auto* service = qobject_cast<Service*>(m_service))
        service->setPrefs(this, body, then);
    else
        m_service->call(this, "PATCH", QStringLiteral("/me"), body, then);
}

bool PlayStats::wanted(const QString& account) const
{
    // With accounts switched off nothing is kept for anybody.
    if (account.isEmpty() || m_service->id().isEmpty())
        return false;
    // An off chosen while installing holds until the account has said it is off.
    if (m_installOffSent || InstallChoice::offPending())
        return false;
    // Another account was chosen since: what this one said last counts. One that was removed has nothing noted.
    if (account != m_service->id())
        return m_service->box().note(account, QStringLiteral("stats:on")).toBool();
    if (m_service->signedIn() && !m_service->me().isEmpty()) {
        const QJsonValue stats = m_service->me().value(QStringLiteral("prefs")).toObject().value(QStringLiteral("stats"));
        return !stats.isBool() || stats.toBool();
    }
    const QJsonValue noted = m_service->box().note(account, QStringLiteral("stats:on"));
    return !noted.isBool() || noted.toBool();
}

void PlayStats::dropYear(const QString& account)
{
    for (const QString& note : { waitingNote(), worldsNote(), openNote() })
        m_service->box().setNote(account, note, QJsonValue());
    m_ledger->clearInstances(account);
    m_ledger->clearSources(account);
}

void PlayStats::dropHelp(const QString& account)
{
    for (const QString& note : { crashesNote(), crashListNote(), openStartsNote() })
        m_service->box().setNote(account, note, QJsonValue());
    m_ledger->clearHelp(account);
    // A session that waits keeps what is the player's year.
    QJsonArray waiting = m_service->box().note(account, waitingNote()).toArray();
    if (waiting.isEmpty())
        return;
    for (qsizetype i = 0; i < waiting.size(); ++i)
        waiting.replace(i, withoutHelp(waiting.at(i).toObject()));
    m_service->box().setNote(account, waitingNote(), waiting);
}

void PlayStats::started(const QString& instanceId, const Game& game, const QString& gameRoot)
{
    // Noted even while statistics are off, so nothing has to be guessed if they are switched on
    // mid-game; whether anything is kept is decided when the game stops.
    Running run;
    run.instanceId = instanceId;
    run.game = game;
    run.root = gameRoot;
    run.start = QDateTime::currentMSecsSinceEpoch();
    run.playAt = m_clock();
    run.account = m_service->id();
    run.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    run.session.id = run.id;
    run.session.game = game;
    run.session.instance = instanceKey(run.account, instanceId);
    run.startId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_ledger->step(run.account, QStringLiteral("instance"));
    m_ledger->step(run.account, QStringLiteral("play"));
    m_running.insert(instanceId, run);
}

void PlayStats::launched(const QString& instanceId, const Launch& launch)
{
    const auto found = m_running.find(instanceId);
    if (found == m_running.end())
        return;
    found->launch = launch;
    found->launchKnown = true;
    found->session.source = launch.source;
    found->session.mods = launch.mods;
    found->session.memoryMb = launch.memoryMb;
    found->session.java = launch.java;
}

void PlayStats::exited(const QString& instanceId, int code, bool stoppedByLauncher, bool crashExit)
{
    const auto found = m_running.find(instanceId);
    if (found == m_running.end())
        return;
    found->exitKnown = true;
    found->exitCode = code;
    found->stoppedByLauncher = stoppedByLauncher;
    found->crashExit = crashExit;
}

void PlayStats::asideChanged(bool aside)
{
    auto* instance = qobject_cast<BaseInstance*>(sender());
    const auto found = instance ? m_running.find(instance->id()) : m_running.end();
    if (found == m_running.end() || !found->up || aside == (found->asideAt >= 0))
        return;
    if (aside) {
        found->asideAt = m_clock();
    } else {
        found->upAt += m_clock() - found->asideAt;
        found->asideAt = -1;
    }
    mark();
}

void PlayStats::gameChanged(bool up)
{
    auto* instance = qobject_cast<BaseInstance*>(sender());
    if (!instance)
        return;
    if (!up) {
        const BaseInstance::Exit exit = instance->lastExit();
        if (exit.known)
            exited(instance->id(), exit.code, exit.stoppedByLauncher, exit.crashExit);
        return;
    }
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    if (minecraft && m_running.contains(instance->id()) && !m_running.value(instance->id()).up) {
        // All of it is in memory by now: the launch read the mods folder and checked Java before the game came up.
        Launch launch;
        if (instance->isManagedPack())
            launch.source = sourceOf(instance->getManagedPackType(), instance->getManagedPackID(), instance->getManagedPackVersionID(),
                                     instance->getManagedPackName());
        int mods = 0;
        for (Resource* resource : minecraft->loaderModList()->allResources()) {
            const auto* mod = dynamic_cast<const Mod*>(resource);
            if (!mod || !mod->enabled())
                continue;
            ++mods;
            ModRef ref;
            ref.modId = mod->modId();
            ref.name = mod->name();
            ref.file = mod->fileinfo().fileName();
            if (const auto meta = mod->metadata()) {
                ref.site = meta->provider == ModPlatform::ResourceProvider::MODRINTH ? QStringLiteral("modrinth") : QStringLiteral("curseforge");
                ref.project = meta->projectId.toString();
                ref.version = meta->fileId.toString();
                ref.title = meta->name;
            }
            launch.modList.append(ref);
        }
        launch.mods = mods;
        const QStringList arguments = minecraft->javaArguments();
        launch.memoryMb = heapMbOf(arguments);
        launch.agent = StatsAgent::isIn(arguments);
        if (LaunchTask* task = minecraft->getLaunchTask())
            launch.pid = task->pid();
        launch.java = minecraft->getJavaVersion().major();
        launch.warm = minecraft->runtimeLaunch() && minecraft->runtimeLaunch()->warm();
        if (LaunchController* controller = minecraft->launchController())
            launch.player = plain(controller->playerId());
        launch.instanceFolder = minecraft->instanceRoot();
        launched(instance->id(), launch);
    }
    gameUp(instance->id());
    if (minecraft)
        watch(minecraft);
}

void PlayStats::watch(MinecraftInstance* instance)
{
    const auto found = m_running.find(instance->id());
    LaunchTask* task = instance->getLaunchTask();
    if (found == m_running.end() || !task || found->lines)
        return;
    LogModel* log = task->getLogModel().get();
    if (!log)
        return;
    // The lines the console gets, as it gets them: a few words of each are looked at, nothing is kept.
    const QString instanceId = instance->id();
    found->lines = connect(log, &QAbstractItemModel::rowsInserted, this, [this, log, instanceId](const QModelIndex&, int first, int last) {
        for (int row = first; row <= last; ++row)
            gameLine(instanceId, log->data(log->index(row, 0), Qt::DisplayRole).toString());
    });
}

void PlayStats::gameLine(const QString& instanceId, const QString& line)
{
    const auto found = m_running.find(instanceId);
    if (found == m_running.end() || !found->up)
        return;
    Running& run = *found;
    const LogLine said = readLogLine(line);
    const auto place = [&run](const QString& kind, const QString& host = QString()) {
        const Join join{ kind, host };
        if (!run.session.joins.contains(join) && run.session.joins.size() < kJoinsAtMost)
            run.session.joins.append(join);
    };
    // Wherever else the game goes, it is not on the server it was on before.
    if (said.says == LogLine::Says::OwnWorld || said.says == LogLine::Says::OpenedToLan || said.says == LogLine::Says::Connecting ||
        (said.says == LogLine::Says::Realms && !said.what.isEmpty())) {
        if (!std::exchange(run.last, {}).isEmpty())
            emit onServer(instanceId, {});
    }
    switch (said.says) {
        case LogLine::Says::Nothing:
            return;
        case LogLine::Says::Window:
            // The first window is the launch: from Play to it. A game held at its window had no Play to count from.
            if (run.session.launchMs < 0 && !run.launch.warm && run.playAt > 0)
                run.session.launchMs = m_clock() - run.playAt;
            m_ledger->step(run.account, QStringLiteral("up"));
            return;
        case LogLine::Says::OwnWorld:
            place(QStringLiteral("single"));
            return;
        case LogLine::Says::OpenedToLan:
            place(QStringLiteral("lan"));
            return;
        case LogLine::Says::Player:
            if (said.what != run.account && !run.session.with.contains(said.what) && run.session.with.size() < kWithAtMost && m_isFriend(said.what))
                run.session.with.append(said.what);
            return;
        case LogLine::Says::Realms:
            if (said.what.isEmpty()) {
                run.realmsAt = m_clock();
                return;
            }
            place(QStringLiteral("realms"));
            return;
        case LogLine::Says::Connecting:
            break;
    }
    const QString address = said.what;
    if (localAddress(address)) {
        place(QStringLiteral("lan"));
        return;
    }
    QString literal = address;
    if (literal.startsWith(QLatin1Char('[')) && literal.endsWith(QLatin1Char(']')))
        literal = literal.mid(1, literal.size() - 2);
    if (!QHostAddress(literal).isNull()) {
        // An address and no name: a realm when Realms spoke just before, otherwise a server nobody is told the name of.
        place(run.realmsAt >= 0 && m_clock() - run.realmsAt <= kRealmsWithin ? QStringLiteral("realms") : QStringLiteral("server"));
        return;
    }
    const QString name = publicName(address);
    // One that is kept private is a server without a name as well.
    if (name.isEmpty() || PrivateServers::Store::get().hidesHost(name)) {
        place(QStringLiteral("server"));
        return;
    }
    run.last = said.port > 0 && said.port != 25565 ? name + QLatin1Char(':') + QString::number(said.port) : name;
    // The same server again: it is already there, or on its way.
    if (run.asked.contains(name)) {
        if (run.open.contains(name))
            emit onServer(instanceId, run.last);
        return;
    }
    // A public name: kept by name once the addresses it leads to are known to be public too, as a server otherwise.
    run.asked.insert(name);
    const QString id = run.id;
    const auto keep = [this, instanceId, id, name](bool named) {
        const auto still = m_running.find(instanceId);
        if (still == m_running.end() || still->id != id)
            return;
        QList<Join>& joins = still->session.joins;
        const Join join{ QStringLiteral("server"), named ? name : QString() };
        if (!joins.contains(join) && joins.size() < kJoinsAtMost)
            joins.append(join);
        if (!named)
            return;
        still->open.insert(name);
        const QString last = still->last;
        // unless the game is somewhere else by now
        if (last == name || last.startsWith(name + QLatin1Char(':')))
            emit onServer(instanceId, last);
    };
    m_resolve(name, this, [this, name, keep](bool reachable) {
        if (reachable)
            m_behindPrivate(name, this, [keep](bool hidden) { keep(!hidden); });
        else
            keep(false);
    });
}

void PlayStats::gameUp(const QString& instanceId)
{
    const auto found = m_running.find(instanceId);
    if (found == m_running.end() || found->up)
        return;
    found->up = true;
    found->start = m_wall();
    found->upAt = m_clock();
    found->upPassed = m_passed();
    found->session.start = found->start;
    found->session.end = found->start;
    // The player's clock as the session begins: one that changes mid-game leaves it on the day it began.
    found->session.offset = QDateTime::currentDateTime().offsetFromUtc() / 60;
    found->session.shots = 0;
    mark();
    if (!m_marks.isActive())
        m_marks.start();
    QTimer::singleShot(kCardAfter, this, [this, instanceId, id = found->id] { lookAtCard(instanceId, id); });

    // The instance as it is played, described for the statistics; its folders are counted on a worker.
    if (found->launchKnown && wanted(found->account)) {
        InstanceFacts facts;
        facts.key = found->session.instance;
        facts.root = found->root;
        facts.folder = found->launch.instanceFolder;
        facts.pack = found->game.name;
        facts.source = found->launch.source;
        facts.minecraft = found->game.minecraft;
        facts.loader = found->game.loader;
        facts.loaderVersion = found->game.loaderVersion;
        facts.mods = found->launch.modList;
        const QString account = found->account;
        auto* describing = new QFutureWatcher<QJsonObject>(this);
        connect(describing, &QFutureWatcher<QJsonObject>::finished, this, [this, describing, account] {
            describing->deleteLater();
            m_ledger->describe(account, describing->result());
        });
        describing->setFuture(QtConcurrent::run(describeInstance, facts));
    }
}

void PlayStats::lookAtCard(const QString& instanceId, const QString& runId)
{
    const auto found = m_running.constFind(instanceId);
    if (found == m_running.constEnd() || found->id != runId || !names(found->account) || m_ledger->parts().cards.isEmpty())
        return;
    auto* looking = new QFutureWatcher<QString>(this);
    connect(looking, &QFutureWatcher<QString>::finished, this, [this, looking, instanceId, runId, account = found->account] {
        looking->deleteLater();
        const QString card = looking->result();
        m_ledger->usedCard(account, card);
        if (const auto still = m_running.find(instanceId); still != m_running.end() && still->id == runId) {
            still->card = card;
            mark();
        }
    });
    looking->setFuture(QtConcurrent::run(cardOfGame, found->launch.pid, m_ledger->parts().cards));
}

QJsonObject PlayStats::startOf(const Running& run)
{
    QJsonObject one{ { QStringLiteral("id"), run.startId },
                     { QStringLiteral("at"), static_cast<double>(run.start) },
                     { QStringLiteral("minecraft"), run.game.minecraft.left(32) },
                     { QStringLiteral("loader"), run.game.loader.toLower().left(32) } };
    if (run.launch.memoryMb > 0)
        one.insert(QStringLiteral("memoryMb"), run.launch.memoryMb);
    if (run.launch.java > 0)
        one.insert(QStringLiteral("java"), run.launch.java);
    if (run.launch.mods >= 0)
        one.insert(QStringLiteral("mods"), std::min(run.launch.mods, 5000));
    if (run.session.launchMs > 0 && run.session.launchMs <= 60 * 60 * 1000)
        one.insert(QStringLiteral("launchMs"), static_cast<double>(run.session.launchMs));
    if (!run.card.isEmpty())
        one.insert(QStringLiteral("gpu"), run.card);
    return one;
}

void PlayStats::countStart(const Running& run, const QString& ended, qint64 played)
{
    QJsonObject one = startOf(run);
    one.insert(QStringLiteral("ended"), ended);
    // Which pack it was belongs to their statistics, so only with those on.
    if (wanted(run.account) && !run.launch.source.isEmpty())
        one.insert(QStringLiteral("source"), run.launch.source);
    m_ledger->start(run.account, one);
    // A game that ran for a while came up, also one whose log says it in words nobody knows.
    const bool never = run.session.launchMs < 0 && played < 60 * 1000;
    if (ended == QLatin1String("failed") || (ended == QLatin1String("crashed") && never))
        m_ledger->stoppedAt(run.account, QStringLiteral("crash"));
    else if (ended == QLatin1String("killed") && never)
        m_ledger->stoppedAt(run.account, QStringLiteral("cancelled"));  // no window yet, and they stopped waiting
    else
        m_ledger->step(run.account, QStringLiteral("up"));
}

void PlayStats::markSoon()
{
    // The screenshots taken so far are counted on a worker first, so the mark has them too.
    if (m_counting)
        return;
    QList<std::tuple<QString, QString, QString, qint64>> games;
    for (auto it = m_running.cbegin(); it != m_running.cend(); ++it) {
        if (it->up && wanted(it->account))
            games.append({ it.key(), it->id, it->root, it->start });
    }
    if (games.isEmpty()) {
        mark();
        return;
    }
    m_counting = true;
    auto* counting = new QFutureWatcher<QList<int>>(this);
    connect(counting, &QFutureWatcher<QList<int>>::finished, this, [this, counting, games] {
        counting->deleteLater();
        m_counting = false;
        const QList<int> shots = counting->result();
        for (qsizetype i = 0; i < games.size() && i < shots.size(); ++i) {
            const auto found = m_running.find(std::get<0>(games.at(i)));
            if (found != m_running.end() && found->id == std::get<1>(games.at(i)))
                found->session.shots = shots.at(i);
        }
        mark();
    });
    counting->setFuture(QtConcurrent::run([games] {
        QList<int> out;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (const auto& game : games)
            out.append(screenshotsBetween(std::get<2>(game), std::get<3>(game), now));
        return out;
    }));
}

void PlayStats::mark()
{
    QHash<QString, QJsonObject> byAccount;
    for (auto it = m_running.cbegin(); it != m_running.cend(); ++it) {
        const Running& run = it.value();
        if (!run.up)
            continue;
        if (helps(run.account)) {
            QJsonObject starts = m_service->box().note(run.account, openStartsNote()).toObject();
            QJsonObject one = m_ledger->withPc(run.account, startOf(run));
            if (m_leaving)
                one.insert(QStringLiteral("left"), true);
            starts.insert(run.startId, one);
            m_service->box().setNote(run.account, openStartsNote(), starts);
        }
        if (!wanted(run.account))
            continue;
        QJsonObject& open = byAccount[run.account];
        if (open.isEmpty())
            open = m_service->box().note(run.account, openNote()).toObject();
        // Measured as the session itself is: from when the game came up, on the clock that only goes forward.
        Session now = run.session;
        now.end = run.start + std::clamp<qint64>((run.asideAt >= 0 ? run.asideAt : m_clock()) - run.upAt, 0, kLongest);
        // What it ran with is not even written down on this PC without a yes.
        QJsonObject one = helps(run.account) ? now.mark() : withoutHelp(now.mark());
        // Only the account's own player has worlds to look for (see stopped).
        if (!run.launch.player.isEmpty() && plain(run.launch.player) == plain(run.account))
            one.insert(QStringLiteral("files"), QJsonObject{ { QStringLiteral("root"), run.root }, { QStringLiteral("instance"), run.instanceId } });
        open.insert(run.id, one);
    }
    for (auto it = byAccount.cbegin(); it != byAccount.cend(); ++it)
        m_service->box().setNote(it.key(), openNote(), it.value());
    if (std::none_of(m_running.cbegin(), m_running.cend(), [](const Running& run) { return run.up; }))
        m_marks.stop();
}

void PlayStats::recoverStarts(const QString& account)
{
    QJsonObject open = m_service->box().note(account, openStartsNote()).toObject();
    if (open.isEmpty())
        return;
    // When this PC came on: a game from before that went down with it.
    const auto on = static_cast<double>(m_wall() - m_passed());
    for (const QString& id : open.keys()) {
        if (std::any_of(m_running.cbegin(), m_running.cend(), [&](const Running& run) { return run.startId == id; }))
            continue;
        QJsonObject one = open.take(id).toObject();
        // Closed by the player, or gone by itself with the PC still on: it did start, and how it ended is not known.
        const bool left = one.take(QStringLiteral("left")).toBool();
        if (!left && one.value(QStringLiteral("at")).toDouble() < on)
            one.insert(QStringLiteral("ended"), QStringLiteral("down"));
        m_ledger->start(account, one);
        m_ledger->step(account, QStringLiteral("up"));
    }
    m_service->box().setNote(account, openStartsNote(), open.isEmpty() ? QJsonValue() : QJsonValue(open));
}

void PlayStats::recover(const QString& account)
{
    if (account.isEmpty())
        return;
    recoverStarts(account);
    QJsonObject open = m_service->box().note(account, openNote()).toObject();
    if (open.isEmpty())
        return;
    QJsonArray waiting = m_service->box().note(account, waitingNote()).toArray();
    bool kept = false;
    for (const QString& key : open.keys()) {
        const QJsonObject left = open.value(key).toObject();
        const QString id = left.value(QStringLiteral("id")).toString();
        // Still up in this run of the launcher: it ends the ordinary way.
        if (std::any_of(m_running.cbegin(), m_running.cend(), [&](const Running& run) { return run.account == account && run.id == id; }))
            continue;
        open.remove(key);
        Session session = Session::fromMark(left);
        session.end = std::min(session.end, session.start + kLongest);
        // The game went down with the launcher or the PC: kept as a session up to the last mark, not called a crash.
        if (session.ended.isEmpty())
            session.ended = QStringLiteral("lost");
        if (session.start > 0 && session.end - session.start >= 5000 && wanted(account)) {
            waiting.append(helps(account) ? session.record() : withoutHelp(session.record()));
            kept = true;
            lookForWorlds(account, session, left.value(QStringLiteral("files")).toObject());
        }
    }
    while (waiting.size() > kWaitingAtMost)
        waiting.removeFirst();
    if (kept)
        m_service->box().setNote(account, waitingNote(), waiting);
    m_service->box().setNote(account, openNote(), open.isEmpty() ? QJsonValue() : QJsonValue(open));
    // Ended while Portal was closed, or with it. However many did, they are one reason for a round.
    if (kept)
        m_later->gameEnded(account, false);
}

void PlayStats::lookForWorlds(const QString& account, const Session& session, const QJsonObject& files)
{
    const QString root = files.value(QStringLiteral("root")).toString();
    if (root.isEmpty())
        return;
    Running run;
    run.game = session.game;
    const int year = QDateTime::fromMSecsSinceEpoch(session.start).date().year();
    const QString instanceId = files.value(QStringLiteral("instance")).toString();
    m_later->reading(true);
    auto* reading = new QFutureWatcher<QJsonArray>(this);
    connect(reading, &QFutureWatcher<QJsonArray>::finished, this, [this, reading, run, account, year, instanceId] {
        reading->deleteLater();
        if (wanted(account))
            sendWorlds(reading->result(), run, account, year, instanceId, m_wall());
        m_later->reading(false);
    });
    reading->setFuture(QtConcurrent::run(leftBehind, root, account, session.start));
}

void PlayStats::forget()
{
    m_full = false;
    if (m_service->signedIn()) {
        for (const QString& note : { waitingNote(), worldsNote(), worldsSentNote(), crashesNote(), crashListNote() })
            m_service->box().setNote(m_service->id(), note, QJsonValue());
        m_later->forgetGames(m_service->id());
        m_ledger->forget(m_service->id());
        m_later->nudge();
    }
}

void PlayStats::fixTried(const QString& instanceId)
{
    PlayLedger::count(QStringLiteral("fix.run"));
    const QString account = m_service->id();
    if (!helps(account))
        return;
    QJsonObject crashes = m_service->box().note(account, crashesNote()).toObject();
    QJsonObject last = crashes.value(instanceId).toObject();
    if (last.isEmpty() || last.value(QStringLiteral("fix")).toBool())
        return;
    last.insert(QStringLiteral("fix"), true);
    crashes.insert(instanceId, last);
    m_service->box().setNote(account, crashesNote(), crashes);
}

void PlayStats::amend(const QString& account, const QString& id, const QJsonObject& found)
{
    const bool help = helps(account);
    if (help) {
        QJsonArray crashes = m_service->box().note(account, crashListNote()).toArray();
        for (qsizetype i = 0; i < crashes.size(); ++i) {
            QJsonObject one = crashes.at(i).toObject();
            if (one.value(QStringLiteral("id")).toString() != id)
                continue;
            const QJsonValue cause = found.value(QStringLiteral("crash")).toObject().value(QStringLiteral("cause"));
            if (cause.isString())
                one.insert(QStringLiteral("cause"), cause);
            if (found.contains(QStringLiteral("fixed")))
                one.insert(QStringLiteral("fixed"), found.value(QStringLiteral("fixed")));
            crashes.replace(i, one);
            m_service->box().setNote(account, crashListNote(), crashes);
            return;
        }
    }
    const QJsonObject fields = help ? found : withoutHelp(found);
    if (fields.isEmpty() || !wanted(account))
        return;
    QJsonArray waiting = m_service->box().note(account, waitingNote()).toArray();
    for (qsizetype i = 0; i < waiting.size(); ++i) {
        QJsonObject record = waiting.at(i).toObject();
        if (record.value(QStringLiteral("id")).toString() != id)
            continue;
        for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
            if (it.key() == QLatin1String("crash")) {
                QJsonObject crash = record.value(QStringLiteral("crash")).toObject();
                const QJsonObject more = it.value().toObject();
                for (auto part = more.constBegin(); part != more.constEnd(); ++part)
                    crash.insert(part.key(), part.value());
                record.insert(QStringLiteral("crash"), crash);
            } else {
                record.insert(it.key(), it.value());
            }
        }
        waiting.replace(i, record);
        m_service->box().setNote(account, waitingNote(), waiting);
        return;
    }
}

void PlayStats::stopped(const QString& instanceId, bool crashed, const QString& stoppedAt)
{
    const auto found = m_running.constFind(instanceId);
    if (found == m_running.constEnd())
        return;
    Running run = found.value();
    disconnect(run.lines);
    m_running.erase(found);
    // It ends the ordinary way: its mark is not needed any more.
    QJsonObject open = m_service->box().note(run.account, openNote()).toObject();
    if (open.contains(run.id) || open.contains(instanceId)) {
        open.remove(run.id);
        open.remove(instanceId);
        m_service->box().setNote(run.account, openNote(), open.isEmpty() ? QJsonValue() : QJsonValue(open));
    }
    if (QJsonObject starts = m_service->box().note(run.account, openStartsNote()).toObject(); starts.contains(run.startId)) {
        starts.remove(run.startId);
        m_service->box().setNote(run.account, openStartsNote(), starts.isEmpty() ? QJsonValue() : QJsonValue(starts));
    }
    // A start that never reached the game (it failed while downloading, or was cancelled) is not a session.
    // Another account was switched to while the game ran: the session waits for the one it was played as, without what
    // only helps make Portal better.
    const QString account = run.account;
    const bool year = wanted(account);
    const bool help = helps(account);
    if (!run.up && help && !stoppedAt.isEmpty()) {
        // What a start needs of this PC, not a download that broke off or somebody who changed their mind.
        const bool failed = QStringList{ QStringLiteral("java"), QStringLiteral("memory"), QStringLiteral("crash"), QStringLiteral("other") }.contains(stoppedAt);
        if (failed)
            countStart(run, QStringLiteral("failed"), 0);
        m_ledger->stoppedAt(account, stoppedAt);
        // Nobody got to play: told as soon as a crash is.
        if (failed)
            m_later->gameEnded(account, true);
    }
    if (!run.up || (!year && !help))
        return;

    // How long it ran is counted on a clock that only goes forward: setting the PC's clock mid-game changes nothing.
    const qint64 played = std::clamp<qint64>((run.asideAt >= 0 ? run.asideAt : m_clock()) - run.upAt, 0, kLongest);
    // The files of the session are looked for from here on, whatever happened to the clock.
    const qint64 wall = m_wall();
    qint64 since = run.start;
    // The PC's clock was changed while the game ran. The one it has now is taken for the right one, so the start moves by
    // as much as it was put forward or back. Files from before the change carry the old time and are still looked for.
    if (const qint64 moved = (wall - run.start) - (m_passed() - run.upPassed); std::abs(moved) > kClockSet) {
        since = std::min(run.start, run.start + moved);
        run.start = run.session.start = run.start + moved;
    }
    // Whatever happened, it did not begin after now.
    if (wall < run.start)
        since = run.start = run.session.start = wall - played;
    Session session = run.session;
    session.end = run.start + played;
    // When the PC slept in between, the session is shorter than the time that went by.
    const qint64 until = std::max(session.end, wall);
    // How it ended, from the process itself: the launcher stopping it is not a crash.
    if (run.exitKnown)
        session.ended = run.stoppedByLauncher ? QStringLiteral("killed")
                        : (run.crashExit || run.exitCode != 0) ? QStringLiteral("crashed")
                                                                : QStringLiteral("closed");
    else
        session.ended = crashed ? QStringLiteral("crashed") : QStringLiteral("closed");
    session.hasCode = run.exitKnown && session.crashed();
    session.code = run.exitCode;
    if (help)
        countStart(run, session.ended, played);

    // The crash before this one: fixed if "Fix it" was used since and this game did not crash.
    if (help) {
        QJsonObject crashes = m_service->box().note(account, crashesNote()).toObject();
        const QJsonObject before = crashes.value(instanceId).toObject();
        if (!before.isEmpty() && !session.crashed() && before.value(QStringLiteral("fix")).toBool())
            amend(account, before.value(QStringLiteral("id")).toString(), QJsonObject{ { QStringLiteral("fixed"), true } });
        if (session.crashed())
            crashes.insert(instanceId, QJsonObject{ { QStringLiteral("id"), run.id }, { QStringLiteral("fix"), false } });
        else
            crashes.remove(instanceId);
        m_service->box().setNote(account, crashesNote(), crashes.isEmpty() ? QJsonValue() : QJsonValue(crashes));
    }

    // Under five seconds is a start that did not happen, not a session.
    const bool kept = year && played >= 5000;
    // With no session to be in, a crash goes by itself: when and on what, never what was played.
    const bool alone = help && !year && played >= 5000 && session.crashed();
    if (alone) {
        const QJsonObject all = session.record();
        QJsonObject one{ { QStringLiteral("id"), run.id }, { QStringLiteral("at"), static_cast<double>(session.end) }, { QStringLiteral("offset"), session.offset } };
        for (const QString& key : { QStringLiteral("minecraft"), QStringLiteral("loader") })
            one.insert(key, all.value(key).toString().left(32));
        QJsonArray list = m_service->box().note(account, crashListNote()).toArray();
        list.append(one);
        while (list.size() > kCrashesAtOnce)
            list.removeFirst();
        m_service->box().setNote(account, crashListNote(), list);
    }
    if (kept) {
        QJsonArray waiting = m_service->box().note(account, waitingNote()).toArray();
        waiting.append(help ? session.record() : withoutHelp(session.record()));
        while (waiting.size() > kWaitingAtMost)
            waiting.removeFirst();
        m_service->box().setNote(account, waitingNote(), waiting);
    }
    // When a round comes says something too, and it must not say what is left out of it. Without a yes to helping, a
    // crash takes as long as any other game. Without the year, a game that was closed is in no hurry: its start goes, and
    // coming right after the end it would tell how long was played.
    const bool crash = help && session.crashed();
    if (kept || crash)
        m_later->gameEnded(account, crash);
    else
        m_later->nudge();
    if (!year && !help)
        return;

    // What the game itself counted in the worlds that were played, the screenshots taken and what a crash names,
    // as they stand now that the game is down. Reading them means opening files: not on the thread the window draws
    // on. The worlds are read only for the player the account is: another account's, or an offline name's, are
    // somebody else's numbers.
    const int began = QDateTime::fromMSecsSinceEpoch(run.start).date().year();
    const QString player = year && !run.launch.player.isEmpty() && plain(run.launch.player) == plain(account) ? account : QString();
    m_later->reading(true);
    auto* reading = new QFutureWatcher<Afterwards>(this);
    connect(reading, &QFutureWatcher<Afterwards>::finished, this, [this, reading, run, account, began, instanceId, kept, alone, played, until] {
        reading->deleteLater();
        const Afterwards found = reading->result();
        if (kept || alone) {
            QJsonObject more{ { QStringLiteral("shots"), std::min(found.shots, 100000) } };
            if (!found.cause.isEmpty())
                more.insert(QStringLiteral("crash"), QJsonObject{ { QStringLiteral("cause"), found.cause.left(80) } });
            amend(account, run.id, more);
        }
        if (helps(account)) {
            QJsonObject more;
            if (!found.kind.isEmpty())
                more.insert(QStringLiteral("crash"), found.kind);
            if (found.fps > 0) {
                more.insert(QStringLiteral("fps"), found.fps);
                more.insert(QStringLiteral("lowFps"), found.lowFps);
            }
            if (!more.isEmpty())
                m_ledger->amendStart(account, run.startId, more);
        }
        if (wanted(account)) {
            sendWorlds(found.worlds, run, account, began, instanceId, until);
            // Played on a server with the agent in: whether the game's own numbers came back. One without a public
            // name may be kept private, and then nothing is looked at.
            const bool onServer = std::any_of(run.session.joins.cbegin(), run.session.joins.cend(), [](const Join& one) { return one.kind == QLatin1String("server"); });
            const bool allNamed = std::none_of(run.session.joins.cbegin(), run.session.joins.cend(),
                                               [](const Join& one) { return one.kind == QLatin1String("server") && one.host.isEmpty(); });
            const bool counted = std::any_of(found.worlds.cbegin(), found.worlds.cend(),
                                             [](const QJsonValue& one) { return one.toObject().value(QStringLiteral("kind")).toString() == QLatin1String("server"); });
            if (run.launch.agent && onServer && (counted || (allNamed && played >= kServerCounted)) && helps(account))
                m_ledger->amendStart(account, run.startId, QJsonObject{ { QStringLiteral("server"), counted } });
        }
        m_later->reading(false);
    });
    reading->setFuture(QtConcurrent::run(lookAfterwards, run.root, run.launch.instanceFolder, player, since, until, session.crashed(), run.launch.modList));
}

void PlayStats::sendWorlds(const QJsonArray& worlds, const Running& run, const QString& account, int year, const QString& instanceId, qint64 end)
{
    if (worlds.isEmpty())
        return;
    // Kept here until the next round of what can wait. A world played again before then replaces its own reading.
    QJsonObject kept = m_service->box().note(account, worldsNote()).toObject();
    const QJsonObject sent = m_service->box().note(account, worldsSentNote()).toObject();
    bool changed = false;
    // A server's numbers are one count wherever they were read, so every instance that joins it has the same key: with
    // a key each, what one of them added would count again when the next one reads it. A launcher from before that gave
    // each instance its own: the first reading of the shared one names it (`from`), and the service, which knows whether
    // another PC moved it already, counts what came between the two once.
    // A world was known by the names of its instance and folder alone up to 2.3.0. Its seed is in the key now, and every
    // reading names the old one the same way: what this PC knows does not tell whether the service has the world under
    // it, from another PC or from a launcher that went back to 2.3.0. The service sees by the numbers which world is there.
    QJsonArray keyed;
    for (const auto& value : worlds) {
        QJsonObject world = value.toObject();
        const QString folder = world.value(QStringLiteral("folder")).toString();
        const QString own = worldKey(account, instanceId, folder);
        const bool shared = world.contains(QStringLiteral("kind"));
        const QString key = shared ? worldKey(account, QString(), folder) : worldKey(account, instanceId, folder, world.value(QStringLiteral("seed")).toString());
        if (shared && !sent.contains(key) && (sent.contains(own) || kept.contains(own)))
            world.insert(QStringLiteral("from"), own);
        if (!shared && key != own) {
            world.insert(QStringLiteral("from"), own);
            // A reading from before the update still waits: this one is newer, and takes over that the world is new. One of
            // last year goes first, so it names the old key too.
            if (!world.value(QStringLiteral("fresh")).toBool() && kept.contains(own) && !kept.contains(key)) {
                QJsonObject waits = kept.take(own).toObject();
                waits.insert(QStringLiteral("key"), key);
                waits.insert(QStringLiteral("from"), own);
                kept.insert(key, waits);
            }
        }
        world.insert(QStringLiteral("key"), key);
        keyed.append(world);
    }
    for (const auto& value : std::as_const(keyed)) {
        const QJsonObject world = value.toObject();
        const QString key = value.toObject().value(QStringLiteral("key")).toString();
        const QJsonObject before = sent.value(key).toObject();
        const double at = std::min(world.value(QStringLiteral("at")).toDouble(static_cast<double>(end)), static_cast<double>(end));
        // Newer numbers of the same server are waiting already. Ones from after now were read by a clock that was ahead.
        const double waits = kept.value(key).toObject().value(QStringLiteral("at")).toDouble();
        if (world.contains(QStringLiteral("kind")) && waits > at && waits <= static_cast<double>(m_wall() + kClockSet))
            continue;
        // Only the advancements the service does not have yet.
        const double had = before.value(QStringLiteral("a")).toDouble();
        QJsonObject advancements;
        const QJsonObject all = world.value(QStringLiteral("advancements")).toObject();
        for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
            if (it.value().toDouble() > had)
                advancements.insert(it.key(), it.value());
        }
        // More of them are new than have a newer time: the PC's clock was ahead when the last ones were earned. All of
        // them go, and the service knows which it has.
        const int earned = before.value(QStringLiteral("n")).toInt(-1);
        if (earned >= 0 && all.size() - earned > advancements.size())
            advancements = all;
        // Hours come from launcher sessions. World clocks can be imported or edited by mods.
        QJsonObject stats = world.value(QStringLiteral("stats")).toObject();
        const QString customKey = QStringLiteral("minecraft:custom");
        if (stats.contains(customKey)) {
            QJsonObject custom = stats.value(customKey).toObject();
            custom.remove(QStringLiteral("minecraft:play_time"));
            custom.remove(QStringLiteral("minecraft:play_one_minute"));
            stats.insert(customKey, custom);
        }
        QJsonObject entry{ { QStringLiteral("key"), key },
                           { QStringLiteral("year"), year },
                           { QStringLiteral("pack"), run.game.name.left(80) },
                           { QStringLiteral("fresh"), world.value(QStringLiteral("fresh")).toBool() || kept.value(key).toObject().value(QStringLiteral("fresh")).toBool() },
                           { QStringLiteral("at"), at },
                           { QStringLiteral("stats"), stats } };
        for (const QString& field : { QStringLiteral("mode"), QStringLiteral("hardcore"), QStringLiteral("kind"), QStringLiteral("host"), QStringLiteral("reader"),
                                      QStringLiteral("achievements") }) {
            if (world.contains(field))
                entry.insert(field, world.value(field));
        }
        if (!advancements.isEmpty())
            entry.insert(QStringLiteral("advancements"), advancements);
        entry.insert(QStringLiteral("earned"), static_cast<int>(all.size()));
        for (const QJsonObject& from : { world, kept.value(key).toObject() }) {
            if (from.contains(QStringLiteral("from")))
                entry.insert(QStringLiteral("from"), from.value(QStringLiteral("from")));
        }
        // Nothing new since the service last took this world: it does not go again.
        if (before.value(QStringLiteral("h")).toString() == worldPrint(entry) && advancements.isEmpty())
            continue;
        // The same for one the service has under its old key: it moves once there is something new in it.
        const QJsonObject old = sent.value(world.value(QStringLiteral("from")).toString()).toObject();
        if (changesKey(world) && before.isEmpty() && old.value(QStringLiteral("h")).toString() == worldPrint(entry) && old.value(QStringLiteral("n")).toInt(-1) == all.size() &&
            newestAdvancement(all) <= old.value(QStringLiteral("a")).toDouble())
            continue;
        // What waits is of last year: that year ends with it, and this one begins from there.
        const QJsonObject last = kept.value(key).toObject();
        if (const int lastYear = last.value(QStringLiteral("year")).toInt(); lastYear > 0 && lastYear < year)
            kept.insert(key + QLatin1Char('|') + QString::number(lastYear), last);
        kept.insert(key, entry);
        changed = true;
    }
    if (!changed)
        return;
    // A PC that has not reached the service in a long time keeps a few hundred worlds, not every world it ever played.
    while (kept.size() > kWaitingAtMost)
        kept.erase(kept.begin());
    m_service->box().setNote(account, worldsNote(), kept);
    m_later->nudge();
}

void PlayStats::addSections()
{
    Later::Section plays;
    plays.name = QStringLiteral("plays");
    plays.take = [this](const QString& account) -> QJsonValue {
        if (m_full || !wanted(account))
            return {};
        const QJsonArray all = sessionsWithoutPrivate(m_service->box().note(account, waitingNote()).toArray(), PrivateServers::Store::get());
        QJsonArray now;
        for (qsizetype i = 0; i < all.size() && i < kPlaysAtOnce; ++i)
            now.append(helps(account) && PlayLedger::told(m_service->box(), account) ? all.at(i) : QJsonValue(withoutHelp(all.at(i).toObject())));
        return now;
    };
    plays.done = [this](const QString& account, const QJsonValue& sent, const QJsonValue& answer) {
        const QJsonObject said = answer.toObject();
        if (Later::notNow(said.value(QStringLiteral("error")).toString()))
            return;
        // Each session the service did not take is named with a reason. Some mean "not now"; every other one is refused
        // for good and stops waiting like the taken ones.
        QSet<QString> later;
        for (const auto& value : said.value(QStringLiteral("rejected")).toArray()) {
            const QString why = value.toObject().value(QStringLiteral("why")).toString();
            if (Later::notNow(why))
                later.insert(value.toObject().value(QStringLiteral("id")).toString());
            m_full = m_full || why == QLatin1String("full");
        }
        QJsonArray left = m_service->box().note(account, waitingNote()).toArray();
        for (const auto& one : sent.toArray()) {
            const QString id = one.toObject().value(QStringLiteral("id")).toString();
            if (later.contains(id))
                continue;
            for (qsizetype i = 0; i < left.size(); ++i) {
                if (left.at(i).toObject().value(QStringLiteral("id")).toString() == id) {
                    left.removeAt(i);
                    break;
                }
            }
        }
        m_service->box().setNote(account, waitingNote(), left);
    };
    m_later->add(plays);

    Later::Section worlds;
    worlds.name = QStringLiteral("worlds");
    worlds.take = [this](const QString& account) -> QJsonValue {
        if (m_full || !wanted(account))
            return {};
        const QJsonObject waiting = m_service->box().note(account, worldsNote()).toObject();
        const QJsonObject kept = worldsWithoutPrivate(waiting, PrivateServers::Store::get());
        if (kept.size() != waiting.size())
            m_service->box().setNote(account, worldsNote(), kept);
        // A year of a world begins with what the year before ended with, so the older reading goes first, and with none
        // of the older ones the newer one waits too.
        QStringList names = kept.keys();
        const auto yearOf = [&kept](const QString& name) { return kept.value(name).toObject().value(QStringLiteral("year")).toInt(); };
        std::stable_sort(names.begin(), names.end(), [&yearOf](const QString& a, const QString& b) { return yearOf(a) < yearOf(b); });
        QSet<QString> heldBack;
        QJsonArray now;
        // The service takes 4 MB in one round; a world's numbers can be large, so a round carries up to 2 MB of them.
        // A world too big for what is left waits for the next round, and the smaller ones after it still go.
        qsizetype bytes = 0;
        for (const QString& name : std::as_const(names)) {
            if (now.size() >= kWorldsAtOnce)
                break;
            // One from a better reader goes only to a service that does not take what it newly names for new: it waits.
            const int reads = m_service->me().value(QStringLiteral("reads")).toInt();
            QJsonObject world = kept.value(name).toObject();
            const QString key = world.value(QStringLiteral("key")).toString();
            if (heldBack.contains(key))
                continue;
            if (world.contains(QStringLiteral("reader")) && reads < 2) {
                heldBack.insert(key);
                continue;
            }
            // A service from before 3 would take a move for a world that started over, when another PC's was under the
            // old key too, and count a world twice that goes on under it. Until then every world stays under that one.
            if (changesKey(world) && reads < 3)
                world = underOldKey(world);
            const qsizetype size = QJsonDocument(world).toJson(QJsonDocument::Compact).size();
            if (!now.isEmpty() && bytes + size > kWorldBytesAtOnce) {
                heldBack.insert(key);
                continue;
            }
            bytes += size;
            now.append(world);
        }
        return now;
    };
    worlds.done = [this](const QString& account, const QJsonValue& sent, const QJsonValue& answer) {
        const QJsonObject said = answer.toObject();
        const QString error = said.value(QStringLiteral("error")).toString();
        if (Later::notNow(error))
            return;
        QSet<QString> later;
        QSet<QString> refused;
        for (const auto& value : said.value(QStringLiteral("rejected")).toArray()) {
            const QJsonObject one = value.toObject();
            (Later::notNow(one.value(QStringLiteral("why")).toString()) ? later : refused).insert(one.value(QStringLiteral("key")).toString());
        }
        QJsonObject kept = m_service->box().note(account, worldsNote()).toObject();
        QJsonObject taken = m_service->box().note(account, worldsSentNote()).toObject();
        for (const auto& value : sent.toArray()) {
            const QJsonObject one = value.toObject();
            const QString key = one.value(QStringLiteral("key")).toString();
            if (later.contains(key))
                continue;
            // A world read again while the round was out keeps its newer reading for the next one.
            for (const QString& name : kept.keys()) {
                const QJsonObject waits = kept.value(name).toObject();
                if (waits == one || (changesKey(waits) && underOldKey(waits) == one))
                    kept.remove(name);
            }
            // What the service has of it now, so the next reading sends only what changed. Refused, alone or as a whole
            // (off, say): the service has nothing new.
            if (error.isEmpty() && !refused.contains(key)) {
                const double newest = std::max(taken.value(key).toObject().value(QStringLiteral("a")).toDouble(),
                                               newestAdvancement(one.value(QStringLiteral("advancements")).toObject()));
                taken.insert(key, QJsonObject{ { QStringLiteral("h"), worldPrint(one) }, { QStringLiteral("a"), newest }, { QStringLiteral("n"), one.value(QStringLiteral("earned")).toInt() } });
            }
        }
        while (taken.size() > kWorldsRemembered)
            taken.erase(taken.begin());
        m_service->box().setNote(account, worldsNote(), kept);
        m_service->box().setNote(account, worldsSentNote(), taken.isEmpty() ? QJsonValue() : QJsonValue(taken));
    };
    m_later->add(worlds);

    Later::Section crashes;
    crashes.name = QStringLiteral("crashes");
    crashes.take = [this](const QString& account) -> QJsonValue { return helps(account) && PlayLedger::told(m_service->box(), account) ? m_service->box().note(account, crashListNote()) : QJsonValue(); };
    crashes.done = [this](const QString& account, const QJsonValue& sent, const QJsonValue& answer) {
        const QJsonObject said = answer.toObject();
        if (Later::notNow(said.value(QStringLiteral("error")).toString()))
            return;
        QSet<QString> gone;
        for (const auto& one : sent.toArray())
            gone.insert(one.toObject().value(QStringLiteral("id")).toString());
        for (const auto& value : said.value(QStringLiteral("rejected")).toArray()) {
            if (Later::notNow(value.toObject().value(QStringLiteral("why")).toString()))
                gone.remove(value.toObject().value(QStringLiteral("id")).toString());
        }
        QJsonArray left;
        for (const auto& one : m_service->box().note(account, crashListNote()).toArray()) {
            if (!gone.contains(one.toObject().value(QStringLiteral("id")).toString()))
                left.append(one);
        }
        m_service->box().setNote(account, crashListNote(), left.isEmpty() ? QJsonValue() : QJsonValue(left));
    };
    m_later->add(crashes);
}

}  // namespace PortalAccount
