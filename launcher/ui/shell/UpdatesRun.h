// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>

#include <functional>
#include <utility>

#include "linkcheck/UpdateFit.h"
#include "net/NetJob.h"
#include "updates/UpdateFacts.h"
#include "updates/UpdateSwap.h"

namespace Portal {

class DiscoverJob;
class UpdatesBackend;

// One run of updates for one instance: every new file is fetched and checked
// first, set down beside the instance, and only then put in place, one mod at a
// time. Until that last step nothing in the instance has been touched, so a
// failure or a cancel while fetching leaves it exactly as it was.
class UpdateRun : public QObject {
    Q_OBJECT

   public:
    UpdateRun(UpdatesBackend* owner, const QString& instanceId, Updates::Journal journal, QObject* parent = nullptr);
    ~UpdateRun() override;

    QString instanceId() const { return m_instanceId; }
    QString runId() const { return m_journal.id; }
    DiscoverJob* job() const { return m_job; }
    void setJob(DiscoverJob* job);
    const Updates::Journal& journal() const { return m_journal; }
    bool ended() const { return m_ended; }
    bool working() const { return m_started && !m_ended; }
    // The keys of the steps that did not go through, for a run that tries them again.
    QStringList unfinishedKeys() const;

    // The build a step puts in, as its site described it.
    static Updates::Build buildOf(const Updates::SwapStep& step);
    // False for something a new version needs while its site has not said what there is of it.
    static bool hasFile(const Updates::SwapStep& step);
    // Something a new version needs, found before the run began. With `problem` its site gave no answer: it is there as
    // a file that failed, and is asked about again with the next try. The same step with its build takes its place then.
    void addStep(const Updates::SwapStep& step, const QString& problem = {});
    // One a site turned out to have no file of.
    void dropStep(const QString& key);
    // What else in this run has to be in before this step.
    void setNeeds(const QString& key, const QStringList& needs);
    // A library that is updated in this run while switched off, and is needed now: it is on once the mod that needs it is in.
    void switchOn(const QString& key);
    // The queue's turn came.
    void begin();
    // Stops it. Files not yet in place are let go; ones already in stay, each whole.
    void cancel();
    void pauseAll();
    void resumeAll();
    void pauseFile(const QString& key);
    void resumeFile(const QString& key);
    void cancelFile(const QString& key);
    void retryFile(const QString& key);
    // A finished run asked to try what failed again, within itself.
    void retryFailed();
    // A file of a step whose site only gives it out in a browser turned up in the downloads folder.
    void offerDownloads(const QString& folder);

    // Faults a scripted run asks for, at the swap of step `at`.
    void injectFault(const QString& what, int at) { m_fault = what; m_faultAt = at; }
    void holdBeforeSwap(bool on);

   signals:
    void finished();

   private:
    struct Item {
        QString key;
        // queued, fetching, paused, staged, browser, failed, cancelled, placing, done
        QString state = QStringLiteral("queued");
        QString problem;
        QString detail;
        // The mod it does not fit, by its file, while that one has an update of its own this run does not have.
        QString beside;
        qint64 received = 0;
        qint64 size = 0;
        bool fromPool = false;
        int retryIn = 0;
        NetJob::Ptr net;
        // Reading, summing or copying a whole file, off this thread. While it lasts the item's file is its own.
        Task::Ptr work;
        // The size and time of each download that was not the right one, so it is not read again before it changes.
        QHash<QString, std::pair<qint64, qint64>> looked;
    };
    // A file in the downloads folder.
    struct Download {
        QString name;
        qint64 size = 0;
        qint64 modified = 0;
    };

    // What putting the files in place came to, by key.
    struct Placed {
        Updates::Journal journal;
        QHash<QString, Updates::FileProblem> problems;
        // Libraries the folder turned out to have already.
        QStringList there;
        // Libraries that are there in a version that is too old, and that somebody holds at it.
        QStringList held;
        // Ones that would break another mod.
        QHash<QString, LinkCheck::Hold> unfit;
        // Ones that can do something on this PC their old version could not, with what that is.
        QHash<QString, QString> reach;
    };

    int indexOf(const QString& key) const;
    Item* itemFor(const QString& key);
    // The files that are here and can go in now, each after what it needs.
    QList<int> placeable() const;
    void waitOut(Item& item);
    QString again(int at) const;
    void reviveNeeds(int at);
    void takeOut(int at);
    void pump();
    void fetch(int at);
    void download(int at);
    void staged(int at);
    // Runs `work` for one item; `then` only comes if nobody stopped or changed the item meanwhile.
    void workOn(int at, Task* work, const std::function<void(int at)>& then);
    void fetched(int at, bool ok, int status, const QString& reason);
    void settleIfIdle();
    void swap();
    void giveTurnBack();
    void matchDownloads(const QString& folder, const QList<Download>& downloads);
    void swapped(const Placed& placed);
    void end();
    void publish();
    void sample();
    void stopNet(Item& item);
    QString describe(const QString& problem, QString* fix, QString* fixLabel) const;
    Updates::FileOps ops() const;
    QString hashOf(int at) const;
    QString hashTypeOf(int at) const;
    QString urlOf(int at) const;
    QString pageOf(int at) const;

    QPointer<UpdatesBackend> m_owner;
    QString m_instanceId;
    Updates::Journal m_journal;
    QList<Item> m_items;
    QPointer<DiscoverJob> m_job;
    bool m_started = false;
    bool m_swapping = false;
    // The shared pack of this instance changes the same files, so one waits for the other: asked for the turn, has it.
    bool m_asked = false;
    bool m_turn = false;
    bool m_cancelled = false;
    bool m_paused = false;
    bool m_ended = false;
    bool m_hold = false;
    // What somebody wants in although it does not fit another mod.
    QSet<QString> m_anyway;
    // What somebody wants in although it can do more than before.
    QSet<QString> m_trusted;
    QString m_fault;
    int m_faultAt = -1;
    QTimer m_sampler;
    QTimer m_retryTimer;
    QTimer m_downloadsTimer;
    // Reading what is in the downloads folder, off this thread.
    Task::Ptr m_listing;
    QTimer m_saveTimer;
    QElapsedTimer m_clock;
    qint64 m_lastBytes = 0;
    qint64 m_lastAt = 0;
    double m_speed = 0;
    QMetaObject::Connection m_gameWatch;
};

}  // namespace Portal
