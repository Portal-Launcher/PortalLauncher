// SPDX-License-Identifier: GPL-3.0-only
#include "OldStats.h"

#include <QFile>
#include <QRegularExpression>

#include <io/stream_reader.h>
#include <tag_compound.h>
#include <tag_list.h>
#include <tag_primitive.h>
#include <tag_string.h>

#include <algorithm>
#include <sstream>

#include "GZip.h"

namespace PortalAccount::OldStats {

namespace {

// Written out of the 1.7.10 game itself, in the order of their numbers; "-" is a number it does not use.
constexpr const char* kFrom0 =
    "air stone grass dirt cobblestone planks sapling bedrock flowing_water water flowing_lava lava sand gravel "
    "gold_ore iron_ore coal_ore log leaves sponge glass lapis_ore lapis_block dispenser sandstone noteblock bed "
    "golden_rail detector_rail sticky_piston web tallgrass deadbush piston piston_head wool piston_extension "
    "yellow_flower red_flower brown_mushroom red_mushroom gold_block iron_block double_stone_slab stone_slab "
    "brick_block tnt bookshelf mossy_cobblestone obsidian torch fire mob_spawner oak_stairs chest redstone_wire "
    "diamond_ore diamond_block crafting_table wheat farmland furnace lit_furnace standing_sign wooden_door "
    "ladder rail stone_stairs wall_sign lever stone_pressure_plate iron_door wooden_pressure_plate redstone_ore "
    "lit_redstone_ore unlit_redstone_torch redstone_torch stone_button snow_layer ice snow cactus clay reeds "
    "jukebox fence pumpkin netherrack soul_sand glowstone portal lit_pumpkin cake unpowered_repeater "
    "powered_repeater stained_glass trapdoor monster_egg stonebrick brown_mushroom_block red_mushroom_block "
    "iron_bars glass_pane melon_block pumpkin_stem melon_stem vine fence_gate brick_stairs stone_brick_stairs "
    "mycelium waterlily nether_brick nether_brick_fence nether_brick_stairs nether_wart enchanting_table "
    "brewing_stand cauldron end_portal end_portal_frame end_stone dragon_egg redstone_lamp lit_redstone_lamp "
    "double_wooden_slab wooden_slab cocoa sandstone_stairs emerald_ore ender_chest tripwire_hook tripwire "
    "emerald_block spruce_stairs birch_stairs jungle_stairs command_block beacon cobblestone_wall flower_pot "
    "carrots potatoes wooden_button skull anvil trapped_chest light_weighted_pressure_plate "
    "heavy_weighted_pressure_plate unpowered_comparator powered_comparator daylight_detector redstone_block "
    "quartz_ore hopper quartz_block quartz_stairs activator_rail dropper stained_hardened_clay "
    "stained_glass_pane leaves2 log2 acacia_stairs dark_oak_stairs - - - - - hay_block carpet hardened_clay "
    "coal_block packed_ice double_plant";
constexpr const char* kFrom256 =
    "iron_shovel iron_pickaxe iron_axe flint_and_steel apple bow arrow coal diamond iron_ingot gold_ingot "
    "iron_sword wooden_sword wooden_shovel wooden_pickaxe wooden_axe stone_sword stone_shovel stone_pickaxe "
    "stone_axe diamond_sword diamond_shovel diamond_pickaxe diamond_axe stick bowl mushroom_stew golden_sword "
    "golden_shovel golden_pickaxe golden_axe string feather gunpowder wooden_hoe stone_hoe iron_hoe diamond_hoe "
    "golden_hoe wheat_seeds wheat bread leather_helmet leather_chestplate leather_leggings leather_boots "
    "chainmail_helmet chainmail_chestplate chainmail_leggings chainmail_boots iron_helmet iron_chestplate "
    "iron_leggings iron_boots diamond_helmet diamond_chestplate diamond_leggings diamond_boots golden_helmet "
    "golden_chestplate golden_leggings golden_boots flint porkchop cooked_porkchop painting golden_apple sign "
    "wooden_door bucket water_bucket lava_bucket minecart saddle iron_door redstone snowball boat leather "
    "milk_bucket brick clay_ball reeds paper book slime_ball chest_minecart furnace_minecart egg compass "
    "fishing_rod clock glowstone_dust fish cooked_fished dye bone sugar cake bed repeater cookie filled_map "
    "shears melon pumpkin_seeds melon_seeds beef cooked_beef chicken cooked_chicken rotten_flesh ender_pearl "
    "blaze_rod ghast_tear gold_nugget nether_wart potion glass_bottle spider_eye fermented_spider_eye "
    "blaze_powder magma_cream brewing_stand cauldron ender_eye speckled_melon spawn_egg experience_bottle "
    "fire_charge writable_book written_book emerald item_frame flower_pot carrot potato baked_potato "
    "poisonous_potato map golden_carrot skull carrot_on_a_stick nether_star pumpkin_pie fireworks "
    "firework_charge enchanted_book comparator netherbrick quartz tnt_minecart hopper_minecart - - - - - - - - "
    "iron_horse_armor golden_horse_armor diamond_horse_armor lead name_tag command_block_minecart";
constexpr const char* kFrom2256 =
    "record_13 record_cat record_blocks record_chirp record_far record_mall record_mellohi record_stal "
    "record_strad record_ward record_11 record_wait";

// A level.dat with a great many mods is a few MB at most.
constexpr qint64 kLevelAtMost = 16 * 1024 * 1024;
constexpr size_t kIdsAtMost = 65536;

}  // namespace

const QHash<int, QString>& gameIds()
{
    static const QHash<int, QString> ids = [] {
        QHash<int, QString> out;
        for (const auto& [from, names] : { std::pair{ 0, kFrom0 }, std::pair{ 256, kFrom256 }, std::pair{ 2256, kFrom2256 } }) {
            int id = from;
            for (const QString& name : QString::fromLatin1(names).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                if (name != QLatin1String("-"))
                    out.insert(id, QStringLiteral("minecraft:") + name);
                ++id;
            }
        }
        return out;
    }();
    return ids;
}

QHash<int, QString> idsOfWorld(const QString& levelDat)
{
    QHash<int, QString> out = gameIds();
    QFile file(levelDat);
    if (file.size() > kLevelAtMost || !file.open(QIODevice::ReadOnly))
        return out;
    QByteArray plain;
    if (!GZip::unzip(file.readAll(), plain))
        return out;
    try {
        std::istringstream stream(std::string(plain.constData(), static_cast<size_t>(plain.size())));
        const auto level = nbt::io::read_compound(stream);
        nbt::tag_compound& root = *level.second;
        if (!root.has_key("FML", nbt::tag_type::Compound))
            return out;
        nbt::tag_compound& fml = root.at("FML").as<nbt::tag_compound>();
        if (!fml.has_key("ItemData", nbt::tag_type::List))
            return out;
        nbt::tag_list& items = fml.at("ItemData").as<nbt::tag_list>();
        if (items.el_type() != nbt::tag_type::Compound || items.size() > kIdsAtMost)
            return out;
        for (nbt::value& value : items) {
            nbt::tag_compound& one = value.as<nbt::tag_compound>();
            if (!one.has_key("K", nbt::tag_type::String) || !one.has_key("V", nbt::tag_type::Int))
                continue;
            // "\u0001mod:block" and "\u0002mod:item"; a block and the item that places it share a number.
            QString name = QString::fromStdString(one.at("K").as<nbt::tag_string>().get());
            if (!name.isEmpty() && name.at(0).unicode() <= 2)
                name.remove(0, 1);
            const int id = one.at("V").as<nbt::tag_int>().get();
            if (id >= 0 && name.count(QLatin1Char(':')) == 1)
                out.insert(id, name);
        }
    } catch (const std::exception&) {
        // What was read so far is right; the rest stays without a name.
    }
    return out;
}

namespace {

const QRegularExpression& numbered()
{
    static const QRegularExpression pattern(QStringLiteral("^(stat\\.(?:mineBlock|craftItem|useItem|breakItem|pickup|drop)\\.)(\\d{1,5})$"));
    return pattern;
}

}  // namespace

QHash<int, QString> idsFor(const QJsonObject& flat, const QString& levelDat)
{
    for (auto it = flat.constBegin(); it != flat.constEnd(); ++it) {
        if (numbered().match(it.key()).hasMatch())
            return levelDat.isEmpty() ? gameIds() : idsOfWorld(levelDat);
    }
    return {};
}

QString named(const QString& key, const QHash<int, QString>& ids)
{
    const auto match = numbered().match(key);
    if (!match.hasMatch())
        return key;
    QString name = ids.value(match.captured(2).toInt());
    return name.isEmpty() ? QString() : match.captured(1) + name.replace(QLatin1Char(':'), QLatin1Char('.'));
}

double valueOf(const QJsonValue& value)
{
    return value.isObject() ? value.toObject().value(QStringLiteral("value")).toDouble() : value.toDouble();
}

QStringList achievementsIn(const QJsonObject& flat)
{
    const QString prefix = QStringLiteral("achievement.");
    static const QRegularExpression plain(QStringLiteral("^[a-z0-9_.-]{1,80}$"));
    QStringList out;
    for (auto it = flat.constBegin(); it != flat.constEnd(); ++it) {
        if (!it.key().startsWith(prefix) || valueOf(it.value()) <= 0)
            continue;
        QString name;
        for (const QChar c : it.key().mid(prefix.size())) {
            if (c.isUpper() && !name.isEmpty())
                name.append(QLatin1Char('_'));
            name.append(c.toLower());
        }
        if (plain.match(name).hasMatch())
            out.append(QStringLiteral("achievement:") + name);
    }
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace PortalAccount::OldStats
