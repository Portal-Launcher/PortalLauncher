// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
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
// what. All of the work runs on one thread a step below normal priority, and
// it stops while a game runs.
//
// What every instance's folders held after the last pass is kept on disk, so a
// start only takes in the instances that changed while the launcher was closed;
// taking in all of them each time read every jar of the library to find nothing
// to do. Who uses what is worked out when something first asks for it.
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
    // Who uses what, worked out soon if it is not known yet (a page that shows it asks).
    void wantUsage();
    // Let go of what nothing uses, soon.
    void sweepSoon();
    // Reads the stored files again, all of them or the ones with these SHA-1 names, and puts right what is wrong.
    void checkFiles(const QSet<QString>& only = {});
    // Where a changed file goes when the others get the original back.
    static QString keptFolder();
    // Works out on the side what deleting this instance would free; answered by deleteMeasured. False when it does not
    // know the instance, and no answer comes.
    bool measureDelete(const QString& instanceId);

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

    void followInstances();
    void libraryChanged();
    // Lists every instance's folders and takes in the ones that changed. `first` also takes in the
    // ones never taken in, and sweeps when instances went while the launcher was closed.
    void lookForChanges(bool first = false);
    void loadPrints();
    void savePrints() const;
    void runPass();
    void finishPass(const StoreTakeIn::Report& report, const StoreTakeIn::Usage& usage, const QHash<QString, quint64>& prints);
    QList<StoreTakeIn::Instance> instancesFor(const QSet<QString>& ids) const;
    void tellKept(const StoreTakeIn::Check& check);
    void setState(const QString& state, double progress);

    QPointer<InstanceList> m_instances;
    QThreadPool m_pool;
    std::shared_ptr<std::atomic_bool> m_stop;
    // There is no connection. The worker cannot ask that itself.
    std::shared_ptr<std::atomic_bool> m_silent = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<Running> m_running;
    QSet<BaseInstance*> m_connected;
    QTimer m_firstTimer;
    QTimer m_queueTimer;
    QTimer m_sweepTimer;
    QTimer m_hourly;
    QTimer m_libraryTimer;
    // When the folders were last listed; looks come with the window back in front, at most this often.
    QElapsedTimer m_lookedAt;
    QString m_printsFile;
    // What every instance held was on disk from an earlier pass when the launcher started.
    bool m_hadRecord = false;
    QSet<QString> m_seen;  // instance ids the library had at the last look
    // What each instance's game folders held at the last look or pass (see fingerprint).
    QHash<QString, quint64> m_prints;
    bool m_looking = false;
    QSet<QString> m_pending;
    bool m_pendingAll = false;
    bool m_sweepPending = false;
    bool m_usagePending = false;
    bool m_busy = false;
    bool m_checkPending = false;
    QSet<QString> m_edited;  // stored files somebody wrote into, for a check of just those
    QSet<QString> m_editedWaiting;  // of those, the ones whose original has to wait for a connection
    // The last pass stopped to leave the disk to a game; it carries on once no game runs.
    bool m_yielded = false;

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
