// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>

#include "UpdateFacts.h"

namespace Updates {

// A folder of an instance and the kind of file it holds (mod, resourcepack, shader, datapack).
struct Place {
    QString type;
    QString path;
};

struct Scanned {
    QList<Have> haves;
    // Files in the folders that no .index entry speaks for: nobody can say whether they are current.
    int untracked = 0;
};

// Reads what the .index folders say each file is. Disk work: keep it off the GUI thread.
Scanned scanPlaces(const QList<Place>& places);

}  // namespace Updates
