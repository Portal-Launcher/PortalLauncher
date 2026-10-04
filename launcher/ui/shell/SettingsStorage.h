// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

#include "net/ContentPoolDedupTask.h"
#include "portalsettings/InstanceArchive.h"

namespace Portal {

class App;
class Library;

// What the launcher keeps on disk: instances, the shared download pool, caches,
// Java, backups and archived instances. Measuring happens on worker threads and
// the numbers arrive as they are found; `scanning` is true until the last one
// is in. Sizes are bytes.
class Storage : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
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

    // Instances, biggest first. [{ instanceId, name, icon, loader, mcVersion, bytes, pending, lastPlayed, idleDays, stale }]
    // lastPlayed is milliseconds since the epoch, 0 for one that was never started. pending is true until its size is known.
    Q_PROPERTY(QVariantList instances READ instances NOTIFY instancesChanged)
    Q_PROPERTY(QVariantList staleInstances READ staleInstances NOTIFY instancesChanged)
    Q_PROPERTY(int staleMonths READ staleMonths CONSTANT)
    Q_PROPERTY(double staleBytes READ staleBytes NOTIFY instancesChanged)
    Q_PROPERTY(QVariant longestIdle READ longestIdle NOTIFY instancesChanged)

    // Instances packed into one file each. [{ archiveId, name, icon, loader, mcVersion, bytes, originalBytes, archivedAt, path }]
    Q_PROPERTY(QVariantList archives READ archives NOTIFY archivesChanged)
    Q_PROPERTY(QString archiveFolder READ archiveFolder CONSTANT)
    // Work in progress by instance id or archive id: 0..1.
    Q_PROPERTY(QVariantMap working READ working NOTIFY workingChanged)

    // [{ key, bytes }]: downloads, logs
    Q_PROPERTY(QVariantList caches READ caches NOTIFY measured)

    // Duplicate files across instances. reclaimState: idle, planning, working, done
    Q_PROPERTY(double duplicateBytes READ duplicateBytes NOTIFY reclaimChanged)
    Q_PROPERTY(int duplicateFiles READ duplicateFiles NOTIFY reclaimChanged)
    Q_PROPERTY(QString reclaimState READ reclaimState NOTIFY reclaimChanged)
    Q_PROPERTY(double reclaimProgress READ reclaimProgress NOTIFY reclaimChanged)
    Q_PROPERTY(double reclaimedBytes READ reclaimedBytes NOTIFY reclaimChanged)

    // The shell already offers Undo when the library sends an instance to the recycle bin.
    Q_PROPERTY(bool shellAnnouncesRemoval READ shellAnnouncesRemoval CONSTANT)

   public:
    Storage(App* app, Library* library, QObject* parent = nullptr);
    ~Storage() override;

    bool scanning() const { return m_scanning; }
    double scannedAt() const { return m_scannedAt; }
    QVariantList parts() const;
    double totalBytes() const;
    double instancesBytes() const;
    double poolBytes() const { return static_cast<double>(m_pool); }
    double cachesBytes() const;
    double javaBytes() const { return static_cast<double>(m_java); }
    double backupsBytes() const { return static_cast<double>(m_backups); }
    double archivesBytes() const;
    int backupCount() const { return m_backupCount; }

    QVariantList instances() const { return m_rows; }
    QVariantList staleInstances() const { return m_stale; }
    int staleMonths() const { return 6; }
    double staleBytes() const { return m_staleBytes; }
    QVariant longestIdle() const { return m_longestIdle; }

    QVariantList archives() const;
    QString archiveFolder() const;
    QVariantMap working() const { return m_working; }
    QVariantList caches() const;

    double duplicateBytes() const { return static_cast<double>(m_plan.bytes); }
    int duplicateFiles() const { return m_plan.files; }
    QString reclaimState() const { return m_reclaimState; }
    double reclaimProgress() const { return m_reclaimProgress; }
    double reclaimedBytes() const { return static_cast<double>(m_reclaimed); }
    bool shellAnnouncesRemoval() const { return true; }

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
    Q_INVOKABLE void moveToRecycleBin(const QString& id);
    // Takes one back out of the recycle bin: the one with this id, or the latest when none is given.
    Q_INVOKABLE void undoMove(const QString& id = QString());
    Q_INVOKABLE bool isArchive(const QString& id) const;

    Q_INVOKABLE void clearCache(const QString& key);
    Q_INVOKABLE void clearAllCaches();

    // Links duplicate files through the shared pool, using the plan made after the last measuring.
    Q_INVOKABLE void reclaim();

   signals:
    void scanningChanged();
    void measured();
    void instancesChanged();
    void archivesChanged();
    void workingChanged();
    void reclaimChanged();
    void archived(const QString& instanceId, const QString& name, double freedBytes);
    void restored(const QString& name);
    void movedToRecycleBin(const QString& id, const QString& name, double freedBytes);
    void movedBack(const QString& id, const QString& name, double bytes);
    void cacheCleared(const QString& key);

   private:
    struct Recycled {
        QString id;
        QString name;
        double bytes = 0;
        bool archive = false;
        PortalSettings::ArchiveInfo info;
        QStringList trashed;  // where the archive's files went, in the order of filesOfArchive
    };

    void scheduleRebuild();
    void rebuildRows();
    void measureCachesAgain();
    void planReclaim();
    void setWorking(const QString& id, double progress);
    void finishWork(const QString& id);
    void reloadArchives();
    void finishScan();
    QStringList instanceRoots() const;

    App* m_app;
    Library* m_library;

    bool m_scanning = false;
    double m_scannedAt = 0;
    int m_scanId = 0;
    int m_pendingWorkers = 0;
    bool m_everScanned = false;
    bool m_afterReclaim = false;
    std::shared_ptr<std::atomic_bool> m_cancel;

    qint64 m_pool = 0;
    qint64 m_java = 0;
    qint64 m_backups = 0;
    int m_backupCount = 0;
    qint64 m_downloads = 0;
    qint64 m_logs = 0;
    QHash<QString, qint64> m_sizes;

    QVariantList m_rows;
    QVariantList m_stale;
    double m_staleBytes = 0;
    QVariant m_longestIdle;
    QTimer m_rebuildTimer;

    QList<PortalSettings::ArchiveInfo> m_archives;
    QVariantMap m_working;
    QHash<QString, QString> m_regroup;
    QList<Recycled> m_recycled;

    QString m_reclaimState = QStringLiteral("idle");
    double m_reclaimProgress = 0;
    qint64 m_reclaimed = 0;
    ContentPoolDedupTask::Plan m_plan;
    ContentPoolDedupTask* m_planTask = nullptr;
};

}  // namespace Portal
