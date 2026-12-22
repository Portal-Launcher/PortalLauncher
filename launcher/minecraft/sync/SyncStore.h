// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  The shared store: one JSON file with the canonical value of every synced
 *  key and the apply history, plus one small file per instance remembering
 *  what that instance looked like when we last touched it.
 */
#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include "minecraft/sync/SyncTypes.h"

namespace Sync {

/** file -> key -> value, as an instance had them at its last apply or harvest. */
using Snapshot = QHash<QString, QHash<QString, QString>>;

class SyncStore {
   public:
    enum class LoadState {
        Empty,  // no store file yet
        Loaded,
        Recovered,  // the file was damaged: it was copied to .bad and we started over
        Unreadable,  // it is there, but something else has it: nothing is saved over it, and the next load() tries again
    };

    explicit SyncStore(const QString& dir);

    LoadState load();
    LoadState loadState() const { return m_state; }
    bool save(QString* error = nullptr) const;

    QString filePath() const;
    /** Where the store keeps its copy of a whole-file item. */
    QString blobPath(const QString& file) const;

    const StoredValue* find(const QString& file, const QString& key) const;
    const QHash<QString, StoredValue>& valuesFor(const QString& file) const;
    void put(const QString& file, const QString& key, const StoredValue& value);

    /** Oldest first. */
    QList<HistoryEntry>& history() { return m_history; }
    const QList<HistoryEntry>& history() const { return m_history; }

    // Snapshots sit in their own files. A modded instance has several hundred
    // key binds, and with a few dozen instances one combined file would grow
    // past a megabyte that every launch had to parse and rewrite.
    Snapshot loadSnapshot(const QString& instanceId) const;
    bool saveSnapshot(const QString& instanceId, const Snapshot& snapshot, QString* error = nullptr) const;
    void removeSnapshot(const QString& instanceId) const;

   private:
    QString snapshotPath(const QString& instanceId) const;

    QString m_dir;
    LoadState m_state = LoadState::Empty;
    QHash<QString, QHash<QString, StoredValue>> m_values;
    QList<HistoryEntry> m_history;
};

}  // namespace Sync
