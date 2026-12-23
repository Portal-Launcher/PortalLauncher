// SPDX-License-Identifier: GPL-3.0-only
#include "Region.h"

#include <QtEndian>

#include <algorithm>
#include <limits>

namespace WorldSpace {

std::optional<RegionPlace> regionPlace(QStringView fileName)
{
    if (!fileName.startsWith(QLatin1String("r.")) || !fileName.endsWith(QLatin1String(".mca")))
        return std::nullopt;
    const QStringView middle = fileName.sliced(2, fileName.size() - 6);
    const qsizetype dot = middle.indexOf(QLatin1Char('.'));
    if (dot <= 0)
        return std::nullopt;
    bool okX = false;
    bool okZ = false;
    const RegionPlace place{ middle.first(dot).toInt(&okX), middle.sliced(dot + 1).toInt(&okZ) };
    // The world ends at 30 million blocks, which is region 58594.
    constexpr int FAR = 70000;
    if (!okX || !okZ || std::abs(place.x) > FAR || std::abs(place.z) > FAR)
        return std::nullopt;
    return place;
}

QString regionName(RegionPlace place)
{
    return QStringLiteral("r.%1.%2.mca").arg(place.x).arg(place.z);
}

QString bigChunkName(int chunkX, int chunkZ)
{
    return QStringLiteral("c.%1.%2.mcc").arg(chunkX).arg(chunkZ);
}

std::optional<RegionHead> RegionHead::from(QByteArrayView head, qint64 fileSize)
{
    if (head.size() < 2 * SECTOR)
        return std::nullopt;
    RegionHead out;
    out.used = 2 * SECTOR;
    for (int i = 0; i < CHUNKS; i++) {
        const auto place = qFromBigEndian<quint32>(head.data() + i * 4);
        Slot& slot = out.table[static_cast<size_t>(i)];
        slot.first = place >> 8;
        slot.sectors = place & 0xffU;
        slot.saved = qFromBigEndian<quint32>(head.data() + SECTOR + i * 4);
        // One that starts past the end of the file is not there, whatever the list says.
        if (!slot.there() || slot.first * SECTOR >= fileSize) {
            slot = {};
            continue;
        }
        out.chunks++;
        out.used += slot.sectors * SECTOR;
    }
    return out;
}

std::optional<RegionHead> RegionHead::read(QFile& file)
{
    if (file.size() < 2 * SECTOR || !file.seek(0))
        return std::nullopt;
    const QByteArray head = file.read(2 * SECTOR);
    return from(head, file.size());
}

QByteArrayView storedChunk(QByteArrayView region, const RegionHead::Slot& slot)
{
    if (!slot.there())
        return {};
    const qint64 at = slot.first * SECTOR;
    if (at + 5 > region.size())
        return {};
    // The last chunk of a file is not always filled up to a whole sector.
    const qint64 most = std::min<qint64>(slot.sectors * SECTOR, region.size() - at);
    const qint64 length = 4 + static_cast<qint64>(qFromBigEndian<quint32>(region.data() + at));
    if (length < 5 || length > most)
        return {};
    return region.sliced(at, length);
}

}  // namespace WorldSpace
