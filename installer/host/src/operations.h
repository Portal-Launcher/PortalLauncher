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
#include <vector>

namespace installer {

namespace up = portal::update;

enum class Mode { Install, Update, Modify, Repair, Uninstall, Apply };
const char* modeName(Mode m);

using ProgressFn = std::function<void(const up::Progress&)>;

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
FolderCheck checkFolder(const fs::path& chosen, uint64_t needBytes);

// Where an install folder's update is fetched to: a hidden .update folder inside it, on the same drive so
// it goes in by renames, and kept between runs so a stopped download picks up where it was.
fs::path stagingFor(const fs::path& dir);

struct InstallRequest {
    fs::path dir;
    up::Release release;
    up::Plan plan;
    bool startMenu = true;
    bool desktop = false;
    bool autoUpdate = true;
    bool pinned = false;  // a version other than the newest, on purpose
    std::optional<Installed> previous;
};

// Fetches, checks and swaps in the plan, then writes the registration, the update settings and the copy of
// this installer in the folder. Returns the done action: install, update, change or repair.
std::expected<std::string, up::Error> install(const InstallRequest& r, const ProgressFn& progress, std::stop_token stop);

// Removes the program's files (only what a version of Portal shipped), the registration and the shortcuts.
// The data folder is never touched. When this copy of the installer runs from `dir`, it takes itself away
// once it has exited.
std::expected<void, up::Error> uninstall(const fs::path& dir, const ProgressFn& progress);

// --apply: swaps in what the launcher fetched, then brings the registration up to date.
std::expected<void, up::Error> applyStaged(const fs::path& dir, const fs::path& staging, const ProgressFn& progress);

// The folder this copy of the installer serves: --dir, else its own folder when it is an install, else the
// one the registry names.
fs::path installDirFor(const fs::path& requested);

// --cleanup: waits for `pid`, then removes `file` and its folder if that is left empty.
int cleanupAfter(const fs::path& file, DWORD pid);
// Copies of the installer left in the temp folder by earlier uninstalls.
void sweepLeftovers();

int exitCodeFor(const up::Error& e);
up::Error makeError(std::string code, std::string message, bool retry = false);

}  // namespace installer
