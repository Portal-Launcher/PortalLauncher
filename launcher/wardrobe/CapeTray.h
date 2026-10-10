// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>

// The small rules of the cape picker, kept apart from anything that draws: which cape comes first,
// how many fit in the row beside the label, and what a search finds.
namespace Wardrobe {

struct CapeEntry {
    QString id;
    QString name;
};

// The cape on the account first, then the rest by name the way a person sorts (no regard for capitals).
QList<CapeEntry> orderCapes(QList<CapeEntry> capes, const QString& worn);

// How many of `count` tiles get a place in one row `width` wide. When they do not all fit, the last
// place in the row is kept for the tile that opens the rest, so the answer is one less than fits.
int tilesInRow(int width, int tile, int gap, int count);

// Whether a cape called `name` answers a search for `words`: every word has to be in it somewhere.
bool capeMatches(const QString& name, const QString& words);

}  // namespace Wardrobe