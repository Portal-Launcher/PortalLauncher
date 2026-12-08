// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <memory>

#include "store/StoreTakeIn.h"

class BaseInstance;
class InstanceList;

// Keeps the shared mod store true without anyone asking: takes in what is in
// the library a while after start, then each instance again when files appear
// in it (a drop on the window, a copy made by hand, an import, a copy of a
// whole instance), lets go of what nothing uses any more, and says who uses
// what. All of the work runs on one background thread at background priority;
// an instance whose game is running is left until the game closes.
class StoreKeeper : public QObject {
    Q_OBJECT

   public:
    explicit StoreKeeper(InstanceList* instances, QObject* parent = nullptr);
    ~StoreKeeper() override;

    static StoreKeeper* current();

    // "waiting" until the first pass, "sharing" or "checking" while one runs, then "idle".
    QString state() const { return m_state; }
    // 0..1 through the instances of the pass under way.
    double progress() const { return m_progress; }
    // What the last finished pass did, and who uses what since.
    const StoreTakeIn::Report& lastReport() const { return m_report; }
    bool hasReport() const { return m_reported; }
    const StoreTakeIn::Usage& usage() const { return m_usage; }
    bool hasUsage() const { return m_hasUsage; }
    const StoreTakeIn::Check& lastCheck() const { return m_check; }
    bool hasCheck() const { return m_checked; }
    // How many other instances use the stored copy behind this file; 0 when none or unknown.
    int alsoIn(const QString& path) const;

    // The first pass waits this long after the window is up, so starting the launcher stays quick.
    void start(int delayMs);
    // Everything again, now.
    void shareNow();
    // One instance again, soon (files arrived in it).
    void queue(const QString& instanceId);
    // Let go of what nothing uses, soon.
    void sweepSoon();
    void checkFiles();
    // Works out on the side what deleting this instance would free; answered by deleteMeasured.
    void measureDelete(const QString& instanceId);

   signals:
    void changed();
    void usageChanged();
    void checked();
    void deleteMeasured(const QString& instanceId, double frees, double sharedBytes, int sharedFiles, int otherInstances);

   private:
    struct Running {
        QMutex mutex;
        QSet<QString> ids;
    };

    void watchInstances();
    void libraryChanged();
    void runPass();
    void finishPass(const StoreTakeIn::Report& report, const StoreTakeIn::Usage& usage, const QSet<QString>& ids);
    QList<StoreTakeIn::Instance> instancesFor(const QSet<QString>& ids) const;
    void setState(const QString& state, double progress);

    QPointer<InstanceList> m_instances;
    QThreadPool m_pool;
    std::shared_ptr<std::atomic_bool> m_stop;
    std::shared_ptr<Running> m_running;
    QFileSystemWatcher m_watcher;
    QHash<QString, QString> m_folderOwner;  // watched folder -> instance id
    QSet<BaseInstance*> m_connected;
    QTimer m_firstTimer;
    QTimer m_queueTimer;
    QTimer m_sweepTimer;
    QTimer m_hourly;
    QTimer m_libraryTimer;
    QSet<QString> m_seen;  // instance ids the library had at the last look
    QSet<QString> m_pending;
    bool m_pendingAll = false;
    bool m_sweepPending = false;
    bool m_busy = false;
    // The last pass stopped to leave the disk to a game; it carries on once no game runs.
    bool m_yielded = false;
    QSet<QString> m_inPass;
    QHash<QString, qint64> m_quietUntil;

    QString m_state = QStringLiteral("waiting");
    double m_progress = 0;
    StoreTakeIn::Report m_report;
    bool m_reported = false;
    StoreTakeIn::Usage m_usage;
    bool m_hasUsage = false;
    StoreTakeIn::Check m_check;
    bool m_checked = false;
    QString m_userAgent;

    static StoreKeeper* s_current;
};
