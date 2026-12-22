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
 *  never wait for it: when a copy from the settings page is in progress they
 *  skip this launch and say so, because syncing must never hold up the game.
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

#include <functional>
#include <memory>

#include "KeptFile.h"
#include "minecraft/sync/SettingsSync.h"
#include "minecraft/sync/SyncServerList.h"
#include "minecraft/sync/SyncTypes.h"

class BaseInstance;
class SettingsObject;

namespace Sync {

/** The switches a fresh install starts with. */
Categories defaultCategories();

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
    bool automatic = true;               // copy at launch and at exit, without being asked
    QHash<QString, Categories> optOuts;  // per instance: categories it sits out

    bool takesPart(const QString& instanceId) const { return scope != QLatin1String("chosen") || chosen.contains(instanceId); }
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
    QString sourceId;      // the instance the first copy comes from, or empty
    bool first = false;
};

struct SyncOutcome {
    QString syncId;  // empty when nothing was written
    int changes = 0;
    int instances = 0;
    QString source;
    QStringList problems;
    bool firstDone = false;  // the first copy is over, one way or the other
};

struct UndoOutcome {
    int restored = 0;  // instances put back
    QStringList problems;
    bool conflict = false;  // the game saved the files since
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

    // ---- the two launch hooks, on the GUI thread ---------------------------
    HookReport beforeLaunch(const Facts& instance);
    HookReport afterExit(const Facts& instance);

    // ---- for a settings page; these may run on a worker thread -------------
    /** What a copy would change now, per instance. Takes in what the game saved since, which writes the shared values only. */
    Review check(const QList<Facts>& instances);
    /** Copies everything in `check` except the changes whose ids are in `skipped`, which are remembered as declined. */
    SyncOutcome syncNow(const QList<Facts>& instances, const QSet<QString>& skipped, const std::function<void(double)>& progress = {});
    /** Puts the files of one copy back, and remembers that the person does not want those values there. */
    UndoOutcome undo(const QString& syncId, bool force = false);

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

   private:
    Config configFor(const Options& options) const;
    Config firstConfig(const Options& options) const;
    Review checkFirst(const Options& options, const QList<Facts>& instances);
    void settle(const QString& instanceId, QList<Change>& planned, const QSet<QString>& declined, bool honourHolds);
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
    std::unique_ptr<SettingsSync> m_sync;
    ServersDatMerger m_merger;
    mutable QMutex m_batchLock;
    QList<Batch> m_batches;
    KeptFile m_batchFile;
    mutable QMutex m_holdLock;
    QHash<QString, QList<Hold>> m_holds;  // by instance id
    KeptFile m_holdFile;
};

}  // namespace Sync
