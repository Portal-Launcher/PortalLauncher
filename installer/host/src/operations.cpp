// SPDX-License-Identifier: GPL-3.0-only
#include "operations.h"

#include "args.h"
#include "json.h"
#include "places.h"
#include "processes.h"

#include <knownfolders.h>
#include <shlobj.h>

#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>
#include <thread>

namespace installer {

namespace {

bool fileExists(const fs::path& p)
{
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool dirExists(const fs::path& p)
{
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool safeRelative(const std::string& p)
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

std::string readFile(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

fs::path knownFolder(REFKNOWNFOLDERID id)
{
    PWSTR p = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &p)) && p)
        out = p;
    CoTaskMemFree(p);
    return out;
}

// Removes a file, waiting a moment for a scanner or the indexer that holds it.
bool removeFile(const fs::path& p)
{
    for (int i = 0; i < 20; ++i) {
        SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (DeleteFileW(p.c_str()))
            return true;
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND)
            return true;
        Sleep(50);
    }
    return false;
}

std::vector<unsigned> versionNumbers(const std::string& v, std::string& pre)
{
    std::vector<unsigned> out;
    size_t i = 0;
    while (i < v.size()) {
        unsigned n = 0;
        bool any = false;
        while (i < v.size() && v[i] >= '0' && v[i] <= '9') {
            n = n * 10 + static_cast<unsigned>(v[i++] - '0');
            any = true;
        }
        if (!any)
            break;
        out.push_back(n);
        if (i < v.size() && v[i] == '.')
            ++i;
        else
            break;
    }
    pre = i < v.size() ? v.substr(i + (v[i] == '-' ? 1 : 0)) : std::string();
    return out;
}

FILETIME fileVersion(const fs::path& exe)
{
    FILETIME out{};
    DWORD ignored = 0;
    DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &ignored);
    if (!size)
        return out;
    std::vector<BYTE> data(size);
    VS_FIXEDFILEINFO* info = nullptr;
    UINT len = 0;
    if (GetFileVersionInfoW(exe.c_str(), 0, size, data.data()) &&
        VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &len) && info) {
        out.dwHighDateTime = info->dwFileVersionMS;
        out.dwLowDateTime = info->dwFileVersionLS;
    }
    return out;
}

// Puts this program in the install folder as PortalLauncherInstaller.exe, which Windows Settings runs for
// Modify and Uninstall and the launcher runs with --apply. A newer copy already there is kept.
void installSelf(const fs::path& dir)
{
    fs::path self = selfPath();
    fs::path target = dir / kInstallerExe;
    if (pathWithin(self, target) && pathWithin(target, self))
        return;
    FILETIME theirs = fileVersion(target), ours = fileVersion(self);
    if (fileExists(target) && CompareFileTime(&theirs, &ours) > 0) {
        logLine(L"a newer installer is in the folder already; keeping it");
        return;
    }
    fs::path fresh = target;
    fresh += L".new";
    if (!CopyFileW(self.c_str(), fresh.c_str(), FALSE)) {
        logLine(L"the installer could not be copied into the folder: " + std::to_wstring(GetLastError()));
        return;
    }
    if (fileExists(target)) {
        fs::path old = target;
        old += L".old";
        removeFile(old);
        // A running copy cannot be deleted, but it can be moved aside.
        if (!MoveFileExW(target.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(fresh.c_str());
            return;
        }
        removeFile(old);
    }
    MoveFileExW(fresh.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING);
}

std::vector<std::string> shippedFiles(const fs::path& dir)
{
    std::vector<std::string> out;
    if (auto doc = json::parse(readFile(dir / L"portal-install.json")))
        for (const json::Value& f : (*doc)["files"].items())
            out.push_back(f["path"].str());
    std::istringstream manifest(readFile(dir / L"manifest.txt"));
    std::string line;
    while (std::getline(manifest, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        out.push_back(line);
    }
    return out;
}

void removeEmptyParents(fs::path p, const fs::path& stop)
{
    for (p = p.parent_path(); !p.empty() && pathWithin(p, stop) && !pathWithin(stop, p); p = p.parent_path())
        if (!RemoveDirectoryW(p.c_str()))
            break;
}

// Removes what versions of Portal put in `dir`, nothing else, then the folders that are left empty.
std::expected<void, up::Error> removeProgramFiles(const fs::path& dir, const ProgressFn& progress)
{
    std::set<std::wstring> seen;
    std::vector<fs::path> files;
    auto add = [&](const fs::path& p) {
        if (seen.insert(lower(p.native())).second)
            files.push_back(p);
    };
    for (const std::string& rel : shippedFiles(dir))
        if (safeRelative(rel))
            add(dir / pathFromUtf8(rel));
    // Installs without a list: the files every version has shipped (as the full installer's uninstaller).
    for (const wchar_t* name : { L"portallauncher.exe", L"portallauncher_filelink.exe", L"portallauncher_updater.exe", L"qt.conf",
                                 L"qtlogging.ini", L"packsquash.exe", L"manifest.txt", L"portal-install.json", L"uninstall.exe" })
        add(dir / name);
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; it != end; it.increment(ec))
        if (lower(it->path().extension().native()) == L".dll")
            add(it->path());
    for (const wchar_t* name : { L"PortalLauncherInstaller.exe.old", L"PortalLauncherInstaller.exe.new" })
        add(dir / name);

    up::Progress pr{ up::Phase::Applying, 0, files.size() + 1, 0, {} };
    std::vector<fs::path> stuck;
    fs::path self = selfPath();
    for (const fs::path& f : files) {
        if (pathWithin(f, self) && pathWithin(self, f))
            continue;  // this very program: it goes once it has exited
        if (fileExists(f) && !removeFile(f))
            stuck.push_back(f);
        removeEmptyParents(f, dir);
        ++pr.done;
        if (progress && (pr.done % 16 == 0 || pr.done == files.size())) {
            pr.file = pathUtf8(f.lexically_relative(dir));
            progress(pr);
        }
    }
    for (const wchar_t* name : { L"iconengines", L"imageformats", L"jars", L"platforms", L"styles", L"tls", L"vc_redist", L".update" })
        fs::remove_all(dir / name, ec);
    if (!stuck.empty()) {
        logLine(L"could not remove " + std::to_wstring(stuck.size()) + L" files, first " + stuck.front().native());
        return std::unexpected(makeError("io", "Some of Portal Launcher's files are in use and could not be removed.", true));
    }
    return {};
}

void removeSelfLater(const fs::path& dir)
{
    fs::path self = selfPath();
    if (!pathWithin(self, dir))
        return;
    // A running program cannot be deleted, but it can be moved. Into the temp folder when that is on the same
    // drive (sweepLeftovers takes it from there next time); else a copy of us waits for this process to end
    // and removes it.
    wchar_t name[64];
    swprintf_s(name, L"PortalLauncherInstaller-%llu.old", GetTickCount64());
    fs::path aside = places().temp / name;
    if (MoveFileExW(self.c_str(), aside.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        RemoveDirectoryW(dir.c_str());
        return;
    }
    swprintf_s(name, L"PortalLauncherInstaller-cleanup-%lu.exe", GetCurrentProcessId());
    fs::path helper = places().temp / name;
    if (!CopyFileW(self.c_str(), helper.c_str(), FALSE))
        return;
    std::wstring line =
        L"\"" + helper.native() + L"\" --cleanup \"" + self.native() + L"\" --pid " + std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(helper.c_str(), line.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS | CREATE_NO_WINDOW, nullptr,
                       places().temp.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

std::string actionFor(const InstallRequest& r)
{
    if (r.plan.repair)
        return "repair";
    if (r.plan.from.empty())
        return "install";
    int c = compareVersions(r.plan.to, r.plan.from);
    if (c == 0)
        return "repair";
    return c > 0 ? "update" : "change";
}

}  // namespace

up::Error makeError(std::string code, std::string message, bool retry)
{
    return up::Error{ std::move(code), std::move(message), retry };
}

const char* modeName(Mode m)
{
    switch (m) {
        case Mode::Install:
            return "install";
        case Mode::Update:
            return "update";
        case Mode::Modify:
            return "modify";
        case Mode::Repair:
            return "repair";
        case Mode::Uninstall:
            return "uninstall";
        case Mode::Apply:
            return "apply";
    }
    return "install";
}

int compareVersions(const std::string& a, const std::string& b)
{
    std::string pa, pb;
    std::vector<unsigned> na = versionNumbers(a, pa), nb = versionNumbers(b, pb);
    for (size_t i = 0; i < std::max(na.size(), nb.size()); ++i) {
        unsigned x = i < na.size() ? na[i] : 0, y = i < nb.size() ? nb[i] : 0;
        if (x != y)
            return x < y ? -1 : 1;
    }
    // 2.2.0-beta.1 comes before 2.2.0
    if (pa.empty() != pb.empty())
        return pa.empty() ? 1 : -1;
    return pa < pb ? -1 : (pa > pb ? 1 : 0);
}

std::expected<std::vector<up::Release>, up::Error> listReleases(bool prereleases)
{
    up::Engine engine(places().defaultInstallDir());
    auto list = engine.releases(prereleases);
    if (!list)
        return list;
    std::stable_sort(list->begin(), list->end(),
                     [](const up::Release& x, const up::Release& y) { return compareVersions(x.version, y.version) > 0; });
    writeLastCheck();
    return list;
}

const up::Release* newest(const std::vector<up::Release>& list, bool prereleases)
{
    for (const up::Release& r : list)
        if (prereleases || !r.prerelease)
            return &r;
    return nullptr;
}

const up::Release* findRelease(const std::vector<up::Release>& list, const std::string& version)
{
    for (const up::Release& r : list)
        if (compareVersions(r.version, version) == 0 && r.version.size() == version.size())
            return &r;
    for (const up::Release& r : list)
        if (compareVersions(r.version, version) == 0)
            return &r;
    return nullptr;
}

FolderCheck checkFolder(const fs::path& chosen, uint64_t needBytes)
{
    FolderCheck out;
    out.dir = chosen.lexically_normal();
    while (out.dir.native().size() > 3 && (out.dir.native().back() == L'\\' || out.dir.native().back() == L'/'))
        out.dir = fs::path(out.dir.native().substr(0, out.dir.native().size() - 1));
    if (!out.dir.is_absolute() || !out.dir.has_root_name()) {
        out.why = "relative";
        return out;
    }
    std::wstring native = out.dir.native();
    if (native.starts_with(L"\\\\")) {
        out.why = "network";
        return out;
    }
    if (fileExists(out.dir)) {
        out.why = "file";
        return out;
    }
    // A drive, or a folder that already holds other things, gets a folder of its own.
    std::error_code ec;
    bool rootOnly = out.dir == out.dir.root_path();
    bool otherThings = false;
    if (dirExists(out.dir) && !fileExists(out.dir / kLauncherExe))
        for (fs::directory_iterator it(out.dir, ec), end; it != end && !otherThings; it.increment(ec))
            otherThings = it->path().filename() != L".update";  // a download an earlier run left is ours
    if (rootOnly || otherThings)
        out.dir /= L"PortalLauncher";

    // Places Windows keeps for itself, and that need an administrator.
    for (REFKNOWNFOLDERID id :
         { FOLDERID_Windows, FOLDERID_ProgramFiles, FOLDERID_ProgramFilesX86, FOLDERID_ProgramData, FOLDERID_System }) {
        fs::path sys = knownFolder(id);
        if (!sys.empty() && pathWithin(out.dir, sys)) {
            out.why = "system";
            return out;
        }
    }
    // Files On-Demand can take a program's files off the disk, and syncing them is no use to anybody.
    for (const wchar_t* var : { L"OneDrive", L"OneDriveConsumer", L"OneDriveCommercial" }) {
        auto od = env(var);
        if (od && !od->empty() && pathWithin(out.dir, fs::path(*od))) {
            out.why = "onedrive";
            return out;
        }
    }
    DWORD attrs = GetFileAttributesW(out.dir.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & (FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_RECALL_ON_OPEN))) {
        out.why = "onedrive";
        return out;
    }

    // The nearest folder that is there already: can we write into it, and how much room is there?
    fs::path probe = out.dir;
    while (!dirExists(probe) && probe.has_parent_path() && probe.parent_path() != probe)
        probe = probe.parent_path();
    if (!dirExists(probe)) {
        out.why = "readonly";
        return out;
    }
    UINT type = GetDriveTypeW(probe.root_path().c_str());
    if (type == DRIVE_REMOTE) {
        out.why = "network";
        return out;
    }
    ULARGE_INTEGER free{};
    if (GetDiskFreeSpaceExW(probe.c_str(), &free, nullptr, nullptr))
        out.freeBytes = free.QuadPart;
    wchar_t name[64];
    swprintf_s(name, L".portal-write-test-%lu", GetCurrentProcessId());
    Handle test(CreateFileW((probe / name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                            FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE, nullptr));
    if (!test) {
        out.why = "readonly";
        return out;
    }
    test.reset();
    // Room for the files, the download beside them, and some to spare.
    if (needBytes && out.freeBytes < needBytes + needBytes / 10 + (64ull << 20)) {
        out.why = "space";
        return out;
    }
    out.ok = true;
    return out;
}

fs::path stagingFor(const fs::path& dir)
{
    return dir / L".update";
}

std::expected<std::string, up::Error> install(const InstallRequest& r, const ProgressFn& progress, std::stop_token stop)
{
    const fs::path& dir = r.dir;
    logLine(L"install " + widen(r.release.version) + L" into " + dir.native() + (r.plan.repair ? L" (repair)" : L""));
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (!dirExists(dir))
        return std::unexpected(makeError("folder", "The install folder could not be made.", false));

    fs::path staging = stagingFor(dir);
    fs::create_directories(staging, ec);
    SetFileAttributesW(staging.c_str(), FILE_ATTRIBUTE_HIDDEN);

    removeLegacyInstall();
    up::Engine engine(dir);
    if (auto s = engine.stage(r.plan, staging, progress, stop); !s)
        return std::unexpected(s.error());
    if (stop.stop_requested())
        return std::unexpected(makeError("cancelled", "Cancelled."));
    if (portalRunning(dir))
        return std::unexpected(makeError("running", "Portal Launcher is open. Close it to continue.", true));
    if (auto a = engine.apply(staging, progress); !a)
        return std::unexpected(a.error());
    RemoveDirectoryW(staging.c_str());

    // An install by the full installer becomes this installer's: its uninstaller goes, the entry is ours.
    if (r.previous && r.previous->byNsis && pathWithin(r.previous->dir, dir) && pathWithin(dir, r.previous->dir))
        removeFile(dir / L"uninstall.exe");
    installSelf(dir);
    Registration reg{ dir, r.release.version, r.startMenu, r.desktop };
    registerInstall(reg);
    writeAutoUpdate(r.autoUpdate);
    writePinned(r.pinned ? r.release.version : std::string());

    // Moved to another folder: the program's files in the old one go (the person's own files stay).
    if (r.previous && !(pathWithin(r.previous->dir, dir) && pathWithin(dir, r.previous->dir))) {
        logLine(L"moved from " + r.previous->dir.native());
        if (!portalRunning(r.previous->dir)) {
            (void)removeProgramFiles(r.previous->dir, nullptr);
            removeFile(r.previous->dir / kInstallerExe);
            RemoveDirectoryW(r.previous->dir.c_str());
        }
    }
    return actionFor(r);
}

std::expected<void, up::Error> uninstall(const fs::path& dir, const ProgressFn& progress)
{
    logLine(L"uninstall " + dir.native());
    if (portalRunning(dir))
        return std::unexpected(makeError("running", "Portal Launcher is open. Close it to continue.", true));
    auto removed = removeProgramFiles(dir, progress);
    // The registration goes even when a file stayed behind: the install is gone either way, and a second
    // uninstall clears what is left.
    unregisterInstall(dir);
    removeSelfLater(dir);
    RemoveDirectoryW(dir.c_str());
    if (progress)
        progress(up::Progress{ up::Phase::Done, 1, 1, 0, {} });
    return removed;
}

std::expected<void, up::Error> applyStaged(const fs::path& dir, const fs::path& staging, const ProgressFn& progress)
{
    logLine(L"apply " + staging.native() + L" to " + dir.native());
    if (!dirExists(staging))
        return std::unexpected(makeError("staging", "Nothing is ready to install.", false));
    if (pathWithin(dir, staging))
        return std::unexpected(makeError("staging", "The update folder cannot hold the install.", false));
    up::Engine engine(dir);
    if (auto a = engine.apply(staging, progress); !a)
        return a;
    std::string version = installedVersion(dir);
    installSelf(dir);
    registerInstall(Registration{ dir, version, hasStartMenuShortcut(), hasDesktopShortcut() });
    return {};
}

fs::path installDirFor(const fs::path& requested)
{
    if (!requested.empty())
        return requested;
    fs::path own = selfPath().parent_path();
    if (fileExists(own / kLauncherExe))
        return own;
    if (auto found = findInstalled())
        return found->dir;
    return {};
}

int cleanupAfter(const fs::path& file, DWORD pid)
{
    waitForProcess(pid, 60000);
    if (lower(file.filename().native()) != lower(std::wstring(kInstallerExe)))
        return exitcode::badArguments;  // only ever the installer itself
    bool gone = false;
    for (int i = 0; i < 100 && !(gone = removeFile(file)); ++i)
        Sleep(100);
    RemoveDirectoryW(file.parent_path().c_str());
    return gone ? exitcode::ok : exitcode::failed;
}

void sweepLeftovers()
{
    std::error_code ec;
    fs::path self = selfPath();
    for (fs::directory_iterator it(places().temp, ec), end; it != end; it.increment(ec)) {
        std::wstring name = it->path().filename().native();
        if (!name.starts_with(L"PortalLauncherInstaller-") || pathWithin(it->path(), self))
            continue;
        if (name.ends_with(L".old") || (name.starts_with(L"PortalLauncherInstaller-cleanup-") && name.ends_with(L".exe")))
            DeleteFileW(it->path().c_str());  // fails, harmlessly, for one still running
    }
}

int exitCodeFor(const up::Error& e)
{
    const std::string& c = e.code;
    auto has = [&](const char* w) { return c.find(w) != std::string::npos; };
    if (has("cancel"))
        return exitcode::cancelled;
    if (has("offline") || has("network") || has("http") || has("rate") || has("timeout") || has("tls"))
        return exitcode::offline;
    if (has("space") || has("full"))
        return exitcode::noSpace;
    if (has("running") || has("in-use") || has("busy"))
        return exitcode::portalRunning;
    if (has("checksum") || has("sha") || has("mismatch") || has("verify"))
        return exitcode::checksum;
    if (has("not-installed"))
        return exitcode::notInstalled;
    if (has("version") || has("not-found"))
        return exitcode::noSuchVersion;
    if (has("folder"))
        return exitcode::folder;
    return exitcode::failed;
}

}  // namespace installer
