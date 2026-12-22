// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>

#include <array>
#include <vector>

#include "Blocks.h"
#include "Nbt.h"

// One chunk as it looks from above, and what is in it. Reads every way Minecraft has stored chunks since 1.2: numbers
// (to 1.12), a palette that runs over its longs (1.13 to 1.15) and one that does not (from 1.16), under "Level" or not.
namespace WorldSpace {

struct ChunkLook {
    // The whole chunk could be walked. Without it nothing here means anything.
    bool good = false;
    // It is finished land. One that was only begun has a size and nothing to see.
    bool finished = false;
    int dataVersion = 0;
    // Ticks somebody was near; -1 when the chunk does not say.
    qint64 lived = -1;
    int blockEntities = 0;
    int creatures = 0;  // only before 1.17, where they are in the chunk
    // The kind there is most of among chests, hoppers and signs, when there are many.
    QByteArray most;
    int mostCount = 0;

    std::array<QRgb, 256> colour{};  // 0 is nothing there
    std::array<qint16, 256> height{};
};

class ChunkReader {
   public:
    explicit ChunkReader(Blocks& blocks) : m_blocks(blocks) {}

    // `bytes` is the chunk unpacked. The result is good until the next one is read.
    const ChunkLook& read(QByteArrayView bytes);

    // How many things are in a chunk of an entities file, and the kind there is most of.
    static int countIn(QByteArrayView bytes, QByteArray* most, int* mostCount);

   private:
    struct Section {
        int y = 0;
        // From 1.13 on
        const char* palette = nullptr;  // where its list starts
        Nbt::Longs states;
        const char* biomes = nullptr;
        Nbt::Longs biomeStates;
        // To 1.12
        QByteArrayView numbers;
        QByteArrayView more;
        QByteArrayView meta;

        bool ready = false;
        bool empty = false;  // nothing but air
        int bits = 0;
        bool runsOver = false;
        std::vector<quint16> ids;
        std::vector<quint16> biomeIds;
    };

    void walk(Nbt& nbt, bool inLevel = false);
    void takeSections(Nbt& nbt, Nbt::Type type);
    void takeSection(Nbt& nbt);
    void takeCounted(Nbt& nbt, Nbt::Type type, int* count);
    void makeReady(Section& section, const Nbt& nbt);
    quint16 blockAt(const Section& section, int x, int y, int z);
    BiomeLook biomeAt(const Section& section, int x, int y, int z) const;
    void look();

    Blocks& m_blocks;
    ChunkLook m_out;
    std::vector<Section> m_sections;
    size_t m_used = 0;
    QByteArray m_status;
    // To 1.17 the biomes are one list for the chunk.
    Nbt::Ints m_biomeInts;
    QByteArrayView m_biomeBytes;
    QHash<QByteArray, int> m_kinds;
};

}  // namespace WorldSpace
