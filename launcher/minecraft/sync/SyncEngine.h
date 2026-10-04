// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  The part that decides and writes: what an instance would change to match
 *  the shared values (plan), writing that safely with a backup (apply), taking
 *  an instance's own changes into the shared values after it has been played
 *  (harvest), and going back (undo). Everything here is synchronous and talks
 *  to the disk only through the instance's game folder, the store folder and
 *  the backup root it is given.
 */
#pragma once

#include <QDateTime>
#include <QString>

#include <functional>

#include "minecraft/sync/SyncStore.h"
#include "minecraft/sync/SyncTypes.h"

namespace Sync {

/** What the engine needs from the launcher besides the store and the settings. */
struct Environment {
    QString backupRoot;                 // every apply gets a timestamped folder in here
    WholeFileMerger* merger = nullptr;  // not owned; without one the server list is skipped
    std::function<QDateTime()> clock;   // tests move time by hand; empty means the system clock
    // Optional: a backup folder of its own for each instance (the launcher keeps them
    // inside the instance, so they go away with it). `backupRoot` is used when this is empty.
    std::function<QString(const Participant&)> backupRootFor;

    QDateTime now() const { return clock ? clock() : QDateTime::currentDateTimeUtc(); }
    QString backupRootOf(const Participant& instance) const { return backupRootFor ? backupRootFor(instance) : backupRoot; }
};

class SyncEngine {
   public:
    /** All three are borrowed and must outlive the engine; changes to them are seen on the next call. */
    SyncEngine(SyncStore& store, const Config& config, const Environment& environment);

    /** What would change in the instance right now. Reads files, writes nothing. */
    Plan plan(const Participant& instance) const;

    /**
     * Backs up every file the plan touches, then writes them. All or nothing:
     * if any step fails the files are put back as they were. Refuses with
     * Outcome::Conflict when a file is no longer what the plan was made from.
     */
    ApplyResult apply(const Plan& plan);

    /**
     * Moves the instance's own changes into the shared values. `playedAt` is
     * when the changes were made, which is the exit time unless the caller is
     * catching up on an earlier session; null means now.
     */
    HarvestResult harvest(const Participant& instance, const QDateTime& playedAt = QDateTime());

    /** Puts the backed up bytes back. Without `force` it refuses if the game changed the files since. */
    UndoResult undo(const QString& historyId, bool force = false);

    /** Keeps the newest Config::historyLimit applies and deletes the backups of the rest. */
    void pruneHistory();

   private:
    QList<HistoryEntry> trimHistory();
    void deleteBackups(const QList<HistoryEntry>& entries) const;
    bool insideBackupRoot(const HistoryEntry& entry) const;

    SyncStore& m_store;
    const Config& m_config;
    const Environment& m_env;
};

}  // namespace Sync
