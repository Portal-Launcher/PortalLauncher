// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "playflow/PlayRun.h"

namespace Portal {

class InstanceItem;
class Library;

// The mods, looked at between pressing Play and the start: what would stop the game before it opens, said in a
// sentence, with the one press that puts it right. Reads the jars on another thread, gives up after a few seconds
// rather than hold the start, and says nothing about mods that have started like this before.
PlayFlow::PlayRun::Mods lookAtMods(Library* library, InstanceItem* item);

}  // namespace Portal
