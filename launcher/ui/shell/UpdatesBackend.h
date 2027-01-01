// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <optional>

#include "updates/UpdateFacts.h"
#include "updates/UpdateScan.h"
#include "updates/UpdateSwap.h"

namespace Portal {

class App;
class Discover;
class DiscoverJob;
class InstanceItem;
class Library;
class UpdateRun;
class Window;

// Knowing which mods have a newer version, without being asked, and taking them.
//
// It looks on start and every few hours (both settings), one instance at a
// time, asking each site a handful of batched questions; it keeps what it found
// on disk so a restart costs nothing, and it backs off when a site says to slow
// down or the network is gone. Every count of waiting updates anywhere in the
// window comes from here, so they agree. Updates run as jobs in Discover's one
// queue; each run is written down beside the instance and can be undone whole.
class UpdatesBackend : public QObject {
    Q_OBJECT
    // Waiting updates across the library, not counting held, skipped or pack-set ones.
    Q_PROPERTY(int total READ total NOTIFY revisionChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY revisionChanged)
    // When the last look at every instance ended; 0 before the first.
    Q_PROPERTY(double checkedAt READ checkedAt NOTIFY revisionChanged)
    // Moves whenever anything here changes, for bindings that call the functions below.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    // The instances with something waiting: [{ instanceId, count, pack }]
    Q_PROPERTY(QVariantList waiting READ waiting NOTIFY revisionChanged)
    Q_PROPERTY(bool lookOnStart READ lookOnStart WRITE setLookOnStart NOTIFY settingsChanged)
    // Hours between looks; 0 for only when asked.
    Q_PROPERTY(int everyHours READ everyHours WRITE setEveryHours NOTIFY settingsChanged)

   public:
    UpdatesBackend(Library* library, App* app, QObject* parent = nullptr);
    ~UpdatesBackend() override;

    static UpdatesBackend* active() { return s_active; }
    // The one for a window, made the first time it is asked for.
    static UpdatesBackend* of(Window* window);

    int total() const;
    bool checking() const { return !m_sweep.isEmpty() || m_busy; }
    double checkedAt() const { return static_cast<double>(m_sweptAt); }
    int revision() const { return m_revision; }
    QVariantList waiting() const;
    bool lookOnStart() const;
    void setLookOnStart(bool on);
    int everyHours() const;
    void setEveryHours(int hours);

    // How it stands for one instance: { state: "" | "checking" | "ready" | "failed" | "waiting",
    // checkedAt, problem, problemText, retryAt, count, held, skipped, packSet, untracked,
    // packManaged, packUpdate, running: a run of this instance is in the queue,
    // unfinished: { runId, count } of a run cut short }
    Q_INVOKABLE QVariantMap stateFor(const QString& instanceId) const;
    // The waiting updates as counted everywhere: held, skipped and pack-set ones left out.
    int countFor(const QString& instanceId) const;
    // Every newer version found, the held and skipped ones included, as rows for the page.
    Q_INVOKABLE QVariantList offers(const QString& instanceId) const;
    // One of them by project key, or an empty map.
    Q_INVOKABLE QVariantMap offer(const QString& instanceId, const QString& key) const;
    // The same, looked up by a file of the instance (its file name, without .disabled).
    Q_INVOKABLE QVariantMap offerForFile(const QString& instanceId, const QString& fileName) const;
    // What taking these would do. No keys: every counted one.
    Q_INVOKABLE QVariantMap plan(const QString& instanceId, const QStringList& keys) const;
    // The changes of the newer version, as HTML; the site is asked the first time.
    // { state: "" | "loading" | "ready" | "failed" | "none", html }
    Q_INVOKABLE QVariantMap changelog(const QString& instanceId, const QString& key);
    // Two version names boiled down to what differs: { from, to }. See Updates::tellApart.
    Q_INVOKABLE QVariantMap sayChange(const QString& from, const QString& to, const QString& title) const;

    Q_INVOKABLE void check(const QString& instanceId);
    // The same when nothing is known yet; what was found and is still fresh stands.
    Q_INVOKABLE void look(const QString& instanceId);
    Q_INVOKABLE void checkAll();
    // Starts a run in the queue and returns its job. No keys: every counted update.
    Q_INVOKABLE QObject* start(const QString& instanceId, const QStringList& keys);
    Q_INVOKABLE void hold(const QString& instanceId, const QString& key, const QString& reason);
    Q_INVOKABLE void release(const QString& instanceId, const QString& key);
    Q_INVOKABLE void skip(const QString& instanceId, const QString& key);
    Q_INVOKABLE void unskip(const QString& instanceId, const QString& key);
    // Somebody put older versions back; these are the ones that left. When the last game crashed they are not offered
    // again, a newer one is. Without a crash nothing is marked: then it was a change of mind.
    void wentBack(const QString& instanceId, const QList<::Updates::WentOut>& out);

    // Runs that can be undone, newest first: [{ runId, when, title, detail, count, names }]
    Q_INVOKABLE QVariantList runs(const QString& instanceId) const;
    Q_INVOKABLE bool undoRun(const QString& instanceId, const QString& runId);
    // A run the launcher was closed in the middle of: take up what it did not get to, or let it go.
    Q_INVOKABLE QObject* finishUnfinished(const QString& instanceId);
    Q_INVOKABLE void dropUnfinished(const QString& instanceId);

    // The queue's per-file controls for a run.
    Q_INVOKABLE void pause(QObject* job);
    Q_INVOKABLE void resume(QObject* job);
    Q_INVOKABLE void pauseFile(QObject* job, const QString& key);
    Q_INVOKABLE void resumeFile(QObject* job, const QString& key);
    Q_INVOKABLE void cancelFile(QObject* job, const QString& key);
    Q_INVOKABLE void retryFile(QObject* job, const QString& key);
    // Starts the parts of a finished run that did not go through, as a new run.
    Q_INVOKABLE QObject* retryFailed(QObject* job);
    Q_INVOKABLE QObject* runFor(const QString& instanceId) const;
    // The newest run of the instance still in the queue, finished or not: a failed one stays to be looked at.
    Q_INVOKABLE QObject* lastRun(const QString& instanceId) const;

    // The builds of one project a file could be moved to, as Updates::versionsToShow puts them, from the same sites (or
    // the stand-in) an update is looked for on. Only builds for the instance's loader when it is a mod, and the one that
    // is installed.
    void versionsOf(const QString& instanceId, const QString& key, const QString& type, const QString& installedId,
                    const std::function<void(bool ok, const QList<::Updates::Build>& builds)>& done);

    // A file moved by hand to a version picked from that list. It goes through the same queue, swap,
    // run record and History as an update, so it can be paused, cancelled and undone the same way.
    struct HandPick {
        QString key;  // Discovery's project key
        ::Updates::Build build;
        QString title;
        QString slug;
        QString type;
        QString folder;
        QString indexDir;
        QString fileName;  // the one there now, without .disabled
        bool disabled = false;
        QString fromVersion;
        QString origin;
    };
    // done is told when the run ends (again after a retry), and once with false if it is let go of
    // or never starts. How it went is said to the person here; why is for the log.
    void changeTo(const QString& instanceId, const HandPick& pick, std::function<void(bool ok, const QString& why)> done);

    // The builds a world was tried with (WorldTest::TrialMods::Outcome::taken), into the instance itself: one run like any
    // other, written down and undone whole. done hears how many did not come along, again after each retry; -1 when the run
    // was let go of or never began.
    void bringAlong(const QString& instanceId, const QJsonArray& taken, std::function<void(int left)> done);

    // A run driven by a script with no stand-in to talk to: nothing is asked of the real sites.
    static bool scriptedWithoutStandIn();

    // Steps for scripted runs: { op: "standin", body } talks to the local stand-in,
    // { op: "fail", what: "diskFull" | "inUse" | "noPermission" | "index", at } makes the next run fail there,
    // { op: "age", hours } makes what was found look older, { op: "hold", on } holds runs before they swap.
    Q_INVOKABLE void lab(const QVariantMap& command);

    // Files of an instance changed here (an install, a run, an undo): offers follow without asking the sites.
    void refreshLocal(const QString& instanceId, const std::function<void()>& then = {});
    // Files switched, removed or put back by hand: what is counted and offered follows the folder at once.
    void filesChanged(const QString& instanceId);
    // Pins changed somewhere else (the instance's own version dialog).
    void reloadChoices(const QString& instanceId);
    // For the instance's rows, cheaply: project key -> the newer version, for every offer that is not
    // skipped and not set by the pack (held ones are in, so a held row can say what it is held from).
    QHash<QString, QString> rowVersions(const QString& instanceId) const;
    // The project keys of the files a run of this instance is working on now.
    QStringList keysRunning(const QString& instanceId) const;

   signals:
    void revisionChanged();
    void settingsChanged();
    // A run ended (done, partly done or failed); the instance's lists read the files again.
    void runEnded(const QString& instanceId);
    // A hold, a release, a skip: the instance's rows show it.
    void choicesChanged(const QString& instanceId);

   private:
    struct Watch;
    struct Sweep;
    friend class UpdateRun;

    Watch& watchFor(const QString& instanceId);
    const Watch* watchOf(const QString& instanceId) const;
    QString rootOf(const QString& instanceId) const;
    QString runsDir(const QString& instanceId) const;
    QString savedFile(const QString& instanceId) const;
    ::Updates::Home homeOf(const QString& instanceId) const;
    QList<::Updates::Place> placesOf(const InstanceItem* item) const;
    Discovery::Target targetOf(const InstanceItem* item) const;
    bool packManaged(const QString& instanceId) const;
    void loadChoices(Watch& watch, const QString& instanceId);
    void loadSaved(Watch& watch, const QString& instanceId);
    void saveChoices(const QString& instanceId);
    void saveLater(const QString& instanceId);
    static QHash<QString, ::Updates::Offer> offersOf(const Watch& watch);
    ::Updates::Tally tallyFor(const QString& instanceId) const;
    QStringList countedKeys(const QString& instanceId) const;
    // The update waiting for this file, as a step of a run. Nothing when there is none to take.
    std::optional<::Updates::SwapStep> stepForFile(const QString& instanceId, const QString& fileName) const;

    void schedule();
    void tick();
    void startSweep(const QStringList& ids, bool forced);
    void nextInSweep();
    void lookAt(const QString& instanceId, bool forced);
    void scanned(const QString& instanceId, const ::Updates::Scanned& scan, bool forced);
    void ask(const std::shared_ptr<Sweep>& sweep);
    void settled(const std::shared_ptr<Sweep>& sweep);
    void failed(const std::shared_ptr<Sweep>& sweep, const QString& site, const QString& problem, int retryAfter);
    void checkPack(const QString& instanceId);
    void publish(const QString& instanceId);
    void bump();
    void loadRuns(const QString& instanceId);
    // The mods somebody pinned, by file name without ".disabled".
    QStringList pinnedFiles(const QString& instanceId);
    // A version picked by hand was held there; once its run is undone the hold goes back to what it was.
    void releasePicks(const QString& instanceId, const ::Updates::Journal& journal);
    void nameUnknown(const QString& instanceId);
    // Asks the sites what these projects are called, those not known yet; `then` runs either way.
    void nameKeys(const QStringList& keys, const std::function<void()>& then);
    QObject* enqueue(const QString& instanceId, const ::Updates::Journal& journal, bool resolveNeeds);
    void setPin(const QString& instanceId, const QString& key, bool on, const QString& version);
    // What is known so far while the needs of a run are looked up.
    struct Search {
        QSet<QString> asked;
        // Needed and not to be had, or not to be fetched.
        QStringList missing;
        std::function<void()> then;
    };
    void prepare(UpdateRun* run, const std::function<void()>& then);
    void lookForNeeds(UpdateRun* run, const std::shared_ptr<Search>& search);
    void askForNeed(UpdateRun* run, const QString& key, const QString& versionId, const std::shared_ptr<Search>& search, const std::function<void()>& then);
    void runFinished(UpdateRun* run);
    UpdateRun* runOf(QObject* job) const;

    Library* m_library;
    App* m_app;
    QHash<QString, std::shared_ptr<Watch>> m_watches;
    // The instances still to look at in this sweep, in order, and the one being looked at.
    QStringList m_sweep;
    QString m_current;
    bool m_forced = false;
    bool m_busy = false;
    qint64 m_sweptAt = 0;
    int m_revision = 0;
    QTimer m_timer;
    QTimer m_bumpTimer;
    // Each site's patience with us.
    ::Updates::Backoff m_modrinth;
    ::Updates::Backoff m_curseforge;
    QList<QPointer<UpdateRun>> m_runs;
    QString m_labFail;
    int m_labFailAt = 0;
    bool m_labHold = false;
    qint64 m_labAge = 0;
    bool m_started = false;
    // When Portal started.
    qint64 m_since = 0;
    // Names and slugs of projects the instance does not have, for what an update brings in.
    QHash<QString, QString> m_titles;
    QHash<QString, QString> m_slugs;
    QSet<QString> m_toldUnfinished;
    // A sweep nobody asked for, the instances it changed, and the ones somebody is looking at meanwhile.
    bool m_quiet = false;
    QSet<QString> m_untold;
    QSet<QString> m_loud;

    static UpdatesBackend* s_active;
};

}  // namespace Portal
