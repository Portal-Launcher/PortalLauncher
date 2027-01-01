// SPDX-License-Identifier: GPL-3.0-only
#include "SeedCheck.h"

#include <QFile>
#include <QSet>

#include <algorithm>
#include <vector>

#include "Nbt.h"
#include "Region.h"

namespace WorldSpace {

namespace {

constexpr int REGIONS = 6;
constexpr int CHUNKS_EACH = 40;
constexpr qint64 BIGGEST = 64LL * 1024 * 1024;

struct Chunk {
    bool whole = false;
    // The highest section that says its biomes: one name for each of 64 cells.
    int sectionY = INT_MIN;
    QList<QByteArray> palette;
    Nbt::Longs cells;
    QSet<QByteArray> starts;
};

void biomesIn(Nbt& nbt, QList<QByteArray>* palette, Nbt::Longs* cells)
{
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (name == "palette" && type == Nbt::List) {
            Nbt::Type of = Nbt::End;
            const qint32 count = nbt.list(&of);
            for (qint32 i = 0; i < count && nbt.ok(); i++) {
                if (of == Nbt::String)
                    palette->append(nbt.text().toByteArray());
                else
                    nbt.skip(of);
            }
        } else if (name == "data" && type == Nbt::LongArray) {
            *cells = nbt.longs();
        } else {
            nbt.skip(type);
        }
    }
}

void startsIn(Nbt& nbt, QSet<QByteArray>* starts)
{
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if ((name != "starts" && name != "Starts") || type != Nbt::Compound) {
            nbt.skip(type);
            continue;
        }
        while (nbt.next(&type, &name)) {
            if (type != Nbt::Compound) {
                nbt.skip(type);
                continue;
            }
            const QByteArray which = name.toByteArray().toLower();
            bool there = false;
            while (nbt.next(&type, &name)) {
                if (name == "id" && type == Nbt::String)
                    there = nbt.text() != "INVALID";
                else
                    nbt.skip(type);
            }
            if (there)
                starts->insert(which);
        }
    }
}

// Since 1.18, where a chunk has no "Level" around it. Older ones are left out: the format changed four times.
Chunk chunkIn(QByteArrayView bytes)
{
    Chunk out;
    Nbt nbt(bytes);
    if (!nbt.enterRoot())
        return out;
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (name == "Status" && type == Nbt::String) {
            const QByteArrayView status = nbt.text();
            out.whole = status == "minecraft:full" || status == "full";
        } else if (name == "sections" && type == Nbt::List) {
            Nbt::Type of = Nbt::End;
            const qint32 count = nbt.list(&of);
            for (qint32 i = 0; i < count && nbt.ok(); i++) {
                if (of != Nbt::Compound) {
                    nbt.skip(of);
                    continue;
                }
                int y = INT_MIN;
                QList<QByteArray> palette;
                Nbt::Longs cells;
                while (nbt.next(&type, &name)) {
                    if (name == "Y")
                        y = static_cast<int>(nbt.whole(type));
                    else if (name == "biomes" && type == Nbt::Compound)
                        biomesIn(nbt, &palette, &cells);
                    else
                        nbt.skip(type);
                }
                if (!palette.isEmpty() && y > out.sectionY) {
                    out.sectionY = y;
                    out.palette = palette;
                    out.cells = cells;
                }
            }
        } else if (name == "structures" && type == Nbt::Compound) {
            startsIn(nbt, &out.starts);
        } else {
            nbt.skip(type);
        }
    }
    out.whole = out.whole && nbt.ok();
    return out;
}

QByteArray biomeIn(const Chunk& chunk, int cell)
{
    if (chunk.palette.size() == 1 || chunk.cells.count == 0)
        return chunk.palette.first();
    int bits = 1;
    while ((qsizetype(1) << bits) < chunk.palette.size())
        bits++;
    const int each = 64 / bits;
    if (cell / each >= chunk.cells.count)
        return {};
    const auto at = static_cast<qsizetype>((chunk.cells.at(cell / each) >> (cell % each * bits)) & ((1ULL << bits) - 1));
    return at < chunk.palette.size() ? chunk.palette.at(at) : QByteArray();
}

void settingsIn(Nbt& nbt, bool overworld, LandType* out, int depth = 0)
{
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (type == Nbt::Compound && depth < 12) {
            const bool within = overworld || name == "minecraft:overworld";
            settingsIn(nbt, within, out, depth + 1);
        } else if (type == Nbt::String) {
            const bool told = overworld && (name == "type" || name == "settings");
            const bool old = name == "generatorName";
            const QByteArrayView value = nbt.text();
            if (told && *out == LandType::Unsaid && (value == "minecraft:noise" || value == "minecraft:overworld"))
                *out = LandType::Usual;
            if ((told && value == "minecraft:flat") || (old && value == "flat"))
                *out = LandType::Flat;
            else if ((told && value == "minecraft:large_biomes") || (old && value.toByteArray().toLower() == "largebiomes"))
                *out = LandType::Large;
            else if (old && *out == LandType::Unsaid)
                *out = LandType::Usual;
        } else {
            nbt.skip(type);
        }
    }
}

QByteArray unpacked(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > BIGGEST)
        return {};
    return unpackDat(file.readAll()).value_or(QByteArray());
}

}  // namespace

LandType landTypeIn(QByteArrayView bytes)
{
    LandType out = LandType::Unsaid;
    Nbt nbt(bytes);
    if (nbt.enterRoot())
        settingsIn(nbt, false, &out);
    return out;
}

LandType landTypeOf(const QString& worldFolder)
{
    // 26.1 and later keep it in a file of its own.
    for (const char* name : { "/data/minecraft/world_gen_settings.dat", "/level.dat" }) {
        const QByteArray bytes = unpacked(worldFolder + QLatin1String(name));
        if (bytes.isEmpty())
            continue;
        if (const LandType type = landTypeIn(bytes); type != LandType::Unsaid)
            return type;
    }
    return LandType::Unsaid;
}

SeedAgreement::Word SeedAgreement::word() const
{
    if (looked < 40)
        return Word::Untested;
    if (same * 100 < looked * 70 || foreign * 100 > looked * 3)
        return Word::Different;
    if (same * 100 < looked * 95)
        return Word::Partly;
    return places >= 4 && found * 2 < places ? Word::Moved : Word::Same;
}

SeedAgreement agreementOf(const SeedMap& map, Ground ground, const QList<RegionFile>& land, const std::atomic_bool* stop)
{
    SeedAgreement out;
    QList<RegionFile> files;
    for (const RegionFile& file : land) {
        if (file.size > 3 * SECTOR && file.size < BIGGEST)
            files.append(file);
    }
    const qsizetype step = std::max<qsizetype>(1, files.size() / REGIONS);
    for (qsizetype f = 0; f < files.size() && f / step < REGIONS; f += step) {
        if (stop && stop->load(std::memory_order_relaxed))
            return {};
        const RegionFile& region = files.at(f);
        QFile file(region.path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QByteArray bytes = file.readAll();
        const auto head = RegionHead::from(bytes, bytes.size());
        if (!head)
            continue;
        const auto chunkAt = [&](int i) {
            const RegionHead::Slot& slot = head->table[static_cast<size_t>(i)];
            if (!slot.there())
                return Chunk();
            const Unpacked unpackedChunk = unpackChunk(storedChunk(bytes, slot));
            if (unpackedChunk.state != Unpacked::State::Fine)
                return Chunk();
            // What it says stays good only while the bytes are there, so it is used up right here.
            Chunk chunk = chunkIn(unpackedChunk.bytes);
            if (chunk.whole && !chunk.palette.isEmpty() && chunk.sectionY > -64 && chunk.sectionY < 128) {
                for (const int cell : { 0, 10 }) {
                    const int cellX = (region.place.x * 32 + (i & 31)) * 4 + (cell & 3);
                    const int cellZ = (region.place.z * 32 + (i >> 5)) * 4 + (cell >> 2);
                    const QByteArray there = biomeIn(chunk, 48 + cell);
                    out.looked++;
                    if (!there.startsWith("minecraft:"))
                        out.foreign++;
                    if (there == map.biomeOfCell(ground, cellX, chunk.sectionY * 4 + 3, cellZ))
                        out.same++;
                }
            }
            chunk.cells = {};
            return chunk;
        };
        int taken = 0;
        // All over the region, not its first rows.
        for (int n = 0; n < CHUNKS && taken < CHUNKS_EACH; n++) {
            if (chunkAt(n * 397 % CHUNKS).whole)
                taken++;
        }
        const QRect blocks(region.place.x * 512, region.place.z * 512, 512, 512);
        for (const SeedPlace& place : map.within(ground, blocks, 64, stop)) {
            const int i = ((place.z >> 4) & 31) * 32 + ((place.x >> 4) & 31);
            const int before = out.looked;
            const int sameBefore = out.same;
            const int foreignBefore = out.foreign;
            const Chunk chunk = chunkAt(i);
            out.looked = before;
            out.same = sameBefore;
            out.foreign = foreignBefore;
            if (!chunk.whole)
                continue;
            out.places++;
            const QByteArray word = wordOf(place.spot).toLatin1();
            if (std::any_of(chunk.starts.cbegin(), chunk.starts.cend(), [&word](const QByteArray& start) { return start.contains(word); }))
                out.found++;
        }
    }
    return out;
}

void Trodden::add(const RegionFile& file)
{
    QFile in(file.path);
    if (!in.open(QIODevice::ReadOnly))
        return;
    const auto head = RegionHead::read(in);
    if (!head)
        return;
    QBitArray there(CHUNKS);
    for (int i = 0; i < CHUNKS; i++)
        there.setBit(i, head->table[static_cast<size_t>(i)].there());
    m_regions.insert(keyOf(file.place.x, file.place.z), there);
}

bool Trodden::has(int chunkX, int chunkZ) const
{
    const auto region = m_regions.constFind(keyOf(chunkX >> 5, chunkZ >> 5));
    return region != m_regions.constEnd() && region->testBit((chunkZ & 31) * 32 + (chunkX & 31));
}

}  // namespace WorldSpace
