// SPDX-License-Identifier: GPL-3.0-only
// The stand-in engine. See include/portal/update.h.
//
// PORTAL_UPDATE_SOURCE names a folder laid out like this:
//   releases.txt            one release a line: version|published|prerelease (0 or 1)|notes
//   <version>/files.txt     one file a line: sha256 size path (path uses /)
//   <version>/files/...     the files themselves
// An empty or missing folder behaves like being offline.

#include "portal/update.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <bcrypt.h>
#include <tlhelp32.h>

#include <chrono>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;

namespace portal::update {

namespace {

struct Entry {
    std::string path, sha256;
    uint64_t size = 0;
};

fs::path source()
{
    wchar_t buffer[2048];
    DWORD n = GetEnvironmentVariableW(L"PORTAL_UPDATE_SOURCE", buffer, 2048);
    if (n == 0 || n >= 2048)
        return {};
    return fs::path(buffer);
}

std::unexpected<Error> fail(std::string code, std::string message, bool retry = false)
{
    return std::unexpected(Error{ std::move(code), std::move(message), retry });
}

bool safePath(const std::string& p)
{
    if (p.empty() || p.front() == '/' || p.find('\\') != std::string::npos || p.find(':') != std::string::npos)
        return false;
    std::stringstream in(p);
    std::string part;
    while (std::getline(in, part, '/'))
        if (part.empty() || part == "." || part == "..")
            return false;
    return true;
}

fs::path local(const fs::path& root, const std::string& rel)
{
    return root / fs::path(std::u8string(rel.begin(), rel.end()));
}

std::string sha256File(const fs::path& file)
{
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return {};
    static BCRYPT_ALG_HANDLE alg = [] {
        BCRYPT_ALG_HANDLE a = nullptr;
        BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
        return a;
    }();
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (!alg || BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) != 0) {
        CloseHandle(h);
        return {};
    }
    std::vector<unsigned char> buf(1 << 20);
    DWORD got = 0;
    while (ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr) && got > 0)
        BCryptHashData(hash, buf.data(), got, 0);
    CloseHandle(h);
    unsigned char digest[32];
    BCryptFinishHash(hash, digest, 32, 0);
    BCryptDestroyHash(hash);
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (unsigned char c : digest) {
        out += hex[c >> 4];
        out += hex[c & 15];
    }
    return out;
}

std::vector<Entry> readList(const fs::path& file)
{
    std::vector<Entry> out;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        std::istringstream row(line);
        Entry e;
        row >> e.sha256 >> e.size;
        std::getline(row >> std::ws, e.path);
        if (!e.path.empty())
            out.push_back(e);
    }
    return out;
}

// The paths the installed version shipped: from portal-install.json, else from manifest.txt.
std::set<std::string> installedPaths(const fs::path& dir)
{
    std::set<std::string> out;
    std::ifstream json(dir / "portal-install.json");
    if (json) {
        std::stringstream s;
        s << json.rdbuf();
        std::string text = s.str();
        const std::string key = "\"path\":\"";
        for (size_t at = text.find(key); at != std::string::npos; at = text.find(key, at)) {
            at += key.size();
            size_t end = text.find('"', at);
            if (end == std::string::npos)
                break;
            out.insert(text.substr(at, end - at));
        }
        return out;
    }
    std::ifstream manifest(dir / "manifest.txt");
    std::string line;
    while (std::getline(manifest, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!line.empty())
            out.insert(line);
    }
    return out;
}

std::string installedVersion(const fs::path& dir)
{
    std::ifstream json(dir / "portal-install.json");
    if (!json)
        return {};
    std::stringstream s;
    s << json.rdbuf();
    std::string text = s.str();
    const std::string key = "\"version\":\"";
    size_t at = text.find(key);
    if (at == std::string::npos)
        return {};
    at += key.size();
    return text.substr(at, text.find('"', at) - at);
}

bool launcherRunning(const fs::path& dir)
{
    std::wstring want = (dir / L"portallauncher.exe").wstring();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W pe{ sizeof(pe) };
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe)) {
        if (_wcsicmp(pe.szExeFile, L"portallauncher.exe") != 0)
            continue;
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (!p)
            continue;
        wchar_t path[MAX_PATH * 4];
        DWORD n = MAX_PATH * 4;
        if (QueryFullProcessImageNameW(p, 0, path, &n) && _wcsicmp(path, want.c_str()) == 0)
            found = true;
        CloseHandle(p);
    }
    CloseHandle(snap);
    return found;
}

std::string jsonEscape(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\')
            out += '\\';
        out += c;
    }
    return out;
}

void slow()
{
    // PORTAL_UPDATE_SLOW=<ms per file> stands in for a slow line, so cancel and the progress cap can be seen.
    wchar_t buffer[32];
    if (GetEnvironmentVariableW(L"PORTAL_UPDATE_SLOW", buffer, 32))
        std::this_thread::sleep_for(std::chrono::milliseconds(_wtoi(buffer)));
}

}  // namespace

Engine::Engine(fs::path installDir) : m_dir(std::move(installDir)) {}

std::expected<std::vector<Release>, Error> Engine::releases(bool prereleases)
{
    fs::path src = source();
    std::ifstream in(src / "releases.txt");
    if (src.empty() || !in)
        return fail("offline", "Portal Launcher's releases could not be reached. Check your connection.", true);
    std::vector<Release> out;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        std::istringstream row(line);
        Release r;
        std::string pre;
        std::getline(row, r.version, '|');
        std::getline(row, r.published, '|');
        std::getline(row, pre, '|');
        std::getline(row, r.notes);
        r.prerelease = pre == "1";
        r.manifestUrl = (src / r.version / "files.txt").string();
        if (!r.version.empty() && (prereleases || !r.prerelease))
            out.push_back(r);
    }
    return out;
}

std::expected<Plan, Error> Engine::plan(const Release& to, bool repair)
{
    std::vector<Entry> files = readList(to.manifestUrl);
    if (files.empty())
        return fail("manifest", "The file list of Portal Launcher " + to.version + " could not be read.", true);
    Plan p;
    p.from = installedVersion(m_dir);
    p.to = to.version;
    p.repair = repair;
    std::set<std::string> wanted;
    for (const Entry& e : files) {
        if (!safePath(e.path))
            return fail("manifest", "The file list names a path outside the install folder.");
        wanted.insert(e.path);
        p.installBytes += e.size;
        std::error_code ec;
        fs::path f = local(m_dir, e.path);
        if (fs::file_size(f, ec) == e.size && !ec && sha256File(f) == e.sha256) {
            ++p.keep;
        } else {
            ++p.fetch;
            p.downloadBytes += e.size;
        }
    }
    for (const std::string& old : installedPaths(m_dir))
        if (!wanted.count(old) && safePath(old))
            ++p.remove;
    return p;
}

std::expected<void, Error> Engine::stage(const Plan& plan,
                                         const fs::path& staging,
                                         std::function<void(const Progress&)> progress,
                                         std::stop_token stop)
{
    fs::path src = source() / plan.to;
    std::vector<Entry> files = readList(src / "files.txt");
    if (files.empty())
        return fail("offline", "Portal Launcher " + plan.to + " could not be downloaded.", true);
    std::error_code ec;
    fs::create_directories(staging / "files", ec);
    if (ec)
        return fail("io", "The download folder could not be made.");

    Progress pr{ Phase::Downloading, 0, plan.downloadBytes, 0, {} };
    auto started = std::chrono::steady_clock::now();
    std::ofstream list(staging / "plan.txt", std::ios::trunc);
    list << plan.to << "\n";
    for (const Entry& e : files) {
        if (stop.stop_requested())
            return fail("cancelled", "Cancelled.");
        list << e.sha256 << ' ' << e.size << ' ' << e.path << "\n";
        fs::path dest = local(staging / "files", e.path);
        fs::path have = local(m_dir, e.path);
        if (fs::file_size(have, ec) == e.size && !ec && sha256File(have) == e.sha256)
            continue;
        if (fs::file_size(dest, ec) == e.size && !ec && sha256File(dest) == e.sha256)
            continue;  // already staged by an earlier run
        fs::create_directories(dest.parent_path(), ec);
        if (!CopyFileW(local(src / "files", e.path).c_str(), dest.c_str(), FALSE))
            return fail("offline", "Portal Launcher " + plan.to + " could not be downloaded.", true);
        if (sha256File(dest) != e.sha256) {
            fs::remove(dest, ec);
            return fail("checksum", e.path + " did not match its fingerprint.", true);
        }
        slow();
        pr.done += e.size;
        pr.file = e.path;
        double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        pr.bytesPerSecond = secs > 0 ? static_cast<double>(pr.done) / secs : 0;
        if (progress)
            progress(pr);
    }
    return {};
}

std::expected<void, Error> Engine::apply(const fs::path& staging, std::function<void(const Progress&)> progress)
{
    std::ifstream list(staging / "plan.txt");
    std::string version;
    if (!std::getline(list, version))
        return fail("staging", "Nothing is ready to install.");
    std::vector<Entry> files;
    std::string line;
    while (std::getline(list, line)) {
        std::istringstream row(line);
        Entry e;
        row >> e.sha256 >> e.size;
        std::getline(row >> std::ws, e.path);
        if (!e.path.empty())
            files.push_back(e);
    }
    list.close();
    for (int i = 0; i < 100 && launcherRunning(m_dir); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (launcherRunning(m_dir))
        return fail("running", "Portal Launcher is open. Close it to continue.", true);

    std::error_code ec;
    fs::create_directories(m_dir, ec);
    fs::path backup = staging / "old";
    std::vector<std::pair<fs::path, bool>> done;  // target, had an old file
    auto rollback = [&] {
        for (auto it = done.rbegin(); it != done.rend(); ++it) {
            std::error_code e2;
            fs::path rel = fs::relative(it->first, m_dir, e2);
            fs::remove(it->first, e2);
            if (it->second)
                MoveFileExW((backup / rel).c_str(), it->first.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    };
    std::set<std::string> wanted;
    Progress pr{ Phase::Applying, 0, files.size(), 0, {} };
    for (const Entry& e : files) {
        wanted.insert(e.path);
        fs::path staged = local(staging / "files", e.path);
        fs::path target = local(m_dir, e.path);
        if (!fs::exists(staged, ec))
            continue;
        fs::create_directories(target.parent_path(), ec);
        bool had = fs::exists(target, ec);
        if (had) {
            fs::path aside = local(backup, e.path);
            fs::create_directories(aside.parent_path(), ec);
            if (!MoveFileExW(target.c_str(), aside.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                rollback();
                return fail("io", e.path + " is in use and could not be replaced.", true);
            }
        }
        if (!MoveFileExW(staged.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            if (had)
                MoveFileExW(local(backup, e.path).c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING);
            rollback();
            return fail("io", e.path + " could not be written.", true);
        }
        done.emplace_back(target, had);
        ++pr.done;
        pr.file = e.path;
        if (progress)
            progress(pr);
    }
    for (const std::string& old : installedPaths(m_dir))
        if (!wanted.count(old) && safePath(old))
            fs::remove(local(m_dir, old), ec);

    std::ofstream out(m_dir / "portal-install.json", std::ios::trunc | std::ios::binary);
    out << "{\"schema\":1,\"version\":\"" << jsonEscape(version) << "\",\"platform\":\"windows-x64\",\"by\":\"installer\",\"files\":[";
    for (size_t i = 0; i < files.size(); ++i)
        out << (i ? "," : "") << "{\"path\":\"" << jsonEscape(files[i].path) << "\",\"size\":" << files[i].size << ",\"sha256\":\""
            << files[i].sha256 << "\"}";
    out << "]}";
    out.close();
    fs::remove_all(staging, ec);
    if (progress)
        progress(Progress{ Phase::Done, pr.total, pr.total, 0, {} });
    return {};
}

}  // namespace portal::update
