// SPDX-License-Identifier: GPL-3.0-only
// What the installer does, on top of the engine. The same calls serve the window, the native fallback and
// --quiet. Everything here blocks: the window runs it on its worker thread.
#pragma once

#include "registration.h"
#include "util.h"

#include <portal/update.h>

#include <expected>
#include <functional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace installer {

namespace up = portal::update;

enum class Mode { Install, Update, Modify, Repair, Uninstall };
const char* modeName(Mode m);
// Under Program Files: a folder only an administrator may change, which only an elevated installer can work on.
bool adminOnlyPlace(const fs::path& dir);

using ProgressFn = up::ProgressFn;

// The engine's settings: the channel from the update settings, and the test server that
// PORTAL_INSTALLER_RELEASES names in place of GitHub: in a sandbox, or a server on this computer (tests/run.ps1).
up::Options engineOptions();
inline up::Engine engineFor(const fs::path& dir)
{
    return up::Engine(dir, engineOptions());
}

int compareVersions(const std::string& a, const std::string& b);

// The releases, newest first. Pre-releases only when asked for.
std::expected<std::vector<up::Release>, up::Error> listReleases(bool prereleases);
// The newest release that is not a pre-release (or the newest of all, with `prereleases`).
const up::Release* newest(const std::vector<up::Release>& list, bool prereleases);
const up::Release* findRelease(const std::vector<up::Release>& list, const std::string& version);

struct FolderCheck {
    fs::path dir;  // where it goes: a subfolder is added to a folder that holds other things
    uint64_t freeBytes = 0;
    bool ok = false;
    std::string why;  // "", "relative", "system", "network", "onedrive", "readonly", "file", "space"
};
// `needBytes` is the plan's: the free space the update takes at its peak.
FolderCheck checkFolder(const fs::path& chosen, uint64_t needBytes);

// The engine's own folder in an install: staged updates (kept between runs, so a stopped download picks up
// where it was), the lock, and the launcher's staged.json.
inline constexpr wchar_t kEngineFolder[] = L".portal-update";
// PortalUpdate.exe's copy that its RunOnce entry runs, kept while an update is cut off in `dir`.
inline fs::path recoveryCopy(const fs::path& dir)
{
    return dir / kEngineFolder / L"PortalUpdate-recover.exe";
}
// Removes it, and the engine's folder when nothing else is left in it (the engine went to remove it while the copy
// was there). Fails, harmlessly, for the copy that is running.
// How many times the recovery entry has run without settling the update: it stops arming itself after 3.
inline fs::path recoveryCount(const fs::path& dir)
{
    return dir / kEngineFolder / L"PortalUpdate-recover.count";
}
inline void removeRecoveryCopy(const fs::path& dir)
{
    if (DeleteFileW(recoveryCopy(dir).c_str())) {
        DeleteFileW(recoveryCount(dir).c_str());
        RemoveDirectoryW((dir / kEngineFolder).c_str());
    }
}

// Whether `dir` holds an apply that was cut off (power, a crash): its journal, or old files the engine moved aside.
// Then the engine's folder holds the only copy of some of Portal's files, and nothing may delete it.
bool cutOffUpdateIn(const fs::path& dir);
// Finishes or undoes an apply that was cut off, in every place an install may be (installPlaces): first thing in
// every mode, before anything asks the network, so a broken install is whole again before it is looked at.
// Logs what it did; a failure is left for the mode itself to meet (plan() and apply() settle as well).
void settleInstalls(const fs::path& prefer = {});
// An install whose folder has no copy of this installer (an earlier copy failed): put it there now, and point the
// uninstall entry at it.
void completeSelfCopy(const fs::path& prefer = {});

struct InstallRequest {
    fs::path dir;
    up::Release release;
    up::Plan plan;
    bool startMenu = true;
    bool desktop = false;
    bool autoUpdate = true;
    bool pinned = false;   // a version other than the newest, on purpose
    bool keepPin = false;  // a repair: Pinned stays as it is, whatever `pinned` says
    // Play statistics, when this run asked: a first install in the window or the native window, or
    // --no-statistics. Unset (an update, a repair, a change of version) leaves the choice as it is.
    std::optional<bool> statistics;
    std::optional<Installed> previous;
    // Asked once everything is downloaded, when Portal is open: close it and say whether it did. Unset, an
    // open Portal is an error (the window shows the page's Close Portal screen instead).
    std::function<bool(const fs::path&)> closePortal;
};

// Fetches, checks and swaps in the plan, then writes the registration, the update settings and the copy of
// this installer in the folder. Returns the done action: install, update, change or repair.
std::expected<std::string, up::Error> install(const InstallRequest& r, const ProgressFn& progress, std::stop_token stop);

// Removes the program's files (only what a version of Portal shipped), the registration and the shortcuts.
// The data folder is never touched. When this copy of the installer runs from `dir`, it takes itself away
// once it has exited.
std::expected<void, up::Error> uninstall(const fs::path& dir, const ProgressFn& progress);

// PortalUpdate.exe: swaps in what the launcher fetched, then brings the registration up to date. `stop` is
// honoured only while nothing has been touched (waiting for Portal to close).
std::expected<void, up::Error> applyStaged(const fs::path& dir,
                                           const fs::path& staging,
                                           const ProgressFn& progress,
                                           std::stop_token stop = {});

// Deletes the single-instance locks Portal's starts leave in the temp folder (%TEMP%\pl*-lockfile). One this
// person cannot open (left by a start as administrator) made every later start quit without a word until 2.1.2.
// A running Portal keeps its own lock open, so that one stays.
void clearStaleLocks();

// The folder this copy of the installer serves: --dir, else its own folder when it is an install, else the
// one the registry names.
fs::path installDirFor(const fs::path& requested);

// --cleanup: waits for `pid`, then removes `file` and its folder if that is left empty.
int cleanupAfter(const fs::path& file, DWORD pid);
// Copies of the installer left in the temp folder by earlier uninstalls, and of PortalUpdate.exe by updates.
void sweepLeftovers();

// The installer's own error codes, beside the engine's (up::codes).
namespace codes {
inline constexpr std::string_view folder = "folder";       // the install cannot go in that folder
inline constexpr std::string_view notReady = "not.ready";  // the page asked to start before the plan was made
}  // namespace codes

int exitCodeFor(const up::Error& e);
up::Error makeError(std::string_view code, std::string message, bool retry = false);

}  // namespace installer
