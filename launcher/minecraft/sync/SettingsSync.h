// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  What the launcher talks to. Two calls matter at run time:
 *
 *      beforeLaunch(instance)  just before the game starts
 *      afterExit(instance)     after the game has exited and written its files
 *
 *  Both are synchronous and quick: the work is a few small files per
 *  instance. The rest is for a settings page and for tests.
 */
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

#include <functional>

#include "minecraft/ServersDat.h"
#include "minecraft/sync/SyncEngine.h"
#include "minecraft/sync/SyncStore.h"
#include "minecraft/sync/SyncTypes.h"

namespace Sync {

class SettingsSync {
   public:
    /**
     * `storeDir` holds the shared values, the history and one baseline per
     * instance. `backupRoot` is where every apply puts its timestamped backup.
     * Both are created on first write.
     */
    SettingsSync(const QString& storeDir, const QString& backupRoot);
    // the engine points into this object, so it must stay where it was made
    SettingsSync(const SettingsSync&) = delete;
    SettingsSync& operator=(const SettingsSync&) = delete;

    // ---- what the launcher hands over ------------------------------------
    void setConfig(const Config& config) { m_config = config; }
    const Config& config() const { return m_config; }
    /** Not owned. Without it the server list is left alone, everything else works. */
    void setMergeHook(WholeFileMerger* merger) { m_env.merger = merger; }
    /** A backup folder per instance, for a launcher that keeps them inside the instance. Replaces the one given to the constructor. */
    void setBackupRootFor(std::function<QString(const Participant&)> backupRootFor) { m_env.backupRootFor = std::move(backupRootFor); }
    /** For tests: the engine reads time from here instead of the system clock. */
    void setClock(std::function<QDateTime()> clock) { m_env.clock = std::move(clock); }

    // ---- the two calls ---------------------------------------------------
    /**
     * Catches up on changes the game made that nobody harvested (a crash, a
     * killed launcher), then plans and applies the shared values for this
     * instance. Never throws and never asks anything; look at the outcomes.
     */
    LaunchStepResult beforeLaunch(const Participant& instance);

    /** Takes the instance's own changes into the shared values. */
    HarvestResult afterExit(const Participant& instance);

    /**
     * The same, for changes made earlier: `playedAt` is when the instance was last
     * played, which decides who wins when two instances changed the same value.
     * For a settings page that looks at instances whose session nobody harvested.
     */
    HarvestResult harvest(const Participant& instance, const QDateTime& playedAt);

    /**
     * The first copy: what this instance has now becomes the shared values, all of them. What was shared
     * before sync was switched off is not mixed in. The history stays. Needs a fixed source in the config.
     */
    HarvestResult startFrom(const Participant& instance);

    /**
     * A kind was switched on while the others were shared already. What was shared of it before goes, and what this
     * instance has of it takes its place, with share(). Two steps, as the first needs nobody's files.
     */
    bool dropShared(Categories kinds, QString* error = nullptr) { return m_engine.dropShared(kinds, error); }
    HarvestResult share(const Participant& instance, Categories kinds, const QDateTime& playedAt)
    {
        return m_engine.share(instance, kinds, playedAt);
    }

    /**
     * Values another PC of the account set become the shared ones. `alone`: they are all there is, and what was shared
     * before sync was switched off is not mixed in. False when they could not be saved, and then nothing has changed.
     */
    bool takeFrom(const QList<SharedValue>& values, bool alone, QString* error = nullptr);
    /** Servers another PC of the account has: added to the shared list, none taken away. False as above. */
    bool takeServers(const QList<ServersDat::Entry>& servers, const StoredValue& from, QString* error = nullptr);

    // ---- when something happens to an instance ---------------------------
    /** An update of the pack has replaced its files; see SyncEngine::filesReplaced. */
    bool filesReplaced(const Participant& instance, bool playersKept, QString* error = nullptr)
    {
        return m_engine.filesReplaced(instance, playersKept, error);
    }
    /** It is gone. A new one of the same name starts from its own values. False when it could not be forgotten yet. */
    bool forget(const QString& instanceId) const { return m_store.removeSnapshot(instanceId); }
    /** Its folder has a new name. False when that could not be written down yet. */
    bool renamed(const QString& from, const QString& to, const std::function<QString(const QString&)>& moved, QString* error = nullptr)
    {
        return m_store.renameInstance(from, to, moved, error);
    }

    // ---- for a settings page ---------------------------------------------
    /** What beforeLaunch would change now, without changing anything. */
    Plan plan(const Participant& instance) const;
    QList<Plan> planAll(const QList<Participant>& instances) const;
    ApplyResult apply(const Plan& plan);

    /** Newest first. Undone entries stay listed until they are pruned. */
    QList<HistoryEntry> history() const;
    UndoResult undo(const QString& historyId, bool force = false);

    // ---- the store -------------------------------------------------------
    SyncStore::LoadState storeState() const { return m_store.loadState(); }
    const SyncStore& store() const { return m_store; }
    /** False while the store file is there but cannot be read. It is looked at again with every call. */
    bool storeReady(QString* error = nullptr) { return m_store.ready(error); }
    /** Reads the store file again, for when something else may have written it. */
    void reloadStore();

   private:
    SyncStore m_store;
    Config m_config;
    Environment m_env;
    SyncEngine m_engine;
};

}  // namespace Sync
