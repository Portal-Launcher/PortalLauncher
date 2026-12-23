// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher: the update engine.
 *
 *  One engine installs Portal, updates it by fetching only the files that changed, changes version up or down,
 *  repairs a damaged install and removes it. The installer (installer/host) and the launcher (launcher/updater)
 *  both link it as it is: C++23 for std::expected, no Qt, and on Windows nothing but WinHTTP, BCrypt and zlib.
 *
 *  The flow is always the same four calls:
 *
 *      Engine engine(installDir);
 *      auto list = engine.releases(false);              // newest first
 *      auto plan = engine.plan(list->front());          // what changes, and how much to download
 *      engine.stage(*plan, engine.stagingFor(*plan), progress, stop);   // fetch and check; the install is untouched
 *      engine.apply(engine.stagingFor(*plan), progress);                // swap in, all or nothing
 *
 *  The launcher stages in the background and leaves apply to PortalUpdate.exe (--apply <staging>), which runs
 *  it after Portal closes. Everything a staging folder needs to be applied is written into it, so any engine on the
 *  same install can apply what another one staged.
 *
 *  Files of a release, the installed state and what a staging folder holds: libraries/portal-update/README.md.
 *  The plan and the contract: tools/dev/INSTALLER.md.
 */

#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace portal::update {

/// The version of this engine, which also goes into the User-Agent of every request it makes.
std::string_view engineVersion() noexcept;

/// Error codes. They are stable: the interface picks its words and the logs are searched by them. A new code may
/// be added; an existing one never changes meaning. Error::message already holds plain words for people.
namespace codes {
inline constexpr std::string_view offline = "network.offline";                   // no connection at all
inline constexpr std::string_view timeout = "network.timeout";                   // the server stopped answering
inline constexpr std::string_view tls = "network.tls";                           // the secure connection could not be made
inline constexpr std::string_view httpStatus = "http.status";                    // an error status (detail says which)
inline constexpr std::string_view releasesUnavailable = "releases.unavailable";  // neither GitHub nor the website
inline constexpr std::string_view releaseNotFound = "release.notfound";          // that version is not published
inline constexpr std::string_view manifestBad = "manifest.bad";                  // portal-files.json is not one we can read
inline constexpr std::string_view manifestHash = "manifest.hash";                // portal-files.json is not the published one
inline constexpr std::string_view manifestUnsafe = "manifest.unsafe";            // a path that could reach outside the folder
inline constexpr std::string_view untrusted = "release.untrusted";     // not on Portal's own release pages, or not signed by Portal
inline constexpr std::string_view archiveChanged = "archive.changed";  // the zip on the server is not the one described
inline constexpr std::string_view corrupt = "download.corrupt";        // a file did not match its sha256, twice
inline constexpr std::string_view diskFull = "disk.full";              // not enough free space (detail: how much)
inline constexpr std::string_view diskWrite = "disk.write";            // a file could not be written or moved
inline constexpr std::string_view diskRead = "disk.read";              // a file could not be read (never "damaged")
inline constexpr std::string_view installMissing = "install.missing";  // there is no install in that folder
inline constexpr std::string_view stagingBad = "staging.bad";          // not a complete staging for this install
inline constexpr std::string_view busy = "engine.busy";                // another engine is changing this install
inline constexpr std::string_view interrupted = "apply.interrupted";   // an apply was cut off; only one that can write here finishes it
inline constexpr std::string_view denied = "install.denied";           // this user cannot change the folder: the installer can
inline constexpr std::string_view unsafeFolder = "install.unsafe";     // elevated, and standard users can change the folder
inline constexpr std::string_view running = "launcher.running";        // Portal is open and did not close in time
inline constexpr std::string_view locked = "file.locked";              // another program holds a file open
inline constexpr std::string_view rolledBack = "apply.rolledback";     // apply failed and every file was put back
inline constexpr std::string_view rollbackFailed = "apply.rollbackfailed";  // and some could not be: repair fixes it
inline constexpr std::string_view cancelled = "cancelled";                  // the caller stopped it
inline constexpr std::string_view internal = "internal";                    // a bug: detail says where
}  // namespace codes

struct Error {
    std::string code;     ///< one of codes::*
    std::string message;  ///< plain words for people, one or two sentences
    bool retry = false;   ///< trying again later may well work (the line, the server, a file in use)
    std::string detail;   ///< for logs: the HTTP status, the Windows error, a path relative to the install. Never a
                          ///< token, a user name or a full path.
};

/// A published version of Portal.
struct Release {
    std::string version;    ///< "2.2.0", the tag
    std::string published;  ///< ISO 8601, UTC
    std::string notes;      ///< the release notes in Markdown, without the part CI generates
    std::string page;       ///< the release's page on GitHub
    bool prerelease = false;

    std::string manifestUrl;     ///< portal-files.json; empty for a release from before it (2.1.x and older)
    std::string manifestSha256;  ///< from the release body or portal-latest.txt, lowercase hex

    /// The release's zip. A release without a manifest is installed from the whole zip, checked by this sha256.
    std::string archiveUrl;
    std::string archiveSha256;
    uint64_t archiveSize = 0;
};

namespace detail {
struct PlanData;
struct EngineState;
}  // namespace detail

/// What an update, a version change, a repair or a fresh install will do. Cheap to copy.
struct Plan {
    std::string from;  ///< the installed version; empty for a fresh install or one the engine cannot name
    std::string to;
    uint64_t downloadBytes = 0;  ///< bytes to fetch from the server
    uint64_t installBytes = 0;   ///< the install's size on disk afterwards
    uint64_t needBytes = 0;      ///< free space the update needs on the install's drive, at its peak
    int fetch = 0;               ///< files to download
    int keep = 0;                ///< files already right
    int remove = 0;              ///< files of the old version the new one does not have
    bool repair = false;         ///< every file was hashed, not only the ones whose size or time changed
    bool whole = false;          ///< the whole zip is downloaded (no manifest, or the changes are most of it)

    /// Nothing to download, remove or record: the install is already exactly this version.
    bool nothingToDo() const noexcept;

    std::shared_ptr<const detail::PlanData> data;  ///< the file lists stage() works from
};

enum class Phase {
    Resolving,    ///< reading the release list or a manifest
    Scanning,     ///< checking the files already installed; done/total are bytes hashed
    Downloading,  ///< fetching changed files; done/total are compressed bytes
    Verifying,    ///< checking every staged file once more before it goes in; done/total are bytes hashed
    Waiting,      ///< waiting for Portal to close; done/total are milliseconds waited out of Options::waitForExit
    Applying,     ///< swapping files in; done/total are files
    Done,
};

/// "resolving", "scanning", "downloading", "verifying", "waiting", "applying", "done": the bridge's words.
std::string_view phaseName(Phase) noexcept;

struct Progress {
    Phase phase = Phase::Resolving;
    uint64_t done = 0, total = 0;  ///< what they count depends on the phase (see Phase); total 0 means not known yet
    double bytesPerSecond = 0;     ///< smoothed over the last few seconds, downloading only
    std::string file;              ///< the file being worked on, relative to the install; may be empty
    /// Downloading only: the line dropped, and the engine is waiting for it to come back before it carries on from
    /// the byte it stopped at, for about two minutes since the last byte came. Show "Waiting for the connection"
    /// while it is set. A report is sent whenever it changes.
    bool reconnecting = false;
};

/// Called at most 20 times a second, and always at a change of phase. Always from the thread that called the
/// engine, one call at a time, so it can touch the caller's own objects. It must return quickly, and should not
/// throw: one that does is not called again, and the work goes on (an exception never leaves an apply half done).
using ProgressFn = std::function<void(const Progress&)>;

/// What portal-install.json says is installed.
struct Installed {
    std::string version;
    std::string channel;      ///< "stable" or "beta"
    std::string by;           ///< "installer" or "launcher"
    std::string installedAt;  ///< ISO 8601, UTC
    int files = 0;
    uint64_t bytes = 0;
};

/// What a staging folder holds.
struct Staged {
    std::string from, to;
    bool complete = false;  ///< every file is fetched and checked: apply() can run
    uint64_t doneBytes = 0, downloadBytes = 0;
};

struct Options {
    /// Where the release list comes from, newest first. The mirror is used when GitHub fails or limits the rate,
    /// and serves the same JSON as the GitHub API, cut down to the fields the engine reads (see README.md).
    std::string releasesUrl = "https://api.github.com/repos/Portal-Launcher/PortalLauncher/releases?per_page=40";
    std::string mirrorUrl = "https://portallauncher.com/releases.json";
    /// The newest release's portal-latest.txt: the last resort, which names the newest version and nothing else.
    std::string latestUrl = "https://github.com/Portal-Launcher/PortalLauncher/releases/latest/download/portal-latest.txt";
    /// Every file's address is made from this, the release's tag and the file's fixed name, whichever list named
    /// the release: a copy of the list on the website can say which releases there are, but cannot send Portal
    /// anything that is not on Portal's own GitHub releases, nor one release's files under another's name.
    std::string downloadsUrl = "https://github.com/Portal-Launcher/PortalLauncher/releases/download/";

    int connections = 4;  ///< parallel downloads, 1 to 8. Four filled a 200 Mbit/s line; more did not help.
    std::chrono::milliseconds waitForExit{ std::chrono::seconds(60) };  ///< how long apply waits for Portal to close
    bool background = false;                                            ///< low CPU and disk priority, for the launcher's background fetch
    std::string by = "installer";                                       ///< written to portal-install.json: "installer" or "launcher"
    std::string channel = "stable";

    /// An HTTP proxy to go through, "host:port", and the name and password for it if it asks. Empty: the one Windows is
    /// set up with, if there is one.
    std::string proxy, proxyUser, proxyPassword;

    /// Plain http to 127.0.0.1 and nothing else. For the tests and benchmarks; never set it in a program.
    bool allowLoopbackHttp = false;
};

/// One engine works on one install folder. Use it from one thread at a time; any number of engines, in any number of
/// processes, can work on the same folder, and they take turns through lock files. A moved-from engine can only be
/// destroyed or assigned to.
///
/// Run as administrator, an engine changes only a folder that no one but SYSTEM, the administrators and
/// TrustedInstaller (and its own user, when UAC is off) owns or may change, read from the access lists of the
/// folder, every folder in it and every folder above it: one under Program Files, say. For any other, plan(),
/// stage(), apply(), discard() and uninstall() fail with codes::unsafeFolder. Anyone else who may change one could
/// swap a folder for a link between the engine's check and its write, and have an administrator write wherever
/// the link points. Without elevation the engine can do nothing its user could not do anyway.
class Engine {
   public:
    explicit Engine(std::filesystem::path installDir, Options options = {});
    ~Engine();
    Engine(Engine&&) noexcept;
    Engine& operator=(Engine&&) noexcept;
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    const std::filesystem::path& installDir() const noexcept;

    /// The published versions, newest first. Drafts never; pre-releases only when asked for.
    std::expected<std::vector<Release>, Error> releases(bool prereleases, std::stop_token stop = {});

    /// What is installed, from portal-install.json. Empty when there is no install, or it was made by an installer
    /// that wrote none (the full installer before 2.2.0): plan() then works it out by checking every file.
    std::expected<std::optional<Installed>, Error> installed() const;

    /// Whether Portal is running from this install folder.
    bool running() const;

    /// Puts the folder right after an apply that was cut off (a power cut, a crash, a kill): finishes it when it
    /// had committed, else puts every old file back. Also takes away what a cut-off clean-up left (old files set
    /// aside, with no apply to go with them), but never while an apply.json.failed or apply.json.unreadable says an
    /// undo could not finish: those old files may still be needed. Local only: no network, and nothing needs to be
    /// installed, so it is safe first thing in every mode, on any folder, even one that holds nothing but that
    /// backup. Does nothing, quickly, when there is nothing to put right. Fails with codes::busy while another engine changes the
    /// folder, codes::interrupted when this user cannot write it (the installer can), codes::rollbackFailed when an
    /// old file could not be put back (repair fixes it), and, run as administrator, codes::unsafeFolder. plan(),
    /// stage(), apply(), discard() and uninstall() do the same first, so calling it is never required, only
    /// clearer: it says what state the folder is in before anything is shown.
    std::expected<void, Error> settle();

    /// Works out what going to `to` takes. Hashes only the files whose size or time changed since they were last
    /// checked; with repair, hashes every file. Finishes or undoes an apply that was cut off (power, a crash) first,
    /// or fails with codes::interrupted when it cannot write the folder to do that. When that undo cannot finish
    /// (codes::rollbackFailed), a repair goes ahead anyway: it puts every file right. May write portal-install.json:
    /// what it learnt about the files, and the version of an install that had none.
    std::expected<Plan, Error> plan(const Release& to, bool repair = false, ProgressFn progress = {}, std::stop_token stop = {});

    /// Where to stage a plan: a folder inside the install, so apply() is only renames. stage(), staged(), apply()
    /// and discard() take only such a folder.
    std::filesystem::path stagingFor(const Plan&) const;

    /// Fetches and checks every changed file into staging. Nothing in the install folder changes. When stopped, it
    /// returns codes::cancelled and keeps what it already checked: the same call later picks up from there. A
    /// staged file that went missing or was found damaged since is fetched again, and only its own bytes. An apply
    /// that was cut off is finished or undone first, as plan() does.
    std::expected<void, Error> stage(const Plan& plan,
                                     const std::filesystem::path& staging,
                                     ProgressFn progress,
                                     std::stop_token stop = {});

    /// What a staging folder holds, to say "Portal 2.2.1 is ready" when it is complete.
    std::expected<Staged, Error> staged(const std::filesystem::path& staging) const;

    /// Swaps the staged files in, all or nothing: old files are moved aside first and put back if anything fails.
    /// Waits for Portal to close (Options::waitForExit), then holds Portal's programs open so that none of them can
    /// start until the files are swapped. Checks every staged file against its sha256 once more first, and flushes
    /// it to the disk; one that fails is dropped from staging, so the next stage() fetches it again. Files in
    /// neither version's manifest are never touched. Nothing is written or moved through a link or junction that
    /// is inside the install when apply looks. The stop token is honoured until the first file moves; after that
    /// apply always finishes or rolls back. Applying again a staging folder whose apply finished, and so is gone,
    /// succeeds while that version is installed.
    std::expected<void, Error> apply(const std::filesystem::path& staging, ProgressFn progress, std::stop_token stop = {});

    /// Deletes a staging folder, for an update that is no longer wanted. An apply that was cut off is finished or
    /// undone first, as plan() does.
    std::expected<void, Error> discard(const std::filesystem::path& staging);

    /// Removes Portal: every file the installed manifest names, the folders that are then empty, and
    /// portal-install.json. Anything else in the folder stays. Waits for Portal to close like apply(). An apply that
    /// was cut off goes too, even one whose undo cannot finish: the files of both versions are removed.
    std::expected<void, Error> uninstall(ProgressFn progress, std::stop_token stop = {});

   private:
    std::unique_ptr<detail::EngineState> m_state;
};

/// A release's zip as somebody else fetched it: what the release calls it, and what arrived.
struct FetchedArchive {
    std::string version;  ///< the release's tag
    std::string name;
    uint64_t size = 0;
    std::string sha256;  ///< of the file as it is on disk
};

/// Whether Portal vouches for that zip, for a program that installs one without the engine (the launcher's old
/// updater). `manifest` and `signatures` are the release's portal-files.json and portal-files.json.sig, byte for byte,
/// both empty for a release that has neither: only the ones from before signing, which the engine knows by heart, pass
/// without. The same rules as plan(), and the same error, codes::untrusted.
std::expected<void, Error> vouchedFor(const FetchedArchive& archive, std::string_view manifest, std::string_view signatures);

}  // namespace portal::update
