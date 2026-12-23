// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

#include "Nbt.h"
#include "WorldFiles.h"

// Which blocks, things, creatures and places of mods a world has in it, and which ones a set of mods knows. Together they say what
// would be gone from a world before any game has opened it. Minecraft's own are left out: the game converts those itself.
namespace WorldSpace {

struct WorldIds {
    // By name ("create:shaft"): in how many chunks a block is, and how often a thing or a creature is there.
    QHash<QByteArray, int> blocks;
    QHash<QByteArray, int> things;
    QHash<QByteArray, int> creatures;
    // Biomes, structures and dimensions: a mod can have made the land without a block of its own in it.
    QHash<QByteArray, int> places;
    // What players carry, Minecraft's own included: how many stacks of each.
    QHash<QByteArray, int> carried;
    int chunks = 0;
    int unread = 0;      // chunks and files that could not be read, so nobody can say what is in them
    bool whole = false;  // false when it was stopped
    // Biomes are written as numbers before 1.18, and nobody can say whose they are.
    bool placesByNumber = false;

    void operator+=(const WorldIds& other);
};

// One chunk, unpacked, of a region or an entities file. `numbers` names the blocks of worlds up to 1.12.
bool addChunk(QByteArrayView bytes, WorldIds* out, const QHash<int, QByteArray>& numbers = {});
// level.dat's bytes or a player's, unpacked.
bool addPlayer(QByteArrayView bytes, WorldIds* out);

// Reads all of a world with a few threads. `told` hears how far it is, 0..1, on one of them.
WorldIds idsOf(const QString& world, const Content& content, const std::atomic_bool* stop = nullptr, const std::function<void(double)>& told = {});
// Only the players.
WorldIds playersOf(const QString& world);

struct KnownIds {
    QSet<QByteArray> blocks;
    QSet<QByteArray> things;
    QSet<QByteArray> places;
    // Namespace -> the file it is from. Mods write into each other's (a recipe for somebody else's machine), so it is the
    // one with the most in it.
    QHash<QByteArray, QString> spaces;
    // Files that could not be read: what they bring is not known.
    QStringList unread;
};
// From the pictures and models in the jars, and in the jars inside them.
KnownIds idsIn(const QStringList& jars, const std::atomic_bool* stop = nullptr);

}  // namespace WorldSpace
