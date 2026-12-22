// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

class BaseInstance;

// Whether the files of an instance are what they should be, for whoever is about to use them: start the game, copy the
// instance, pack it into a file. What an update or a search for a broken mod left half done is put right first.
namespace InstanceReady {

// The files are all of one version of the pack. Empty, or why they are not.
QString whole(BaseInstance* instance);
// That, and the mods that are on are the ones the player has on. Empty, or why not.
QString unsettled(BaseInstance* instance);

// Takes the name and the version of an update that is in place into the settings. False when there is nothing to take,
// or they could not be saved yet; then it is asked again the next time.
bool takeUpdate(BaseInstance* instance);

}  // namespace InstanceReady
