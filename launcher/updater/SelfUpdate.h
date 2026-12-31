// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <memory>

namespace SelfUpdate {

class UpdateSettings;
class WhatsNew;

// A release as the launcher keeps it: what the engine says, and the page with its full notes.
struct Release {
    QString version;
    QString published;
    QString notes;
    QString manifestUrl;
    QString manifestSha256;
    bool prerelease = false;
    // The release's page, and its zip: a release from before portal-files.json (2.1.x and older)
    // is fetched whole, checked by the zip's sha256.
    QString page;
    QString archiveUrl;
    QString archiveSha256;
    qint64 archiveSize = 0;

    bool valid() const { return !version.isEmpty(); }
};

struct Progress {
    qint64 done = 0;
    qint64 total = 0;
    double bytesPerSecond = 0;
    // "resolving", "scanning", "downloading", "verifying"
    QString phase;
};

// Whether `a` is a newer version than `b`: "2.2.1" against "2.2.0", "2.2.0" against "2.2.0-beta2".
// A leading "v" is ignored. Text that is not a version is never newer.
bool newer(const QString& a, const QString& b);

// Which test an early version belongs to: "worlds" of 2.4.0-worlds.3, "beta" of 2.4.0-beta.1. Empty for a finished one.
QString testOf(const QString& version);

// The first paragraph of release notes, as plain words: what a notice has room for.
QString summaryOf(const QString& notes);
// The page a release has on GitHub, or nothing when `version` is not one. Built here rather than taken from what an
// answer or a file on disk calls the page, so "What's new" only ever leads to Portal's own releases.
QString pageOf(const QString& notesBase, const QString& version);

// Everything the flow does to the world goes through here, so tests can stand in for it.
// Every callback comes on the flow's thread, once (progress any number of times first).
class Port {
   public:
    virtual ~Port() = default;
    // The releases there are, newest first or not. An empty error and an empty list: nothing.
    virtual void releases(bool beta, std::function<void(const QList<Release>&, const QString& error)> done) = 0;
    // Fetches and checks the changed files of `release` into `staging`. `background` runs it at
    // the lowest priority there is, for a fetch nobody is waiting on.
    virtual void stage(const Release& release,
                       const QString& staging,
                       bool background,
                       std::function<void(const Progress&)> progress,
                       std::function<void(const QString& error, bool stopped)> done) = 0;
    // Ends a stage soon; its done() then says it was stopped. What was checked is kept.
    virtual void stop() = 0;
    // Starts a program on its own, not waiting for it.
    virtual bool start(const QString& program, const QStringList& args) = 0;
    virtual bool exists(const QString& path) const = 0;
    // Whether a staging folder holds a whole update, every file fetched and checked.
    virtual bool complete(const QString& staging) const;
    // Takes a folder away, in the background.
    virtual void discard(const QString& path) = 0;
    // Asks the launcher to close the way a person closes it.
    virtual void quit() = 0;
    // Something is not finished (a download), so quit() asks first, and Portal may stay open or close much later.
    virtual bool closeWaits() const { return false; }
    virtual qint64 now() const = 0;  // unix seconds
    // How far this start of Portal got, as StartupGuard keeps it in startup.txt: "starting", "open", "stuck" or
    // "crashed". Empty when there is no such note for this process (another system, or a start that handed over).
    virtual QString startup() const { return {}; }
    // The language Portal speaks now ("en_US", "de"), for the words PortalUpdate.exe shows. Empty: English.
    virtual QString language() const { return {}; }
    // How the PortalUpdate.exe that the launcher with this pid started, at `handedAt` (unix seconds), to put in
    // `to`, ended: its exit code, or -1 when that is not known (still going, nothing written, another system). A run
    // that gave up because Portal was still open says 3 here: like one that was cancelled, it tried nothing.
    virtual int applyExit(qint64 /*launcherPid*/, const QString& /*to*/, qint64 /*handedAt*/) const { return -1; }
    // Windows is logging off or shutting down: nothing is handed over then, because it would be cut off half way.
    virtual bool sessionEnding() const { return false; }
    // Portal's installer runs now.
    virtual bool installerOpen() const { return false; }
};

// Where things are, decided once at start.
struct Places {
    QString running;       // the version that is running, "2.1.0"
    QString installDir;    // the folder PortalLauncher.exe is in
    QString dataDir;       // the data folder, for the old updater
    QString helper;        // <install>/PortalUpdate.exe, which puts a staged update in (from 2.2.0)
    QString installer;     // <install>/PortalLauncherInstaller.exe, for another version and for repairs
    QString prismUpdater;  // <install>/portallauncher_updater.exe, the fallback before 2.2.0
    QString stagingRoot;   // where staged versions wait, on the install's volume
    QString cacheFile;     // what the last check found, between starts
    QString notesBase;     // a release's page is notesBase + version
    qint64 pid = 0;
    // This player tests Portal (the badge on their account), and the tests they chose. See Flow::follow().
    bool tester = false;
    QStringList picked;
    int startDelayMs = 5000;
    int installerLookMs = 2000;  // how often leave() looks whether the installer is still open
};

// The launcher's own updates (tools/dev/INSTALLER.md, "In the launcher").
//
// It checks at every start and every few hours after that, sharing LastCheck with the installer, and never while a
// game is launching. With Auto on it fetches the changed files in the background, paused while a
// game runs, into a folder beside the install, and the update goes in when Portal closes, or at
// once with Restart now: then PortalUpdate.exe takes over with --apply. Pinned stops all of it. An
// install without PortalUpdate.exe (older than 2.2.0) uses the old updater program instead.
//
// Nothing is handed over while Portal is still starting. After a hand-over the next start of the
// new version is watched: it says it updated only once that start is open, and when a start of it
// never opened, it offers to go back to the version before, which is then pinned.
class Flow : public QObject {
    Q_OBJECT

   public:
    // What there is to say. Idle: nothing known yet.
    // Unopened: the update went in, but a start of the new version never opened.
    enum class State { Idle, Checking, Current, Out, Fetching, Ready, Pinned, Failed, Unopened };
    Q_ENUM(State)
    // How an update goes in on this install.
    enum class Way { Helper, OldUpdater, None };
    // A game from Portal is being started, or is running.
    enum class Game { None, Launching, Running };

    static constexpr qint64 kInterval = 6 * 3600;
    // Looked this recently, here or by the installer: opening Portal again so soon does not look again.
    static constexpr qint64 kJustChecked = 10 * 60;

    Flow(UpdateSettings* settings, Port* port, Places places, QObject* parent = nullptr);
    ~Flow() override;

    // Reads what waits from the last start and plans the first check.
    void begin();

    State state() const { return m_state; }
    QString stateName() const;
    Way way() const;
    // The newer release, when there is one; the version a staged update brings once it is staged.
    const Release& release() const { return m_release; }
    const Progress& progress() const { return m_progress; }
    // A background fetch that waits for the game to close.
    bool paused() const { return m_paused; }
    QString error() const { return m_error; }
    Game game() const { return m_game; }
    // Restart now was pressed while a game ran: it happens when the game closes.
    bool restartArmed() const { return m_restartArmed; }
    qint64 lastCheck() const;
    const Places& places() const { return m_places; }
    // The notes of the last versions, kept beside the cache.
    WhatsNew& whatsNew() const { return *m_whatsNew; }
    // The folder handed to PortalUpdate.exe for the release that is staged.
    QString stagingFor(const QString& version) const;
    // After a hand-over: the version that ran before it.
    QString backTo() const { return m_backTo; }
    // Pinned to another version than the one that runs: Portal is on its way there.
    bool goingBack() const;
    // What was last asked to start, for a scripted run and the tests.
    const QStringList& lastStart() const { return m_lastStart; }

    // A check now. By hand it goes even when the installer checked a moment ago.
    void check(bool byHand);
    // "Update", with Auto off: fetch it now, and it goes in when Portal closes or on Restart now.
    void fetch();
    // Restart now: hands over to PortalUpdate.exe and closes. While a game runs, or while Portal is
    // still starting, it waits. While a download runs Portal asks before it closes, and the hand-over
    // waits for the close: PortalUpdate.exe gives up after a minute.
    void restartNow();
    // The answer was to stay open: the restart is off, and Restart now can be pressed again.
    void stay();
    void cancelRestart();
    // Stop, on a fetch that was asked for with Update: it waits to be asked again.
    void stopFetch();
    // The installer was started for this install (another version, a repair): nothing goes in from here, until it is
    // closed again with Portal still open.
    void leave();
    // Update was pressed for the release: it goes in on close even with Auto off.
    bool requested() const { return m_requested; }
    // A hand-over started: Portal is on its way out.
    bool handedOver() const { return m_handedOver; }
    // The installer has this install (another version, a repair).
    bool leftToInstaller() const { return m_leftToInstaller; }
    // This version came by going back, not by an update.
    bool wentBack() const { return m_wentBack; }
    // A version handed to PortalUpdate.exe that did not go in: it was undone (13), or it could not be and the
    // installer repaired Portal (14). Said until that version goes in, or a newer one is out. Empty: none.
    QString notIn() const { return m_notIn; }
    bool repaired() const { return m_repaired; }
    // "Go back to updates": forgets the pinned version and looks for the newest.
    void unpin();
    void setGame(Game game);
    // Early versions are for testers alone: whoever is none, or no longer one, gets finished versions, whatever the
    // channel says. Who is a tester is said by their Portal account.
    void setTester(bool on);
    bool tester() const { return m_tester; }
    // With the channel on "beta", which early versions come: those of the tests named here, or every one (empty). One
    // version runs at a time, so of several tests the one that came out last. Finished versions that are newer always come.
    void follow(const QStringList& tests);
    QStringList picked() const { return m_picked; }
    // Early versions may come to this Portal.
    bool early() const;
    // The newest version of every test that is running, as the last check found them.
    const QList<Release>& tests() const { return m_tests; }
    // Portal is closing: a staged update that may go in goes in now, without opening Portal again.
    void closing();
    // Unopened: pins the version before and fetches it, to go back with Restart now.
    void goBack();
    // Unopened: stays on the new version and says no more about it.
    void keep();

   signals:
    void changed();
    // Said once per version and state: "ready" or "out". The notice in Notifications stays.
    // "updated" once a start after a hand-over is open.
    void announce(const QString& what);

   private:
    void set(State state);
    void settingsChanged();
    void schedule(qint64 inSeconds);
    void found(const QList<Release>& releases, const QString& error);
    void findTests(const QList<Release>& releases);
    void decide();
    void stageNow(bool background);
    void staged(const QString& error, bool stopped);
    bool readStaged();
    void writeStaged();
    void dropStaged();
    void readCache();
    void writeCache();
    void tell(const QString& what);
    // `atClose`: Portal is closing already, so it is not asked to.
    bool handOver(bool relaunch, bool atClose = false);
    bool handOverToOldUpdater(bool atClose = false);
    // Asks Portal to close, and leaves the hand-over to closing(), when the close has to ask first.
    bool leftForClose(bool atClose);
    void armedGo();
    // This start is open, or keeps no note of it.
    bool opened() const;
    void watchOpen();
    void wasOpened();
    void lookForInstaller();
    // The staged files are gone: the update is not ready any more. `lookAgain`: it is looked for and fetched again.
    bool lostStaged(bool lookAgain);
    // A hand-over in the cache: from, to, and how many starts of `to` began.
    void readApplied();
    void writeApplied(const QString& from, const QString& to, int starts, bool back = false);
    // Whether a release may come at all: a finished one, or one of a test that is followed.
    bool taken(const QString& version) const;
    // What is followed, in one word, to tell whether something kept is still for it.
    QString track() const;
    // Whether a staged or found release is the one Portal wants: newer, or the pinned one it goes back to.
    bool wanted(const Release& release) const;
    // Whether it comes after the version that runs, pinned or not: a pinned Portal still says what is out.
    bool ahead(const Release& release) const;
    // A staged update may go in, whatever a check by hand is saying meanwhile.
    bool goesIn() const { return m_stagedReady && !m_unopened && wanted(m_release); }

    std::unique_ptr<WhatsNew> m_whatsNew;
    UpdateSettings* m_settings;
    Port* m_port;
    Places m_places;
    QTimer m_timer;
    QTimer m_openTimer;
    int m_openTicks = 0;
    QTimer m_installerTimer;
    bool m_installerSeen = false;
    int m_installerAway = 0;

    State m_state = State::Idle;
    Release m_release;
    Progress m_progress;
    QString m_error;
    Game m_game = Game::None;
    bool m_paused = false;
    bool m_staging = false;
    bool m_stagingBackground = false;
    bool m_checking = false;
    bool m_checkByHand = false;
    bool m_stagedReady = false;
    // Update was pressed for this release: it goes in on close even with Auto off.
    bool m_requested = false;
    bool m_restartArmed = false;
    bool m_checkWaiting = false;
    // What is followed changed while a check ran, whose answer is for what was followed before.
    bool m_lookAgain = false;
    bool m_handedOver = false;
    // A restart was asked for and the close is still being asked about: closing() hands over, and Portal opens again.
    bool m_restartAtClose = false;
    bool m_lastAuto = true;
    QString m_lastPinned;
    QString m_lastTrack;
    bool m_tester = false;
    QStringList m_picked;
    QList<Release> m_tests;
    // When the version that runs came out, as far as a check has said: two tests of one version have no other order.
    QString m_runningPublished;
    qint64 m_cacheCheckedAt = 0;
    QStringList m_lastStart;
    // After a hand-over: the version it came from, whether to say it updated once open, and the
    // pinned version the last check looked for.
    QString m_backTo;
    bool m_sayUpdated = false;
    bool m_sayNotIn = false;
    bool m_sayReady = false;
    // What announce() said since this start: once for each version, and again at the next start while it is not in.
    QString m_told;
    bool m_unopened = false;
    QString m_lookedFor;
    // The version goBack() pinned, kept between starts until Portal is on it.
    QString m_goBackTo;
    bool m_wentBack = false;
    bool m_leftToInstaller = false;
    QString m_notIn;
    bool m_repaired = false;
    void writeNotIn(const QString& version, bool repaired);
    // The few lines PortalUpdate.exe's window shows, in Portal's language, beside the staged files.
    void writeWords(const QString& staging) const;
};

}  // namespace SelfUpdate
