// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the update engine (libraries/portal-update), built against the API in
// tools/dev/INSTALLER.md so the installer can be built and tested before the engine lands.
// It reads releases from a folder (PORTAL_UPDATE_SOURCE) instead of GitHub, and copies whole files.
// The installer builds against the real engine whenever libraries/portal-update is in the tree.
#pragma once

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
    std::string from, to;  // from is empty for a fresh install
    uint64_t downloadBytes = 0;
    uint64_t installBytes = 0;
    int fetch = 0, keep = 0, remove = 0;
    bool repair = false;
};

enum class Phase { Resolving, Scanning, Downloading, Verifying, Applying, Done };

struct Progress {
    Phase phase = Phase::Resolving;
    uint64_t done = 0, total = 0;
    double bytesPerSecond = 0;
    std::string file;
};

struct Error {
    std::string code, message;
    bool retry = false;
};

class Engine {
   public:
    explicit Engine(std::filesystem::path installDir);
    std::expected<std::vector<Release>, Error> releases(bool prereleases);
    std::expected<Plan, Error> plan(const Release& to, bool repair = false);
    std::expected<void, Error> stage(const Plan&,
                                     const std::filesystem::path& staging,
                                     std::function<void(const Progress&)>,
                                     std::stop_token);
    std::expected<void, Error> apply(const std::filesystem::path& staging, std::function<void(const Progress&)>);

   private:
    std::filesystem::path m_dir;
};

}  // namespace portal::update
