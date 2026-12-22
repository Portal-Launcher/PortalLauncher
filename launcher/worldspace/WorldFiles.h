// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include <atomic>

#include "Region.h"

// Which files a world has, and what they are for. Looks at names, sizes and times only.
namespace WorldSpace {

enum class Lock {
    Free,
    Held,     // a game has the world open
    Unknown,  // cannot be told, which is treated like Held by whoever wants to change something
};
Lock lockOf(const QString& world);
// Portal itself has the world right now, see WorldHold.
bool heldByPortal(const QString& world);

// What a part of a world is, as the player would sort it.
enum class Kind {
    Land,       // region files
    Creatures,  // entities files
    Places,     // poi: villagers' beds, bells, portals
    Players,    // who was here, what they carry, statistics, advancements
    FarView,    // Distant Horizons and the like: what the land looks like from far away, made again by the mod
    Maps,       // map items, and what map mods keep
    DataPacks,
    ModData,  // what mods keep about the world
    Rest,
};
constexpr int KINDS = 9;

// "31 MB", "6.1 GB": as the pages word a size.
QString sizeWord(qint64 bytes);

// Whether a file is only a name here and its bytes are in OneDrive or the like. Reading it would download it, and with
// it, one by one, the whole world.
bool onlyInTheCloud(const QString& path);

struct RegionFile {
    RegionPlace place;
    QString path;
    qint64 size = 0;
    qint64 modified = 0;
};

struct Dimension {
    QString id;  // "minecraft:the_nether"
    // The folders of its region, entities and poi files, from the world folder.
    QString folder;
    QList<RegionFile> land;
    qint64 landBytes = 0;
    qint64 otherBytes = 0;  // entities, poi and the chunks in files of their own
    // An upgrade to 26.1 or later left this one behind: the game reads the other one. Only ever named, never removed.
    bool leftBehind = false;
    qint64 bytes() const { return landBytes + otherBytes; }
};

struct Content {
    QList<Dimension> dimensions;
    std::array<qint64, KINDS> kinds{};
    // The far-view files, from the world folder.
    QStringList farView;
    qint64 bytes = 0;
    int files = 0;
    bool whole = false;  // false when it was stopped or something could not be listed
};
// Lists the world folder. Links to folders elsewhere are counted as what they are, not followed.
Content contentOf(const QString& world, const std::atomic_bool* stop = nullptr);

// "The Nether", "Twilight Forest"
QString nameOfDimension(const QString& id);
QString nameOfKind(Kind kind);
QString wordOfKind(Kind kind);

}  // namespace WorldSpace
