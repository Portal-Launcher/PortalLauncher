// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QSet>

#include "NbtTree.h"

// A game without a mod does not know that mod's blocks and things, and leaves them out when it saves a chunk. So they are
// copied out before that, and put back into the same places once the mod is there again, wherever nothing else has taken them.
namespace ModKeep {

// The parts before the colon ("create") of mods that are not there.
using Spaces = QSet<QByteArray>;

struct Count {
    int blocks = 0;
    int things = 0;     // stacks
    int creatures = 0;  // and everything else that is not a block: carts, dropped things
    Count& operator+=(const Count& other);
    bool any() const { return blocks + things + creatures > 0; }
};

// Quick and on the safe side: whether there is anything of them in these bytes at all.
bool mentions(QByteArrayView bytes, const Spaces& spaces);
bool mentions(const Tag& tag, const Spaces& spaces);

// What a chunk would lose: of the land or of an entities file. An empty compound when nothing.
Tag keepChunk(const Tag& chunk, const Spaces& away, Count* count);
// Puts it back. What is of a mod that is still away, or has no room, stays in `kept`; the rest is taken out of it. False when
// the chunk did not have to be changed.
bool giveChunk(Tag* chunk, Tag* kept, const Spaces& away, Count* count);
// An entities file has no chunk where nothing lives.
Tag emptyEntities(const Tag& kept, int x, int z);

// The same for a file about a player, where only things can go.
Tag keepPlayer(const Tag& file, const Spaces& away, Count* count);
bool givePlayer(Tag* file, Tag* kept, const Spaces& away, Count* count);

bool isEmpty(const Tag& kept);

}  // namespace ModKeep
