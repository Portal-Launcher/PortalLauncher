// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>

// When Portal itself goes down, a report is written before it does: what failed and where, the stack
// of the thread that failed, the parts of Portal and of Windows that were loaded, and the last lines of
// the log. The next start finds it and tells the person (DiagnosticsBackend, CrashReport).
//
// Nothing in a report names the person: modules are written by file name only, never by the folder
// they were loaded from, and the log lines it repeats already had their tokens taken out. A small
// minidump goes beside it on Windows, for a developer to open; it stays on the PC and is never part
// of what Portal shares.
//
// Everything a crash needs is made ready before one happens. The handler itself only writes into
// buffers that already exist, and on Windows it does its work on a thread of its own, so a crash
// that ran out of stack can still be written down.
namespace CrashGuard {

// First thing in main(), before Qt starts: crashes while starting up count too. Until setFolder()
// the reports go to a folder in the system's temporary files; the launcher moves them in later.
void install();

// Where reports go from now on: <data>/crashes. The folder must exist.
void setFolder(const QString& folder);
// The folder used before setFolder(), so the launcher can collect what an early crash left there.
QString earlyFolder();

// A few lines about the build and the PC, repeated in every report ("version: 2.1.1").
void setFacts(const QString& facts);

// One finished log line, newest last. The handler repeats the last ones. Called with the logger's
// lock held, so there is only ever one writer.
void remember(const QByteArray& line);

// The words of a fatal message (qFatal), so a report says why Portal chose to stop.
void setReason(const QByteArray& reason);

// A fatal message (qFatal) is about to end Portal. On Windows Qt then ends the process in a way no
// handler sees, so the report is written here, before it does.
void reportFatal(const QByteArray& reason);

// Called once a report is written for a way out that no exception filter sees (an exception nobody caught, a pure
// virtual call, a bad argument to the C runtime, a fatal message), just before Portal ends: the start-up guard
// uses it to start Portal again and offer safe mode when that happened while it was opening.
void setLastWord(void (*lastWord)(unsigned long code));

}  // namespace CrashGuard
