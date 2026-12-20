// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// A stand-in for the update engine's header (libraries/portal-update/include/portal/update.h,
// tools/dev/INSTALLER.md, "The engine"), with the same names, so the launcher is written against
// the engine before it lands. The build uses the real one as soon as libraries/portal-update is
// there, and this folder goes then.
//
// What stands behind it here reads a feed folder (PORTAL_UPDATE_FEED) instead of GitHub: the
// fake releases the lab and the tests use. Without one there are no releases.

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <vector>

namespace portal::update {

struct Release {
    std::string version, published, notes, manifestUrl, manifestSha256;
    bool prerelease = false;
};

struct Plan {
    std::string from, to;        // from is empty for a fresh install
    uint64_t downloadBytes = 0;  // compressed bytes to fetch
    uint64_t installBytes = 0;   // size on disk afterwards
    int fetch = 0, keep = 0, remove = 0;
    bool repair = false;
};

enum class Phase { Resolving, Scanning, Downloading, Verifying, Applying, Done };

struct Progress {
    Phase phase;
    uint64_t done = 0, total = 0;
    double bytesPerSecond = 0;
    std::string file;
};

struct Error {
    std::string code, message;  // code is stable, message is for people
    bool retry = false;
};

class Engine {
   public:
    explicit Engine(std::filesystem::path installDir);
    std::expected<std::vector<Release>, Error> releases(bool prereleases);
    std::expected<Plan, Error> plan(const Release& to, bool repair = false);
    // Fetches and checks every changed file into staging. Nothing in the install folder changes.
    std::expected<void, Error> stage(const Plan&,
                                     const std::filesystem::path& staging,
                                     std::function<void(const Progress&)>,
                                     std::stop_token);
    // Swaps staged files in. Old files are moved aside first and put back if anything fails.
    std::expected<void, Error> apply(const std::filesystem::path& staging, std::function<void(const Progress&)>);

   private:
    std::filesystem::path m_installDir;
};

}  // namespace portal::update
