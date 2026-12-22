// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - world backups
 *
 *  Zips worlds into <instance root>/backups/worlds/<world folder>/<timestamp>.zip.
 *  Each zip contains the world under its own folder name, so it is also a
 *  normal importable world zip. Backups are skipped when the world has not
 *  changed since its newest backup, and pruned to a per-world keep count.
 */
#pragma once

#include <QCoreApplication>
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

/** Existing backup zips for one world, newest first. */
QFileInfoList listBackups(const QString& instanceRoot, const QString& worldFolderName);

/** The newest of those with a world in it that can be opened, or the newest one when none has. Empty without backups. */
QString newestWhole(const QString& instanceRoot, const QString& worldFolderName);

/** Nothing is pruned. */
constexpr int KeepAll = -1;

/** Zip one world now (even if unchanged) and prune to 'keep'. `reason` (manual, deleted, restore) goes into the
 *  name from the start; a backup with a reason is never pruned and does not count. */
bool backupOneWorld(const QString& instanceRoot, const QString& worldDir, int keep, QString* error = nullptr, const QString& reason = {});

/** The world as an importable zip at a place of the player's choice. It only gets its name once it is complete.
 *  `last` is asked just before that; what it answers is why the zip is thrown away instead. */
bool zipTo(const QString& worldDir, const QString& zipPath, QString* error = nullptr, const std::function<QString()>& last = {});

/** Zip every world under worldsDir that changed since its newest backup.
 *  Runs fine off the GUI thread; touches only the paths given. */
Result backupChangedWorlds(const QString& instanceRoot, const QString& worldsDir, int keep);

/** Restore a backup zip over the world it came from. The current state is
 *  zipped first (if it changed), so a restore is itself undoable. The backup is
 *  unpacked whole beside the worlds before the current one is touched, and the two
 *  change places by name: whatever goes wrong, the world is the old one or the new one. */
bool restoreBackup(const QString& instanceRoot, const QString& worldsDir, const QString& worldFolderName, const QString& zipPath, QString* error = nullptr);

/** Puts a world back that was between two names when Portal or the PC stopped in a restore. */
void finishInterrupted(const QString& worldsDir);

}  // namespace WorldBackup
