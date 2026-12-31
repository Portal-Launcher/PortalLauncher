// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

#include "QObjectPtr.h"
#include "portalsettings/InstanceArchive.h"
#include "portalsettings/WorldBackups.h"
#include "worldshrink/BackupVault.h"

class NetJob;
class StoreKeeper;
namespace Care {
class Housekeeper;
}

namespace Portal {

class App;
class Library;

// What the launcher keeps on disk: instances, the files they share, caches,
// Java, backups and archived instances. Measuring happens on worker threads and
// the numbers arrive as they are found; `scanning` is true until the last one
// is in. Sizes are bytes. Nothing is measured until the page asks.
class Storage : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    // When the last measuring finished, 0 before the first one has.
    Q_PROPERTY(double scannedAt READ scannedAt NOTIFY scanningChanged)

    // Where the space goes. Order is fixed: instances, pool, caches, java, backups, then archives once there are any.
    Q_PROPERTY(QVariantList parts READ parts NOTIFY measured)
    Q_PROPERTY(double totalBytes READ totalBytes NOTIFY measured)
    Q_PROPERTY(double instancesBytes READ instancesBytes NOTIFY measured)
    Q_PROPERTY(double poolBytes READ poolBytes NOTIFY measured)
    Q_PROPERTY(double cachesBytes READ cachesBytes NOTIFY measured)
    Q_PROPERTY(double javaBytes READ javaBytes NOTIFY measured)
    Q_PROPERTY(double backupsBytes READ backupsBytes NOTIFY measured)
    Q_PROPERTY(double archivesBytes READ archivesBytes NOTIFY archivesChanged)
    Q_PROPERTY(int backupCount READ backupCount NOTIFY measured)
    // World backups by instance, the most room first: Portal's own and those of the FTB Backups 3 mod.
    // [{ instanceId, name, icon, bytes, count, freeCount, freeBytes, broken }]. free* is what keeping the newest keepBackups
    // of each world would clear; broken ones (cut off while they were written) are in it and never count as kept.
    Q_PROPERTY(QVariantList worldBackups READ worldBackups NOTIFY worldBackupsChanged)
    Q_PROPERTY(double worldBackupsBytes READ worldBackupsBytes NOTIFY worldBackupsChanged)
    Q_PROPERTY(double trimBytes READ trimBytes NOTIFY worldBackupsChanged)
    Q_PROPERTY(int keepBackups READ keepBackups WRITE setKeepBackups NOTIFY worldBackupsChanged)
    // Backups that were shrunk or can be, see worldshrink/BackupVault.h, the most to gain first.
    // [{ instanceId, name, icon, count, were, bytes, more, moreBytes }]
    Q_PROPERTY(QVariantList shrinking READ shrinking NOTIFY shrinkingChanged)
    Q_PROPERTY(bool shrinksByItself READ shrinksByItself WRITE setShrinksByItself NOTIFY shrinkingChanged)
    // Everything Portal keeps, packed by the drive, see diskpress/Smaller.h. Empty where the drive cannot do it.
    // [{ key, were, bytes, pressed }], key: worlds, instances, mods, game. "press:" and the key is in `working` meanwhile.
    Q_PROPERTY(QVariantList smaller READ smaller NOTIFY smallerChanged)
    Q_PROPERTY(bool canBeSmaller READ canBeSmaller CONSTANT)
    Q_PROPERTY(bool keepsSmall READ keepsSmall WRITE setKeepsSmall NOTIFY smallerChanged)
    Q_PROPERTY(bool pressing READ pressing NOTIFY smallerChanged)
    // Folders an import left half done, which the library cannot show. [{ path, name, bytes, worlds }]
    Q_PROPERTY(QVariantList halfInstances READ halfInstances NOTIFY halfInstancesChanged)
    Q_PROPERTY(double halfInstancesBytes READ halfInstancesBytes NOTIFY halfInstancesChanged)
    // Files of the player's that Portal put aside when it repaired a shared one. Nothing but the player removes them.
    Q_PROPERTY(int keptCount READ keptCount NOTIFY measured)
    Q_PROPERTY(double keptBytes READ keptBytes NOTIFY measured)

    // Instances, biggest first. [{ instanceId, name, icon, loader, mcVersion, bytes, sharedBytes, pending, lastPlayed, idleDays, stale }]
    // lastPlayed is milliseconds since the epoch, 0 for one that was never started. pending is true until its size is known.
    // bytes is what is its own (it leaves the disk with it); sharedBytes is the stored files it uses that other
    // instances use too, counted once with the shared files.
    Q_PROPERTY(QVariantList instances READ instances NOTIFY instancesChanged)
    Q_PROPERTY(QVariantList staleInstances READ staleInstances NOTIFY instancesChanged)
    Q_PROPERTY(int staleMonths READ staleMonths CONSTANT)
    Q_PROPERTY(double staleBytes READ staleBytes NOTIFY instancesChanged)
    // The instance nobody has started for the longest time, or null.
    Q_PROPERTY(QVariant longestIdle READ longestIdle NOTIFY instancesChanged)

    // Instances packed into one file each. [{ archiveId, name, icon, loader, mcVersion, bytes, originalBytes, archivedAt, path,
    //   elsewhere (how many files the site still has instead), away (on a drive that is not connected), drive }]
    Q_PROPERTY(QVariantList archives READ archives NOTIFY archivesChanged)
    Q_PROPERTY(QString archiveFolder READ archiveFolder CONSTANT)
    // Work in progress by instance id or archive id: 0..1. "trim:" and an instance id while its old backups go, a path while
    // a half instance goes.
    Q_PROPERTY(QVariantMap working READ working NOTIFY workingChanged)
    // Files instances came back from their archives without, because nobody had them: { instance id: [names] }.
    Q_PROPERTY(QVariantMap missingFiles READ missingFiles NOTIFY missingFilesChanged)

    // The quickest ways to more room on the drive Portal is on, at most three and the best first. What comes back by itself
    // stands before what would cost the player something; within that the largest real gain is first.
    // [{ key, bytes, count, ids, title, detail, button }], key: caches, backups or archive. title and detail are ready to show.
    Q_PROPERTY(QVariantList roomWays READ roomWays NOTIFY roomWaysChanged)
    // The first of them, or an empty map when nothing is worth it. For whoever says that the drive is nearly full.
    Q_PROPERTY(QVariantMap bestRoomWay READ bestRoomWay NOTIFY roomWaysChanged)
    // Still being worked out; what is there already is right.
    Q_PROPERTY(bool findingRoom READ findingRoom NOTIFY roomWaysChanged)
    // The drive Portal's folder is on: { drive, freeBytes, totalBytes }, empty until measured.
    Q_PROPERTY(QVariantMap drive READ drive NOTIFY roomWaysChanged)
    // What Portal has put into the recycle bin since it was opened. It takes room until the player empties the bin.
    Q_PROPERTY(double binnedBytes READ binnedBytes NOTIFY roomWaysChanged)

    // Copies of worlds, after listBackups(). [{ instanceId, instance, world, bytes, copies: [{ path, bytes, at, reason }] }],
    // the world with the most first, its newest copy first. reason: as in InstanceWorlds::reasonOf().
    Q_PROPERTY(QVariantList backups READ backups NOTIFY backupsListed)
    Q_PROPERTY(bool backupsKnown READ backupsKnown NOTIFY backupsListed)

    // What can be cleared and comes back by itself. [{ key, bytes }]: downloads, metadata, logs
    Q_PROPERTY(QVariantList caches READ caches NOTIFY measured)
    // What tidies up by itself, see Care::Housekeeper::about().
    Q_PROPERTY(QVariantMap housekeeping READ housekeeping NOTIFY housekeepingChanged)

    // The shared mod store keeps every mod, resource pack and shader pack once, whatever number of
    // instances have it, and takes in what arrives by itself. storeState: waiting (its first look
    // after start has not come yet), sharing, checking, idle.
    Q_PROPERTY(QString storeState READ storeState NOTIFY storeChanged)
    Q_PROPERTY(double storeProgress READ storeProgress NOTIFY storeChanged)
    // { known, entries, storeBytes, sharedFiles, sharedBytes, savedBytes, heldBytes, heldByBackups, heldElsewhere,
    //   unusedBytes, linked, freed, apart: [{ folder, why }], waitingOnGames }. known is false until it has looked once.
    Q_PROPERTY(QVariantMap sharing READ sharing NOTIFY storeChanged)
    // The last "check files": { done, entries, bytes, damaged, repaired, lost: [file names], waiting: [those for a connection] }.
    Q_PROPERTY(QVariantMap fileCheck READ fileCheck NOTIFY storeChanged)
    // Goes up whenever who uses what changes, so a binding on alsoIn() reads it again.
    Q_PROPERTY(int storeRevision READ storeRevision NOTIFY storeChanged)

   public:
    Storage(App* app, Library* library, QObject* parent = nullptr);
    ~Storage() override;
    // Nothing without a window.
    static Storage* active() { return s_active; }

    bool scanning() const { return m_scanning; }
    double scannedAt() const { return m_scannedAt; }
    QVariantList parts() const;
    double totalBytes() const;
    double instancesBytes() const;
    double poolBytes() const { return static_cast<double>(m_pool); }
    double cachesBytes() const { return static_cast<double>(m_downloads + m_metadata + m_logs); }
    double javaBytes() const { return static_cast<double>(m_java); }
    double backupsBytes() const { return static_cast<double>(m_backups); }
    double archivesBytes() const;
    int backupCount() const { return m_backupCount; }
    QVariantList worldBackups() const { return m_backupRows; }
    double worldBackupsBytes() const { return m_backupRowsBytes; }
    double trimBytes() const { return m_trimBytes; }
    int keepBackups() const { return m_keepBackups; }
    void setKeepBackups(int keep);
    QVariantList shrinking() const { return m_shrinkRows; }
    bool shrinksByItself() const;
    void setShrinksByItself(bool on);
    QVariantList smaller() const { return m_smaller; }
    bool canBeSmaller() const { return m_canBeSmaller; }
    bool keepsSmall() const;
    void setKeepsSmall(bool on);
    bool pressing() const { return m_stopPressing != nullptr; }
    QVariantList halfInstances() const { return m_half; }
    double halfInstancesBytes() const;
    int keptCount() const { return m_keptCount; }
    double keptBytes() const { return static_cast<double>(m_kept); }

    QVariantList instances() const { return m_rows; }
    QVariantList staleInstances() const { return m_stale; }
    int staleMonths() const { return 6; }
    double staleBytes() const { return m_staleBytes; }
    QVariant longestIdle() const { return m_longestIdle; }

    QVariantList archives() const;
    QString archiveFolder() const;
    QVariantMap working() const { return m_working; }
    QVariantMap missingFiles() const;
    QVariantList roomWays() const { return m_ways; }
    QVariantMap bestRoomWay() const { return m_ways.isEmpty() ? QVariantMap() : m_ways.first().toMap(); }
    bool findingRoom() const { return m_wantsRoom && (m_scanning || m_measuringStale); }
    QVariantMap drive() const { return m_drive; }
    double binnedBytes() const { return m_binned; }
    QVariantList backups() const { return m_backupList; }
    bool backupsKnown() const { return m_backupsKnown; }
    QVariantList caches() const;

    QString storeState() const;
    double storeProgress() const;
    QVariantMap sharing() const;
    QVariantMap fileCheck() const;
    QVariantMap housekeeping() const;
    int storeRevision() const { return m_storeRevision; }

    // Bytes of the instances that sit directly in this folder, as far as measured.
    double bytesIn(const QString& folder) const;

    // Measures everything again.
    Q_INVOKABLE void rescan();
    // Measures once, the first time the page asks.
    Q_INVOKABLE void ensureScanned();

    // Packs the instance into a single file, then moves the instance to the recycle bin.
    Q_INVOKABLE void archive(const QString& instanceId);
    // The same for several, one after the other, into `folder` (empty: Portal's own). `freeNow` deletes each for good once
    // its archive has been read back whole; only after the player said so.
    Q_INVOKABLE void archiveAll(const QStringList& instanceIds, const QString& folder, bool freeNow);
    // What archiving these would take and give, answered by archivePlanned. Asks the sites which mods they still have.
    Q_INVOKABLE void planArchive(const QStringList& instanceIds, const QString& folder);
    // Nobody is waiting for that any more.
    Q_INVOKABLE void dropPlan();
    // Asks for a folder for archives; empty when none was chosen.
    Q_INVOKABLE QString pickArchiveFolder(const QString& now);
    // Unpacks an archive back into the library.
    Q_INVOKABLE void restore(const QString& archiveId);
    // Looks once more for what an instance came back without.
    Q_INVOKABLE void getMissing(const QString& instanceId);
    // The player does without them.
    Q_INVOKABLE void forgetMissing(const QString& instanceId);
    int missingIn(const QString& instanceId) const { return static_cast<int>(m_missing.value(instanceId).size()); }
    // Sends an instance (by instance id) or an archive file (by archive id) to the recycle bin.
    // An instance goes the library's way, so the window offers the same Undo as anywhere else.
    Q_INVOKABLE void moveToRecycleBin(const QString& id);
    // Takes one back out of the recycle bin: the one with this id, or the latest when none is given.
    Q_INVOKABLE void undoMove(const QString& id = QString());
    // Moves the world backups past the newest keepBackups of each world to the recycle bin.
    Q_INVOKABLE void trimBackups(const QString& instanceId);
    // Shrinks what can be, or makes all of them zips again. "shrink:" and the id is in `working` meanwhile.
    Q_INVOKABLE void shrinkBackups(const QString& instanceId);
    Q_INVOKABLE void unshrinkBackups(const QString& instanceId);
    // Stops either. What is done stays done.
    Q_INVOKABLE void stopShrinking(const QString& instanceId);
    // Packs one kind of file, or with an empty key all of them, or undoes it. One at a time.
    Q_INVOKABLE void makeSmaller(const QString& key = QString());
    Q_INVOKABLE void makePlain(const QString& key);
    Q_INVOKABLE void stopPressing();
    // Moves one of halfInstances to the recycle bin.
    Q_INVOKABLE void binHalfInstance(const QString& path);
    // Puts back what one of those two moved; `token` came with the signal.
    Q_INVOKABLE void undoBinned(int token);
    Q_INVOKABLE bool isArchive(const QString& id) const;

    // Works out roomWays, measuring first when nothing has been measured yet. Cheap to call again.
    Q_INVOKABLE void findRoom();
    Q_INVOKABLE void listBackups();
    // One copy of a world, by its path from `backups`, to the recycle bin. undoBackup() brings back the last one.
    Q_INVOKABLE void binBackup(const QString& path);
    Q_INVOKABLE void undoBackup();

    Q_INVOKABLE void clearCache(const QString& key);
    Q_INVOKABLE void clearAllCaches();
    Q_INVOKABLE void setHousekeeping(bool on);

    // Every instance through the store again, now, rather than when files arrive.
    Q_INVOKABLE void shareNow();
    // Reads every stored file against the hash it is named for, and fetches a good copy of a damaged one.
    Q_INVOKABLE void checkFiles();
    // The folder with files somebody had changed while several instances shared them.
    Q_INVOKABLE void showKept();
    // How many other instances use the stored copy behind this file (0 when it is its own).
    Q_INVOKABLE int alsoIn(const QString& filePath) const;
    // What deleting the instance would free; the answer comes back as deleteMeasured.
    Q_INVOKABLE void measureDelete(const QString& instanceId);

   signals:
    void scanningChanged();
    void measured();
    void instancesChanged();
    void archivesChanged();
    void workingChanged();
    void storeChanged();
    void housekeepingChanged();
    void filesChecked();
    // frees: bytes that leave the disk with it (once out of the recycle bin); sharedBytes: its stored files
    // other instances use too, which stay; otherInstances: how many instances those are shared with.
    void deleteMeasured(const QString& instanceId, double frees, double sharedBytes, int sharedFiles, int otherInstances);
    void worldBackupsChanged();
    void shrinkingChanged();
    void smallerChanged();
    void halfInstancesChanged();
    // token is for undoBinned, 0 when the bin did not say where the files went.
    void backupsTrimmed(const QString& name, int count, double bytes, int token);
    void halfInstanceBinned(const QString& name, double bytes, int token);
    // freedBytes: what it really gives back. inBin: only once the recycle bin has been emptied.
    void archived(const QString& instanceId, const QString& name, double freedBytes, bool inBin);
    // None is waiting to be archived any more.
    void archivingOver();
    // missing: how many of its files nobody had. They are looked for again.
    void restored(const QString& name, const QString& instanceId, int missing);
    // { ids, folder, drive, freeBytes, needs (at most), room, roomOneByOne (when each original is deleted at once), frees (at
    //   least), originalBytes, leftOut, leftOutBytes, asked, sameDrive, refused: [{ name, why }] }
    void archivePlanned(const QVariantMap& plan);
    void missingFilesChanged();
    void roomWaysChanged();
    void backupsListed();
    void backupBinned(const QString& world, double bytes);
    void movedToRecycleBin(const QString& id, const QString& name, double freedBytes);
    void movedBack(const QString& id, const QString& name, double bytes);
    // key is empty when every cache was cleared in one go.
    void cacheCleared(const QString& key);

   private:
    struct Recycled {
        QString id;
        QString name;
        double bytes = 0;
        bool archive = false;
        QString root;  // where an instance was, to tell whether something else already brought it back
        int removal = 0;  // what the library calls this removal, to undo this one and no other
        PortalSettings::ArchiveInfo info;
        QStringList trashed;  // where the archive's files went, in the order of filesOfArchive
    };
    // What one measuring found, piece by piece.
    struct Found {
        QString what;
        QString id;
        qint64 bytes = 0;
        int count = 0;
        QList<PortalSettings::BackupFile> files;
        QVariantList rows;
        WorldShrink::Tally shrunk;
    };
    // What went to the recycle bin in one go, and where from.
    struct Binned {
        int token = 0;
        QString name;
        QString instanceId;  // empty for a half instance
        QString root;
        QList<std::pair<QString, QString>> moved;  // where it was, where it is
        QHash<QString, QJsonArray> ftbLines;  // by the mod's folder
        int count = 0;
        qint64 bytes = 0;
        bool refused = false;
    };

    void rebuildBackups();
    void rebuildShrinking();
    void workOnBackups(const QString& instanceId, bool shrink);
    void pressSome(const QStringList& keys, bool press);
    void measureSmaller();
    int keepBinned(Binned binned);
    void scheduleRebuild();
    void rebuildRows();
    void take(int scanId, const Found& found);
    void workerDone(int scanId);
    void finishScan();
    void measureCaches();
    void measureKept();
    void clearCaches(const QStringList& keys, const QString& announce);
    void setWorking(const QString& id, double progress);
    void finishWork(const QString& id);
    void reloadArchives();
    void finishRestore(const std::shared_ptr<PortalSettings::ArchiveRestore>& restore, const std::shared_ptr<std::atomic_bool>& cancel);
    void endRestore(const PortalSettings::ArchiveInfo& info, const QList<PortalSettings::ElsewhereFile>& missing, bool ok, const QString& error);

    // What archiving one instance comes to.
    struct Prepared {
        QList<PortalSettings::ElsewhereFile> elsewhere;  // the ones a site has
        QStringList links;
        qint64 originalBytes = 0;
        qint64 frees = 0;
        bool asked = false;  // the sites answered, or there was nothing to ask
        qint64 at = 0;
        qint64 leftOut() const;
    };
    struct Order {
        QString id;
        QString folder;
        bool freeNow = false;
        std::shared_ptr<std::atomic_bool> cancel;
    };
    void prepare(const QString& instanceId, const std::shared_ptr<std::atomic_bool>& cancel, std::function<void(const Prepared&)> done);
    void askSites(const QList<PortalSettings::ElsewhereFile>& files, std::function<void(const QList<PortalSettings::ElsewhereFile>&, bool)> done);
    // From the sites to where each belongs; what has arrived is whole. `work` is what it is stopped by.
    void fetchFiles(const QString& work, const QList<QPair<PortalSettings::ElsewhereFile, QString>>& files, bool askAgain, std::function<void()> done);
    void stopFetch(const QString& work);
    void planNext();
    void archiveNext();
    void runArchive(const Order& order, const PortalSettings::ArchiveInfo& info, const QString& root, qint64 frees);
    void finishArchive(const Order& order, const PortalSettings::ArchiveInfo& info, qint64 frees, bool ok, const QString& error);
    void endOrder(const QString& instanceId);
    void lookForMissing();
    void searchMissing(const QString& instanceId, bool quiet);
    void waysChanged();
    void measureNextStale();
    // The archives again, on a worker; `then` afterwards.
    void reloadArchives(std::function<void()> then);

    QStringList instanceRoots() const;
    QList<QPair<QString, QString>> instancePairs() const;
    qint64 ownStoredTotal() const;
    // Its own bytes: what was measured, and the stored files only it uses.
    qint64 ownBytesOf(const QString& instanceId) const;

    static Storage* s_active;
    App* m_app;
    Library* m_library;

    bool m_scanning = false;
    double m_scannedAt = 0;
    int m_scanId = 0;
    int m_pendingWorkers = 0;
    bool m_everScanned = false;
    // Something changed on disk while a measuring was under way, so it is done once more.
    bool m_scanAgain = false;
    std::shared_ptr<std::atomic_bool> m_cancel;

    qint64 m_pool = 0;
    qint64 m_java = 0;
    qint64 m_backups = 0;
    int m_backupCount = 0;
    QHash<QString, QList<PortalSettings::BackupFile>> m_worldBackups;
    QVariantList m_backupRows;
    double m_backupRowsBytes = 0;
    double m_trimBytes = 0;
    int m_keepBackups = 3;
    QVariantList m_half;
    QVariantList m_smaller;
    bool m_canBeSmaller = false;
    std::shared_ptr<std::atomic_bool> m_stopPressing;
    QHash<QString, WorldShrink::Tally> m_shrunk;
    QVariantList m_shrinkRows;
    QHash<QString, std::shared_ptr<std::atomic_bool>> m_stopShrinking;
    QList<Binned> m_binnedLots;
    int m_lastToken = 0;
    qint64 m_kept = 0;
    int m_keptCount = 0;
    qint64 m_downloads = 0;
    qint64 m_metadata = 0;
    qint64 m_logs = 0;
    QHash<QString, qint64> m_sizes;

    QVariantList m_rows;
    QVariantList m_stale;
    double m_staleBytes = 0;
    QVariant m_longestIdle;
    QTimer m_rebuildTimer;

    QList<PortalSettings::ArchiveInfo> m_archives;
    QVariantMap m_working;
    QList<Recycled> m_recycled;

    StoreKeeper* m_keeper = nullptr;
    Care::Housekeeper* m_housekeeper = nullptr;
    int m_storeRevision = 0;
    // Bytes of stored files that only one instance uses, by instance, as the keeper last counted them.
    // They are shown with that instance rather than with the shared files.
    QHash<QString, qint64> m_ownStored;
    QHash<QString, qint64> m_sharedStored;
    qint64 m_storeEntriesBytes = 0;

    QHash<QString, Prepared> m_prepared;
    QHash<QString, QList<std::function<void(qint64)>>> m_waitingForCost;
    // Instances still to be archived, the one being archived first.
    QList<Order> m_orders;
    bool m_archiving = false;

    struct Plan {
        QStringList ids;
        QString folder;
        int at = 0;
        std::shared_ptr<std::atomic_bool> cancel;
    };
    std::optional<Plan> m_plan;

    // Downloads for a restore or for missing files, by instance or archive id.
    QHash<QString, shared_qobject_ptr<NetJob>> m_fetches;
    QSet<QString> m_stoppedFetches;
    QHash<QString, QList<PortalSettings::ElsewhereFile>> m_missing;
    QTimer m_missingTimer;
    bool m_lookingForMissing = false;

    QVariantList m_ways;
    QVariantMap m_drive;
    bool m_wantsRoom = false;
    bool m_measuringStale = false;

    QVariantList m_backupList;
    bool m_backupsKnown = false;
    struct BinnedBackup {
        QString path;
        QString where;
    };
    QList<BinnedBackup> m_binnedBackups;
    double m_binned = 0;
};

}  // namespace Portal
