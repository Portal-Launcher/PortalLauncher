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

#include <functional>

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
        Unreadable,  // it is there, but something else has it, or a newer Portal wrote it: nothing is saved over it
    };

    explicit SyncStore(const QString& dir);

    LoadState load(int tries = 5);
    LoadState loadState() const { return m_state; }
    /** Whether what is in memory is what the file says. An unreadable file is looked at once more, without waiting. */
    bool ready(QString* error = nullptr);
    bool save(QString* error = nullptr) const;

    QString filePath() const;
    /** Where the store keeps its copy of a whole-file item. */
    QString blobPath(const QString& file) const;

    const StoredValue* find(const QString& file, const QString& key) const;
    const QHash<QString, StoredValue>& valuesFor(const QString& file) const;
    void put(const QString& file, const QString& key, const StoredValue& value);
    /** All shared values, to put them back when what was done to them cannot be saved. */
    using Values = QHash<QString, QHash<QString, StoredValue>>;
    const Values& values() const { return m_values; }
    void setValues(const Values& values) { m_values = values; }

    /** Oldest first. */
    QList<HistoryEntry>& history() { return m_history; }
    const QList<HistoryEntry>& history() const { return m_history; }

    // Snapshots sit in their own files. A modded instance has several hundred
    // key binds, and with a few dozen instances one combined file would grow
    // past a megabyte that every launch had to parse and rewrite.
    /** `unreadable` is set when there is one that cannot be read right now, which is not the same as none. */
    Snapshot loadSnapshot(const QString& instanceId, bool* unreadable = nullptr) const;
    bool saveSnapshot(const QString& instanceId, const Snapshot& snapshot, QString* error = nullptr) const;
    /** False when it is still there. */
    bool removeSnapshot(const QString& instanceId) const;

    /**
     * An instance whose folder has a new name: its values, history and snapshot go with it. `moved` gives a path in the
     * old folder its new place. False when nothing was changed.
     */
    bool renameInstance(const QString& from, const QString& to, const std::function<QString(const QString&)>& moved, QString* error = nullptr);

   private:
    QString snapshotPath(const QString& instanceId) const;

    QString m_dir;
    LoadState m_state = LoadState::Empty;
    bool m_newer = false;  // Unreadable because a newer Portal wrote it
    Values m_values;
    QList<HistoryEntry> m_history;
};

}  // namespace Sync
