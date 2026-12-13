// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

// How far a run of the game got, read from its log. Used to tell, without asking, that a test got
// past the point where the crash it is testing for happened.
namespace RunStage {

enum Stage {
    Started = 0,  // Java ran, nothing more is known
    Window = 1,   // the game opened its window
    Frame = 2,    // it drew its first frames (the loading screen)
    Title = 3,    // it reached the title screen
    World = 4,    // it went into a world or onto a server
};

// The furthest stage a log shows. The runtime's own markers ("[portal] title-screen 18234") say it
// exactly when the boost is on; without them the game's plain lines are read.
int reached(const QString& logText);

// A test that got to `test` shows it got past a crash that happened at `crash`: it went further, and
// at least to the first frames (a start that dies before its window tells nothing yet).
bool past(int crash, int test);

}  // namespace RunStage
