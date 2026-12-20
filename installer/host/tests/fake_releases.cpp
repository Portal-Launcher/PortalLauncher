// SPDX-License-Identifier: GPL-3.0-only
// portal-fake-releases <folder> <address file> [--rate <bytes a second>]
//
// Plays GitHub for the installer's tests, on 127.0.0.1, with the update engine's own test server: the release
// list, each release's zip and portal-files.json behind a redirect, the website's copy of the list and
// portal-latest.txt. The releases are the folder's: releases.txt holds one line per release, newest first,
//
//     version|published|prerelease (0 or 1)|manifest (0 for a release from before portal-files.json)|notes
//
// and <folder>/<version>/ holds its files. Writes the server's address to the address file once it is ready,
// then serves until it is ended. --rate slows the line, for a run that must take a while. Tests only.
#include "fixtures.h"
#include "server.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace t = portal::update::testing;

namespace {

std::string readAll(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

std::vector<std::string> split(const std::string& line, char by, size_t parts)
{
    std::vector<std::string> out;
    size_t start = 0;
    while (out.size() + 1 < parts) {
        size_t at = line.find(by, start);
        if (at == std::string::npos)
            break;
        out.push_back(line.substr(start, at - start));
        start = at + 1;
    }
    out.push_back(line.substr(start));
    return out;
}

std::string utf8(const fs::path& p)
{
    std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}

}  // namespace

int wmain(int argc, wchar_t** argv)
{
    double rate = 0;
    if (argc == 5 && std::wstring(argv[3]) == L"--rate")
        rate = _wtof(argv[4]);
    else if (argc != 3) {
        std::fwprintf(stderr, L"usage: portal-fake-releases <folder> <address file> [--rate <bytes a second>]\n");
        return 2;
    }
    const fs::path root(argv[1]);
    std::vector<std::unique_ptr<t::FakeRelease>> releases;
    std::istringstream list(readAll(root / "releases.txt"));
    std::string line;
    while (std::getline(list, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
            line.pop_back();
        if (line.empty())
            continue;
        std::vector<std::string> f = split(line, '|', 5);
        if (f.size() != 5) {
            std::fprintf(stderr, "bad line: %s\n", line.c_str());
            return 2;
        }
        auto r = std::make_unique<t::FakeRelease>();
        r->version = f[0];
        r->published = f[1];
        r->prerelease = f[2] == "1";
        r->withManifest = f[3] != "0";
        r->notes = f[4];
        const fs::path dir = root / fs::path(std::u8string(r->version.begin(), r->version.end()));
        std::error_code ec;
        for (fs::recursive_directory_iterator it(dir, ec), end; it != end; it.increment(ec))
            if (it->is_regular_file(ec))
                r->files.push_back(t::FakeFile{ utf8(it->path().lexically_relative(dir)), readAll(it->path()) });
        std::sort(r->files.begin(), r->files.end(), [](const t::FakeFile& a, const t::FakeFile& b) { return a.path < b.path; });
        t::build(*r);
        releases.push_back(std::move(r));
    }

    t::Server server;
    server.faults.bytesPerSecond = rate;
    std::vector<const t::FakeRelease*> all;
    for (const auto& r : releases) {
        t::publish(server, *r);
        all.push_back(r.get());
    }
    const std::string answer = t::releaseList(server, all);
    server.put("/api/releases", answer);
    server.put("/mirror/releases.json", answer);
    for (const auto& r : releases)
        if (!r->prerelease) {
            server.put("/latest/download/portal-latest.txt", t::latestFile(*r));
            break;
        }

    // Written whole and then moved, so a reader never sees half of it.
    const fs::path ready(argv[2]);
    fs::path part = ready;
    part += L".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out << server.url("");
    }
    std::error_code ec;
    fs::rename(part, ready, ec);
    if (ec)
        return 1;
    std::printf("serving %zu releases at %s\n", releases.size(), server.url("").c_str());
    std::fflush(stdout);
    Sleep(INFINITE);
    return 0;
}
