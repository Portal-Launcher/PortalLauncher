// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include "home/HomeScan.h"
#include "tasks/Task.h"

namespace Portal {

class App;
class Library;
class InstanceItem;

namespace Home {
class SessionRecorder;
}

// What Home shows, gathered from what the launcher already knows: the instances
// played lately, the worlds and servers to jump into, what is waiting on the
// person, and how long they played this week. Slow reading (world files, server
// lists, the disk) happens on a worker thread and comes back here; nothing on
// this object blocks the window.
class Feed : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList recent READ recent NOTIFY recentChanged)
    Q_PROPERTY(int recentLimit READ recentLimit CONSTANT)
    Q_PROPERTY(QVariantList quickPlay READ quickPlay NOTIFY quickPlayChanged)
    Q_PROPERTY(int quickPlayLimit READ quickPlayLimit CONSTANT)
    // False until the first look at the worlds and servers is done, so Home does not
    // say there is nothing to play while it is still reading.
    Q_PROPERTY(bool scanned READ scanned NOTIFY scannedChanged)
    // What Play has to download first, by instance: { kind: "files", bytes }. Only looked at for the instance played
    // last, and only there when it is enough to be felt.
    Q_PROPERTY(QVariantMap pending READ pending NOTIFY pendingChanged)
    // The worlds and servers the player keeps first, by entryId, the one kept last at the front.
    Q_PROPERTY(QStringList keptFirst READ keptFirst NOTIFY keptFirstChanged)
    // How many colours colorOf() has found so far.
    Q_PROPERTY(int picturesRead READ picturesRead NOTIFY picturesReadChanged)
    // When the new screenshots Home speaks of were last looked at.
    Q_PROPERTY(double shotsSeen READ shotsSeen WRITE setShotsSeen NOTIFY shotsSeenChanged)
    Q_PROPERTY(QVariantList attention READ attention NOTIFY attentionChanged)
    Q_PROPERTY(QVariantList week READ week NOTIFY weekChanged)
    Q_PROPERTY(int weekTotal READ weekTotal NOTIFY weekChanged)
    Q_PROPERTY(int lastWeekTotal READ lastWeekTotal NOTIFY weekChanged)
    Q_PROPERTY(QVariant weekTop READ weekTop NOTIFY weekChanged)

   public:
    Feed(Library* library, App* app, QObject* parent = nullptr);
    ~Feed() override;

    QVariantList recent() const { return m_recent; }
    int recentLimit() const { return 13; }
    QVariantList quickPlay() const { return m_quickPlay; }
    int quickPlayLimit() const { return 6; }
    bool scanned() const { return m_scanned; }
    QVariantMap pending() const { return m_pending; }
    QStringList keptFirst() const { return m_keptFirst; }
    double shotsSeen() const { return m_shotsSeen; }
    int picturesRead() const { return m_picturesRead; }
    void setShotsSeen(double when);
    QVariantList attention() const { return m_attention; }
    QVariantList week() const { return m_week; }
    int weekTotal() const { return m_weekTotal; }
    int lastWeekTotal() const { return m_lastWeekTotal; }
    QVariant weekTop() const { return m_weekTop; }

    // The worlds and servers of one instance, newest first.
    Q_INVOKABLE QVariantList quickPlayFor(const QString& instanceId) const;
    // The colour of the part of a banner's picture that the words stand on, transparent while it is not known. The first
    // time it is asked for, the picture is read in the background; picturesRead then goes up.
    Q_INVOKABLE QColor colorOf(const QUrl& picture);
    // The last time an instance was played: { start, end, seconds, world }, with the world's name when it was one and
    // only one. Empty when Portal did not see it: another launcher's time, or a history that was cleared.
    Q_INVOKABLE QVariantMap lastVisit(const QString& instanceId) const;
    // A world was moved in or out of the instance by something other than its game.
    Q_INVOKABLE void worldsMoved(const QString& instanceId);
    // Keeps a world or a server at the front of quickPlay, or lets it take its turn again.
    Q_INVOKABLE void keepFirst(const QString& entryId, bool on);
    // Starts the entry's instance and goes straight into the world or server.
    Q_INVOKABLE void play(const QVariantMap& entry);
    // Home is on screen: look again at what may have changed and ask the servers how they are.
    Q_INVOKABLE void refresh();
    // Takes an item out of the list once it has been dealt with or looked at.
    Q_INVOKABLE void dismiss(const QString& itemId);

   signals:
    void recentChanged();
    void quickPlayChanged();
    void scannedChanged();
    // What lastVisit() says may be different now.
    void visitsChanged();
    void pendingChanged();
    void keptFirstChanged();
    void shotsSeenChanged();
    void picturesReadChanged();
    void attentionChanged();
    void weekChanged();

   private:
    struct Disk {
        QString drive;
        qint64 free = 0;
        bool known = false;
    };
    struct ScanResult {
        QHash<QString, Home::Scan> scans;
        Disk disk;
    };
    // What the last ping of one server address said. `shown` is the latency the list
    // displays: a few milliseconds of jitter between two pings is not worth redrawing a row for.
    struct Ping {
        QString status = QStringLiteral("pinging");
        int players = 0;
        int max = 0;
        int ms = 0;
        int shown = 0;
        int attempt = 0;
        bool answered = false;
        qint64 asked = 0;
    };

    void libraryChanged();
    void runningChanged();
    void rebuildRecent();
    void syncRecent();
    void rebuildAttention();
    QStringList keptWorlds(const QString& instanceId) const;
    void lookAtFiles();
    void filesLookedAt(const QString& id, qint64 bytes);
    void rebuildWeek();
    void armMidnight();

    void queueScan(const QString& id);
    void startScan();
    void scanFinished(const ScanResult& result);
    void rebuildJumps();
    void publish();
    QVariantMap entryFor(const Home::Jump& jump) const;
    QStringList pingTargets() const;
    QList<int> listedJumps() const;
    void ensurePings(bool stale);
    void ping(const QString& address);
    void answered(const QString& key, int attempt, const Ping& result);
#ifdef LAUNCHER_UI_DRIVER
    void applyTestStates();
    qint64 m_diskOverride = -1;
#endif

    Library* m_library;
    App* m_app;
    Home::SessionRecorder* m_recorder = nullptr;

    QStringList m_recentIds;
    QList<QObject*> m_recentItems;
    QVariantList m_recent;

    QSet<QString> m_known;
    QHash<QString, Home::Scan> m_scans;
    QStringList m_queue;
    QTimer m_scanTimer;
    Disk m_disk;
    bool m_scanBusy = false;
    bool m_diskWanted = true;
    bool m_scanned = false;
    qint64 m_lastFullScan = 0;
    QList<Home::Jump> m_jumps;
    QVariantList m_quickPlay;
    QString m_signature;

    QHash<QString, Ping> m_pings;
    QHash<QString, Task::Ptr> m_tasks;
    qint64 m_lastPings = 0;
    QTimer m_publishTimer;

    void followLead();
    void setPending(const QVariantMap& pending);
    QPointer<InstanceItem> m_lead;
    // Which instance that is, on which versions, and whether its files are coming in.
    QStringList m_leadState;
    double m_shotsSeen = 0;
    QHash<QUrl, QColor> m_pictureColors;
    int m_picturesRead = 0;
    QStringList m_keptFirst;
    QVariantMap m_pending;
    QTimer m_filesTimer;
    // The instance whose files were looked at last, and when.
    QString m_filesOf;
    qint64 m_filesAt = 0;
    bool m_filesBusy = false;

    QSet<QString> m_running;
    QSet<QString> m_dismissed;
    QHash<QString, qint64> m_crashSeen;
    QVariantList m_attention;

    QVariantList m_week;
    int m_weekTotal = 0;
    int m_lastWeekTotal = 0;
    QVariant m_weekTop;
    QTimer m_midnight;
};

}  // namespace Portal
