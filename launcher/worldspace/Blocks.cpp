// SPDX-License-Identifier: GPL-3.0-only
#include "Blocks.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace WorldSpace {

namespace {

struct Named {
    const char* name;
    QRgb colour;
};

// Vanilla from above, for when the game's own files are not at hand. Without "minecraft:".
constexpr Named VANILLA[] = {
    { "stone", 0x7e7e7e }, { "granite", 0x956755 }, { "diorite", 0xbdbdbe }, { "andesite", 0x888889 }, { "deepslate", 0x57575a },
    { "tuff", 0x6c6d66 }, { "calcite", 0xdfe0dc }, { "dirt", 0x866043 }, { "coarse_dirt", 0x77553b }, { "rooted_dirt", 0x90674c },
    { "podzol", 0x5b3f18 }, { "mycelium", 0x6f6365 }, { "farmland", 0x8f6646 }, { "dirt_path", 0x947a41 }, { "grass_path", 0x947a41 },
    { "mud", 0x3c393d }, { "clay", 0xa0a6b3 }, { "gravel", 0x837f7e }, { "sand", 0xdbcfa3 }, { "red_sand", 0xbe6621 },
    { "sandstone", 0xe0d6aa }, { "red_sandstone", 0xb5621f }, { "snow", 0xf9fefe }, { "snow_block", 0xf9fefe }, { "powder_snow", 0xf8fdfd },
    { "ice", 0x91b7fd }, { "packed_ice", 0x8db4fa }, { "blue_ice", 0x74a7fd }, { "frosted_ice", 0x8cb5fc }, { "bedrock", 0x555555 },
    { "obsidian", 0x0f0a18 }, { "crying_obsidian", 0x200a3c }, { "lava", 0xd45a12 }, { "magma_block", 0x8e3f1f }, { "netherrack", 0x612626 },
    { "nether_bricks", 0x2c151a }, { "soul_sand", 0x513e32 }, { "soul_soil", 0x4b392e }, { "basalt", 0x515156 }, { "smooth_basalt", 0x48484e },
    { "blackstone", 0x2a2328 }, { "glowstone", 0xab8354 }, { "crimson_nylium", 0x821f1f }, { "warped_nylium", 0x2b7265 },
    { "nether_wart_block", 0x720202 }, { "warped_wart_block", 0x167779 }, { "shroomlight", 0xf09246 }, { "quartz_block", 0xebe5de },
    { "end_stone", 0xdbde9e }, { "end_stone_bricks", 0xdae0a2 }, { "purpur_block", 0xa97da9 }, { "purpur_pillar", 0xab81ab },
    { "chorus_plant", 0x5d395d }, { "chorus_flower", 0x977897 }, { "cobblestone", 0x7f7f7f }, { "mossy_cobblestone", 0x6e765e },
    { "stone_bricks", 0x7a7979 }, { "mossy_stone_bricks", 0x73796a }, { "bricks", 0x966153 }, { "moss_block", 0x596d2d },
    { "pale_moss_block", 0x6b7069 }, { "sculk", 0x0c1d24 }, { "dripstone_block", 0x866b5c }, { "terracotta", 0x985e43 },
    { "white_terracotta", 0xd1b2a1 }, { "orange_terracotta", 0xa15325 }, { "yellow_terracotta", 0xba8523 }, { "red_terracotta", 0x8f3d2e },
    { "brown_terracotta", 0x4d3323 }, { "light_gray_terracotta", 0x876a61 }, { "oak_planks", 0xa2834f }, { "spruce_planks", 0x725430 },
    { "birch_planks", 0xc0af79 }, { "jungle_planks", 0xa07350 }, { "acacia_planks", 0xa85a32 }, { "dark_oak_planks", 0x432b14 },
    { "mangrove_planks", 0x753630 }, { "cherry_planks", 0xe2b2ac }, { "pale_oak_planks", 0xe3d9d8 }, { "bamboo_planks", 0xc1ad50 },
    { "crimson_planks", 0x653046 }, { "warped_planks", 0x2b6863 }, { "cherry_leaves", 0xe5adc2 }, { "pale_oak_leaves", 0x747c74 },
    { "azalea_leaves", 0x5a732c }, { "flowering_azalea_leaves", 0x636f3d }, { "pumpkin", 0xc67418 }, { "melon", 0x6f911e },
    { "hay_block", 0xa68b0c }, { "cactus", 0x55802b }, { "bamboo", 0x5d9013 }, { "sugar_cane", 0x94c065 }, { "wheat", 0xa6975a },
    { "lily_pad", 0x208030 }, { "kelp", 0x4f7c2e }, { "seagrass", 0x2f7208 }, { "brown_mushroom_block", 0x957051 },
    { "red_mushroom_block", 0xc82f2d }, { "mushroom_stem", 0xcbc4b9 }, { "sponge", 0xc3c04b }, { "prismarine", 0x639c97 },
    { "prismarine_bricks", 0x63ac9e }, { "dark_prismarine", 0x335b4b }, { "sea_lantern", 0xacc8be }, { "iron_block", 0xdcdcdc },
    { "gold_block", 0xf6d03d }, { "diamond_block", 0x62ede4 }, { "emerald_block", 0x2acb58 }, { "lapis_block", 0x1f438c },
    { "redstone_block", 0xb01805 }, { "coal_block", 0x101010 }, { "copper_block", 0xc06c50 }, { "oxidized_copper", 0x52a384 },
    { "netherite_block", 0x433d3f }, { "amethyst_block", 0x8662bf }, { "bookshelf", 0xa2834f }, { "crafting_table", 0x78492a },
    { "chest", 0x9a6f2c }, { "furnace", 0x6e6e6e }, { "campfire", 0x5a4632 }, { "cobbled_deepslate", 0x4d4d51 },
};

// What a block of a mod is made of, by the last word that says so. The order matters: "red_sand" before "sand".
constexpr Named MADE_OF[] = {
    { "leaves", 0x6f9a3a }, { "leaf", 0x6f9a3a }, { "needles", 0x4c6b3a }, { "planks", 0x9c7a4c }, { "log", 0x6b5130 },
    { "wood", 0x7a5c36 }, { "stem", 0x7a4a4a }, { "hyphae", 0x7a3a4a }, { "bark", 0x6b5130 }, { "thatch", 0xb39a4e },
    { "moss", 0x5e7331 }, { "grass", 0x7fa84f }, { "turf", 0x7fa84f }, { "sod", 0x7fa84f }, { "nylium", 0x5a4a5a },
    { "dirt", 0x866043 }, { "soil", 0x7a563b }, { "loam", 0x84603f }, { "mud", 0x4a423c }, { "silt", 0x8f8574 },
    { "peat", 0x4a3524 }, { "clay", 0xa0a6b3 }, { "path", 0x947a41 }, { "farmland", 0x8f6646 }, { "red_sandstone", 0xb5621f },
    { "sandstone", 0xe0d6aa }, { "red_sand", 0xbe6621 }, { "black_sand", 0x3a3638 }, { "sand", 0xdbcfa3 }, { "gravel", 0x837f7e },
    { "snow", 0xf5fafa }, { "ice", 0x91b7fd }, { "lava", 0xd45a12 }, { "magma", 0x8e3f1f }, { "ash", 0x4a4648 },
    { "basalt", 0x515156 }, { "slate", 0x57575a }, { "marble", 0xe2e2df }, { "limestone", 0xc9c0a8 }, { "chalk", 0xe6e4dc },
    { "granite", 0x956755 }, { "diorite", 0xbdbdbe }, { "andesite", 0x888889 }, { "gabbro", 0x5e5c5a }, { "travertine", 0xcdbb9d },
    { "netherrack", 0x612626 }, { "blackstone", 0x2a2328 }, { "end_stone", 0xdbde9e }, { "obsidian", 0x140d20 },
    { "terracotta", 0x985e43 }, { "concrete", 0x8a8c8e }, { "asphalt", 0x3c3d40 }, { "brick", 0x8a6a5e }, { "bricks", 0x8a6a5e },
    { "tile", 0x7f7b78 }, { "tiles", 0x7f7b78 }, { "roof", 0x6a4a40 }, { "cobble", 0x7f7f7f }, { "cobblestone", 0x7f7f7f },
    { "ore", 0x7e7e7e }, { "stone", 0x7e7e7e }, { "rock", 0x7a7876 }, { "copper", 0xc06c50 }, { "brass", 0xc6a04c },
    { "gold", 0xf6d03d }, { "iron", 0xdcdcdc }, { "steel", 0x9aa0a8 }, { "casing", 0x8d8f94 }, { "machine", 0x8d8f94 },
    { "wool", 0xe9ecec }, { "carpet", 0xe9ecec }, { "glass", 0xc0d8dc }, { "mushroom", 0xb0805a }, { "hay", 0xa68b0c },
    { "coral", 0xc05a8a }, { "crystal", 0x9a80d0 }, { "quartz", 0xebe5de },
};

struct Dyed {
    const char* name;
    QRgb colour;
};
// The longer names first: "light_blue" before "blue".
constexpr Dyed DYES[] = {
    { "light_blue", 0x3aafd9 }, { "light_gray", 0x8e8e86 }, { "white", 0xe9ecec }, { "orange", 0xf07613 }, { "magenta", 0xbd44b3 },
    { "yellow", 0xf8c627 }, { "lime", 0x70b919 }, { "pink", 0xed8dac }, { "gray", 0x3e4447 }, { "cyan", 0x158991 },
    { "purple", 0x792aac }, { "blue", 0x35399d }, { "brown", 0x724728 }, { "green", 0x546d1b }, { "red", 0xa12722 },
    { "black", 0x141519 },
};

// Drawn as what is under them: they are thin, small or clear, and a map full of torches is no map.
constexpr const char* THROUGH[] = {
    "air", "cave_air", "void_air", "light", "barrier", "structure_void", "short_grass", "grass", "tall_grass", "fern", "large_fern",
    "dead_bush", "bush", "short_dry_grass", "tall_dry_grass", "leaf_litter", "vine", "glow_lichen", "torch", "wall_torch",
    "redstone_wire", "tripwire", "lever", "rail", "ladder", "fire", "soul_fire", "string", "cobweb", "glass", "glass_pane",
    "tinted_glass", "iron_bars", "chain", "end_rod", "lightning_rod", "spore_blossom", "hanging_roots", "moving_piston",
};
constexpr const char* THROUGH_ENDS[] = {
    "_sapling", "_tulip", "_torch", "_rail", "_button", "_pressure_plate", "_sign", "_banner", "_glass", "_glass_pane", "_bluet",
    "_orchid", "_flower", "_flowers", "_roots", "_sprouts", "_air", "_candle", "_head", "_skull", "_coral_fan", "_bush",
    "_wall_sign", "_vines", "_vines_plant", "_petals", "_fungus", "_rod",
};
constexpr const char* FLOWERS[] = {
    "dandelion", "poppy", "allium", "cornflower", "sunflower", "lilac", "peony", "rose_bush", "wildflowers", "torchflower",
    "lily_of_the_valley", "oxeye_daisy", "wither_rose", "brown_mushroom", "red_mushroom", "sweet_berry_bush", "nether_sprouts",
};

// The blocks of a world before 1.13, by their number. Empty is nothing to see.
constexpr const char* NUMBERS[] = {
    "air", "stone", "grass_block", "dirt", "cobblestone", "oak_planks", "oak_sapling", "bedrock", "water", "water", "lava", "lava",
    "sand", "gravel", "gold_ore", "iron_ore", "coal_ore", "oak_log", "oak_leaves", "sponge", "glass", "lapis_ore", "lapis_block",
    "furnace", "sandstone", "note_block", "red_wool", "powered_rail", "detector_rail", "sticky_piston", "cobweb", "short_grass",
    "dead_bush", "piston", "piston_head", "white_wool", "moving_piston", "dandelion", "poppy", "brown_mushroom", "red_mushroom",
    "gold_block", "iron_block", "smooth_stone", "smooth_stone", "bricks", "tnt", "bookshelf", "mossy_cobblestone", "obsidian",
    "torch", "fire", "spawner", "oak_planks", "chest", "redstone_wire", "diamond_ore", "diamond_block", "crafting_table", "wheat",
    "farmland", "furnace", "furnace", "oak_sign", "oak_door", "ladder", "rail", "cobblestone", "oak_wall_sign", "lever",
    "stone_pressure_plate", "iron_door", "oak_pressure_plate", "redstone_ore", "redstone_ore", "torch", "torch", "stone_button",
    "snow", "ice", "snow_block", "cactus", "clay", "sugar_cane", "jukebox", "oak_planks", "pumpkin", "netherrack", "soul_sand",
    "glowstone", "nether_portal", "pumpkin", "cake", "repeater", "repeater", "glass", "oak_planks", "stone", "stone_bricks",
    "brown_mushroom_block", "red_mushroom_block", "iron_bars", "glass_pane", "melon", "dead_bush", "dead_bush", "vine", "oak_planks",
    "bricks", "stone_bricks", "mycelium", "lily_pad", "nether_bricks", "nether_bricks", "nether_bricks", "nether_wart",
    "enchanting_table", "brewing_stand", "cauldron", "end_portal", "end_portal_frame", "end_stone", "dragon_egg", "redstone_lamp",
    "redstone_lamp", "oak_planks", "oak_planks", "cocoa", "sandstone", "emerald_ore", "ender_chest", "tripwire", "tripwire",
    "emerald_block", "spruce_planks", "birch_planks", "jungle_planks", "command_block", "beacon", "cobblestone", "flower_pot",
    "wheat", "wheat", "stone_button", "skeleton_skull", "anvil", "chest", "oak_pressure_plate", "oak_pressure_plate", "repeater",
    "repeater", "daylight_detector", "redstone_block", "nether_quartz_ore", "hopper", "quartz_block", "quartz_block", "rail",
    "dropper", "terracotta", "glass_pane", "acacia_leaves", "acacia_log", "acacia_planks", "dark_oak_planks", "slime_block",
    "barrier", "iron_block", "prismarine", "sea_lantern", "hay_block", "white_carpet", "terracotta", "coal_block", "packed_ice",
    "tall_grass", "white_banner", "white_banner", "daylight_detector", "red_sandstone", "red_sandstone", "red_sandstone",
    "red_sandstone",
};

struct Biome {
    const char* word;
    BiomeLook look;
};
// By a word of the name, so a mod's "maple_swamp" is a swamp. The first that fits counts.
constexpr Biome BIOMES[] = {
    { "badlands", { 0xff90814d, 0xff9e814d, 0xff3f76e4 } },
    { "mesa", { 0xff90814d, 0xff9e814d, 0xff3f76e4 } },
    { "desert", { 0xffbfb755, 0xffaea42a, 0xff3f76e4 } },
    { "savanna", { 0xffbfb755, 0xffaea42a, 0xff3f76e4 } },
    { "nether", { 0xffbfb755, 0xffaea42a, 0xff905957 } },
    { "mangrove", { 0xff6a7039, 0xff8db127, 0xff3a7a6a } },
    { "swamp", { 0xff6a7039, 0xff6a7039, 0xff617b64 } },
    { "bamboo", { 0xff59c93c, 0xff30bb0b, 0xff3f76e4 } },
    { "jungle", { 0xff59c93c, 0xff30bb0b, 0xff3f76e4 } },
    { "dark_forest", { 0xff507a32, 0xff59ae30, 0xff3f76e4 } },
    { "roofed", { 0xff507a32, 0xff59ae30, 0xff3f76e4 } },
    { "pale_garden", { 0xff778272, 0xff878d76, 0xff76889d } },
    { "cherry", { 0xffb6db61, 0xffb6db61, 0xff5db7ef } },
    { "meadow", { 0xff83bb6d, 0xff63a948, 0xff0e4ecf } },
    { "birch", { 0xff88bb67, 0xff6ba941, 0xff3f76e4 } },
    { "flower", { 0xff79c05a, 0xff59ae30, 0xff3f76e4 } },
    { "old_growth", { 0xff86b87f, 0xff68a55f, 0xff3f76e4 } },
    { "snowy", { 0xff80b497, 0xff60a17b, 0xff3d57d6 } },
    { "frozen", { 0xff80b497, 0xff60a17b, 0xff3938c9 } },
    { "ice", { 0xff80b497, 0xff60a17b, 0xff3938c9 } },
    { "grove", { 0xff80b497, 0xff60a17b, 0xff3f76e4 } },
    { "taiga", { 0xff86b783, 0xff68a464, 0xff3f76e4 } },
    { "windswept", { 0xff8ab689, 0xff6da36b, 0xff3f76e4 } },
    { "hills", { 0xff8ab689, 0xff6da36b, 0xff3f76e4 } },
    { "forest", { 0xff79c05a, 0xff59ae30, 0xff3f76e4 } },
    { "mushroom", { 0xff55c93f, 0xff2bbb0f, 0xff3f76e4 } },
    { "warm_ocean", { 0xff8eb971, 0xff71a74d, 0xff43d5ee } },
    { "cold_ocean", { 0xff8eb971, 0xff71a74d, 0xff3d57d6 } },
    { "ocean", { 0xff8eb971, 0xff71a74d, 0xff3f76e4 } },
    { "river", { 0xff8eb971, 0xff71a74d, 0xff3f76e4 } },
    { "beach", { 0xff91bd59, 0xff77ab2f, 0xff3f76e4 } },
};

constexpr const char* BIOME_NUMBERS[] = {
    "ocean", "plains", "desert", "windswept_hills", "forest", "taiga", "swamp", "river", "nether_wastes", "the_end", "frozen_ocean",
    "frozen_river", "snowy_plains", "snowy_hills", "mushroom_fields", "mushroom_fields", "beach", "desert", "forest", "taiga",
    "windswept_hills", "jungle", "jungle", "jungle", "ocean", "beach", "snowy_beach", "birch_forest", "birch_forest", "dark_forest",
    "snowy_taiga", "snowy_taiga", "old_growth_taiga", "old_growth_taiga", "windswept_forest", "savanna", "savanna", "badlands",
    "badlands", "badlands",
};

bool has(QByteArrayView name, const char* word)
{
    // A whole word of it: "ore" is in "iron_ore" and not in "store".
    const QByteArrayView w(word);
    for (qsizetype at = name.indexOf(w); at >= 0; at = name.indexOf(w, at + 1)) {
        const bool starts = at == 0 || name.at(at - 1) == '_' || name.at(at - 1) == '/';
        const qsizetype end = at + w.size();
        const bool ends = end == name.size() || name.at(end) == '_' || name.at(end) == '/';
        if (starts && ends)
            return true;
    }
    return false;
}

QRgb mixed(QRgb a, QRgb b, double b01)
{
    const auto one = [b01](int x, int y) { return static_cast<int>(x + (y - x) * b01 + 0.5); };
    return qRgb(one(qRed(a), qRed(b)), one(qGreen(a), qGreen(b)), one(qBlue(a), qBlue(b)));
}

}  // namespace

BlockLook Blocks::lookOf(QByteArrayView full)
{
    const qsizetype colon = full.indexOf(':');
    const QByteArrayView name = colon < 0 ? full : full.sliced(colon + 1);
    const bool vanilla = colon < 0 || full.first(colon) == "minecraft";
    const auto is = [&name](const char* one) { return name == QByteArrayView(one); };

    if (is("water") || is("flowing_water") || is("bubble_column"))
        return { 0xff3f76e4, See::Water, Tint::Water };
    if (is("bedrock"))
        return { 0xff555555, See::Bedrock, Tint::None };
    if (is("grass_block"))
        return { 0xff91bd59, See::Solid, Tint::Grass };
    // They stand in water and are drawn as it.
    if (vanilla && (is("kelp") || is("kelp_plant") || is("seagrass") || is("tall_seagrass")))
        return { 0xff3f76e4, See::Water, Tint::Water };
    if (std::any_of(std::begin(THROUGH), std::end(THROUGH), is) || std::any_of(std::begin(FLOWERS), std::end(FLOWERS), is) ||
        std::any_of(std::begin(THROUGH_ENDS), std::end(THROUGH_ENDS), [&name](const char* end) { return name.endsWith(QByteArrayView(end)); }))
        return { 0, See::Through, Tint::None };

    for (const Named& one : VANILLA) {
        if (is(one.name))
            return { 0xff000000 | one.colour, See::Solid, Tint::None };
    }
    if (vanilla && name.endsWith("_leaves")) {
        // Two kinds have a colour of their own, wherever they grow.
        if (is("spruce_leaves"))
            return { 0xff4a7348, See::Solid, Tint::None };
        if (is("birch_leaves"))
            return { 0xff5f8042, See::Solid, Tint::None };
        return { 0xff77ab2f, See::Solid, Tint::Leaves };
    }

    const Named* made = nullptr;
    qsizetype last = -1;
    for (const Named& one : MADE_OF) {
        if (!has(name, one.name))
            continue;
        // "stone_bricks" is bricks, "sandstone_ore" is ore: the last word says what it is.
        const qsizetype at = name.lastIndexOf(QByteArrayView(one.name));
        if (at > last) {
            last = at;
            made = &one;
        }
    }
    const Dyed* dye = nullptr;
    for (const Dyed& one : DYES) {
        if (has(name, one.name)) {
            dye = &one;
            break;
        }
    }
    if (made && dye)
        return { 0xff000000 | mixed(0xff000000 | made->colour, 0xff000000 | dye->colour, 0.85), See::Solid, Tint::None };
    if (made)
        return { 0xff000000 | made->colour, See::Solid, Tint::None };
    if (dye)
        return { 0xff000000 | dye->colour, See::Solid, Tint::None };
    // Nothing known about it: a grey of its own, so two such blocks side by side are still two.
    size_t mark = 5381;
    for (const char c : full)
        mark = mark * 33 + static_cast<uchar>(c);
    const int grey = 104 + static_cast<int>(mark % 48);
    return { qRgb(grey, grey - 4, grey + 4), See::Solid, Tint::None };
}

BiomeLook Blocks::biomeLookOf(QByteArrayView full)
{
    const QByteArrayView name = full.sliced(full.indexOf(':') + 1);
    for (const Biome& one : BIOMES) {
        if (name.contains(QByteArrayView(one.word)))
            return one.look;
    }
    return {};
}

Blocks::Blocks(Colours learned, QHash<int, QByteArray> numbers) : m_learned(std::move(learned)), m_numbers(std::move(numbers))
{
    // 0 is nothing at all, for whoever finds no block.
    m_looks.append(BlockLook{ 0, See::Through, Tint::None });
    m_biomes.append(BiomeLook{});
}

quint16 Blocks::idOf(QByteArrayView name)
{
    // Looked up without a copy of the name; it is made only for one that is new.
    const QByteArray key = QByteArray::fromRawData(name.data(), name.size());
    if (const auto known = m_ids.constFind(key); known != m_ids.constEnd())
        return *known;
    BlockLook look = lookOf(name);
    if (look.see == See::Solid) {
        if (const auto learned = m_learned.constFind(key); learned != m_learned.constEnd())
            look.colour = *learned;
    }
    const auto id = static_cast<quint16>(std::min<qsizetype>(m_looks.size(), 0xffff));
    if (id == m_looks.size())
        m_looks.append(look);
    m_ids.insert(name.toByteArray(), id < m_looks.size() ? id : quint16(0));
    return m_ids.value(name.toByteArray());
}

quint16 Blocks::idOfNumber(int number, int meta)
{
    // Wool, terracotta and the like are one number with sixteen colours.
    const bool dyed = number == 35 || number == 159 || number == 171 || number == 251 || number == 252;
    const int key = number * 16 + (dyed || number == 1 || number == 12 || number == 5 ? meta & 15 : 0);
    if (const auto known = m_numberIds.constFind(key); known != m_numberIds.constEnd())
        return *known;
    QByteArray name = m_numbers.value(number);
    if (number >= 0 && number < static_cast<int>(std::size(NUMBERS)))
        name = NUMBERS[number];
    static constexpr const char* COLOURS[] = { "white", "orange", "magenta", "light_blue", "yellow", "lime", "pink", "gray",
                                               "light_gray", "cyan", "purple", "blue", "brown", "green", "red", "black" };
    if (dyed)
        name = QByteArray(COLOURS[meta & 15]) + (number == 159 ? "_terracotta" : number == 251 || number == 252 ? "_concrete" : "_wool");
    else if (number == 12 && meta == 1)
        name = "red_sand";
    else if (number == 1 && meta > 0)
        name = meta < 3 ? "granite" : meta < 5 ? "diorite" : "andesite";
    else if (number == 5 && meta > 0 && meta < 6)
        name = QByteArray(std::array{ "oak", "spruce", "birch", "jungle", "acacia", "dark_oak" }[static_cast<size_t>(meta)]) + "_planks";
    if (name.isEmpty())
        name = "block" + QByteArray::number(number);
    const quint16 id = idOf(name.contains(':') ? name : "minecraft:" + name);
    m_numberIds.insert(key, id);
    return id;
}

quint16 Blocks::biomeOf(QByteArrayView name)
{
    const QByteArray key = QByteArray::fromRawData(name.data(), name.size());
    if (const auto known = m_biomeIds.constFind(key); known != m_biomeIds.constEnd())
        return *known;
    const auto id = static_cast<quint16>(std::min<qsizetype>(m_biomes.size(), 0xfffe));
    if (id == m_biomes.size())
        m_biomes.append(biomeLookOf(name));
    m_biomeIds.insert(name.toByteArray(), id < m_biomes.size() ? id : quint16(0));
    return m_biomeIds.value(name.toByteArray());
}

quint16 Blocks::biomeOfNumber(int number)
{
    // The rare kinds of a biome are the same number plus 128.
    const int plain = number >= 128 ? number - 128 : number;
    if (plain >= 0 && plain < static_cast<int>(std::size(BIOME_NUMBERS)))
        return biomeOf(BIOME_NUMBERS[plain]);
    return number == 168 || number == 169 ? biomeOf("jungle") : quint16(0);
}

}  // namespace WorldSpace
