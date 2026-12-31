// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

#include "minecraft/runtime/ModCheck.h"

// Putting updated files in place, one mod at a time, so that whatever goes wrong
// (a file the game holds open, a full disk, a folder that cannot be written, the
// launcher closing halfway) leaves each mod either as it was or as it should be,
// never in between. Everything a run did is written down in a journal beside the
// files it kept, which is how a run is undone, and how one cut off by a crash is
// put right the next time the launcher starts.
namespace Updates {

// Why a file could not be moved, in the terms the page explains.
enum class FileProblem { None, InUse, NoPermission, DiskFull, Missing, Other };
QString problemWord(FileProblem problem);
FileProblem problemFromWord(const QString& word);

struct SwapStep {
    QString key;
    QString title;
    QString folder;      // where the file lives
    QString indexDir;    // the folder's .index
    QString oldName;     // the file as it is now, ".disabled" and all; empty for something new
    QString newName;     // the file as it will be
    QString staged;      // the downloaded, checked new file
    QString fromVersion;
    QString toVersion;
    // pending: not here yet; staged: downloaded and checked; out: the old file is set aside;
    // in: the new one is in place; done; failed; undone.
    QString state = QStringLiteral("pending");
    QString problem;
    // The index entries that named the old file, as saved, and the ones written for the new one.
    QStringList indexBefore;
    QStringList indexAfter;
    // What the index entry for the new file is written from.
    QJsonObject install;
    // The number of the folder its old file is kept in, which stays its own when steps before it are let go.
    // -1 until something is kept, and in a run written before this was noted.
    int slot = -1;

    bool finished() const { return state == QLatin1String("done"); }
    // Only switched on, since a new version of another mod needs it: the file stays the one it was.
    bool woken() const { return install.value(QStringLiteral("wake")).toBool(); }
    // Only there for another mod's new version, which needs it: brought in or switched on, never without that.
    bool along() const { return woken() || install.value(QStringLiteral("along")).toBool(); }
    // An update of a library that is switched off, and that a new version of another mod needs switched on. It goes in as
    // it is, and is switched on when that mod goes in.
    bool switchesOn() const { return install.value(QStringLiteral("switchOn")).toBool(); }
    // The steps of the same run that have to be in before this one, by key.
    QStringList needs() const;
};

// The instance a journal is read for. A journal says which files to move, and it lies inside the instance, so it may
// have come with somebody's zip, or have been written before the instance was moved, renamed or copied. What it says
// is therefore only ever taken as names within this instance's own folders.
struct Home {
    QString instanceId;
    QString root;
    // Where the instance keeps what a run changes: its mods, resource packs, shaders and data packs. A run works in
    // these and nowhere else. They count as its own wherever they are, since a person may have linked them to
    // another disk.
    QStringList folders;
};

struct Journal {
    QString id;
    QString dir;  // the run's own folder: kept/, index/, new/ and run.json
    QString instanceId;
    qint64 started = 0;
    qint64 ended = 0;
    // running, done, undoing, undone
    QString state = QStringLiteral("running");
    QList<SwapStep> steps;

    QString keptDir() const;
    QString indexDir() const;
    QString newDir() const;
    bool save() const;
    // Reads the run in `dir` as one of `home`'s, with every path in it brought back to that instance. Nothing when
    // there is none, or when it cannot be used: held by another program, damaged, from a newer Portal, or about files
    // anywhere else. `leave` then says that something is there, which nobody may throw away.
    static std::optional<Journal> load(const QString& dir, const Home& home, bool* leave = nullptr);
    int doneCount() const;
    int unfinishedCount() const;
};

// The file work, so tests can make any step of it fail.
struct FileOps {
    std::function<FileProblem(const QString& from, const QString& to)> move;
    std::function<FileProblem(const QString& from, const QString& to)> copy;
    std::function<bool(const QString& path)> remove;
    // Writes the index entry for the new file of a step; true when it is there.
    std::function<bool(const SwapStep& step)> index;
    // The real thing, on this disk.
    static FileOps real(std::function<bool(const SwapStep&)> index);
};

// What the file of a step is called until its site has said what there is of the project `key`. A run is only read back
// when every name in it is one, so a step never goes without.
QString nameUntilKnown(const QString& key);

// The index entries in `indexDir` that name `fileName`.
QStringList entriesNaming(const QString& indexDir, const QString& fileName);

// Puts one staged file in place of the old one. An old file switched on or off since the step was written is taken as it
// is now, and the new one goes in the same way. On any failure the folder and its
// index are as they were before the call, and the step says why.
FileProblem swapOne(Journal& journal, int step, const FileOps& ops);

// Switches on what a step needs and what is in, but switched off, where the run found that it has to be on. The places it
// switched are added to `on`; switchBack undoes them when the step did not go in after all.
FileProblem switchOnFor(Journal& journal, int step, const FileOps& ops, QList<int>* on);
void switchBack(Journal& journal, const QList<int>& on, const FileOps& ops);

// Which of the steps `staged` can go in now, in the order to put them in: each after what it needs. One that needs a
// step which is neither in nor among them waits, and what comes along waits for a mod that needs it. `letGo` are steps
// nobody waits for: the old file of them is there.
QList<int> placeable(const Journal& journal, const QList<int>& staged, const QStringList& letGo = {});

// The same mod as a library that is about to be added, there under another name or from another site.
struct Twin {
    QString fileName;  // as it lies there, ".disabled" and all
    QString version;
    // New enough for everyone in the run who needs it.
    bool enough = false;
    bool on = true;
};
std::optional<Twin> twinOf(const QList<Runtime::ModFile>& there,
                           const QString& addedName,
                           const Runtime::JarSays& added,
                           const QList<Runtime::JarSays>& askers,
                           const QString& loader);
// Looks for the twin of a staged library on the disk. True when it is good enough, so the library is not to be put in
// beside it. One that is good enough but switched off is switched on by the step in its place. One that is too old
// becomes the old file of the step, and is replaced; `held` are the files somebody holds at their version, and with one
// of those `isHeld` says so and nothing is changed.
bool alreadyThere(Journal& journal, int step, const QString& loader, const QStringList& held = {}, bool* isHeld = nullptr);

// After a run that stopped in the middle: a step caught between "out" and "done", or right before either was noted,
// gets its old file back. One whose files cannot be moved right now stays as it is. Returns how many steps it put right.
int repair(Journal& journal, const FileOps& ops);

// Whether a step still waits for its old file to be put back: its run's folder then has the only copy and stays.
bool keepsOldFile(const Journal& journal);

// Takes the steps a run did not finish out of it, and lets its folder go when nothing is left in it. A step that still
// waits for its old file stays, and the run stays one the next start puts right.
void dropUnfinished(Journal& journal);

// The steps of a cut-off run it did not finish, as a run of their own beside it, with the
// files it had already fetched moved over. The old run then keeps only what it finished,
// or is let go when that is nothing. With nothing left to do the result has no steps and
// nothing is changed.
Journal carryUnfinished(Journal& journal);

// Takes every finished step of a run back, last first. Steps that cannot be taken back
// are named in `problems`, as "title:why"; the rest are. A mod that another build has replaced since stays as it is
// ("newer"): its old file beside that one would be the same mod twice.
bool undo(Journal& journal, const FileOps& ops, QStringList* problems = nullptr);

}  // namespace Updates
