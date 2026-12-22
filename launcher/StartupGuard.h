// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Portal never fails to open without saying so. Until its window is up, this keeps a note of how far the start got
// (%LOCALAPPDATA%\PortalLauncher\startup.txt), and:
//  (The note is read by Portal's installer, which cannot change once published: lines 1-4 are state
//  (starting|open|stuck|crashed), what it was doing, process id, error code in hex. Anything new goes after them:
//  line 5 is "closing" once the window is gone.)
//  - a start that takes too long with nothing on the screen asks whether to keep waiting or open in safe mode,
//  - a crash while starting is caught, and the next start offers safe mode,
//  - a start that finds another Portal which does not answer says so, instead of quitting without a word.
// Safe mode draws with Windows' own software renderer and leaves out what is not needed to get in: friends, play
// statistics and Discord. Everything here does nothing on other systems, apart from reading --safe-mode.
namespace StartupGuard {

// First thing in main(), before Qt is set up.
void begin(int argc, char** argv);
bool safeMode();

// This start is the launcher (it did not hand over to a running one): watch it until its window is up.
void primary();
// What the start is doing now, in words that follow "while" ("loading your instances"). Kept as given.
void stage(const char* what);
// A window is on the screen, or nothing more is to be shown (a game launched from a shortcut, a terminal command).
void settled();
// The window is gone and work is being finished. A start that meets this one waits for it instead of offering to end it.
void closing();

enum class HandOver { StartHere, Quit };
// Another start holds the lock but did not take the hand-over. Decides, asking if needed, whether this start goes on
// as the launcher (after ending one that hangs) or leaves.
HandOver handOverFailed();

}  // namespace StartupGuard
