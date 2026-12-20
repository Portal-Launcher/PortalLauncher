// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>

namespace SelfUpdate {

class UpdateSettings;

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

// The first paragraph of release notes, as plain words: what a notice has room for.
QString summaryOf(const QString& notes);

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
    virtual qint64 now() const = 0;  // unix seconds
};

// Where things are, decided once at start.
struct Places {
    QString running;       // the version that is running, "2.1.0"
    QString installDir;    // the folder PortalLauncher.exe is in
    QString dataDir;       // the data folder, for the old updater
    QString installer;     // <install>/PortalLauncherInstaller.exe
    QString prismUpdater;  // <install>/portallauncher_updater.exe, the fallback
    QString stagingRoot;   // where staged versions wait, on the install's volume
    QString cacheFile;     // what the last check found, between starts
    QString notesBase;     // a release's page is notesBase + version
    qint64 pid = 0;
    int startDelayMs = 20000;
};

// The launcher's own updates (tools/dev/INSTALLER.md, "In the launcher").
//
// It checks at start and every few hours, sharing LastCheck with the installer, and never while a
// game is launching. With Auto on it fetches the changed files in the background, paused while a
// game runs, into a folder beside the install, and the update goes in when Portal closes, or at
// once with Restart now: then the installer takes over with --apply. Pinned stops all of it. An
// install without the installer uses the old updater program instead.
class Flow : public QObject {
    Q_OBJECT

   public:
    // What there is to say. Idle: nothing known yet.
    enum class State { Idle, Checking, Current, Out, Fetching, Ready, Pinned, Failed };
    Q_ENUM(State)
    // How an update goes in on this install.
    enum class Way { Installer, OldUpdater, None };
    // A game from Portal is being started, or is running.
    enum class Game { None, Launching, Running };

    static constexpr qint64 kInterval = 6 * 3600;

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
    // The folder handed to the installer for the release that is staged.
    QString stagingFor(const QString& version) const;
    // What was last asked to start, for a scripted run and the tests.
    const QStringList& lastStart() const { return m_lastStart; }

    // A check now. By hand it goes even when the installer checked a moment ago.
    void check(bool byHand);
    // "Update", with Auto off: fetch it now, and it goes in when Portal closes or on Restart now.
    void fetch();
    // Restart now: hands over to the installer and closes. While a game runs it waits for it.
    void restartNow();
    void cancelRestart();
    // "Go back to updates": forgets the pinned version and looks for the newest.
    void unpin();
    void setGame(Game game);
    // Portal is closing: a staged update that may go in goes in now, without opening Portal again.
    void closing();

   signals:
    void changed();
    // Said once per version and state: "ready" or "out". The notice in Notifications stays.
    void announce(const QString& what);

   private:
    void set(State state);
    void settingsChanged();
    void schedule(qint64 inSeconds);
    void found(const QList<Release>& releases, const QString& error);
    void decide();
    void stageNow(bool background);
    void staged(const QString& error, bool stopped);
    bool readStaged();
    void writeStaged();
    void dropStaged();
    void readCache();
    void writeCache();
    void tell(const QString& what);
    bool handOver(bool relaunch);
    bool handOverToOldUpdater();
    void armedGo();

    UpdateSettings* m_settings;
    Port* m_port;
    Places m_places;
    QTimer m_timer;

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
    bool m_handedOver = false;
    bool m_lastAuto = true;
    QString m_lastPinned;
    QString m_lastChannel;
    qint64 m_cacheCheckedAt = 0;
    QStringList m_lastStart;
};

}  // namespace SelfUpdate
