// SPDX-License-Identifier: GPL-3.0-only
// portal-stage <install dir> <releases address> <version>
//
// Does what the launcher does before it starts the installer with --apply: plans the release against the
// install and downloads what it needs into the engine's staging folder for it, then writes the launcher's
// .portal-update/staged.json beside it. Prints the staging folder. The address is portal-fake-releases'.
// Tests only.
#include <portal/update.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stop_token>
#include <string>

namespace up = portal::update;

namespace {

int fail(const up::Error& e)
{
    std::fprintf(stderr, "%s: %s (%s)\n", e.code.c_str(), e.message.c_str(), e.detail.c_str());
    return 1;
}

std::string narrow(const wchar_t* w)
{
    std::u8string s = std::filesystem::path(w).u8string();
    return std::string(s.begin(), s.end());
}

}  // namespace

int wmain(int argc, wchar_t** argv)
{
    if (argc != 4) {
        std::fwprintf(stderr, L"usage: portal-stage <install dir> <releases address> <version>\n");
        return 2;
    }
    const std::string base = narrow(argv[2]);
    up::Options options;
    options.releasesUrl = base + "/api/releases";
    options.mirrorUrl = base + "/mirror/releases.json";
    options.latestUrl = base + "/latest/download/portal-latest.txt";
    options.downloadsUrl = base + "/download/";
    options.allowLoopbackHttp = true;
    options.by = "launcher";
    up::Engine engine(std::filesystem::path(argv[1]), options);
    const std::string want = narrow(argv[3]);
    auto list = engine.releases(true);
    if (!list)
        return fail(list.error());
    const up::Release* release = nullptr;
    for (const up::Release& r : *list)
        if (r.version == want)
            release = &r;
    if (!release) {
        std::fprintf(stderr, "no release %s\n", want.c_str());
        return 3;
    }
    auto plan = engine.plan(*release);
    if (!plan)
        return fail(plan.error());
    const std::filesystem::path staging = engine.stagingFor(*plan);
    if (auto staged = engine.stage(*plan, staging, nullptr); !staged)
        return fail(staged.error());
    std::ofstream(staging.parent_path() / "staged.json", std::ios::binary) << "{\"version\":\"" << want << "\"}\n";
    std::u8string out = staging.u8string();
    std::printf("%s\n", std::string(out.begin(), out.end()).c_str());
    return 0;
}
