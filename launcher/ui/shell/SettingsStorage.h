// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

#include "portalsettings/InstanceArchive.h"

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

    // Instances packed into one file each. [{ archiveId, name, icon, loader, mcVersion, bytes, originalBytes, archivedAt, path }]
    Q_PROPERTY(QVariantList archives READ archives NOTIFY archivesChanged)
    Q_PROPERTY(QString archiveFolder READ archiveFolder CONSTANT)
    // Work in progress by instance id or archive id: 0..1.
    Q_PROPERTY(QVariantMap working READ working NOTIFY workingChanged)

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
    // Unpacks an archive back into the library.
    Q_INVOKABLE void restore(const QString& archiveId);
    // Sends an instance (by instance id) or an archive file (by archive id) to the recycle bin.
    // An instance goes the library's way, so the window offers the same Undo as anywhere else.
    Q_INVOKABLE void moveToRecycleBin(const QString& id);
    // Takes one back out of the recycle bin: the one with this id, or the latest when none is given.
    Q_INVOKABLE void undoMove(const QString& id = QString());
    Q_INVOKABLE bool isArchive(const QString& id) const;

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
    void archived(const QString& instanceId, const QString& name, double freedBytes);
    void restored(const QString& name);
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
    };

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
    void finishArchive(const QString& instanceId, const PortalSettings::ArchiveInfo& info, const QString& root, bool ok, const QString& error);
    void reloadArchives();
    QStringList instanceRoots() const;
    QList<QPair<QString, QString>> instancePairs() const;
    qint64 ownStoredTotal() const;
    // Its own bytes: what was measured, and the stored files only it uses.
    qint64 ownBytesOf(const QString& instanceId) const;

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
};

}  // namespace Portal
