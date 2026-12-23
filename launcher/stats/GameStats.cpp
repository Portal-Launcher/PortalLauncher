// SPDX-License-Identifier: GPL-3.0-only
#include "GameStats.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <memory>

#include "archive/ArchiveReader.h"
#include "minecraft/World.h"
#include "minecraft/WorldFiles.h"
#include "portalaccount/OldStats.h"
#include "portalaccount/PlayStats.h"

namespace Portal::GameStats {

namespace {

const QString kCustom = QStringLiteral("minecraft:custom");
const QString kPlayTime = QStringLiteral("minecraft:play_time");
// Its name before 1.17.
const QString kPlayTimeBefore = QStringLiteral("minecraft:play_one_minute");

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

QString stamp(const QFileInfo& file)
{
    if (!file.exists())
        return file.fileName() + QStringLiteral(":-");
    return QStringLiteral("%1:%2:%3").arg(file.fileName()).arg(file.size()).arg(file.lastModified().toMSecsSinceEpoch());
}

// The biggest `kept` of a list of counts, biggest first; ties by id, so the same counts always give the same order.
QList<Count> biggest(const QHash<QString, double>& counts, int kept)
{
    QList<Count> all;
    all.reserve(counts.size());
    for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
        if (it.value() > 0)
            all.append({ it.key(), it.value() });
    }
    const auto order = [](const Count& a, const Count& b) { return a.n != b.n ? a.n > b.n : a.id < b.id; };
    if (kept >= 0 && all.size() > kept) {
        std::partial_sort(all.begin(), all.begin() + kept, all.end(), order);
        all.resize(kept);
    } else {
        std::sort(all.begin(), all.end(), order);
    }
    return all;
}

// The short kind of a modern category: "minecraft:mined" is "mined". A mod's own category keeps its namespace.
QString shortKind(const QString& category)
{
    return category.startsWith(QLatin1String("minecraft:")) ? category.mid(10) : category;
}

// Things used that are not placed: tools, weapons, armour, food, potions and the like.
bool notABlock(const QString& name)
{
    static const QStringList endings{
        QStringLiteral("_pickaxe"),  QStringLiteral("_axe"),        QStringLiteral("_shovel"),      QStringLiteral("_hoe"),
        QStringLiteral("_sword"),    QStringLiteral("_helmet"),     QStringLiteral("_chestplate"),  QStringLiteral("_leggings"),
        QStringLiteral("_boots"),    QStringLiteral("_boat"),       QStringLiteral("_raft"),        QStringLiteral("_minecart"),
        QStringLiteral("_bucket"),   QStringLiteral("_spawn_egg"),  QStringLiteral("_horse_armor"), QStringLiteral("_smithing_template"),
        QStringLiteral("_pottery_sherd"), QStringLiteral("_banner_pattern"), QStringLiteral("_dye"), QStringLiteral("_stew"),
        QStringLiteral("_soup"),     QStringLiteral("_potion"),     QStringLiteral("_arrow"),       QStringLiteral("_on_a_stick"),
        QStringLiteral("_bundle"),   QStringLiteral("_harness"),
    };
    static const QSet<QString> names{
        QStringLiteral("bow"),          QStringLiteral("crossbow"),        QStringLiteral("trident"),       QStringLiteral("shield"),
        QStringLiteral("fishing_rod"),  QStringLiteral("flint_and_steel"), QStringLiteral("shears"),        QStringLiteral("elytra"),
        QStringLiteral("totem_of_undying"), QStringLiteral("ender_pearl"), QStringLiteral("ender_eye"),     QStringLiteral("snowball"),
        QStringLiteral("egg"),          QStringLiteral("experience_bottle"), QStringLiteral("firework_rocket"), QStringLiteral("potion"),
        QStringLiteral("honey_bottle"), QStringLiteral("bone_meal"),       QStringLiteral("name_tag"),      QStringLiteral("lead"),
        QStringLiteral("saddle"),       QStringLiteral("spyglass"),        QStringLiteral("goat_horn"),     QStringLiteral("brush"),
        QStringLiteral("mace"),         QStringLiteral("wind_charge"),     QStringLiteral("bundle"),        QStringLiteral("compass"),
        QStringLiteral("recovery_compass"), QStringLiteral("clock"),       QStringLiteral("map"),           QStringLiteral("filled_map"),
        QStringLiteral("writable_book"), QStringLiteral("written_book"),   QStringLiteral("book"),          QStringLiteral("enchanted_book"),
        QStringLiteral("bowl"),         QStringLiteral("glass_bottle"),    QStringLiteral("arrow"),         QStringLiteral("fire_charge"),
        QStringLiteral("apple"),        QStringLiteral("golden_apple"),    QStringLiteral("enchanted_golden_apple"), QStringLiteral("bread"),
        QStringLiteral("cookie"),       QStringLiteral("pumpkin_pie"),     QStringLiteral("melon_slice"),   QStringLiteral("baked_potato"),
        QStringLiteral("poisonous_potato"), QStringLiteral("golden_carrot"), QStringLiteral("dried_kelp"),  QStringLiteral("rotten_flesh"),
        QStringLiteral("spider_eye"),   QStringLiteral("chorus_fruit"),    QStringLiteral("beef"),          QStringLiteral("cooked_beef"),
        QStringLiteral("porkchop"),     QStringLiteral("cooked_porkchop"), QStringLiteral("chicken"),       QStringLiteral("cooked_chicken"),
        QStringLiteral("mutton"),       QStringLiteral("cooked_mutton"),   QStringLiteral("rabbit"),        QStringLiteral("cooked_rabbit"),
        QStringLiteral("cod"),          QStringLiteral("cooked_cod"),      QStringLiteral("salmon"),        QStringLiteral("cooked_salmon"),
        QStringLiteral("tropical_fish"), QStringLiteral("pufferfish"),     QStringLiteral("carrot_on_a_stick"), QStringLiteral("debug_stick"),
        QStringLiteral("knowledge_book"), QStringLiteral("ominous_bottle"), QStringLiteral("trial_key"),    QStringLiteral("ominous_trial_key"),
    };
    if (names.contains(name))
        return true;
    if (name.startsWith(QLatin1String("music_disc_")))
        return true;
    return std::any_of(endings.cbegin(), endings.cend(), [&name](const QString& end) { return name.endsWith(end); });
}

}  // namespace

QStringList kinds()
{
    return { QStringLiteral("mined"),  QStringLiteral("placed"),    QStringLiteral("crafted"), QStringLiteral("used"),
             QStringLiteral("broken"), QStringLiteral("picked_up"), QStringLiteral("dropped"), QStringLiteral("killed"),
             QStringLiteral("killed_by") };
}

std::optional<QJsonObject> readObject(const QString& path, bool* tooBig)
{
    if (tooBig)
        *tooBig = false;
    QFile file(path);
    if (!file.exists())
        return std::nullopt;
    if (file.size() > kFileAtMost) {
        if (tooBig)
            *tooBig = true;
        return std::nullopt;
    }
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return std::nullopt;
    return document.object();
}

QJsonObject modernOf(const QJsonObject& file, bool* ok, const QString& levelDat)
{
    if (ok)
        *ok = true;
    const QJsonValue stats = file.value(QStringLiteral("stats"));
    if (stats.isObject())
        return stats.toObject();
    if (!stats.isUndefined()) {
        if (ok)
            *ok = false;
        return {};
    }
    // Before 1.13 the file is one flat list: "stat.<kind>.<id>": count. An object with nothing of the kind is not one.
    bool flat = file.isEmpty();
    for (auto it = file.constBegin(); !flat && it != file.constEnd(); ++it)
        flat = it.key().startsWith(QLatin1String("stat.")) || it.key().startsWith(QLatin1String("achievement."));
    if (!flat) {
        if (ok)
            *ok = false;
        return {};
    }
    return PortalAccount::modernStats(file, PortalAccount::OldStats::idsFor(file, levelDat));
}

void add(Tally& tally, const QJsonObject& modern)
{
    for (auto kind = modern.constBegin(); kind != modern.constEnd(); ++kind) {
        if (!kind.value().isObject())
            continue;
        const QJsonObject items = kind.value().toObject();
        QHash<QString, double>& into = tally[kind.key()];
        into.reserve(into.size() + items.size());
        for (auto item = items.constBegin(); item != items.constEnd(); ++item) {
            const double n = item.value().toDouble();
            if (item.value().isDouble() && n > 0)
                into[item.key()] += n;
        }
    }
}

bool placeable(const QString& id, const QHash<QString, double>& mined)
{
    const qsizetype colon = id.indexOf(QLatin1Char(':'));
    const QString space = colon > 0 ? id.left(colon) : QStringLiteral("minecraft");
    if (space != QLatin1String("minecraft"))
        return mined.value(id) > 0;
    return !notABlock(colon > 0 ? id.mid(colon + 1) : id);
}

void settle(Place& place, const Tally& tally, int kept)
{
    place.totals.clear();
    place.top.clear();
    place.custom.clear();
    place.entries = 0;
    const QHash<QString, double> mined = tally.value(QStringLiteral("minecraft:mined"));
    for (auto kind = tally.constBegin(); kind != tally.constEnd(); ++kind) {
        place.entries += static_cast<int>(kind.value().size());
        if (kind.key() == kCustom || kind.key().endsWith(QLatin1String(":custom"))) {
            for (auto it = kind.value().constBegin(); it != kind.value().constEnd(); ++it)
                place.custom[it.key()] += it.value();
            continue;
        }
        const QString name = shortKind(kind.key());
        double total = 0;
        for (auto it = kind.value().constBegin(); it != kind.value().constEnd(); ++it)
            total += it.value();
        place.totals.insert(name, total);
        place.top.insert(name, biggest(kind.value(), kept));
    }
    // The blocks among the things used: what was placed.
    QHash<QString, double> placed;
    const QHash<QString, double> used = tally.value(QStringLiteral("minecraft:used"));
    double total = 0;
    for (auto it = used.constBegin(); it != used.constEnd(); ++it) {
        if (placeable(it.key(), mined)) {
            placed.insert(it.key(), it.value());
            total += it.value();
        }
    }
    place.totals.insert(QStringLiteral("placed"), total);
    place.top.insert(QStringLiteral("placed"), biggest(placed, kept));
}

QList<Advancement> mergeAdvancements(const QList<QJsonObject>& lists)
{
    QHash<QString, qint64> earliest;
    for (const QJsonObject& list : lists) {
        for (auto it = list.constBegin(); it != list.constEnd(); ++it) {
            const qint64 at = static_cast<qint64>(it.value().toDouble());
            if (at <= 0 || it.key().section(QLatin1Char(':'), -1).startsWith(QLatin1String("recipes/")))
                continue;
            const auto there = earliest.constFind(it.key());
            if (there == earliest.constEnd() || at < there.value())
                earliest.insert(it.key(), at);
        }
    }
    QList<Advancement> out;
    out.reserve(earliest.size());
    for (auto it = earliest.constBegin(); it != earliest.constEnd(); ++it)
        out.append({ it.key(), it.value() });
    std::sort(out.begin(), out.end(), [](const Advancement& a, const Advancement& b) { return a.at != b.at ? a.at > b.at : a.id < b.id; });
    return out;
}

QString worldSignature(const QString& worldDir, const QStringList& uuids)
{
    const QDir dir(worldDir);
    QStringList parts{ stamp(QFileInfo(dir.filePath(QStringLiteral("level.dat")))) };
    for (const QString& uuid : uuids) {
        parts.append(stamp(QFileInfo(WorldFiles::stats(worldDir, uuid))));
        parts.append(stamp(QFileInfo(WorldFiles::advancements(worldDir, uuid))));
    }
    return parts.join(QLatin1Char('|'));
}

Place readWorld(const QString& worldDir, const QStringList& uuids, const Place* cached, int kept)
{
    const QString signature = worldSignature(worldDir, uuids);
    if (cached && cached->signature == signature)
        return *cached;

    const QFileInfo info(worldDir);
    const QDir dir(worldDir);
    Place place;
    place.kind = QStringLiteral("world");
    place.folder = info.fileName();
    place.key = QStringLiteral("world/") + place.folder;
    place.signature = signature;
    place.name = place.folder;

    if (QFileInfo::exists(dir.filePath(QStringLiteral("level.dat")))) {
        World level(info);
        level.loadMetadata();
        if (level.isValid()) {
            if (!level.name().trimmed().isEmpty())
                place.name = level.name();
            place.mode = modeName(level.gameType());
            place.hardcore = level.hardcore();
            place.seed = level.seed();
            if (level.lastPlayed().isValid())
                place.lastPlayed = level.lastPlayed().toMSecsSinceEpoch();
        }
    }
    const QString icon = dir.filePath(QStringLiteral("icon.png"));
    if (QFileInfo::exists(icon))
        place.icon = icon;

    Tally tally;
    QList<QJsonObject> done;
    bool counted = false;
    for (const QString& uuid : uuids) {
        const QString statsPath = WorldFiles::stats(worldDir, uuid);
        if (QFileInfo::exists(statsPath)) {
            bool tooBig = false;
            const std::optional<QJsonObject> file = readObject(statsPath, &tooBig);
            bool ok = file.has_value();
            const QJsonObject modern = ok ? modernOf(*file, &ok, QDir(worldDir).filePath(QStringLiteral("level.dat"))) : QJsonObject();
            if (!ok) {
                // Nothing half: a place that cannot be read whole says so, and keeps what it is.
                place.state = tooBig ? QStringLiteral("tooBig") : QStringLiteral("unreadable");
                return place;
            }
            add(tally, modern);
            counted = true;
        }
        const QString advancementsPath = WorldFiles::advancements(worldDir, uuid);
        if (QFileInfo::exists(advancementsPath)) {
            bool tooBig = false;
            const std::optional<QJsonObject> file = readObject(advancementsPath, &tooBig);
            bool ok = false;
            const QJsonObject list = file ? PortalAccount::advancementsDone(*file, &ok) : QJsonObject();
            if (!ok) {
                place.state = tooBig ? QStringLiteral("tooBig") : QStringLiteral("unreadable");
                return place;
            }
            done.append(list);
            counted = true;
        }
    }
    settle(place, tally, kept);
    place.advancements = mergeAdvancements(done);
    place.state = counted ? QStringLiteral("ok") : QStringLiteral("none");
    return place;
}

QList<Place> readServers(const QString& gameRoot, const QStringList& uuids, const QHash<QString, Place>& cached, int kept)
{
    QList<Place> out;
    QSet<QString> players;
    for (const QString& uuid : uuids)
        players.insert(QString(uuid).remove(QLatin1Char('-')).toLower());
    if (players.isEmpty())
        return out;
    // The file alone does not say whether it was read for the players of now, or by a launcher that reads less of it (the
    // lifetime record keeps signatures over an update). Counted up when more of a file is read: 2 is the old names.
    QStringList sorted = players.values();
    sorted.sort();
    const QString readAs = QStringLiteral("|2|") + sorted.join(QLatin1Char(','));
    const QDir folder(QDir(gameRoot).filePath(QStringLiteral(".portal/stats")));
    static const QRegularExpression named(QStringLiteral("^(server|realms)-([A-Za-z0-9_-]{1,64})\\.json$"));
    for (const QFileInfo& file : folder.entryInfoList({ QStringLiteral("*.json") }, QDir::Files, QDir::Name)) {
        const auto parts = named.match(file.fileName());
        if (!parts.hasMatch())
            continue;
        const QString key = parts.captured(1) + QLatin1Char('/') + parts.captured(2);
        const QString signature = stamp(file) + readAs;
        const auto there = cached.constFind(key);
        if (there != cached.constEnd() && there->signature == signature) {
            out.append(there.value());
            continue;
        }
        Place place;
        place.kind = parts.captured(1);
        place.folder = parts.captured(2);
        place.key = key;
        place.signature = signature;
        place.lastPlayed = file.lastModified().toMSecsSinceEpoch();

        bool tooBig = false;
        const std::optional<QJsonObject> read = readObject(file.filePath(), &tooBig);
        if (!read) {
            place.state = tooBig ? QStringLiteral("tooBig") : QStringLiteral("unreadable");
            out.append(place);
            continue;
        }
        const QJsonObject& kept_ = *read;
        // Another player's file is somebody else's numbers: not shown here at all.
        const QString who = kept_.value(QStringLiteral("uuid")).toString().remove(QLatin1Char('-')).toLower();
        if (!players.contains(who))
            continue;
        if (kept_.value(QStringLiteral("v")).toInt() != 1 || kept_.value(QStringLiteral("kind")).toString() != place.kind ||
            !kept_.value(QStringLiteral("stats")).isObject()) {
            place.state = QStringLiteral("unreadable");
            out.append(place);
            continue;
        }
        if (place.kind == QLatin1String("server"))
            place.name = PortalAccount::publicName(kept_.value(QStringLiteral("host")).toString());
        const double at = kept_.value(QStringLiteral("at")).toDouble();
        if (at > 0)
            place.lastPlayed = static_cast<qint64>(at);
        Tally tally;
        add(tally, PortalAccount::agentStats(kept_));
        settle(place, tally, kept);
        place.advancements = mergeAdvancements({ kept_.value(QStringLiteral("advancements")).toObject() });
        place.state = QStringLiteral("ok");
        out.append(place);
    }
    return out;
}

QList<Place> readGame(const QString& gameRoot, const QStringList& uuids, const QHash<QString, Place>& cached, int kept)
{
    QList<Place> out;
    const QDir saves(QDir(gameRoot).filePath(QStringLiteral("saves")));
    for (const QFileInfo& world : saves.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (!QFileInfo::exists(QDir(world.filePath()).filePath(QStringLiteral("level.dat"))))
            continue;
        const auto there = cached.constFind(QStringLiteral("world/") + world.fileName());
        out.append(readWorld(world.filePath(), uuids, there != cached.constEnd() ? &there.value() : nullptr, kept));
    }
    out.append(readServers(gameRoot, uuids, cached, kept));
    return out;
}

Place sum(const QList<const Place*>& places, int kept)
{
    Place out;
    out.kind = QStringLiteral("all");
    out.state = QStringLiteral("none");
    QHash<QString, QHash<QString, double>> lists;
    for (const Place* place : places) {
        if (!place || place->state != QLatin1String("ok"))
            continue;
        out.state = QStringLiteral("ok");
        out.entries += place->entries;
        for (auto it = place->totals.constBegin(); it != place->totals.constEnd(); ++it)
            out.totals[it.key()] += it.value();
        for (auto it = place->custom.constBegin(); it != place->custom.constEnd(); ++it) {
            if (it.key() != kPlayTimeBefore)
                out.custom[it.key()] += it.value();
            else if (!place->custom.contains(kPlayTime))
                out.custom[kPlayTime] += it.value();
        }
        for (auto kind = place->top.constBegin(); kind != place->top.constEnd(); ++kind) {
            QHash<QString, double>& into = lists[kind.key()];
            for (const Count& count : kind.value())
                into[count.id] += count.n;
        }
        out.advancements.append(place->advancements);
        out.lastPlayed = std::max(out.lastPlayed, place->lastPlayed);
    }
    for (auto kind = lists.constBegin(); kind != lists.constEnd(); ++kind)
        out.top.insert(kind.key(), biggest(kind.value(), kept));
    std::stable_sort(out.advancements.begin(), out.advancements.end(),
                     [](const Advancement& a, const Advancement& b) { return a.at != b.at ? a.at > b.at : a.id < b.id; });
    return out;
}

double playedSeconds(const QHash<QString, double>& custom)
{
    const double ticks = custom.value(kPlayTime, custom.value(kPlayTimeBefore));
    return ticks / 20.0;
}

QList<Count> distances(const QHash<QString, double>& custom)
{
    QHash<QString, double> ways;
    for (auto it = custom.constBegin(); it != custom.constEnd(); ++it) {
        const QString& id = it.key();
        if (!id.endsWith(QLatin1String("_one_cm")) || it.value() <= 0)
            continue;
        QString way = id.section(QLatin1Char(':'), -1);
        way.chop(7);
        if (way == QLatin1String("fall"))
            continue;
        // A mod's way of moving keeps its namespace, so it is never taken for one of the game's own.
        if (spaceOf(id) != QLatin1String("minecraft"))
            way = spaceOf(id) + QLatin1Char(':') + way;
        ways[way] += it.value();
    }
    return biggest(ways, -1);
}

Names namesFromLang(const QByteArray& json)
{
    Names out;
    const QJsonObject all = QJsonDocument::fromJson(json).object();
    static const QStringList kept{ QStringLiteral("block."), QStringLiteral("item."), QStringLiteral("entity.") };
    for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
        const QString& key = it.key();
        const bool title = key.startsWith(QLatin1String("advancements.")) && (key.endsWith(QLatin1String(".title")) || key.endsWith(QLatin1String(".description")));
        // Only a thing's own name: "block.minecraft.stone", not "block.minecraft.bed.occupied".
        const bool thing = std::any_of(kept.cbegin(), kept.cend(), [&key](const QString& p) { return key.startsWith(p); }) && key.count(QLatin1Char('.')) == 2;
        if ((title || thing) && it.value().isString())
            out.insert(key, it.value().toString());
    }
    return out;
}

std::shared_ptr<const Names> gameNames(const QString& clientJar)
{
    // A few versions at most: each is a few thousand short strings.
    constexpr int kVersionsKept = 4;
    static QMutex lock;
    static QList<QPair<QString, std::shared_ptr<const Names>>> kept;

    static const auto none = std::make_shared<const Names>();
    const QFileInfo file(clientJar);
    if (clientJar.isEmpty() || !file.isFile())
        return none;
    const QString key = file.absoluteFilePath() + QLatin1Char('\n') + QString::number(file.size()) + QLatin1Char('\n') +
                        QString::number(file.lastModified().toMSecsSinceEpoch());
    {
        const QMutexLocker locked(&lock);
        for (qsizetype i = 0; i < kept.size(); ++i) {
            if (kept.at(i).first == key) {
                kept.move(i, 0);
                return kept.first().second;
            }
        }
    }
    MMCZip::ArchiveReader jar(file.absoluteFilePath());
    jar.takeWhatIsThere();
    const auto lang = jar.readFile(QStringLiteral("assets/minecraft/lang/en_us.json"));
    auto names = std::make_shared<const Names>(lang ? namesFromLang(lang.value()) : Names());
    const QMutexLocker locked(&lock);
    kept.prepend({ key, names });
    while (kept.size() > kVersionsKept)
        kept.removeLast();
    return names;
}

QString nameIn(const Names& names, const QString& id, const QString& kind)
{
    if (names.isEmpty())
        return {};
    const QString space = spaceOf(id);
    const QString path = id.section(QLatin1Char(':'), -1);
    if (kind == QLatin1String("advancement") || kind == QLatin1String("advancementAbout")) {
        const QString end = kind == QLatin1String("advancement") ? QStringLiteral(".title") : QStringLiteral(".description");
        return names.value(QStringLiteral("advancements.") + QString(path).replace(QLatin1Char('/'), QLatin1Char('.')) + end);
    }
    if (kind == QLatin1String("killed") || kind == QLatin1String("killed_by"))
        return names.value(QStringLiteral("entity.") + space + QLatin1Char('.') + path);
    const QString block = names.value(QStringLiteral("block.") + space + QLatin1Char('.') + path);
    return block.isEmpty() ? names.value(QStringLiteral("item.") + space + QLatin1Char('.') + path) : block;
}

QString nameOf(const Names* names, const QString& id, const QString& kind)
{
    const QString game = names ? nameIn(*names, id, kind) : QString();
    return game.isEmpty() ? readableName(id) : game;
}

QString spaceOf(const QString& id)
{
    const qsizetype colon = id.indexOf(QLatin1Char(':'));
    return colon > 0 ? id.left(colon) : QStringLiteral("minecraft");
}

QString readableName(const QString& id)
{
    QString name = id.section(QLatin1Char(':'), -1);
    // An advancement's path: the last part is what was done.
    name = name.section(QLatin1Char('/'), -1);
    name.replace(QLatin1Char('_'), QLatin1Char(' '));
    name.replace(QLatin1Char('.'), QLatin1Char(' '));
    name = name.simplified();
    if (name.isEmpty())
        return id;
    // Words that are written in capitals, as the game writes them.
    static const QSet<QString> capitals{ QStringLiteral("tnt"), QStringLiteral("xp"), QStringLiteral("ae2"), QStringLiteral("me"), QStringLiteral("rf"), QStringLiteral("fe") };
    QStringList words = name.split(QLatin1Char(' '));
    for (QString& word : words) {
        if (capitals.contains(word.toLower()))
            word = word.toUpper();
    }
    name = words.join(QLatin1Char(' '));
    name[0] = name.at(0).toUpper();
    return name;
}

QString advancementGroup(const QString& id)
{
    const QString path = id.section(QLatin1Char(':'), -1);
    if (path.contains(QLatin1Char('/')))
        return path.section(QLatin1Char('/'), 0, 0);
    return spaceOf(id);
}

bool rootAdvancement(const QString& id)
{
    return id.section(QLatin1Char(':'), -1).section(QLatin1Char('/'), -1) == QLatin1String("root");
}

QString dashedUuid(const QString& id)
{
    QString plain = QString(id).remove(QLatin1Char('-')).remove(QLatin1Char('{')).remove(QLatin1Char('}')).toLower();
    if (plain.size() != 32)
        return {};
    const QUuid uuid = QUuid::fromString(plain.insert(8, QLatin1Char('-')).insert(13, QLatin1Char('-')).insert(18, QLatin1Char('-')).insert(23, QLatin1Char('-')));
    return uuid.isNull() ? QString() : uuid.toString(QUuid::WithoutBraces);
}

}  // namespace Portal::GameStats
