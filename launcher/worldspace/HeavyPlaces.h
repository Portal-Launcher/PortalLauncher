// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "MapBook.h"

namespace WorldSpace {

// One place a person would call one place, such as a storage hall over nine chunks.
struct HeavyPlace {
    int chunkX = 0;  // its first chunk
    int chunkZ = 0;
    int wide = 1;  // in chunks
    int deep = 1;
    int chunks = 0;  // of those, the heavy ones
    qint64 bytes = 0;
    int things = 0;
    QByteArray most;
    int mostCount = 0;
};

// The heaviest chunks put together into places, biggest first. Only what stands out against a chunk as big as they
// usually are here: where all are alike there is no heaviest place, whatever is on top of the list.
QList<HeavyPlace> placesOf(const QList<Heavy>& chunks, qint64 usual);

}  // namespace WorldSpace
