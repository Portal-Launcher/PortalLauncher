// SPDX-License-Identifier: GPL-3.0-only
#include "HeavyPlaces.h"

#include <QHash>

#include <algorithm>
#include <cstdlib>
#include <iterator>

namespace WorldSpace {

namespace {
constexpr int TIMES_USUAL = 4;
constexpr qint64 LEAST = 24 * 1024;
// With one ordinary chunk between them they still belong together: a wall, a yard.
constexpr int NEXT_TO = 2;
}  // namespace

QList<HeavyPlace> placesOf(const QList<Heavy>& chunks, qint64 usual)
{
    const qint64 least = std::max(LEAST, usual * TIMES_USUAL);
    QList<Heavy> left;
    std::copy_if(chunks.cbegin(), chunks.cend(), std::back_inserter(left), [least](const Heavy& one) { return one.bytes >= least; });

    QList<HeavyPlace> out;
    while (!left.isEmpty()) {
        QList<Heavy> together{ left.takeFirst() };
        for (qsizetype i = 0; i < together.size(); i++) {
            const Heavy at = together.at(i);
            for (qsizetype j = left.size() - 1; j >= 0; j--) {
                if (std::abs(left.at(j).chunkX - at.chunkX) <= NEXT_TO && std::abs(left.at(j).chunkZ - at.chunkZ) <= NEXT_TO)
                    together.append(left.takeAt(j));
            }
        }
        HeavyPlace place;
        int lastX = together.first().chunkX;
        int lastZ = together.first().chunkZ;
        place.chunkX = lastX;
        place.chunkZ = lastZ;
        QHash<QByteArray, int> counts;
        for (const Heavy& one : together) {
            place.chunkX = std::min(place.chunkX, one.chunkX);
            place.chunkZ = std::min(place.chunkZ, one.chunkZ);
            lastX = std::max(lastX, one.chunkX);
            lastZ = std::max(lastZ, one.chunkZ);
            place.bytes += one.bytes;
            place.things += one.things;
            if (one.mostCount > 0)
                counts[one.most] += one.mostCount;
        }
        place.chunks = static_cast<int>(together.size());
        place.wide = lastX - place.chunkX + 1;
        place.deep = lastZ - place.chunkZ + 1;
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
            // The name decides between two of the same number, so the words do not change from one look to the next.
            if (it.value() > place.mostCount || (it.value() == place.mostCount && it.key() < place.most)) {
                place.most = it.key();
                place.mostCount = it.value();
            }
        }
        out.append(place);
    }
    std::sort(out.begin(), out.end(), [](const HeavyPlace& a, const HeavyPlace& b) { return a.bytes > b.bytes; });
    return out;
}

}  // namespace WorldSpace
