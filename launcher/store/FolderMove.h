// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

// Moves a folder full of things nobody can get back (worlds) to another place. The old folder is only read:
// everything is copied next to the new place, compared byte for byte, and only then given its name. Whoever
// asked then points the launcher at it, and the old folder goes when the person says so, file by file, and
// only those files that are still what was copied.
//
// What was going on is written down, so a move the power cut stopped goes on or is undone at the next start.
// Nothing here touches settings or the interface; all of it is slow and belongs on a worker thread.
namespace FolderMove {

enum class Step { Counting, Copying, Checking, Removing };
// How far it is, in bytes. Return false to stop.
using Report = std::function<bool(Step step, qint64 done, qint64 total)>;

struct Entry {
    enum Kind { File, Folder, Link };
    // Below the folder, with forward slashes.
    QString path;
    Kind kind = File;
    qint64 size = 0;
    // Milliseconds since 1970, 0 when it says nothing.
    qint64 modified = 0;
    // Where a link leads.
    QString target;
    bool operator==(const Entry& other) const = default;
};

struct Outcome {
    bool ok = false;
    // Stopped by the report, not by a problem.
    bool stopped = false;
    QString error;
    // Files that stayed, when removing.
    int left = 0;
};

// What was under way, kept in `notes`, a folder of the launcher's own.
struct Journal {
    enum Stage {
        None,
        Copying,   // a part of it is next to the new place
        Placed,    // the copy is whole and has its name, or is about to get it
        Switched,  // the launcher uses the new place, the old copy waits for an answer
    };
    Stage stage = None;
    QString from;
    QString to;
};
Journal journal(const QString& notes);
bool write(const QString& notes, const Journal& journal);
void forget(const QString& notes);

// Where the copy is put together: beside its final place, so it only needs a new name at the end.
QString partOf(const QString& to);

// Why this move cannot be, in words for the person. "" when nothing speaks against it.
QString whyNot(const QString& from, const QString& to);

// The first of these that can take the folder: empty or not there yet, on no cloud, not inside the old one.
QString suggest(const QString& from, const QStringList& candidates);

// Everything under a folder, sorted by path. Links are listed and not followed. False when it was stopped.
bool list(const QString& root, QList<Entry>& out, const Report& report = {});

// Copies, compares and gives the copy its name. What an earlier try copied is kept and compared again.
Outcome copy(const QString& from, const QString& to, const QString& notes, const Report& report = {});

// Takes back a move that was not switched to yet. The old folder was never touched.
bool undo(const QString& notes);

// Removes the old folder after the switch. A file that is not what was copied any more stays, and so do the
// folders it is in.
Outcome removeOld(const QString& notes, const Report& report = {});

// True while a move runs anywhere in the launcher. No game may start then.
bool underWay();
void setUnderWay(bool on);

}  // namespace FolderMove
