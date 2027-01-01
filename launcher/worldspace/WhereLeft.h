// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArrayView>
#include <QList>
#include <QString>

// Where the one whose world it is stood when it was saved last, and what they had at hand: for somebody who comes back to
// a world after months. Only reads, and never throws anything at a damaged file.
namespace WorldSpace {

struct WhereLeft {
    struct Spot {
        // "minecraft:the_nether"; empty when there is none.
        QString dimension;
        int x = 0;
        int y = 0;
        int z = 0;
        bool operator==(const Spot&) const = default;
    };
    struct Thing {
        QString id;
        // A name somebody gave it on an anvil, where that is plain text.
        QString name;
        int count = 1;
        bool operator==(const Thing&) const = default;
    };

    bool valid = false;
    Spot here;
    // The bed or anchor they wake up at. Empty when they have none.
    Spot bed;
    // Since 1.19.
    Spot death;
    Thing held;
    // The rest of the bar, left to right.
    QList<Thing> bar;
    int level = 0;
};

// `player` is a file in playerdata, or level.dat with the player in it.
WhereLeft whereLeftFrom(QByteArrayView player);
WhereLeft readWhereLeft(const QString& worldFolder);

}  // namespace WorldSpace
