// SPDX-License-Identifier: GPL-3.0-only
// portal-stage <install dir> <staging folder> <version>
//
// Does what the launcher does before it starts the installer with --apply: plans the release against the
// install and downloads what it needs into the staging folder, through the same engine. Tests only.
#include <portal/update.h>

#include <cstdio>
#include <filesystem>
#include <stop_token>
#include <string>

namespace up = portal::update;

namespace {

int fail(const up::Error& e)
{
    std::fprintf(stderr, "%s: %s\n", e.code.c_str(), e.message.c_str());
    return 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv)
{
    if (argc != 4) {
        std::fwprintf(stderr, L"usage: portal-stage <install dir> <staging folder> <version>\n");
        return 2;
    }
    up::Engine engine{ std::filesystem::path(argv[1]) };
    const std::string want = std::filesystem::path(argv[3]).string();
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
    auto plan = engine.plan(*release, false);
    if (!plan)
        return fail(plan.error());
    auto staged = engine.stage(*plan, std::filesystem::path(argv[2]), nullptr, std::stop_token{});
    if (!staged)
        return fail(staged.error());
    std::printf("staged %s\n", want.c_str());
    return 0;
}
