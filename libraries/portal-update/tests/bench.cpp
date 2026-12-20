// SPDX-License-Identifier: GPL-3.0-only
// The update engine's benchmarks, on two real releases served by the local server through a line of a set speed.
//
//     portal_update_bench <dir> [--summary <file>]
//
// <dir> holds PortalLauncher-Windows-MSVC-<v>.zip and portal-files-<v>.json for 2.1.0 and 2.1.1 (the manifests are
// made by .github/scripts/portal-files.py, as CI makes them for every release). Prints a Markdown table, appends it
// to the summary file when given (CI's job summary), and exits 1 when a budget is missed.
#include "fixtures.h"
#include "server.h"

#include "engine.h"

#include <portal/update.h>

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace portal::update;
using namespace portal::update::testing;

namespace {

using Clock = std::chrono::steady_clock;

std::string slurp(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

double seconds(Clock::duration d)
{
    return std::chrono::duration<double>(d).count();
}

std::string fixed(double v, int places)
{
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.*f", places, v);
    return buffer;
}

std::string mb(uint64_t bytes)
{
    return fixed(static_cast<double>(bytes) / 1e6, 1) + " MB";
}

struct Row {
    std::string scenario, result, budget;
    bool met = true;
};

[[noreturn]] void die(const std::string& what, const Error& e)
{
    std::printf("%s failed: %s: %s [%s]\n", what.c_str(), e.code.c_str(), e.message.c_str(), e.detail.c_str());
    std::exit(2);
}

template <class T>
T must(std::expected<T, Error>&& r, const char* what)
{
    if (!r)
        die(what, r.error());
    return std::move(*r);
}

void must(std::expected<void, Error>&& r, const char* what)
{
    if (!r)
        die(what, r.error());
}

}  // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::printf("usage: portal_update_bench <dir> [--summary <file>]\n");
        return 2;
    }
    // its folders are where CI puts them, which an elevated run would refuse
    portal::update::detail::testHooks().anyFolder = true;
    portal::update::detail::testHooks().anyUnsignedRelease = true;  // the fake releases without a manifest
    const fs::path dir = argv[1];
    std::string summary;
    for (int i = 2; i + 1 < argc; ++i) {
        if (std::string_view(argv[i]) == "--summary")
            summary = argv[i + 1];
    }

    Server server;
    std::vector<FakeRelease> releases;
    for (const auto& [version, published] :
         { std::pair{ "2.1.0", "2026-11-01T00:00:00Z" }, std::pair{ "2.1.1", "2026-12-01T00:00:00Z" } }) {
        const std::string zipName = std::string("PortalLauncher-Windows-MSVC-") + version + ".zip";
        std::string zip = slurp(dir / zipName);
        std::string manifest = slurp(dir / (std::string("portal-files-") + version + ".json"));
        if (zip.empty() || manifest.empty()) {
            std::printf("missing %s or its manifest in %s\n", zipName.c_str(), dir.string().c_str());
            return 2;
        }
        releases.push_back(fromFiles(version, zipName, std::move(zip), std::move(manifest), published));
    }
    for (const auto& r : releases)
        publish(server, r);
    server.put("/api/releases", releaseList(server, { &releases[1], &releases[0] }));

    const fs::path root = fs::temp_directory_path() / "portal-update-bench" / std::to_string(GetCurrentProcessId());
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);

    Options options;
    options.releasesUrl = server.url("/api/releases");
    options.mirrorUrl = {};
    options.latestUrl = {};
    options.downloadsUrl = server.url("/download/");
    options.allowLoopbackHttp = true;

    const auto releaseOf = [&](Engine& e, std::string_view version) {
        for (auto& r : must(e.releases(false), "releases")) {
            if (r.version == version)
                return r;
        }
        std::printf("%.*s is not listed\n", static_cast<int>(version.size()), version.data());
        std::exit(2);
    };

    struct Timing {
        double plan = 0, stage = 0, apply = 0;
        double landed = 0;  ///< from the start of stage to the last byte off the line
        Plan result;
        double total() const { return plan + stage + apply; }
    };
    const auto update = [&](const fs::path& install, std::string_view version, bool repair = false) {
        Engine e(install, options);
        const Release release = releaseOf(e, version);
        Timing t;
        auto t0 = Clock::now();
        t.result = must(e.plan(release, repair), "plan");
        t.plan = seconds(Clock::now() - t0);
        t0 = Clock::now();
        const auto progress = [&](const Progress& p) {
            if (t.landed == 0 && p.phase == Phase::Downloading && p.total && p.done >= p.total)
                t.landed = seconds(Clock::now() - t0);
        };
        must(e.stage(t.result, e.stagingFor(t.result), progress), "stage");
        t.stage = seconds(Clock::now() - t0);
        if (t.landed == 0)
            t.landed = t.stage;
        t0 = Clock::now();
        must(e.apply(e.stagingFor(t.result), {}), "apply");
        t.apply = seconds(Clock::now() - t0);
        return t;
    };

    std::vector<Row> rows;
    const fs::path install = root / "Portal Launcher";

    // 1. a fresh install with no line in the way: how fast the engine itself is
    {
        const Timing t = update(install, "2.1.0");
        rows.push_back({ "Fresh install of 2.1.0, no line limit",
                         fixed(t.total(), 2) + " s: " + mb(t.result.downloadBytes) + " down in " + fixed(t.landed, 2) + " s, unpacked " +
                             fixed(t.stage - t.landed, 2) + " s after, applied in " + fixed(t.apply, 2) + " s",
                         "", true });
    }

    // 2. the plan Portal makes at every start
    {
        Engine e(install, options);
        const Release release = releaseOf(e, "2.1.0");
        double best = 1e9;
        Plan plan;
        for (int i = 0; i < 5; ++i) {
            const auto t0 = Clock::now();
            plan = must(e.plan(release), "plan");
            best = std::min(best, seconds(Clock::now() - t0));
        }
        const bool met = plan.nothingToDo() && best < 1.0;
        rows.push_back(
            { "Plan with nothing to do (" + std::to_string(plan.keep) + " files)", fixed(best * 1000, 0) + " ms", "under 1 s", met });
    }

    // 3. repair: every installed file hashed
    {
        Engine e(install, options);
        const Release release = releaseOf(e, "2.1.0");
        const auto t0 = Clock::now();
        const Plan plan = must(e.plan(release, true), "repair plan");
        const double s = seconds(Clock::now() - t0);
        const bool met = plan.fetch == 0 && s < 3.0;
        rows.push_back({ "Repair: hash the whole install (" + mb(plan.installBytes) + ")",
                         fixed(s, 2) + " s (" + fixed(static_cast<double>(plan.installBytes) / 1e9 / s, 2) + " GB/s)", "under 3 s", met });
    }

    // 4. the update from 2.1.0 to 2.1.1 at 50 Mbit/s, with 30 ms to the server
    server.faults.bytesPerSecond = 50e6 / 8;
    server.faults.latencyMs = 30;
    {
        server.resetCounters();
        const Timing t = update(install, "2.1.1");
        const bool met = t.total() < 10.0;
        rows.push_back({ "Patch 2.1.0 to 2.1.1 at 50 Mbit/s, end to end (" + std::to_string(t.result.fetch) + " files, " +
                             mb(t.result.downloadBytes) + ")",
                         fixed(t.total(), 2) + " s (plan " + fixed(t.plan, 2) + ", download " + fixed(t.stage, 2) + ", apply " +
                             fixed(t.apply, 2) + "; " + mb(server.bodyBytes) + " sent)",
                         "under 10 s", met });
    }
    {
        const Timing t = update(install, "2.1.0");
        rows.push_back({ "Downgrade 2.1.1 to 2.1.0 at 50 Mbit/s, end to end",
                         fixed(t.total(), 2) + " s (" + mb(t.result.downloadBytes) + ")", "", true });
    }

    // 5. a fresh install on a 200 Mbit/s line: the line should be full
    server.faults.bytesPerSecond = 200e6 / 8;
    server.faults.latencyMs = 20;
    {
        const Timing t = update(root / "Second", "2.1.1");
        const double line = 200e6 / 8;
        // the line is full while the zip comes down; the files still unpacking after its last byte are the tail
        const double share = static_cast<double>(t.result.downloadBytes) / t.landed / line * 100;
        rows.push_back({ "Fresh install of 2.1.1 at 200 Mbit/s",
                         mb(t.result.downloadBytes) + " down in " + fixed(t.landed, 2) + " s: " + fixed(share, 0) +
                             "% of the line; unpacked " + fixed(t.stage - t.landed, 2) + " s after the last byte, applied in " +
                             fixed(t.apply, 2) + " s",
                         "90% of the line", share >= 90 });
    }

    fs::remove_all(root, ec);

    std::string table = "### Update engine benchmarks\n\n| Scenario | Result | Budget |\n|---|---|---|\n";
    bool all = true;
    for (const auto& r : rows) {
        table += "| " + r.scenario + " | " + r.result + " | " + (r.budget.empty() ? std::string("") : (r.met ? "✅ " : "❌ ") + r.budget) +
                 " |\n";
        all = all && r.met;
    }
    std::printf("%s", table.c_str());
    if (!summary.empty()) {
        std::ofstream out(summary, std::ios::binary | std::ios::app);
        out << table << "\n";
    }
    return all ? 0 : 1;
}
