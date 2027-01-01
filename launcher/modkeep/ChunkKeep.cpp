// SPDX-License-Identifier: GPL-3.0-only
#include "ChunkKeep.h"

#include <QHash>
#include <QtEndian>

#include <algorithm>
#include <array>
#include <bit>

namespace ModKeep {

namespace {

// 1.16, from which on a block's number is never split between two longs; 1.18, which took a level out.
constexpr int OLDEST = 2566;
constexpr int FLAT = 2836;

constexpr int BLOCKS = 4096;

bool ofAway(QByteArrayView id, const Spaces& away)
{
    const qsizetype colon = id.indexOf(':');
    return colon > 0 && away.contains(id.first(colon).toByteArray());
}

bool isAir(QByteArrayView id)
{
    return id == "minecraft:air" || id == "minecraft:cave_air" || id == "minecraft:void_air";
}

// What the parts of a chunk are called in this version.
struct Names {
    bool flat = true;
    const char* sections() const { return flat ? "sections" : "Sections"; }
    const char* tiles() const { return flat ? "block_entities" : "TileEntities"; }
};

Tag* bodyOf(Tag* chunk, Names* names)
{
    const qint64 version = chunk->numberAt("DataVersion");
    names->flat = version >= FLAT;
    if (version < OLDEST)
        return nullptr;
    return names->flat ? chunk : chunk->find("Level");
}

Tag* paletteOf(Tag* section, bool flat)
{
    Tag* in = flat ? section->find("block_states") : section;
    Tag* palette = in ? in->find(flat ? "palette" : "Palette") : nullptr;
    return palette && palette->type == Type::List && palette->of == Type::Compound && !palette->items.empty() ? palette : nullptr;
}

int bitsFor(size_t palette)
{
    return std::max(4, static_cast<int>(std::bit_width(palette - 1)));
}

using Cells = std::array<quint16, BLOCKS>;

// Which entry of the palette each of the 4096 places has.
bool readCells(const Tag& section, bool flat, size_t palette, Cells* cells)
{
    const Tag* in = flat ? section.find("block_states") : &section;
    const Tag* data = in ? in->find(flat ? "data" : "BlockStates") : nullptr;
    cells->fill(0);
    if (!data || data->raw.isEmpty())
        return palette == 1;
    const int bits = bitsFor(palette);
    const int each = 64 / bits;
    if (data->type != Type::LongArray || data->raw.size() < static_cast<qsizetype>((BLOCKS + each - 1) / each) * 8)
        return false;
    const quint64 mask = (quint64(1) << bits) - 1;
    for (int i = 0; i < BLOCKS; i++) {
        const quint64 value = (qFromBigEndian<quint64>(data->raw.constData() + (i / each) * 8) >> ((i % each) * bits)) & mask;
        if (value >= palette)
            return false;
        (*cells)[static_cast<size_t>(i)] = static_cast<quint16>(value);
    }
    return true;
}

void writeCells(Tag* section, bool flat, size_t palette, const Cells& cells)
{
    const int bits = bitsFor(palette);
    const int each = 64 / bits;
    std::vector<quint64> longs(static_cast<size_t>((BLOCKS + each - 1) / each), 0);
    for (int i = 0; i < BLOCKS; i++)
        longs[static_cast<size_t>(i / each)] |= static_cast<quint64>(cells[static_cast<size_t>(i)]) << ((i % each) * bits);
    Tag data;
    data.type = Type::LongArray;
    data.raw.resize(static_cast<qsizetype>(longs.size()) * 8);
    for (size_t i = 0; i < longs.size(); i++)
        qToBigEndian<quint64>(longs[i], data.raw.data() + i * 8);
    (flat ? section->at("block_states", Type::Compound) : *section).set(flat ? "data" : "BlockStates", std::move(data));
}

bool looksLikeStack(const Tag& tag)
{
    return tag.type == Type::Compound && !tag.textAt("id").isEmpty() && (tag.find("count") || tag.find("Count"));
}

const Tag* slotOf(const Tag& tag)
{
    for (const char* name : { "Slot", "slot" }) {
        if (const Tag* slot = tag.find(name); slot && slot->isNumber() && (looksLikeStack(tag) || tag.find("item")))
            return slot;
    }
    return nullptr;
}

// Every stack with something of an away mod in it, and the way to it. One inside another goes with the outer one: the game
// gives up all of it.
void findStacks(const Tag& in, const Spaces& away, Tag way, Tag* out, Count* count)
{
    const auto keep = [&](const Tag& what, Tag path, const Tag* slot) {
        Tag one = Tag::compound();
        one.set("way", std::move(path));
        if (slot)
            one.set("slot", Tag::integer(static_cast<qint32>(slot->number())));
        one.set("what", what);
        out->items.push_back(std::move(one));
        count->things++;
    };
    for (const auto& [name, field] : in.fields) {
        if (field.type != Type::Compound && !(field.type == Type::List && (field.of == Type::Compound || field.of == Type::List)))
            continue;
        Tag path = way;
        path.items.push_back(Tag::text(name));
        if (field.type == Type::Compound) {
            if (!looksLikeStack(field))
                findStacks(field, away, std::move(path), out, count);
            else if (mentions(field, away))
                keep(field, std::move(path), nullptr);
            continue;
        }
        for (size_t i = 0; i < field.items.size(); i++) {
            const Tag& item = field.items[i];
            if (item.type != Type::Compound)
                continue;
            if (const Tag* slot = slotOf(item)) {
                if (mentions(item, away))
                    keep(item, path, slot);
                continue;
            }
            Tag further = path;
            further.items.push_back(Tag::text('#' + QByteArray::number(static_cast<qulonglong>(i))));
            findStacks(item, away, std::move(further), out, count);
        }
    }
}

enum class Gave { Done, NoNeed, NoRoom };

Gave giveStack(Tag* root, const Tag& kept)
{
    const Tag* way = kept.find("way");
    const Tag* what = kept.find("what");
    if (!way || !what || way->items.empty())
        return Gave::NoNeed;
    const Tag* slot = kept.find("slot");
    Tag* at = root;
    const size_t last = way->items.size() - 1;
    for (size_t i = 0; i < last; i++) {
        const QByteArray& step = way->items[i].raw;
        if (at->type == Type::List) {
            const auto index = static_cast<size_t>(step.mid(1).toULongLong());
            at = index < at->items.size() ? &at->items[index] : nullptr;
        } else {
            at = at->find(step);
        }
        if (!at)
            return Gave::NoRoom;
    }
    const QByteArray& name = way->items[last].raw;
    if (at->type != Type::Compound)
        return Gave::NoRoom;
    if (!slot) {
        if (const Tag* there = at->find(name); there && !there->fields.empty())
            return there->textAt("id") == what->textAt("id") ? Gave::NoNeed : Gave::NoRoom;
        at->set(name, *what);
        return Gave::Done;
    }
    Tag& list = at->at(name, Type::List);
    if (!list.items.empty() && list.of != Type::Compound)
        return Gave::NoRoom;
    QSet<qint64> taken;
    for (const Tag& item : list.items) {
        const Tag* number = slotOf(item);
        if (!number)
            continue;
        taken.insert(number->number());
        if (number->number() == slot->number() && item.textAt("id") == what->textAt("id"))
            return Gave::NoNeed;
    }
    Tag given = *what;
    if (taken.contains(slot->number())) {
        // Somebody's own pockets are the one place where another slot does as well.
        if (name != "Inventory")
            return Gave::NoRoom;
        int free = 9;
        while (free < 36 && taken.contains(free))
            free++;
        if (free == 36)
            return Gave::NoRoom;
        given.set("Slot", Tag::byte(static_cast<qint8>(free)));
    }
    list.of = Type::Compound;
    list.items.push_back(std::move(given));
    return Gave::Done;
}

// Whether two creatures, or two blocks with something in them, are the same one.
bool sameOne(const Tag& a, const Tag& b)
{
    const Tag* one = a.find("UUID");
    const Tag* other = b.find("UUID");
    return one && other && *one == *other;
}

bool samePlace(const Tag& a, const Tag& b)
{
    return a.numberAt("x") == b.numberAt("x") && a.numberAt("y") == b.numberAt("y") && a.numberAt("z") == b.numberAt("z");
}

int cellOf(const Tag& tile)
{
    return static_cast<int>(((tile.numberAt("y") & 15) << 8) | ((tile.numberAt("z") & 15) << 4) | (tile.numberAt("x") & 15));
}

// For a tile or a creature that is not of an away mod, but has things in it that are.
void keepInside(const Tag& holder, const Spaces& away, Tag* out, Count* count)
{
    if (!mentions(holder, away))
        return;
    Tag stacks = Tag::list(Type::Compound);
    findStacks(holder, away, Tag::list(Type::String), &stacks, count);
    if (stacks.items.empty())
        return;
    Tag one = Tag::compound();
    for (const char* name : { "id", "x", "y", "z", "UUID" }) {
        if (const Tag* field = holder.find(name))
            one.set(name, *field);
    }
    one.set("stacks", std::move(stacks));
    out->items.push_back(std::move(one));
}

void putIfAny(Tag* kept, const QByteArray& name, Tag list)
{
    if (!list.items.empty())
        kept->set(name, std::move(list));
}

// `same` finds the one it was in. Takes what was given out of `kept`.
template <typename Same>
bool giveInside(Tag* holders, Tag* kept, const QByteArray& name, const Spaces& away, Count* count, const Same& same)
{
    Tag* all = kept->find(name);
    if (!all)
        return false;
    bool changed = false;
    std::erase_if(all->items, [&](Tag& one) {
        Tag* stacks = one.find("stacks");
        const auto holder = !holders ? std::vector<Tag>::iterator() : std::find_if(holders->items.begin(), holders->items.end(), [&](const Tag& there) { return there.textAt("id") == one.textAt("id") && same(there, one); });
        // A chest somebody broke took its things with it, like any other chest.
        if (!stacks || !holders || holder == holders->items.end())
            return !mentions(one, away);
        std::erase_if(stacks->items, [&](const Tag& stack) {
            if (mentions(stack, away))
                return false;
            const Gave gave = giveStack(&*holder, stack);
            if (gave == Gave::Done) {
                changed = true;
                count->things++;
            }
            return gave != Gave::NoRoom;
        });
        return stacks->items.empty();
    });
    if (all->items.empty())
        kept->remove(name);
    return changed;
}

Tag* listIn(Tag* in, const QByteArray& name)
{
    Tag* list = in->find(name);
    return list && list->type == Type::List && (list->of == Type::Compound || list->items.empty()) ? list : nullptr;
}

}  // namespace

Count& Count::operator+=(const Count& other)
{
    blocks += other.blocks;
    things += other.things;
    creatures += other.creatures;
    return *this;
}

bool mentions(QByteArrayView bytes, const Spaces& spaces)
{
    return std::any_of(spaces.cbegin(), spaces.cend(), [bytes](const QByteArray& space) { return bytes.contains(space + ':'); });
}

bool mentions(const Tag& tag, const Spaces& spaces)
{
    if (tag.type == Type::String)
        return ofAway(tag.raw, spaces);
    return std::any_of(tag.fields.cbegin(), tag.fields.cend(), [&](const auto& field) { return ofAway(field.first, spaces) || mentions(field.second, spaces); }) ||
           ((tag.of == Type::String || tag.of == Type::Compound || tag.of == Type::List) && std::any_of(tag.items.cbegin(), tag.items.cend(), [&](const Tag& item) { return mentions(item, spaces); }));
}

Tag keepChunk(const Tag& chunk, const Spaces& away, Count* count)
{
    Tag kept = Tag::compound();
    Names names;
    // Nothing is changed in here: the helpers below are shared with the way back.
    Tag* root = const_cast<Tag*>(&chunk);
    Tag* body = bodyOf(root, &names);
    if (!body)
        return kept;
    if (const Tag* sections = listIn(body, names.sections())) {
        Tag blocks = Tag::list(Type::Compound);
        for (const Tag& section : sections->items) {
            const Tag* palette = paletteOf(const_cast<Tag*>(&section), names.flat);
            if (!palette)
                continue;
            QHash<quint16, quint16> wanted;
            Tag states = Tag::list(Type::Compound);
            for (size_t i = 0; i < palette->items.size(); i++) {
                if (!ofAway(palette->items[i].textAt("Name"), away))
                    continue;
                wanted.insert(static_cast<quint16>(i), static_cast<quint16>(states.items.size()));
                states.items.push_back(palette->items[i]);
            }
            Cells cells{};
            if (wanted.isEmpty() || !readCells(section, names.flat, palette->items.size(), &cells))
                continue;
            Tag places;
            places.type = Type::IntArray;
            for (int i = 0; i < BLOCKS; i++) {
                const auto state = wanted.constFind(cells[static_cast<size_t>(i)]);
                if (state == wanted.cend())
                    continue;
                places.raw.append(Tag::integer((*state << 12) | i).raw);
                count->blocks++;
            }
            if (places.raw.isEmpty())
                continue;
            Tag one = Tag::compound();
            one.set("y", Tag::integer(static_cast<qint32>(section.numberAt("Y"))));
            one.set("states", std::move(states));
            one.set("places", std::move(places));
            blocks.items.push_back(std::move(one));
        }
        putIfAny(&kept, "blocks", std::move(blocks));
    }
    if (const Tag* tiles = listIn(body, names.tiles())) {
        Tag gone = Tag::list(Type::Compound);
        Tag inside = Tag::list(Type::Compound);
        for (const Tag& tile : tiles->items) {
            if (ofAway(tile.textAt("id"), away))
                gone.items.push_back(tile);
            else
                keepInside(tile, away, &inside, count);
        }
        putIfAny(&kept, "tiles", std::move(gone));
        putIfAny(&kept, "inTiles", std::move(inside));
    }
    if (const Tag* creatures = listIn(body, "Entities")) {
        Tag gone = Tag::list(Type::Compound);
        Tag inside = Tag::list(Type::Compound);
        for (const Tag& creature : creatures->items) {
            const Tag* item = creature.textAt("id") == "minecraft:item" ? creature.find("Item") : nullptr;
            if (ofAway(creature.textAt("id"), away) || (item && mentions(*item, away))) {
                gone.items.push_back(creature);
                count->creatures++;
            } else {
                keepInside(creature, away, &inside, count);
            }
        }
        putIfAny(&kept, "creatures", std::move(gone));
        putIfAny(&kept, "inCreatures", std::move(inside));
    }
    if (!isEmpty(kept))
        kept.set("version", Tag::integer(static_cast<qint32>(chunk.numberAt("DataVersion"))));
    return kept;
}

bool giveChunk(Tag* chunk, Tag* kept, const Spaces& away, Count* count)
{
    Names names;
    Tag* body = bodyOf(chunk, &names);
    // A newer game writes these things another way, and only the game can turn one into the other.
    if (!body || chunk->numberAt("DataVersion") != kept->numberAt("version"))
        return false;
    bool changed = false;
    bool land = false;
    // The blocks that stand where they stood, by height of the section and place in it.
    QHash<qint64, QByteArray> stands;
    if (Tag* blocks = kept->find("blocks")) {
        Tag& sections = body->at(names.sections(), Type::List);
        std::erase_if(blocks->items, [&](Tag& one) {
            const Tag* states = one.find("states");
            Tag* places = one.find("places");
            if (!states || !places)
                return true;
            const qint64 height = one.numberAt("y");
            auto section = std::find_if(sections.items.begin(), sections.items.end(), [height](const Tag& there) { return there.find("Y") && there.numberAt("Y") == height; });
            if (section == sections.items.end()) {
                // Up to 1.17 a section with only air in it is not written at all.
                if (names.flat)
                    return !mentions(one, away);
                Tag made = Tag::compound();
                made.set("Y", Tag::byte(static_cast<qint8>(height)));
                sections.of = Type::Compound;
                sections.items.push_back(std::move(made));
                section = std::prev(sections.items.end());
            }
            Tag* palette = paletteOf(&*section, names.flat);
            if (!palette) {
                if (names.flat)
                    return false;
                Tag air = Tag::compound();
                air.set("Name", Tag::text("minecraft:air"));
                Tag list = Tag::list(Type::Compound);
                list.items.push_back(std::move(air));
                section->set("Palette", std::move(list));
                palette = section->find("Palette");
            }
            Cells cells{};
            if (!readCells(*section, names.flat, palette->items.size(), &cells))
                return false;
            QHash<int, quint16> added;
            QByteArray left;
            bool here = false;
            for (qsizetype at = 0; at + 4 <= places->raw.size(); at += 4) {
                const auto packed = qFromBigEndian<qint32>(places->raw.constData() + at);
                const int cell = packed & (BLOCKS - 1);
                const int state = packed >> 12;
                if (state < 0 || static_cast<size_t>(state) >= states->items.size())
                    continue;
                const Tag& block = states->items[static_cast<size_t>(state)];
                const QByteArray name = block.textAt("Name");
                if (ofAway(name, away)) {
                    left.append(places->raw.constData() + at, 4);
                    continue;
                }
                const QByteArray now = palette->items[cells[static_cast<size_t>(cell)]].textAt("Name");
                if (now == name) {
                    stands.insert(height * BLOCKS + cell, name);
                    continue;
                }
                if (!isAir(now))
                    continue;
                auto index = added.constFind(state);
                if (index == added.cend()) {
                    auto known = std::find(palette->items.begin(), palette->items.end(), block);
                    if (known == palette->items.end()) {
                        palette->items.push_back(block);
                        known = std::prev(palette->items.end());
                    }
                    index = added.insert(state, static_cast<quint16>(known - palette->items.begin()));
                }
                cells[static_cast<size_t>(cell)] = *index;
                stands.insert(height * BLOCKS + cell, name);
                count->blocks++;
                here = true;
            }
            if (here) {
                writeCells(&*section, names.flat, palette->items.size(), cells);
                changed = land = true;
            }
            places->raw = left;
            return left.isEmpty();
        });
        if (blocks->items.empty())
            kept->remove("blocks");
    }
    if (Tag* tiles = kept->find("tiles")) {
        Tag& there = body->at(names.tiles(), Type::List);
        Tag later = Tag::list(Type::Compound);
        std::erase_if(tiles->items, [&](const Tag& tile) {
            if (ofAway(tile.textAt("id"), away))
                return false;
            const qint64 key = static_cast<qint64>(tile.numberAt("y") >> 4) * BLOCKS + cellOf(tile);
            if (stands.contains(key) && std::none_of(there.items.cbegin(), there.items.cend(), [&tile](const Tag& one) { return samePlace(one, tile); })) {
                there.of = Type::Compound;
                there.items.push_back(tile);
                changed = true;
            }
            // It may hold something of a mod that is not back yet, which the game is about to throw out.
            Count again;
            keepInside(tile, away, &later, &again);
            return true;
        });
        if (tiles->items.empty())
            kept->remove("tiles");
        if (!later.items.empty()) {
            Tag& all = kept->at("inTiles", Type::List);
            all.of = Type::Compound;
            all.items.insert(all.items.end(), later.items.begin(), later.items.end());
        }
    }
    changed = giveInside(listIn(body, names.tiles()), kept, "inTiles", away, count, samePlace) || changed;
    if (Tag* creatures = kept->find("creatures")) {
        Tag& there = body->at("Entities", Type::List);
        Tag later = Tag::list(Type::Compound);
        std::erase_if(creatures->items, [&](const Tag& creature) {
            const Tag* item = creature.textAt("id") == "minecraft:item" ? creature.find("Item") : nullptr;
            if (ofAway(creature.textAt("id"), away) || (item && mentions(*item, away)))
                return false;
            Count again;
            keepInside(creature, away, &later, &again);
            if (std::none_of(there.items.cbegin(), there.items.cend(), [&creature](const Tag& one) { return sameOne(one, creature); })) {
                there.of = Type::Compound;
                there.items.push_back(creature);
                count->creatures++;
                changed = true;
            }
            return true;
        });
        if (creatures->items.empty())
            kept->remove("creatures");
        if (!later.items.empty()) {
            Tag& all = kept->at("inCreatures", Type::List);
            all.of = Type::Compound;
            all.items.insert(all.items.end(), later.items.begin(), later.items.end());
        }
    }
    changed = giveInside(listIn(body, "Entities"), kept, "inCreatures", away, count, sameOne) || changed;
    if (land) {
        // The game works these out again when they are not there.
        body->remove("Heightmaps");
        body->set("isLightOn", Tag::byte(0));
    }
    return changed;
}

Tag emptyEntities(const Tag& kept, int x, int z)
{
    Tag root = Tag::compound();
    root.set("DataVersion", Tag::integer(static_cast<qint32>(kept.numberAt("version"))));
    Tag place;
    place.type = Type::IntArray;
    place.raw = Tag::integer(x).raw + Tag::integer(z).raw;
    root.set("Position", std::move(place));
    root.set("Entities", Tag::list(Type::Compound));
    return root;
}

Tag keepPlayer(const Tag& file, const Spaces& away, Count* count)
{
    Tag kept = Tag::compound();
    Tag stacks = Tag::list(Type::Compound);
    findStacks(file, away, Tag::list(Type::String), &stacks, count);
    putIfAny(&kept, "stacks", std::move(stacks));
    return kept;
}

bool givePlayer(Tag* file, Tag* kept, const Spaces& away, Count* count)
{
    Tag* stacks = kept->find("stacks");
    bool changed = false;
    if (!stacks)
        return false;
    std::erase_if(stacks->items, [&](const Tag& stack) {
        if (mentions(stack, away))
            return false;
        const Gave gave = giveStack(file, stack);
        if (gave == Gave::Done) {
            count->things++;
            changed = true;
        }
        return gave != Gave::NoRoom;
    });
    if (stacks->items.empty())
        kept->remove("stacks");
    return changed;
}

bool isEmpty(const Tag& kept)
{
    return std::none_of(kept.fields.cbegin(), kept.fields.cend(), [](const auto& field) { return field.second.type == Type::List && !field.second.items.empty(); });
}

}  // namespace ModKeep
