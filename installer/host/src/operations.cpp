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

// The engine's guard (libraries/portal-update/src/win.h, private to the engine, whose json.h would clash with ours),
// declared here as it is there: the first folder, of `dir` and those above it, that someone other than SYSTEM, the
// administrators or TrustedInstaller may change when this process is elevated; empty when none, or not elevated.
namespace portal::update::win {
std::filesystem::path othersCanChange(const std::filesystem::path& dir,
                                      const std::vector<std::string>& paths,
                                      const std::vector<std::wstring>& trees,
                                      int asIf);
}  // namespace portal::update::win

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

// Puts this program in the install folder as PortalLauncherInstaller.exe, unchanged, which Windows Settings runs
// for Modify and Uninstall. A newer copy already there is kept: the installer never replaces a newer one.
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
        if (!MoveFileExW(fresh.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            // the one that was there goes back, so the uninstall entry still has a program to run
            logLine(L"the installer could not be put in the folder: " + std::to_wstring(GetLastError()));
            MoveFileExW(old.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING);
            DeleteFileW(fresh.c_str());
            return;
        }
        removeFile(old);
        return;
    }
    if (!MoveFileExW(fresh.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        logLine(L"the installer could not be put in the folder: " + std::to_wstring(GetLastError()));
        DeleteFileW(fresh.c_str());
    }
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
    // Installs without a list (a very old full installer): only the files Portal has shipped, each by name, never a
    // pattern. A DLL or a folder of the person's own in Portal's folder stays.
    static constexpr const wchar_t* kKnownFiles[] = { L"portallauncher.exe",
                                                      L"portallauncher_filelink.exe",
                                                      L"portallauncher_updater.exe",
                                                      L"qt.conf",
                                                      L"qtlogging.ini",
                                                      L"packsquash.exe",
                                                      L"manifest.txt",
                                                      L"portal-install.json",
                                                      L"uninstall.exe",
                                                      L"PortalUpdate.exe",
                                                      L"QtWebEngineProcess.exe",
                                                      L"concrt140.dll",
                                                      L"msvcp140.dll",
                                                      L"msvcp140_1.dll",
                                                      L"msvcp140_2.dll",
                                                      L"msvcp140_atomic_wait.dll",
                                                      L"msvcp140_codecvt_ids.dll",
                                                      L"vccorlib140.dll",
                                                      L"vcruntime140.dll",
                                                      L"vcruntime140_1.dll",
                                                      L"vcruntime140_threads.dll",
                                                      L"Qt6Concurrent.dll",
                                                      L"Qt6Core.dll",
                                                      L"Qt6Core5Compat.dll",
                                                      L"Qt6Gui.dll",
                                                      L"Qt6LabsFolderListModel.dll",
                                                      L"Qt6Network.dll",
                                                      L"Qt6NetworkAuth.dll",
                                                      L"Qt6OpenGL.dll",
                                                      L"Qt6Positioning.dll",
                                                      L"Qt6Qml.dll",
                                                      L"Qt6QmlMeta.dll",
                                                      L"Qt6QmlModels.dll",
                                                      L"Qt6QmlWorkerScript.dll",
                                                      L"Qt6Quick.dll",
                                                      L"Qt6QuickControls2.dll",
                                                      L"Qt6QuickControls2Basic.dll",
                                                      L"Qt6QuickControls2BasicStyleImpl.dll",
                                                      L"Qt6QuickControls2FluentWinUI3StyleImpl.dll",
                                                      L"Qt6QuickControls2Fusion.dll",
                                                      L"Qt6QuickControls2FusionStyleImpl.dll",
                                                      L"Qt6QuickControls2Imagine.dll",
                                                      L"Qt6QuickControls2ImagineStyleImpl.dll",
                                                      L"Qt6QuickControls2Impl.dll",
                                                      L"Qt6QuickControls2Material.dll",
                                                      L"Qt6QuickControls2MaterialStyleImpl.dll",
                                                      L"Qt6QuickControls2Universal.dll",
                                                      L"Qt6QuickControls2UniversalStyleImpl.dll",
                                                      L"Qt6QuickControls2WindowsStyleImpl.dll",
                                                      L"Qt6QuickDialogs2.dll",
                                                      L"Qt6QuickDialogs2QuickImpl.dll",
                                                      L"Qt6QuickDialogs2Utils.dll",
                                                      L"Qt6QuickEffects.dll",
                                                      L"Qt6QuickLayouts.dll",
                                                      L"Qt6QuickShapes.dll",
                                                      L"Qt6QuickTemplates2.dll",
                                                      L"Qt6Sql.dll",
                                                      L"Qt6Svg.dll",
                                                      L"Qt6WebChannel.dll",
                                                      L"Qt6WebChannelQuick.dll",
                                                      L"Qt6WebEngineCore.dll",
                                                      L"Qt6WebEngineQuick.dll",
                                                      L"Qt6WebEngineQuickDelegatesQml.dll",
                                                      L"Qt6WebSockets.dll",
                                                      L"Qt6Widgets.dll",
                                                      L"Qt6Xml.dll",
                                                      L"iconengines\\qsvgicon.dll",
                                                      L"imageformats\\qgif.dll",
                                                      L"imageformats\\qicns.dll",
                                                      L"imageformats\\qico.dll",
                                                      L"imageformats\\qjpeg.dll",
                                                      L"imageformats\\qsvg.dll",
                                                      L"imageformats\\qtga.dll",
                                                      L"imageformats\\qtiff.dll",
                                                      L"imageformats\\qwbmp.dll",
                                                      L"imageformats\\qwebp.dll",
                                                      L"platforms\\qwindows.dll",
                                                      L"styles\\qmodernwindowsstyle.dll",
                                                      L"styles\\qwindowsvistastyle.dll",
                                                      L"tls\\qcertonlybackend.dll",
                                                      L"tls\\qschannelbackend.dll",
                                                      L"tls\\qopensslbackend.dll",
                                                      L"sqldrivers\\qsqlite.dll",
                                                      L"jars\\JavaCheck.jar",
                                                      L"jars\\NewLaunch.jar",
                                                      L"jars\\NewLaunchLegacy.jar",
                                                      L"jars\\portal-agent.jar",
                                                      L"jars\\portal-stats-agent.jar",
                                                      L"vc_redist\\vc_redist.x64.exe",
                                                      L"PortalLauncherInstaller.exe.old",
                                                      L"PortalLauncherInstaller.exe.new" };
    for (const wchar_t* name : kKnownFiles)
        add(dir / name);
    std::error_code ec;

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
    // The engine's own folder, unless it holds an apply that was cut off: then it has the only copy of some files.
    if (!cutOffUpdateIn(dir))
        fs::remove_all(dir / kEngineFolder, ec);
    if (!stuck.empty()) {
        logLine(L"could not remove " + std::to_wstring(stuck.size()) + L" files, first " + stuck.front().native());
        return std::unexpected(makeError(up::codes::locked, "Some of Portal Launcher's files are in use and could not be removed.", true));
    }
    return {};
}

// The engine removes what the installed version's list names (portal-install.json, or the manifest.txt of a
// release from before it). An install with neither, from a very old full installer, gets the sweep above. Then
// what the installers themselves left: the full installer's uninstaller and this program's spare copies.
std::expected<void, up::Error> removeProgram(const fs::path& dir, const ProgressFn& progress)
{
    up::Engine engine = engineFor(dir);
    auto removed = engine.uninstall(progress);
    if (!removed && removed.error().code == up::codes::installMissing && fileExists(dir / kLauncherExe)) {
        logLine(L"the install has no list of its files: removing what versions of Portal ship");
        removed = removeProgramFiles(dir, progress);
    }
    if (!removed)
        return removed;
    for (const wchar_t* name : { L"uninstall.exe", L"PortalLauncherInstaller.exe.old", L"PortalLauncherInstaller.exe.new" })
        removeFile(dir / name);
    // The copy of this program the folder keeps; when it is the one running, removeSelfLater takes it.
    fs::path copy = dir / kInstallerExe, self = selfPath();
    if (!(pathWithin(copy, self) && pathWithin(self, copy)))
        removeFile(copy);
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

// After an install or an apply: the launcher's note of what it staged, and every staged update, were made
// against the version that was there before, so they go. The engine's folder goes too once it is empty.
void forgetStaged(up::Engine& engine, const fs::path& dir)
{
    fs::path work = dir / kEngineFolder;
    removeFile(work / L"staged.json");
    std::error_code ec;
    std::vector<fs::path> staged;
    for (fs::directory_iterator it(work, ec), end; it != end; it.increment(ec))
        if (it->is_directory(ec))
            staged.push_back(it->path());
    for (const fs::path& p : staged)
        if (auto d = engine.discard(p); !d)
            logLine("a staged update could not be removed: " + d.error().code + " " + d.error().detail);
    RemoveDirectoryW(work.c_str());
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

up::Error makeError(std::string_view code, std::string message, bool retry)
{
    return up::Error{ std::string(code), std::move(message), retry, {} };
}

up::Options engineOptions()
{
    up::Options o;
    o.by = "installer";
    o.channel = readUpdateSettings().channel == "beta" ? "beta" : "stable";
#ifdef PORTAL_INSTALLER_TEST_HOOKS
    // The test builds only (core.cmake): the tests' server on this computer in place of GitHub and the website.
    // A program that ships has no such code, so no variable can send an install anywhere else.
    if (auto base = env(L"PORTAL_INSTALLER_RELEASES"); base && !base->empty()) {
        std::string b = narrow(*base);
        bool local = b.starts_with("http://127.0.0.1:") || b.starts_with("http://[::1]:") || b.starts_with("http://localhost:");
        if (places().sandbox || local) {
            o.releasesUrl = b + "/api/releases";
            o.mirrorUrl = b + "/mirror/releases.json";
            o.latestUrl = b + "/latest/download/portal-latest.txt";
            o.downloadsUrl = b + "/download/";  // every file's address is made from this: none may reach GitHub
            o.allowLoopbackHttp = true;
        }
    }
#endif
    return o;
}

uint64_t installedBytes(const up::Engine& engine)
{
    auto i = engine.installed();
    return i && *i ? (*i)->bytes : 0;
}

bool cutOffUpdateIn(const fs::path& dir)
{
    const fs::path work = dir / kEngineFolder;
    if (fileExists(work / L"apply.json") || fileExists(work / L"apply.json.failed"))
        return true;
    std::error_code ec;
    return fs::is_directory(work / L"backup", ec) && !fs::is_empty(work / L"backup", ec);
}

void completeSelfCopy(const fs::path& prefer)
{
    std::optional<Installed> i = findInstalled(prefer);
    if (!i || i->byNsis || fileExists(i->dir / kInstallerExe))
        return;
    // Outside the engine, so with the engine's guard: elevated, nothing is copied into, or removed from, a folder a
    // standard user may change (a junction and an object-manager link there would aim the copy at a system file).
    if (runningElevated() && (!adminOnlyPlace(i->dir) || !up::win::othersCanChange(i->dir, {}, {}, 0).empty())) {
        logLine(L"the install has no copy of the installer, and this run, as administrator, leaves it to its owner");
        return;
    }
    logLine(L"the install has no copy of the installer: putting one in " + i->dir.native());
    installSelf(i->dir);
    if (fileExists(i->dir / kInstallerExe))
        pointUninstallAt(i->dir / kInstallerExe);
}

void settleInstalls(const fs::path& prefer)
{
    for (const fs::path& dir : installPlaces(prefer)) {
        if (!cutOffUpdateIn(dir))
            continue;
        logLine(L"an update was cut off in " + dir.native() + L": settling it");
        up::Engine engine(dir, engineOptions());
        if (auto settled = engine.settle(); !settled)
            logLine("settle: " + settled.error().code + ": " + settled.error().message);
        else
            logLine(L"settled: the install is whole again");
    }
    // PortalUpdate's recovery copy goes once nothing is cut off where it is (it fails, harmlessly, while it runs).
    for (const fs::path& dir : installPlaces(prefer))
        if (!cutOffUpdateIn(dir))
            removeRecoveryCopy(dir);
}

bool adminOnlyPlace(const fs::path& dir)
{
    for (REFKNOWNFOLDERID id : { FOLDERID_ProgramFiles, FOLDERID_ProgramFilesX86 }) {
        fs::path p = knownFolder(id);
        if (!p.empty() && pathWithin(dir, p))
            return true;
    }
    return false;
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
    up::Engine engine = engineFor(places().defaultInstallDir());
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
            otherThings = it->path().filename() != kEngineFolder;  // a download an earlier run left is ours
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
    // Tried the way the install will go: into the folder itself when it is there, else through a new folder made in
    // the nearest one, as the install makes its own. A person who may make folders in C:\ but not put files there
    // can still install into a new C:\Games\Portal.
    wchar_t name[64];
    swprintf_s(name, L".portal-write-test-%lu", GetCurrentProcessId());
    fs::path made = probe == out.dir ? fs::path() : probe / name;
    if (!made.empty() && !CreateDirectoryW(made.c_str(), nullptr)) {
        out.why = "readonly";
        return out;
    }
    if (!made.empty())
        SetFileAttributesW(made.c_str(), FILE_ATTRIBUTE_HIDDEN);  // should a scanner hold it past the removal below
    fs::path into = made.empty() ? probe : made;
    Handle test(CreateFileW((into / name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE,
                            nullptr));
    bool wrote = static_cast<bool>(test);
    test.reset();
    if (!made.empty() && !RemoveDirectoryW(made.c_str())) {
        Sleep(200);  // an antivirus that looked at the new folder may hold it a moment
        RemoveDirectoryW(made.c_str());
    }
    if (!wrote) {
        out.why = "readonly";
        return out;
    }
    // What the update takes at its peak, and a little to spare for the log and the registry.
    if (needBytes && out.freeBytes < needBytes + (16ull << 20)) {
        out.why = "space";
        return out;
    }
    out.ok = true;
    return out;
}

std::expected<std::string, up::Error> install(const InstallRequest& r, const ProgressFn& progress, std::stop_token stop)
{
    const fs::path& dir = r.dir;
    logLine(L"install " + widen(r.release.version) + L" into " + dir.native() + (r.plan.repair ? L" (repair)" : L""));
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (!dirExists(dir))
        return std::unexpected(makeError(codes::folder, "The install folder could not be made.", false));

    removeLegacyInstall();
    up::Engine engine = engineFor(dir);
    if (!r.plan.nothingToDo()) {
        fs::path staging = engine.stagingFor(r.plan);
        if (auto s = engine.stage(r.plan, staging, progress, stop); !s)
            return std::unexpected(s.error());
        if (stop.stop_requested())
            return std::unexpected(makeError(up::codes::cancelled, "Stopped. Nothing was changed."));
        // Portal stays open while the download runs, and is closed only for the swap.
        if (portalRunning(dir) && !(r.closePortal && r.closePortal(dir)))
            return std::unexpected(makeError(up::codes::running, "Portal Launcher is open. Close it to continue.", true));
        if (auto a = engine.apply(staging, progress, stop); !a)
            return std::unexpected(a.error());
    } else if (progress) {
        progress(up::Progress{ up::Phase::Done, 1, 1, 0, {} });
    }
    forgetStaged(engine, dir);
    SetFileAttributesW((dir / kEngineFolder).c_str(), FILE_ATTRIBUTE_HIDDEN);

    // An install by the full installer becomes this installer's: its uninstaller goes, the entry is ours.
    if (r.previous && r.previous->byNsis && pathWithin(r.previous->dir, dir) && pathWithin(dir, r.previous->dir))
        removeFile(dir / L"uninstall.exe");
    installSelf(dir);
    clearStaleLocks();
    Registration reg{ dir, r.release.version, r.startMenu, r.desktop, installedBytes(engine) };
    registerInstall(reg);
    writeAutoUpdate(r.autoUpdate);
    if (r.statistics)
        writeStatisticsChoice(*r.statistics);
    if (!r.keepPin)
        writePinned(r.pinned ? r.release.version : std::string());

    // Moved to another folder: the program's files in the old one go (the person's own files stay).
    if (r.previous && !(pathWithin(r.previous->dir, dir) && pathWithin(dir, r.previous->dir))) {
        logLine(L"moved from " + r.previous->dir.native());
        if (!portalRunning(r.previous->dir)) {
            (void)removeProgram(r.previous->dir, nullptr);
            removeFile(r.previous->dir / kInstallerExe);
            RemoveDirectoryW(r.previous->dir.c_str());
        }
    }
    return actionFor(r);
}

// The games of an instance with the sandbox on have a few rights and folders of their own in Windows. Only Portal knows where, so
// it takes them back before it goes. An older one does not know the word, and has none.
static void takeBackSandboxes(const fs::path& dir)
{
    wchar_t roaming[MAX_PATH]{};
    GetEnvironmentVariableW(L"APPDATA", roaming, MAX_PATH);
    bool any = false;
    for (const fs::path& data : { fs::path(roaming) / L"PortalLauncher", dir, dir / L"UserData" })
        any = any || GetFileAttributesW((data / L"portal" / L"sandbox" / L"boxes.json").c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!any)
        return;
    std::wstring line = L"\"" + (dir / kLauncherExe).native() + L"\" --take-back-sandboxes";
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi)) {
        logLine(L"the sandboxes could not be taken back");
        return;
    }
    WaitForSingleObject(pi.hProcess, 120000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    logLine(L"took back the sandboxes");
}

std::expected<void, up::Error> uninstall(const fs::path& dir, const ProgressFn& progress)
{
    logLine(L"uninstall " + dir.native());
    if (portalRunning(dir))
        return std::unexpected(makeError(up::codes::running, "Portal Launcher is open. Close it to continue.", true));
    takeBackSandboxes(dir);
    auto removed = removeProgram(dir, progress);
    // The registration goes even when a file stayed behind: the install is gone either way, and a second
    // uninstall clears what is left.
    unregisterInstall(dir);
    removeSelfLater(dir);
    RemoveDirectoryW(dir.c_str());
    if (progress)
        progress(up::Progress{ up::Phase::Done, 1, 1, 0, {} });
    return removed;
}

// Portal's single-instance locks (QLockFile) in the temp folder. A running Portal holds its lock open without
// sharing delete, so only the locks of a Portal that is gone can be deleted: a live one stays.
void clearStaleLocks()
{
    WIN32_FIND_DATAW found{};
    HANDLE h = FindFirstFileW((places().temp / L"pl*-lockfile").c_str(), &found);
    if (h == INVALID_HANDLE_VALUE)
        return;
    int cleared = 0;
    do {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && DeleteFileW((places().temp / found.cFileName).c_str()))
            ++cleared;
    } while (FindNextFileW(h, &found));
    FindClose(h);
    if (cleared)
        logLine(L"cleared " + std::to_wstring(cleared) + L" stale lock(s) of Portal's");
}

std::expected<void, up::Error> applyStaged(const fs::path& dir, const fs::path& staging, const ProgressFn& progress, std::stop_token stop)
{
    logLine(L"apply " + staging.native() + L" to " + dir.native());
    if (!dirExists(staging))
        return std::unexpected(makeError(up::codes::stagingBad, "Nothing is ready to install.", false));
    if (pathWithin(dir, staging))
        return std::unexpected(makeError(up::codes::stagingBad, "The update folder cannot hold the install.", false));
    up::Engine engine = engineFor(dir);
    if (auto a = engine.apply(staging, progress, stop); !a)
        return a;
    forgetStaged(engine, dir);
    clearStaleLocks();
    registerInstall(
        Registration{ dir, installedVersion(dir), hasStartMenuShortcut(), hasDesktopShortcut(), installedBytes(engine), true });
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
        if (pathWithin(it->path(), self))
            continue;
        bool ours = name.starts_with(L"PortalLauncherInstaller-") &&
                    (name.ends_with(L".old") || (name.starts_with(L"PortalLauncherInstaller-cleanup-") && name.ends_with(L".exe")));
        if (ours || (name.starts_with(L"PortalUpdate-") && name.ends_with(L".exe")))
            DeleteFileW(it->path().c_str());  // fails, harmlessly, for one still running
    }
}

int exitCodeFor(const up::Error& e)
{
    namespace c = up::codes;
    const std::string& code = e.code;
    auto is = [&](std::string_view w) { return code == w; };
    if (is(c::cancelled))
        return exitcode::cancelled;
    if (is(c::offline) || is(c::timeout) || is(c::tls) || is(c::httpStatus) || is(c::releasesUnavailable))
        return exitcode::offline;
    if (is(c::diskFull))
        return exitcode::noSpace;
    if (is(c::running) || is(c::locked))
        return exitcode::portalRunning;
    if (is(c::corrupt) || is(c::manifestHash) || is(c::archiveChanged))
        return exitcode::checksum;
    if (is(c::installMissing))
        return exitcode::notInstalled;
    if (is(c::releaseNotFound))
        return exitcode::noSuchVersion;
    if (is(c::busy))
        return exitcode::busy;
    if (is(c::rolledBack))
        return exitcode::rolledBack;
    if (is(c::rollbackFailed))
        return exitcode::rollbackFailed;
    // This user cannot change the folder (install.denied), or an elevated run may not (install.unsafe): the folder.
    if (is(codes::folder) || is(c::denied) || is(c::unsafeFolder))
        return exitcode::folder;
    return exitcode::failed;
}

}  // namespace installer
