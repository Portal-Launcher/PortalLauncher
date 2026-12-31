// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

class QIODevice;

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

// The end of the log at `path`, at most `bytes` of it, when something was written to it at `since` (milliseconds since
// 1970) or later. Else nothing: until a game opens its log, the file there is the one of the run before.
QString logSince(const QString& path, double since, qint64 bytes);

// Seconds since midnight from "[20:14:03] [Render thread/INFO]" or "[19Dec2026 20:14:03.123] [...]", or -1.
int clockOf(const QByteArray& line);

// What a whole log says about how the game went, read line by line, so a log of any size will do.
struct Facts {
    int stage = Started;
    // Seconds spent in a world or on a server, by the times at the start of the lines. 0 when the lines have none.
    int worldSeconds = 0;
    // The game wrote that it was closing, whatever it did after.
    bool stopping = false;
};
Facts read(QIODevice& log);

// A game that got as far as a world, for long enough to say that the pack works.
constexpr int kGoodWorldSeconds = 5 * 60;

// A test that got to `test` shows it got past a crash that happened at `crash`: it went further, and
// at least to the first frames (a start that dies before its window tells nothing yet).
bool past(int crash, int test);

}  // namespace RunStage
