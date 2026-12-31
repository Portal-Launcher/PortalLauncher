// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

#include "portalsettings/DiskScan.h"

// The work of the shared mod store that walks whole libraries: taking in what
// instances already hold, dropping what nothing uses, telling who uses what,
// and checking that stored files are still the bytes they are named for.
// Everything here runs on a worker thread and touches only files.
namespace StoreTakeIn {

struct Instance {
    QString id;
    QString root;
};

// The folders of an instance whose files the store takes: mods, resource packs
// and shader packs of the game folder, what an undo keeps of them (the last
// working sets, the snapshots from before mod updates), and besideFolders.
QStringList contentFolders(const QString& instanceRoot);
// The same folders of anything else kept beside the game in the instance: a server made from it, a copy put aside before a
// repair. They hold the very jars the game folder has. In contentFolders too.
QStringList besideFolders(const QString& instanceRoot);
// Every file in them the store would take, with sub folders, without hidden ones.
QStringList contentFiles(const QString& instanceRoot);

// ---- Journal

// What a pass writes down as it goes, so a kill or a power cut midway loses
// nothing: the hash of each file it has read (a resumed pass does not read it
// again) and each swap it starts and ends (a swap left half way is removed).
class Journal {
   public:
    explicit Journal(QString path);
    ~Journal();
    // Reads what is there and cleans up after a pass that did not finish. Returns the swaps removed.
    int open();
    QString knownSha1(const PortalSettings::FileKey& key, qint64 size, qint64 modified) const;
    // True when the file was read before and is not what it was then.
    bool changed(const PortalSettings::FileKey& key, qint64 size, qint64 modified) const;
    void hashed(const PortalSettings::FileKey& key, qint64 size, qint64 modified, const QString& sha1);
    void swapStarting(const QString& swap);
    void swapDone(const QString& swap);
    // Rewrites the file with the hashes of the files still worth remembering.
    void compact(const QSet<PortalSettings::FileKey>& keep);
    void close();
    QString path() const { return m_path; }

   private:
    struct Known {
        qint64 size = 0;
        qint64 modified = 0;
        QString sha1;
    };
    void append(const QByteArray& line);

    QString m_path;
    QHash<PortalSettings::FileKey, Known> m_known;
    void* m_file = nullptr;
};

// ---- Taking in

struct Progress {
    int done = 0;
    int total = 0;
    QString instanceId;
};

struct Report {
    int instances = 0;
    int files = 0;
    int shared = 0;   // already names of a stored copy
    int linked = 0;   // duplicates that became names of a stored copy
    int added = 0;    // new to the store
    int kept = 0;     // stay copies of their own
    int busy = 0;     // held open; tried again later
    int damaged = 0;  // a stored copy had gone bad and was replaced
    // SHA-1 names of stored files that somebody wrote into, from before that was refused.
    QSet<QString> edited;
    qint64 bytesFreed = 0;
    qint64 bytesAdded = 0;
    // Instances skipped because their game was running.
    QStringList running;
    // Instance roots whose files stay copies, with why in one word: cloud, or StoreFiles::code.
    QHash<QString, QString> apart;
    int leftovers = 0;  // half done swaps cleaned up from an earlier pass
    int hashed = 0;     // files read to learn their hash this time
    bool stopped = false;
    bool yielded = false;  // stopped to leave the disk to a game
    qint64 ms = 0;
};

struct Options {
    const std::atomic_bool* stop = nullptr;
    // Asked before each instance and every so often inside one, from the worker thread.
    std::function<bool(const QString& instanceId)> running;
    // Asked before each file: true while any game runs, so the pass stops and leaves the disk to
    // it. What was done stays done, and the next pass carries on from there.
    std::function<bool()> yield;
    std::function<void(const Progress&)> progress;
    // Empty: store.journal in the main store.
    QString journal;
    // Let everything else on the processor go first.
    bool background = true;
};

Report takeIn(const QList<Instance>& instances, const Options& options);

// Entries named by another hash than SHA-1, from before every file had one
// name: renamed to their SHA-1 name, or left for the sweep when that entry is
// there already (its instances are moved over by the take-in). Returns how many were seen.
int migrate(const std::atomic_bool* stop = nullptr);

// ---- Letting go

struct Sweep {
    int removed = 0;
    qint64 bytes = 0;
    int aliases = 0;
};

// Removes every entry nothing else has a name for. Entries handed out within
// `graceMs` are left: something may be about to link them.
Sweep sweep(const std::atomic_bool* stop = nullptr, qint64 graceMs = 10 * 60 * 1000);

// ---- Who uses what

struct Usage {
    struct PerInstance {
        qint64 own = 0;      // stored files no other instance uses
        qint64 shared = 0;   // stored files other instances use too
        int ownFiles = 0;
        int sharedFiles = 0;
        int partners = 0;    // other instances it shares at least one file with
    };
    QHash<QString, PerInstance> instances;
    // Clean lower case path of a content file -> how many other instances use the same stored copy.
    QHash<QString, int> alsoIn;
    int entries = 0;
    qint64 storeBytes = 0;
    int sharedEntries = 0;  // used by two instances or more
    qint64 sharedBytes = 0;
    qint64 savedBytes = 0;  // what the copies would take on top
    // No instance uses it, but something still has a name for it.
    qint64 heldByBackups = 0;  // a last working set, or a snapshot from before a mod update
    qint64 heldElsewhere = 0;  // the recycle bin, or a copy made by hand
    int heldEntries = 0;
    // Nothing has a name for it: the next sweep removes it.
    qint64 unusedBytes = 0;
    int unusedEntries = 0;
};

Usage usage(const QList<Instance>& instances, const std::atomic_bool* stop = nullptr);

// What deleting an instance frees: its own files, and the stored files only it uses.
struct DeleteCost {
    qint64 frees = 0;
    qint64 sharedBytes = 0;  // stored files that stay because other instances use them
    int sharedFiles = 0;
    int otherInstances = 0;  // how many instances share with it
};
DeleteCost deleteCost(const Instance& instance, const QList<Instance>& others, const std::atomic_bool* stop = nullptr);

// ---- Checking

struct Check {
    int entries = 0;
    qint64 bytes = 0;
    // SHA-1 names of entries whose bytes are no longer the ones they are named for.
    QStringList damaged;
    // Of those, the ones put right, and the ones that could not be.
    QStringList repaired;
    QStringList lost;
    // Nobody could be asked for these, because there was no connection. They are not lost: a later check fetches them.
    QStringList waiting;
    // And the ones somebody was writing into, which are left alone.
    QStringList busy;
    // Somebody had changed the file. With one instance using it, it is that instance's own now. With more, the others get
    // the original back and the changed one is kept: its name in the instances, and where it is.
    QStringList released;
    QList<QPair<QString, QString>> kept;
    // The same for files that went bad by themselves and were put right. Nobody can be sure of that, so they are kept too.
    QList<QPair<QString, QString>> spoilt;
    // Instance file paths that had a damaged copy, by SHA-1.
    QHash<QString, QStringList> where;
    bool stopped = false;
};

// Reads every entry. For a damaged one, `fetch(sha1, names, into)` is asked for good
// bytes; when it brings them, every name of the damaged copy in the instances
// is replaced by a name of the good one. Whatever is replaced in an instance is copied into
// `keepIn` first, and is left alone when anybody touched it meanwhile. `only` are the ones whose date
// says that somebody wrote into them.
// `only` reads just the entries with these SHA-1 names.
Check check(const QList<Instance>& instances, const std::atomic_bool* stop, const std::function<void(int, int)>& progress,
            const std::function<bool(const QString& sha1, const QStringList& names, const QString& into)>& fetch, const QString& keepIn = {},
            const QSet<QString>& only = {});

}  // namespace StoreTakeIn
