// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "crashfix/LogScrub.h"
#include "minecraft/runtime/ModCheck.h"

// What happens to lines between the game (or a log file) and the console: what must not be seen is
// hidden, very long lines are cut, and each line gets its level. Runs on a worker thread.
namespace Portal::LogText {

// How much the console holds. A game that floods its log fills this and no more.
constexpr int kMaxLines = 20000;
constexpr qsizetype kMaxChars = 8 * 1024 * 1024;
// A longer line is not read by anyone, and it is slow to draw.
constexpr qsizetype kMaxLine = 4000;

struct Chunk {
    QStringList text;
    QList<int> levels;
    // True on the line where a warning or an error begins. The lines that go on with it (its stack
    // trace, "Caused by", "... 12 more") are false: an exception and its trace are one error.
    QList<bool> heads;
    // The level the next line continues from, and whether the last line was a frame of a stack trace.
    int last = 0;
    bool lastFrame = false;
    // Where the last block of errors begins, or -1. Only known for a log read from disk.
    int crash = -1;
    // Lines of the log in front of these that were not read; -1 when nobody counted them.
    qint64 skipped = 0;
};

// Hides tokens, session ids, addresses and the user folder in every line. As many lines come back.
QStringList hidden(const QStringList& lines, const LogScrub::Known& known);
QString shortened(const QString& line);

// A line inside a stack trace: "\tat ...", "Caused by: ...", "Suppressed: ...", "... 12 more".
bool isFrame(const QString& line);
// The exception itself on a line of its own ("java.lang.IllegalStateException: ...").
bool isThrown(const QString& line);

// `floors` holds the level the launcher gave each line itself (0 to 2), which the text can only raise.
// A line that goes on with the warning or error before it takes that one's level, whatever its floor:
// the launcher marks every frame of a trace as an error, also under a warning. `previous` and
// `afterFrame` are the `last` and `lastFrame` of the chunk before.
Chunk prepare(const QStringList& lines, const QList<int>& floors, int previous, const LogScrub::Known& known, bool afterFrame = false);

// The end of a log on disk, as it is or gzipped.
Chunk readTail(const QString& path, const LogScrub::Known& known);

// Why the game in this log stopped, as far as the log says it: the line to look at, and what it means. The likeliest
// first. Empty for a log of a game that was closed, and for one that says nothing.
struct Cause {
    int line = -1;
    QString title;
    bool operator==(const Cause&) const = default;
};
QList<Cause> causesIn(const QStringList& lines, const QList<::Runtime::ModFile>& mods);

// How many lines to take off the front so that count and size are within the limits, with some room
// to spare so this is not needed for every line. 0 when they are.
int toDrop(const QStringList& lines, qsizetype chars, int maxLines = kMaxLines, qsizetype maxChars = kMaxChars);

}  // namespace Portal::LogText
