// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

#include "minecraft/runtime/LoaderNeeds.h"

// Which set of mods an instance got to the title screen with. Nothing is checked, and nothing is asked, about a
// set that has shown that it starts: the game knows better than anything read from the jars.
namespace PlayFlow {

// A mark for the jars that are switched on, with the loader and the game they run on. Names, sizes and times only.
QString modsMark(const QString& modsFolder, const Runtime::LoaderFacts& facts);

// Kept in one small file. The set that is starting now, that it got there, and whether one did.
void modsStarting(const QString& instanceId, const QString& mark);
void modsReached(const QString& instanceId);
bool modsProved(const QString& instanceId, const QString& mark);

}  // namespace PlayFlow
