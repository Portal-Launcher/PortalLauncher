// SPDX-License-Identifier: GPL-3.0-only
#include "CapeTray.h"

#include <algorithm>

namespace Wardrobe {

QList<CapeEntry> orderCapes(QList<CapeEntry> capes, const QString& worn)
{
    std::stable_sort(capes.begin(), capes.end(), [&worn](const CapeEntry& a, const CapeEntry& b) {
        const bool first = !worn.isEmpty() && a.id == worn;
        const bool second = !worn.isEmpty() && b.id == worn;
        if (first != second)
            return first;
        const int byName = a.name.compare(b.name, Qt::CaseInsensitive);
        return byName != 0 ? byName < 0 : a.id < b.id;
    });
    return capes;
}

int tilesInRow(int width, int tile, int gap, int count)
{
    if (count <= 0 || tile <= 0)
        return 0;
    const int fits = std::max(1, (width + gap) / (tile + gap));
    if (count <= fits)
        return count;
    return std::max(1, fits - 1);
}

bool capeMatches(const QString& name, const QString& words)
{
    const QStringList wanted = words.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString& word : wanted) {
        if (!name.contains(word, Qt::CaseInsensitive))
            return false;
    }
    return true;
}

}  // namespace Wardrobe