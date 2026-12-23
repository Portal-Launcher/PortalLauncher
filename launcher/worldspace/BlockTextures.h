// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QStringList>

#include <atomic>

#include "Blocks.h"

namespace WorldSpace {

// The colours of blocks from the textures in these jars, the game's own and the mods': what the player sees when they
// look down in this very version and with these very mods. What was learned from a jar is kept in `folder` for as long as
// the jar stays the same. A jar that cannot be read teaches nothing.
Colours coloursFrom(const QStringList& jars, const QString& folder, const std::atomic_bool* stop);

// What the numbers of a world before 1.13 stand for, as Forge wrote it into level.dat. Empty for a world without mods.
QHash<int, QByteArray> numbersOf(const QString& world);

}  // namespace WorldSpace
