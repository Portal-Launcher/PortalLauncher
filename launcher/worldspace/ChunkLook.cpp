// SPDX-License-Identifier: GPL-3.0-only
#include "ChunkLook.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace WorldSpace {

namespace {

constexpr int BLOCKS = 4096;

// A number out of longs that hold as many as fit whole, or run over into the next one.
int packed(const Nbt::Longs& from, int bits, bool runsOver, int index)
{
    const quint64 mask = (quint64(1) << bits) - 1;
    if (!runsOver) {
        const int each = 64 / bits;
        const qsizetype at = index / each;
        if (at >= from.count)
            return 0;
        return static_cast<int>((from.at(at) >> ((index % each) * bits)) & mask);
    }
    const qint64 bit = static_cast<qint64>(index) * bits;
    const qsizetype at = bit >> 6;
    const int shift = static_cast<int>(bit & 63);
    if (at >= from.count)
        return 0;
    quint64 value = from.at(at) >> shift;
    if (shift + bits > 64 && at + 1 < from.count)
        value |= from.at(at + 1) << (64 - shift);
    return static_cast<int>(value & mask);
}

int bitsFor(size_t many, int least)
{
    return many <= 1 ? least : std::max(least, static_cast<int>(std::bit_width(many - 1)));
}

int half(QByteArrayView nibbles, int index)
{
    if ((index >> 1) >= nibbles.size())
        return 0;
    const auto two = static_cast<uchar>(nibbles.at(index >> 1));
    return (index & 1) != 0 ? two >> 4 : two & 15;
}

QRgb mixed(QRgb a, QRgb b, double part)
{
    const auto one = [part](int x, int y) { return static_cast<int>(x + (y - x) * part + 0.5); };
    return qRgb(one(qRed(a), qRed(b)), one(qGreen(a), qGreen(b)), one(qBlue(a), qBlue(b)));
}

// Light goes on being swallowed, so the first few blocks of water matter most.
double murk(int depth)
{
    static const auto table = [] {
        std::array<double, 64> t{};
        for (size_t i = 0; i < t.size(); i++)
            t[i] = 0.42 + 0.5 * (1.0 - std::exp(-static_cast<double>(i) * 0.11));
        return t;
    }();
    return table[static_cast<size_t>(std::clamp(depth, 0, 63))];
}

}  // namespace

const ChunkLook& ChunkReader::read(QByteArrayView bytes)
{
    m_out = {};
    m_used = 0;
    m_status.clear();
    m_biomeInts = {};
    m_biomeBytes = {};
    m_kinds.clear();

    Nbt nbt(bytes);
    if (!nbt.enterRoot())
        return m_out;
    walk(nbt);
    if (!nbt.ok())
        return m_out;
    m_out.good = true;
    // Before 1.13 there was no word for it; a chunk that is there is finished.
    m_out.finished = m_status.isEmpty() ? m_used > 0
                                        : m_status.endsWith("full") || m_status == "fullchunk" || m_status == "postprocessed" || m_status == "mobs_spawned";
    for (auto it = m_kinds.cbegin(); it != m_kinds.cend(); ++it) {
        if (*it > m_out.mostCount) {
            m_out.mostCount = *it;
            // The names point into what was read, which the caller may let go of.
            m_out.most = QByteArray(it.key().constData(), it.key().size());
        }
    }
    if (m_out.finished) {
        for (size_t i = 0; i < m_used; i++)
            makeReady(m_sections[i], nbt);
        std::sort(m_sections.begin(), m_sections.begin() + static_cast<std::ptrdiff_t>(m_used), [](const Section& a, const Section& b) { return a.y > b.y; });
        look();
    }
    return m_out;
}

void ChunkReader::walk(Nbt& nbt, bool inLevel)
{
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (name == "Level" && type == Nbt::Compound && !inLevel)
            walk(nbt, true);
        else if (name == "DataVersion")
            m_out.dataVersion = static_cast<int>(nbt.whole(type));
        else if (name == "InhabitedTime")
            m_out.lived = nbt.whole(type);
        else if (name == "Status" && type == Nbt::String)
            m_status = nbt.text().toByteArray();
        else if ((name == "sections" || name == "Sections") && type == Nbt::List)
            takeSections(nbt, type);
        else if ((name == "block_entities" || name == "TileEntities") && type == Nbt::List)
            takeCounted(nbt, type, &m_out.blockEntities);
        else if (name == "Entities" && type == Nbt::List)
            takeCounted(nbt, type, &m_out.creatures);
        else if (name == "Biomes" && type == Nbt::IntArray)
            m_biomeInts = nbt.ints();
        else if (name == "Biomes" && type == Nbt::ByteArray)
            m_biomeBytes = nbt.bytes();
        else
            nbt.skip(type);
    }
}

void ChunkReader::takeCounted(Nbt& nbt, Nbt::Type, int* count)
{
    Nbt::Type of = Nbt::End;
    const qint32 many = nbt.list(&of);
    if (of != Nbt::Compound) {
        for (qint32 i = 0; i < many && nbt.ok(); i++)
            nbt.skip(of);
        return;
    }
    *count += many;
    Nbt::Type type;
    QByteArrayView name;
    for (qint32 i = 0; i < many && nbt.ok(); i++) {
        while (nbt.next(&type, &name)) {
            if (name == "id" && type == Nbt::String) {
                const QByteArrayView id = nbt.text();
                m_kinds[QByteArray::fromRawData(id.data(), id.size())]++;
            } else {
                nbt.skip(type);
            }
        }
    }
}

int ChunkReader::countIn(QByteArrayView bytes, QByteArray* most, int* mostCount)
{
    Blocks none;
    ChunkReader reader(none);
    Nbt nbt(bytes);
    if (!nbt.enterRoot())
        return -1;
    reader.walk(nbt);
    if (!nbt.ok())
        return -1;
    *mostCount = 0;
    for (auto it = reader.m_kinds.cbegin(); it != reader.m_kinds.cend(); ++it) {
        if (*it > *mostCount) {
            *mostCount = *it;
            *most = QByteArray(it.key().constData(), it.key().size());
        }
    }
    return reader.m_out.creatures;
}

void ChunkReader::takeSections(Nbt& nbt, Nbt::Type)
{
    Nbt::Type of = Nbt::End;
    const qint32 many = nbt.list(&of);
    for (qint32 i = 0; i < many && nbt.ok(); i++) {
        if (of == Nbt::Compound)
            takeSection(nbt);
        else
            nbt.skip(of);
    }
}

void ChunkReader::takeSection(Nbt& nbt)
{
    if (m_used == m_sections.size())
        m_sections.emplace_back();
    Section& s = m_sections[m_used];
    // The lists keep their room from chunk to chunk.
    std::vector<quint16> ids = std::move(s.ids);
    std::vector<quint16> biomeIds = std::move(s.biomeIds);
    s = {};
    s.ids = std::move(ids);
    s.biomeIds = std::move(biomeIds);
    s.ids.clear();
    s.biomeIds.clear();

    Nbt::Type type;
    QByteArrayView name;
    const auto container = [&nbt](const char** palette, Nbt::Longs* states) {
        Nbt::Type inner;
        QByteArrayView what;
        while (nbt.next(&inner, &what)) {
            if (what == "palette" && inner == Nbt::List) {
                *palette = nbt.place();
                nbt.skip(inner);
            } else if (what == "data" && inner == Nbt::LongArray) {
                *states = nbt.longs();
            } else {
                nbt.skip(inner);
            }
        }
    };
    while (nbt.next(&type, &name)) {
        if (name == "Y")
            s.y = static_cast<int>(nbt.whole(type));
        else if (name == "block_states" && type == Nbt::Compound)
            container(&s.palette, &s.states);
        else if (name == "biomes" && type == Nbt::Compound)
            container(&s.biomes, &s.biomeStates);
        else if (name == "Palette" && type == Nbt::List) {
            s.palette = nbt.place();
            nbt.skip(type);
        } else if (name == "BlockStates" && type == Nbt::LongArray)
            s.states = nbt.longs();
        else if (name == "Blocks" && type == Nbt::ByteArray)
            s.numbers = nbt.bytes();
        else if (name == "Add" && type == Nbt::ByteArray)
            s.more = nbt.bytes();
        else if (name == "Data" && type == Nbt::ByteArray)
            s.meta = nbt.bytes();
        else
            nbt.skip(type);
    }
    // Sections with only light in them are not land.
    if (nbt.ok() && s.y >= -128 && s.y < 256 && (s.palette || s.numbers.size() == BLOCKS))
        m_used++;
}

void ChunkReader::makeReady(Section& s, const Nbt& nbt)
{
    if (!s.palette) {
        s.empty = std::all_of(s.numbers.begin(), s.numbers.end(), [](char c) { return c == 0; }) && s.more.isEmpty();
        return;
    }
    Nbt list = nbt.from(s.palette);
    Nbt::Type of = Nbt::End;
    const qint32 many = list.list(&of);
    s.empty = true;
    Nbt::Type type;
    QByteArrayView name;
    for (qint32 i = 0; i < many && i < BLOCKS && list.ok(); i++) {
        quint16 id = 0;
        if (of == Nbt::Compound) {
            while (list.next(&type, &name)) {
                if (name == "Name" && type == Nbt::String)
                    id = m_blocks.idOf(list.text());
                else
                    list.skip(type);
            }
        } else if (of == Nbt::String) {
            id = m_blocks.idOf(list.text());
        } else {
            list.skip(of);
        }
        s.ids.push_back(id);
        s.empty = s.empty && m_blocks.look(id).see == See::Through;
    }
    if (s.ids.empty()) {
        s.empty = true;
        return;
    }
    s.bits = bitsFor(s.ids.size(), 4);
    // How many longs there are says which of the two ways it is; the version is not always told.
    const int whole = (BLOCKS + 64 / s.bits - 1) / (64 / s.bits);
    s.runsOver = s.states.count != whole && s.states.count == (BLOCKS * s.bits + 63) / 64;

    if (s.biomes) {
        Nbt biomes = nbt.from(s.biomes);
        const qint32 kinds = biomes.list(&of);
        for (qint32 i = 0; i < kinds && i < 64 && of == Nbt::String && biomes.ok(); i++)
            s.biomeIds.push_back(m_blocks.biomeOf(biomes.text()));
    }
}

quint16 ChunkReader::blockAt(const Section& s, int x, int y, int z)
{
    const int index = (y << 8) | (z << 4) | x;
    if (s.palette) {
        if (s.ids.size() == 1 || s.states.count == 0)
            return s.ids.front();
        const auto at = static_cast<size_t>(packed(s.states, s.bits, s.runsOver, index));
        return at < s.ids.size() ? s.ids[at] : quint16(0);
    }
    const int number = static_cast<uchar>(s.numbers.at(index)) | (half(s.more, index) << 8);
    return number == 0 ? quint16(0) : m_blocks.idOfNumber(number, half(s.meta, index));
}

BiomeLook ChunkReader::biomeAt(const Section& s, int x, int y, int z) const
{
    if (!s.biomeIds.empty()) {
        if (s.biomeIds.size() == 1 || s.biomeStates.count == 0)
            return m_blocks.biome(s.biomeIds.front());
        const auto at = static_cast<size_t>(packed(s.biomeStates, bitsFor(s.biomeIds.size(), 1), false, ((y >> 2) << 4) | ((z >> 2) << 2) | (x >> 2)));
        return m_blocks.biome(at < s.biomeIds.size() ? s.biomeIds[at] : quint16(0));
    }
    int number = -1;
    if (m_biomeInts.count == 256) {
        number = m_biomeInts.at((z << 4) | x);
    } else if (m_biomeInts.count >= 1024) {
        const int level = std::clamp((s.y * 16 + y) >> 2, 0, static_cast<int>(m_biomeInts.count / 16) - 1);
        number = m_biomeInts.at((level << 4) | ((z >> 2) << 2) | (x >> 2));
    } else if (m_biomeBytes.size() == 256) {
        number = static_cast<uchar>(m_biomeBytes.at((z << 4) | x));
    }
    return number < 0 ? BiomeLook{} : m_blocks.biome(m_blocks.biomeOfNumber(number));
}

void ChunkReader::look()
{
    // Every column is followed down from the sky until something is there to see. Bedrock can be the roof of a dimension:
    // then what counts is the ground under the first open space below it, which is where people walk in the Nether.
    enum class At : quint8 { Sky, Roof, UnderRoof, InWater, Done };
    struct Column {
        At at = At::Sky;
        QRgb roof = 0;
        qint16 roofHeight = 0;
        QRgb water = 0;
        qint16 surface = 0;
    };
    std::array<Column, 256> columns{};
    int open = 256;

    const auto colourOf = [this](const Section& s, const BlockLook& block, int x, int y, int z) -> QRgb {
        if (block.tint == Tint::None)
            return block.colour | 0xff000000;
        const BiomeLook biome = biomeAt(s, x, y, z);
        return block.tint == Tint::Grass ? biome.grass : block.tint == Tint::Leaves ? biome.leaves : biome.water;
    };

    for (size_t n = 0; n < m_used && open > 0; n++) {
        const Section& s = m_sections[n];
        for (int i = 0; i < 256; i++) {
            Column& c = columns[static_cast<size_t>(i)];
            if (c.at == At::Done)
                continue;
            if (s.empty) {
                if (c.at == At::Roof)
                    c.at = At::UnderRoof;
                continue;
            }
            const int x = i & 15;
            const int z = i >> 4;
            for (int y = 15; y >= 0 && c.at != At::Done; y--) {
                const BlockLook& block = m_blocks.look(blockAt(s, x, y, z));
                const auto height = static_cast<qint16>(s.y * 16 + y);
                const auto done = [&](QRgb colour, qint16 at) {
                    m_out.colour[static_cast<size_t>(i)] = colour;
                    m_out.height[static_cast<size_t>(i)] = at;
                    c.at = At::Done;
                    open--;
                };
                if (block.see == See::Through) {
                    if (c.at == At::Roof)
                        c.at = At::UnderRoof;
                    continue;
                }
                if (c.at == At::Roof)
                    continue;
                if (block.see == See::Water) {
                    if (c.at != At::InWater) {
                        c.at = At::InWater;
                        c.water = colourOf(s, block, x, y, z);
                        c.surface = height;
                    }
                    continue;
                }
                if (c.at == At::InWater) {
                    const int depth = c.surface - height;
                    // Deep water is darker as well as bluer.
                    const QRgb deep = mixed(c.water, 0xff10204a, std::min(0.55, depth * 0.018));
                    done(mixed(colourOf(s, block, x, y, z), deep, murk(depth)), c.surface);
                    continue;
                }
                if (block.see == See::Bedrock && c.at == At::Sky) {
                    c.at = At::Roof;
                    c.roof = block.colour;
                    c.roofHeight = height;
                    continue;
                }
                done(colourOf(s, block, x, y, z), height);
            }
        }
    }
    // A floor of bedrock with nothing under it, and water without a floor.
    for (size_t i = 0; i < 256 && open > 0; i++) {
        const Column& c = columns[i];
        if (c.at == At::Done)
            continue;
        if (c.at == At::InWater) {
            m_out.colour[i] = c.water;
            m_out.height[i] = c.surface;
        } else if (c.roof != 0) {
            m_out.colour[i] = c.roof;
            m_out.height[i] = c.roofHeight;
        }
    }
}

}  // namespace WorldSpace
