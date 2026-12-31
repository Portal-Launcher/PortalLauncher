// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  The launcher's side of the sync engine: where the options are kept, which
 *  instances take part, the two launch hooks, and the operations a settings
 *  page needs (look, copy, undo). Nothing in here knows about QML or about the
 *  window; the page backend and the launch step both call it.
 *
 *  Everything that touches the engine runs under one lock. The launch hooks
 *  never wait for a copy from the settings page: they skip this launch and say
 *  so, because syncing must never hold up the game. A mere look makes way for
 *  them between two instances.
 */
#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

#include "KeptFile.h"
#include "minecraft/ServersDat.h"
#include "minecraft/sync/SettingsSync.h"
#include "minecraft/sync/SyncServerList.h"
#include "minecraft/sync/SyncTypes.h"

class BaseInstance;
class SettingsObject;

namespace Sync {

/** The switches a fresh install starts with. */
Categories defaultCategories();

/**
 * In Options::fixedSource when the chosen instance is gone and another one has its name now. No instance can have this id,
 * as it is no name for a folder, so it reads as one that is gone, also to versions that do not know it.
 */
inline const QString LostSource = QStringLiteral("/");

/** What the person chose in Settings, as plain data. */
struct Options {
    bool enabled = false;
    Categories categories = defaultCategories();
    QString scope = QStringLiteral("all");        // all, chosen
    QStringList chosen;                           // instance ids, read when scope is "chosen"
    QString rule = QStringLiteral("lastPlayed");  // lastPlayed, fixed
    QString fixedSource;
    // Set from turning sync on until the first copy has been looked through and done.
    // Until then nothing is copied by itself.
    QString firstSource;
    // Kinds switched on after that. They are collected like the others, but not copied by themselves until what a
    // copy would change has been looked through.
    Categories unseen;
    bool automatic = true;               // copy at launch and at exit, without being asked
    QHash<QString, Categories> optOuts;  // per instance: categories it sits out

    /** One instance goes its own way. When all took part until now, the others in `everybody` go on. */
    void leaveOut(const QString& instanceId, const QStringList& everybody);
    /** The id belongs to another instance from now on. What was chosen for the one before, which is gone, is not about it. */
    void startOver(const QString& instanceId);
    bool takesPart(const QString& instanceId) const { return scope != QLatin1String("chosen") || chosen.contains(instanceId); }
    /** Whether the others get what it changes: it takes part, or it is the one everything is copied from. That one may be left out itself. */
    bool gives(const QString& instanceId) const
    {
        return takesPart(instanceId) || (rule == QLatin1String("fixed") && !fixedSource.isEmpty() && instanceId == fixedSource);
    }
    bool operator==(const Options&) const = default;
};

/** What the engine needs to know about one instance. */
struct Facts {
    QString id;
    QString name;
    QString gameDir;
    QString minecraftVersion;
    bool busy = false;  // being launched or running: its files are left alone

    Participant participant() const { return Participant{ id, name, gameDir, minecraftVersion }; }
};

Facts factsOf(BaseInstance* instance);

/** A line for the game log: what sync did, or why it did not. */
struct HookLine {
    QString text;
    bool warning = false;
};

struct HookReport {
    bool ran = false;  // the engine was asked
    int changed = 0;   // settings written (before launch) or shared (after exit)
    QList<HookLine> lines;
};

struct ReviewGroup {
    Participant instance;
    QList<Change> changes;
    QList<Skip> skipped;
};

struct Review {
    QList<ReviewGroup> groups;
    QSet<QString> held;    // ids of changes the person declined before; they start unticked
    QStringList problems;  // instances that could not be looked at, one sentence each
    QStringList unseen;    // their ids
    QString sourceId;      // the instance the first copy comes from, or empty
    bool first = false;
    bool sourceFailed = false;  // the instance to copy from cannot be used, so there is nothing to copy
    bool stopped = false;       // a game is starting, which goes first: this is not the whole answer
    Categories seen;            // of Options::unseen: the kinds this look has taken in; none when an instance was left out
};

struct SyncOutcome {
    QString syncId;  // empty when nothing was written
    int changes = 0;
    int instances = 0;
    QString source;
    QStringList problems;
    bool firstDone = false;  // the first copy is over, one way or the other
    Categories seen;         // of Options::unseen: the kinds that were part of this copy; none when an instance was left out
};

struct UndoOutcome {
    int restored = 0;  // instances put back, all of it or what was not changed again
    QStringList problems;
    bool conflict = false;  // the files were changed since, and nothing in them could be put back
};

/** One copy as the person sees it: everything one press of Sync now did, or one launch. */
struct Batch {
    QString syncId;
    QDateTime at;
    QString source;
    int changes = 0;
    int instances = 0;
    bool automatic = false;
    bool first = false;
    bool undone = false;
    bool canUndo = false;
    QStringList entryIds;  // the engine's history entries, one per instance
};

/** A value the person chose to leave alone in one instance. It lapses when the shared value changes. */
struct Hold {
    QString file;
    QString key;
    QString value;  // the shared value that was declined

    bool operator==(const Hold&) const = default;
};

class Service : public QObject {
    Q_OBJECT

   public:
    /** `dataDir` holds the shared store and the logs of this class. It is created on the first write. */
    Service(SettingsObject* settings, const QString& dataDir, QObject* parent = nullptr);
    ~Service() override;

    /** The one used by the launcher: the application's settings and `<data>/sync`. */
    static Service* instance();

    // ---- options ---------------------------------------------------------
    Options options() const;
    /** Writes into the launcher's settings, and tells everyone. GUI thread only. */
    void setOptions(const Options& options);
    /**
     * Switches kinds on. While sync is on, they start the way sync itself does: from what `source` has now, and with
     * the first copy looked through before anything is copied by itself. `source` may be empty. GUI thread only.
     */
    void switchOn(Categories kinds, const Facts& source);

    // ---- the two launch hooks, on the GUI thread ---------------------------
    HookReport beforeLaunch(const Facts& instance);
    HookReport afterExit(const Facts& instance);
    /** From before the first hook until the game is gone: its files are not looked at and not written. Any thread. */
    void setInUse(const QString& instanceId, bool on);
    bool inUse(const QString& instanceId) const;

    // ---- what happens to an instance, on the GUI thread; none of these waits --
    /** It was deleted or archived. What the person chose about it stays, for when that is undone. */
    void forget(const QString& instanceId);
    /** A new one was made. What was chosen for another of that name, which is gone, is not about it. */
    void made(const QString& instanceId);
    /** Its folder has a new name, and with it a new id. */
    void renamed(const QString& oldId, const QString& newId, const QString& oldRoot, const QString& newRoot);
    /** An update of its pack was finished after an interruption. */
    void filesReplaced(const Facts& instance);

    // ---- around an update of the pack, on the worker that does it -------------
    void beforeUpdate(const Facts& instance);
    void afterUpdate(const Facts& instance, bool replaced);

    /** Whether there still is an instance of that id. Asked on the GUI thread. Without it all of them are taken to be there. */
    void setExists(std::function<bool(const QString&)> exists) { m_exists = std::move(exists); }

    // ---- for a settings page; these may run on a worker thread -------------
    /** What a copy would change now, per instance. Takes in what the game saved since, which writes the shared values only. */
    Review check(const QList<Facts>& instances);
    /** Copies everything in `check` except the changes whose ids are in `skipped`, which are remembered as declined. */
    SyncOutcome syncNow(const QList<Facts>& instances, const QSet<QString>& skipped, const std::function<void(double)>& progress = {});
    /** Puts the files of one copy back, and remembers that the person does not want those values there. */
    UndoOutcome undo(const QString& syncId, bool force = false);

    // ---- the player's other PCs, on the GUI thread; none of these waits -------
    /** The shared values that may follow the player to another PC (followsPlayer), as they were after the last job. */
    QList<SharedValue> travelling() const;
    /** Values another PC set. They count here at once and are written by the worker; until then `takingIn` is true. */
    void takeIn(const QList<SharedValue>& values);
    bool takingIn() const { return m_taking > 0; }
    /**
     * What a first copy copies when Options::firstSource is AccountSource. `alone`: sync was off until now, so what was
     * shared before is not mixed in. Kept here only: whoever offers it says it again after a start.
     */
    void setOffer(const QList<SharedValue>& values, bool alone);
    /** Whether the offer goes to a PC where sync was off. */
    bool offerAlone() const;
    /** What taking the offer would change here, whatever the options say now. For a worker thread. */
    Review lookAtOffer(const QList<Facts>& instances);
    /**
     * The shared server list without the servers that are kept private. Nothing until it has been asked for with `on`
     * and read, and while it cannot be read: "no servers" and "not known" are not the same.
     */
    void followServers(bool on);
    std::optional<QList<ServersDat::Entry>> sharedServers() const;
    void takeServers(const QList<ServersDat::Entry>& servers, const QString& from);

    /** Newest first. Cheap: kept up to date by whatever changes it. */
    QList<Batch> batches() const;
    bool isHeld(const QString& instanceId, const Change& change) const;

    /** The id a change has in a review. */
    static QString changeId(const QString& instanceId, const Change& change);
    /** Where an instance keeps its own backups of replaced files. */
    static QString backupRootOf(const Participant& instance);
    /** Where the store lives, for tests and for the page. */
    QString dataDir() const { return m_dir; }

   signals:
    void optionsChanged();
    /** A hook or an operation changed what is stored; a page should look again. */
    void activity();
    /** travelling() or sharedServers() says something else now. */
    void sharedChanged();
    /** A first copy from the account is over: its values are the shared ones here. */
    void offerTaken();

   private:
    Config configFor(const Options& options) const;
    Categories startedOver(const Options& options);
    Config firstConfig(const Options& options) const;
    Review checkFirst(const Options& options, const QList<Facts>& instances);
    bool enterForLaunch();
    void catchUp();
    void later(std::function<bool()> job);
    bool sourceGone(const Options& options) const;
    void settle(const QString& instanceId, QList<Change>& planned, const QSet<QString>& declined, bool honourHolds);
    void publish();
    void loadBatches();
    void saveBatches();
    bool takeInBatches(const QByteArray& data);
    void refreshBatches();
    void recordBatch(const Batch& batch);
    void loadHolds();
    void saveHolds();
    bool takeInHolds(const QByteArray& data);
    QString sourceNameOf(const QList<Change>& changes) const;
    void load();
    void save() const;

    SettingsObject* m_settings;
    QString m_dir;
    mutable QMutex m_optionsLock;
    Options m_options;
    mutable QMutex m_engineLock;
    std::atomic_bool m_copying = false;  // whoever has the engine writes into the instances
    std::atomic_int m_launches = 0;      // hooks that want the engine now
    std::unique_ptr<SettingsSync> m_sync;
    ServersDatMerger m_merger;
    mutable QMutex m_batchLock;
    QList<Batch> m_batches;
    KeptFile m_batchFile;
    mutable QMutex m_holdLock;
    QHash<QString, QList<Hold>> m_holds;  // by instance id
    KeptFile m_holdFile;
    std::function<bool(const QString&)> m_exists;
    mutable QMutex m_sharedLock;
    QList<SharedValue> m_travelling;
    std::optional<QList<ServersDat::Entry>> m_servers;
    QList<SharedValue> m_offer;
    bool m_offerAlone = false;
    std::atomic_bool m_followServers = false;
    std::atomic_int m_taking = 0;  // values that count here already and are not in the file yet
    mutable QMutex m_useLock;
    QSet<QString> m_inUse;
    // What is to be done with the store before anybody uses it again.
    QMutex m_waitingLock;
    QList<std::function<bool()>> m_waiting;
    // Last, so that its thread is through before anything it uses goes.
    QThreadPool m_pool;
};

}  // namespace Sync
