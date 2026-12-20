// SPDX-License-Identifier: GPL-3.0-only
// The engine's own state and the pieces plan, stage and apply share.
#pragma once

#include "http.h"
#include "internal.h"
#include "win.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace portal::update::detail {

struct EngineState {
    fs::path installDir;  ///< absolute and normal
    Options options;
    std::unique_ptr<Http> http;

    fs::path workDir() const { return installDir / std::string(kWorkDir); }
    fs::path lockPath() const { return workDir() / "lock"; }
    fs::path journalPath() const { return workDir() / "apply.json"; }
    fs::path backupDir() const { return workDir() / "backup"; }
};

/// Calls the caller's progress function on the caller's thread, at most 20 times a second and at every change
/// of phase.
class Reporter {
   public:
    explicit Reporter(ProgressFn fn) : m_fn(std::move(fn)) {}

    void operator()(Phase phase, uint64_t done, uint64_t total, double speed = 0, std::string file = {}, bool force = false)
    {
        if (!m_fn)
            return;
        const auto now = std::chrono::steady_clock::now();
        if (!force && m_sent && phase == m_phase && m_reconnecting == m_reconnectingSent && now - m_at < std::chrono::milliseconds(50))
            return;
        m_sent = true;
        m_phase = phase;
        m_at = now;
        m_reconnectingSent = m_reconnecting;
        Progress p;
        p.phase = phase;
        p.done = done;
        p.total = total;
        p.bytesPerSecond = speed;
        p.file = std::move(file);
        p.reconnecting = m_reconnecting && phase == Phase::Downloading;
        try {
            m_fn(p);
        } catch (...) {
            // never through the engine, which may be half way through a swap: no more progress, the work goes on
            m_fn = nullptr;
        }
    }

    /// Whether the next reports say the line is being waited for (Progress::reconnecting); a change is reported at once.
    void reconnecting(bool on) noexcept { m_reconnecting = on; }

   private:
    ProgressFn m_fn;
    bool m_sent = false;
    bool m_reconnecting = false, m_reconnectingSent = false;
    Phase m_phase = Phase::Resolving;
    std::chrono::steady_clock::time_point m_at{};
};

/// Runs work(i) for i in [0, count) on a few threads while the calling thread calls tick() every 50 ms.
void parallel(size_t count, unsigned threads, bool background, const std::function<void(size_t)>& work, const std::function<void()>& tick);

/// The version in portallauncher.exe's version resource ("2.1.1"), for an install with no portal-install.json.
std::string exeVersion(const fs::path& installDir);

/// Undoes or finishes an apply that was cut off. Needs the install's lock. With `force`, an undo that cannot finish
/// sets its journal aside (apply.json.failed) instead of failing: for a repair, which puts every file right anyway.
/// `held`: the name of a staging folder whose lock the caller holds, which recovery may change all the same.
std::expected<void, Error> recover(EngineState& s, bool force = false, std::string_view held = {});

/// A staging folder this engine may use: one of the install's own, <install>/.portal-update/<version>, and not
/// one of the names the engine keeps for itself there (backup, lock, apply.json...).
std::expected<void, Error> checkStaging(const EngineState& s, const fs::path& staging);

/// The last part of a staging folder's path: its version.
std::string stagingName(const fs::path& staging);
bool stagingNameOk(std::string_view name);

/// A checked staging folder as the engine spells it, <install>/.portal-update/<version>, however the caller spelt
/// it (letter case, "..", a trailing slash): only this spelling is used once it is checked.
fs::path ownStaging(const EngineState& s, const fs::path& staging);

/// Whether two folders are the same name, as Windows compares names.
bool sameFolder(const fs::path& a, const fs::path& b);

/// Threads for hashing many files under `dir`: one on a spinning disk, else up to eight.
unsigned hashThreads(const fs::path& dir);

/// A link or junction where the engine keeps its own folder is taken away, as a link: the engine makes the real
/// folder instead, so nothing it writes there can land anywhere else.
void unlinkFolder(const fs::path& dir);

/// Takes the install's lock. An error only when another engine holds it; a folder that cannot be written is
/// left to the step that writes (lock.held() says).
std::expected<void, Error> lockInstall(EngineState& s, win::LockFile& lock);

/// Elevated, the engine changes no folder that standard users can change (win::othersCanChange): one could swap
/// a folder for a link between a check and a write, and so have an administrator write wherever it points. The
/// folders looked at are the ones the engine may write in: the install folder, its own .portal-update, and the
/// folders of the installed files (portal-install.json, or a release's manifest.txt from before 2.2.0), of an apply
/// cut off (its journals) and of `more` (the files an apply puts in or takes out).
std::expected<void, Error> guardFolder(const EngineState& s, const std::vector<std::string>& more = {});

/// The paths an apply's journal names (apply.json, and an apply.json.failed kept aside): its files and folders.
std::vector<std::string> journalPaths(const EngineState& s);

/// An apply that was cut off is finished or undone before a staging folder is touched: its undo moves new files
/// back into one. Busy when another engine holds the install.
std::expected<void, Error> settle(EngineState& s);

std::expected<Plan, Error> makePlan(EngineState& s, const Release& to, bool repair, Reporter& report, std::stop_token stop);
std::expected<void, Error> stagePlan(EngineState& s, const Plan& plan, const fs::path& staging, Reporter& report, std::stop_token stop);
std::expected<void, Error> applyStaged(EngineState& s, const fs::path& staging, Reporter& report, std::stop_token stop);
std::expected<void, Error> removeInstall(EngineState& s, Reporter& report, std::stop_token stop);

/// Waits until no program runs from the install folder, for at most Options::waitForExit.
std::expected<void, Error> waitForExit(EngineState& s, Reporter& report, std::stop_token stop);

// ---- a staging folder ----

struct StageFile {
    bool complete = false;
    PlanData plan;
    std::optional<Manifest> resolved;  ///< a release without a manifest, once its files were unpacked and hashed
};

std::optional<StageFile> readStageFile(const fs::path& staging, Error* why = nullptr);
DWORD writeStageFile(const fs::path& staging, const json::Value& plan, bool complete, const Manifest* resolved);

inline fs::path stagedFile(const fs::path& staging, std::string_view relative)
{
    return under(staging / "files", relative);
}

/// The names of a staging folder: removed by discard() and before a new stage starts in it.
void clearStaging(const fs::path& staging);

/// Takes the given staged files out and marks the staging folder not complete, so the next stage() fetches them.
void reopenStaging(const fs::path& staging, const StageFile& file, const std::vector<std::string>& paths);

// ---- for the tests: only a build of the engine for its tests (PORTAL_UPDATE_TEST_HOOKS) can change these; in
// every other build they are constants, at their defaults ----

struct TestHooks {
    std::atomic<int64_t> freeBytes{ -1 };         ///< pretend the drive has this much free
    std::atomic<int> crashAfterMoves{ -1 };       ///< apply stops dead after this many moves, as if the power went
    std::atomic<bool> crashAfterCommit{ false };  ///< apply stops dead once "committed" is written, before the clean-up
    std::atomic<bool> kill{ false };              ///< stopping dead ends the process, as a power cut would
    std::atomic<bool> anyFolder{ false };         ///< no elevation guard: the tests' folders are under %TEMP%
    std::atomic<void (*)(const fs::path& install)> afterHold{ nullptr };  ///< called once apply holds Portal's programs
    std::atomic<bool> onlyKnownUnsigned{ false };   ///< a test-keys build takes only the published zips, as a real one
    std::atomic<bool> anyUnsignedRelease{ false };  ///< any release without a manifest counts as a known one
    std::atomic<int64_t> retryBudgetMs{ -1 };       ///< how long a dropped line is waited for, in place of two minutes
    std::atomic<int> crashAfterUndoMoves{ -1 };     ///< an undo stops dead after this many files are moved back
    std::atomic<int> sendingSeen{ 0 };              ///< WinHTTP's notices of a request about to go, counted (http.cpp)
    std::atomic<int> revocationChecks{ 0 };         ///< server chains checked for revocation
    std::atomic<int> revocationUnknown{ 0 };        ///< of them, those that could not be found out
    std::atomic<int64_t> revocationWaitMs{ 0 };     ///< the time all the checks took
};
#ifdef PORTAL_UPDATE_TEST_HOOKS
TestHooks& testHooks();
#else
const TestHooks& testHooks();
#endif

}  // namespace portal::update::detail
