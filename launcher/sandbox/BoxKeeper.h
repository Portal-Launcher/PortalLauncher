// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

// Puts sandboxes away that nobody plays in any more: the instance is gone, or plays without one. Its entries come off the files,
// and the folder Windows kept for it goes. In the background, and never while a game is being put in one.
namespace Sandbox::Keeper {

// In a while: after a start of Portal, or when the setting or an instance changed. The last call counts.
void lookIn(int ms);
// A game is about to start in one. Ends what is under way; it is looked at again later.
void makeWay();

// The uninstaller runs Portal with this, and it takes back everything for everybody: -1 when this start is an ordinary one.
int runForUninstaller(int argc, char* argv[]);

}  // namespace Sandbox::Keeper
