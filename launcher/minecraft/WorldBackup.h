// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - world backups
 *
 *  Zips worlds into <instance root>/backups/worlds/<world folder>/<timestamp>.zip.
 *  Each zip contains the world under its own folder name, so it is also a
 *  normal importable world zip. contents.json beside the zips says what each
 *  holds: the number of files, their size, and a sum over their names, sizes and
 *  dates; where it says nothing, the list in the zip is read. Backups are skipped
 *  when the newest one holds the world as it is, and pruned to a per-world keep
 *  count. Nothing is pruned for a copy that may be of the same world again.
 */
#pragma once

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfoList>
#include <QString>
#include <QStringList>

#include <functional>

namespace WorldBackup {

struct Result {
    int backedUp = 0;
    int skipped = 0;  // unchanged since their newest backup
    QStringList errors;
};

/** Folder holding all world backups of an instance. */
QString backupsRoot(const QString& instanceRoot);

/** When a backup was made. Its name says so as well, since a copied instance has its files dated by the copying on Linux
 *  and macOS. */
QDateTime madeAt(const QFileInfo& backup);

/** Existing backup zips for one world, newest first. */
QFileInfoList listBackups(const QString& instanceRoot, const QString& worldFolderName);

/** The newest of those with a world in it that can be opened, or the newest one when none has. One made when the world was
 *  deleted counts also when the clock was ahead then. Empty without backups. */
QString newestWhole(const QString& instanceRoot, const QString& worldFolderName);

/** Nothing is pruned. */
constexpr int KeepAll = -1;

/** Zip one world now (even if unchanged) and prune to 'keep'. `reason` (manual, deleted, restore, hunt) goes into the
 *  name from the start; a backup with a reason is never pruned and does not count. None is made of a world that is open,
 *  or that was opened meanwhile. */
bool backupOneWorld(const QString& instanceRoot, const QString& worldDir, int keep, QString* error = nullptr, const QString& reason = {});

/** The same under this reason, unless the newest one under it still has the world as it is: trying something twice
 *  makes one backup. */
bool backupOnce(const QString& instanceRoot, const QString& worldDir, const QString& reason, QString* error = nullptr);

/** The world as an importable zip at a place of the player's choice. It only gets its name once it is complete.
 *  `last` is asked just before that; what it answers is why the zip is thrown away instead. */
bool zipTo(const QString& worldDir, const QString& zipPath, QString* error = nullptr, const std::function<QString()>& last = {});

/** Zip every world under worldsDir that is not in its newest backup as it is now.
 *  Runs fine off the GUI thread; touches only the paths given. */
Result backupChangedWorlds(const QString& instanceRoot, const QString& worldsDir, int keep);

/** Every world as it is now, before a search for a broken mod asks the player to play in one of them. A world whose newest
 *  backup already has it is not zipped again; an automatic one is kept from the pruning that the test runs bring with them.
 *  Of these copies the newest `HuntCopies` of each world stay. `next` hears which of how many worlds is about to be copied;
 *  answering false stops there. The error is why nothing was begun, or why a world could not be copied. */
constexpr int HuntCopies = 3;
struct HuntResult {
    int worlds = 0;  // worlds there are
    int copied = 0;
    bool stopped = false;
    QString error;
};
HuntResult backupForHunt(const QString& instanceRoot, const QString& worldsDir, const std::function<bool(int at, int of)>& next = {});

/** Restore a backup zip over the world it came from. The current state is
 *  zipped first (unless a backup that stays has exactly that), so a restore is
 *  itself undoable. The backup is unpacked whole beside the world before the current one is touched, and the two
 *  change places by name: whatever goes wrong, the world is the old one or the new one. A world that a game has open, or
 *  opened meanwhile, stays as it is. */
bool restoreBackup(const QString& instanceRoot, const QString& worldsDir, const QString& worldFolderName, const QString& zipPath, QString* error = nullptr);

/** Whether a world in there is being restored this minute, and for a worker thread: waits until none is. A game that is
 *  about to start waits, so nobody plays in a world that is about to be replaced. False when `stopped`, which is asked
 *  now and then, said so before that; the restore goes on. */
bool restoring(const QString& worldsDir);
bool waitForRestore(const QString& worldsDir, const std::function<bool()>& stopped = {});

/** A restore that was cut off, by a crash or a power cut, between taking the
 *  world out and putting the backup in, is finished here. Quick when there is
 *  nothing to do; otherwise it can take a while, so off the GUI thread. */
void settle(const QString& worldsDir);
bool needsSettling(const QString& worldsDir);

}  // namespace WorldBackup
