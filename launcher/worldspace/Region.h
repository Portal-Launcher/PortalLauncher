// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QFile>
#include <QString>
#include <QStringView>

#include <array>
#include <optional>

// A region file: 32 by 32 chunks, each in whole sectors of 4 KB, with a list of where each one is at its start.
namespace WorldSpace {

constexpr int CHUNKS = 1024;
constexpr qint64 SECTOR = 4096;

struct RegionPlace {
    int x = 0;
    int z = 0;
    bool operator==(const RegionPlace&) const = default;
};
// From "r.-1.4.mca"; nothing for any other name. Also Minecraft's older .mcr files are left out: they are from 2011.
std::optional<RegionPlace> regionPlace(QStringView fileName);
QString regionName(RegionPlace place);
// Where a chunk too big for a region file is, next to it.
QString bigChunkName(int chunkX, int chunkZ);

struct RegionHead {
    struct Slot {
        quint32 first = 0;    // sector it starts at; 0 is none
        quint32 sectors = 0;  // how many it takes
        quint32 saved = 0;    // when, in seconds
        bool there() const { return first >= 2 && sectors > 0; }
    };
    std::array<Slot, CHUNKS> table{};
    int chunks = 0;
    qint64 used = 0;  // bytes in sectors that belong to a chunk, and the list itself

    static std::optional<RegionHead> read(QFile& file);
    static std::optional<RegionHead> from(QByteArrayView head, qint64 fileSize);
};

// The bytes of one chunk as they are stored: its length, how it is packed, the data. Empty when the list lies.
QByteArrayView storedChunk(QByteArrayView region, const RegionHead::Slot& slot);

}  // namespace WorldSpace
