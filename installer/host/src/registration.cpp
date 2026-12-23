// SPDX-License-Identifier: GPL-3.0-only
#include "registration.h"

#include "json.h"
#include "places.h"

#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <vector>

namespace installer {

namespace {

constexpr wchar_t kAppId[] = L"PortalLauncher.App";
constexpr wchar_t kShortcut[] = L"Portal Launcher.lnk";
constexpr wchar_t kClasses[] = L"Software\\Classes\\";

std::wstring classes(const std::wstring& rest)
{
    return std::wstring(kClasses) + rest;
}

std::wstring quoted(const fs::path& p)
{
    return L"\"" + p.native() + L"\"";
}

bool fileExists(const fs::path& p)
{
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// The program a command line starts: the quoted first word, or everything up to the first space.
fs::path programOf(const std::wstring& command)
{
    if (command.empty())
        return {};
    if (command[0] == L'"') {
        size_t end = command.find(L'"', 1);
        return fs::path(command.substr(1, end == std::wstring::npos ? std::wstring::npos : end - 1));
    }
    return fs::path(command.substr(0, command.find(L' ')));
}

bool pointsInto(const std::wstring& command, const fs::path& dir)
{
    fs::path p = programOf(command);
    return !p.empty() && pathWithin(p, dir);
}

// The program an open command names is not there any more (moved, or removed without its uninstaller). Never for a
// command that does not say where its program is, or one on a drive that is not there now.
bool programGone(const std::wstring& command)
{
    std::wstring line = command;
    wchar_t expanded[4096];
    if (DWORD n = ExpandEnvironmentStringsW(command.c_str(), expanded, 4096); n > 0 && n <= 4096)
        line = expanded;
    fs::path program = programOf(line);
    // C:\Program Files\App\app.exe "%1", without the quotes it should have
    if (!line.empty() && line[0] != L'"')
        if (size_t end = lower(line).find(L".exe"); end != std::wstring::npos)
            program = fs::path(line.substr(0, end + 4));
    return program.is_absolute() && GetFileAttributesW(program.root_path().c_str()) != INVALID_FILE_ATTRIBUTES && !fileExists(program);
}

// Whether an update may write itself into a link's entry: nobody has it, this install does, or its program is gone.
bool freeLink(const std::wstring& scheme, const fs::path& dir)
{
    RegKey key = RegKey::open(classes(scheme + L"\\shell\\open\\command"));
    if (!key)
        return true;
    if (key.hasValue(L"DelegateExecute"))
        return false;
    const std::wstring command = key.string(L"").value_or(L"");
    return command.empty() || pointsInto(command, dir) || programGone(command);
}

std::string versionResource(const fs::path& exe)
{
    DWORD ignored = 0;
    DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &ignored);
    if (!size)
        return {};
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(exe.c_str(), 0, size, data.data()))
        return {};
    VS_FIXEDFILEINFO* info = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &len) || !info)
        return {};
    char buf[64];
    snprintf(buf, sizeof(buf), "%u.%u.%u", HIWORD(info->dwProductVersionMS), LOWORD(info->dwProductVersionMS),
             HIWORD(info->dwProductVersionLS));
    return buf;
}

// "2.2.0-beta.1" -> {2, 2, 0, 0}
void versionParts(const std::string& v, unsigned out[4])
{
    out[0] = out[1] = out[2] = out[3] = 0;
    size_t i = 0;
    for (int part = 0; part < 4 && i < v.size(); ++part) {
        unsigned n = 0;
        bool any = false;
        while (i < v.size() && v[i] >= '0' && v[i] <= '9') {
            n = n * 10 + static_cast<unsigned>(v[i++] - '0');
            any = true;
        }
        if (!any)
            break;
        out[part] = n;
        if (i < v.size() && v[i] == '.')
            ++i;
        else
            break;
    }
}

bool makeShortcut(const fs::path& link, const fs::path& dir)
{
    fs::path exe = dir / kLauncherExe;
    IShellLinkW* shell = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell))))
        return false;
    shell->SetPath(exe.c_str());
    shell->SetWorkingDirectory(dir.c_str());
    shell->SetIconLocation(exe.c_str(), 0);
    shell->SetDescription(kDisplayName);
    IPersistFile* file = nullptr;
    bool ok = false;
    if (SUCCEEDED(shell->QueryInterface(IID_PPV_ARGS(&file)))) {
        std::error_code ec;
        fs::create_directories(link.parent_path(), ec);
        ok = SUCCEEDED(file->Save(link.c_str(), TRUE));
        file->Release();
    }
    shell->Release();
    return ok;
}

void dropShortcut(const fs::path& link, const fs::path& dir)
{
    if (!fileExists(link))
        return;
    // Only ours: a shortcut that points somewhere else (another install) is left alone.
    IShellLinkW* shell = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell)))) {
        IPersistFile* file = nullptr;
        bool ours = true;
        if (SUCCEEDED(shell->QueryInterface(IID_PPV_ARGS(&file)))) {
            if (SUCCEEDED(file->Load(link.c_str(), STGM_READ))) {
                wchar_t target[MAX_PATH * 4] = {};
                if (SUCCEEDED(shell->GetPath(target, MAX_PATH * 4, nullptr, SLGP_RAWPATH)) && target[0])
                    ours = pathWithin(fs::path(target), dir);
            }
            file->Release();
        }
        shell->Release();
        if (!ours)
            return;
    }
    DeleteFileW(link.c_str());
}

void writeHandler(const std::wstring& scheme, const fs::path& exe, const wchar_t* description, bool icon)
{
    RegKey key = RegKey::create(classes(scheme));
    if (description)
        key.setString(L"", description);
    key.setString(L"URL Protocol", L"");
    if (icon)
        RegKey::create(classes(scheme + L"\\DefaultIcon")).setString(L"", quoted(exe) + L",0");
    RegKey::create(classes(scheme + L"\\shell\\open\\command")).setString(L"", quoted(exe) + L" \"%1\"");
}

void dropHandler(const std::wstring& scheme, const fs::path& dir)
{
    RegKey cmd = RegKey::open(classes(scheme + L"\\shell\\open\\command"));
    auto value = cmd.string(L"");
    cmd = RegKey();
    if (value && pointsInto(*value, dir))
        RegKey::removeTree(classes(scheme));
}

// NSIS: APP_SETUP and APP_ASSOCIATE(_DEFAULT) in win_install.nsi.in.
void writeFileTypes(const fs::path& dir, bool update)
{
    fs::path exe = dir / kLauncherExe;
    std::wstring command = quoted(exe) + L" -I \"%1\"";
    std::wstring app = std::wstring(kAppId);
    RegKey::create(classes(app)).setString(L"", kDisplayName);
    RegKey::create(classes(app + L"\\DefaultIcon")).setString(L"", exe.native() + L",0");
    RegKey::create(classes(app + L"\\shell")).setString(L"", L"open");
    RegKey::create(classes(app + L"\\shell\\open")).setString(L"", kDisplayName);
    RegKey::create(classes(app + L"\\shell\\open\\command")).setString(L"", command);
    std::wstring apps = std::wstring(L"Applications\\") + kLauncherExe;
    RegKey::create(classes(apps + L"\\shell\\open\\command")).setString(L"", command);
    RegKey::create(classes(apps)).setString(L"FriendlyAppName", kDisplayName);

    // .mrpack opens in Portal: the class it had is kept beside it, to be put back on uninstall.
    {
        RegKey ext = RegKey::create(classes(L".mrpack"));
        std::wstring current = ext.string(L"").value_or(L"");
        bool take = current != app;
        if (take && update && !current.empty()) {
            // Another program's by now. Only one that is gone gives it back.
            const std::wstring command = RegKey::open(classes(current + L"\\shell\\open\\command")).string(L"").value_or(L"");
            take = !command.empty() && programGone(command);
        }
        if (take) {
            ext.setString(app + L"_backup", current);
            ext.setString(L"", app);
        }
    }
    RegKey::create(classes(apps + L"\\Capabilities\\FileAssociations")).setString(L".mrpack", app);
    for (const wchar_t* e : { L".mrpack", L".zip" }) {
        RegKey::create(classes(std::wstring(e) + L"\\OpenWithList")).setNone(kLauncherExe);
        RegKey::create(classes(std::wstring(e) + L"\\OpenWithProgids")).setNone(app);
    }
}

// NSIS: APP_TEARDOWN_DEFAULT and APP_UNASSOCIATE.
void dropFileTypes(const fs::path& dir)
{
    std::wstring app = std::wstring(kAppId);
    std::wstring apps = std::wstring(L"Applications\\") + kLauncherExe;
    RegKey cmd = RegKey::open(classes(app + L"\\shell\\open\\command"));
    auto value = cmd.string(L"");
    cmd = RegKey();
    // Another install's registration is not ours to take away.
    if (value && !pointsInto(*value, dir))
        return;

    for (const wchar_t* e : { L".zip", L".mrpack" }) {
        std::wstring ext = classes(e);
        {
            RegKey k = RegKey::open(ext, KEY_READ | KEY_WRITE);
            if (k && k.string(L"").value_or(L"") == app) {
                std::wstring backup = k.string(app + L"_backup").value_or(L"");
                if (backup.empty())
                    k.remove(L"");
                else
                    k.setString(L"", backup);
            }
            if (k)
                k.remove(app + L"_backup");
        }
        RegKey::removeValue(ext + L"\\OpenWithList", kLauncherExe);
        RegKey::removeIfEmpty(ext + L"\\OpenWithList");
        RegKey::removeValue(ext + L"\\OpenWithProgids", app);
        RegKey::removeIfEmpty(ext + L"\\OpenWithProgids");
        RegKey::removeIfEmpty(ext);
        // What the Windows shell leaves behind
        const std::wstring toasts = L"Software\\Microsoft\\Windows\\CurrentVersion\\ApplicationAssociationToasts";
        RegKey::removeValue(toasts, app + L"_" + e);
        RegKey::removeValue(toasts, L"Applications\\" + std::wstring(kLauncherExe) + L"_" + e);
        const std::wstring fileExts = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" + std::wstring(e);
        RegKey::removeValue(fileExts + L"\\OpenWithProgids", app);
        RegKey::removeIfEmpty(fileExts + L"\\OpenWithProgids");
        RegKey::removeIfEmpty(fileExts + L"\\OpenWithList");
        RegKey::removeIfEmpty(fileExts);
    }

    RegKey::removeTree(classes(app));
    RegKey::removeTree(classes(apps));
    RegKey::removeValue(L"Software\\RegisteredApplications", kDisplayName);
    fs::path exe = dir / kLauncherExe;
    RegKey::removeValue(L"Software\\Microsoft\\Windows\\CurrentVersion\\Search\\JumplistData", exe.native());
    const std::wstring mui = L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\Shell\\MuiCache";
    RegKey::removeValue(mui, exe.native() + L".FriendlyAppName");
    RegKey::removeValue(mui, exe.native() + L".ApplicationCompany");
    RegKey::removeValue(L"Software\\Microsoft\\Windows\\ShellNoRoam\\MUICache", exe.native());
    RegKey::removeValue(L"Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Compatibility Assistant\\Store", exe.native());
}

bool runAndWait(const std::wstring& command, DWORD timeoutMs, DWORD& exitCode)
{
    std::wstring line = command;
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    bool done = WaitForSingleObject(pi.hProcess, timeoutMs) == WAIT_OBJECT_0;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    return done;
}

}  // namespace

std::string installedVersion(const fs::path& dir)
{
    std::ifstream in(dir / L"portal-install.json", std::ios::binary);
    if (in) {
        std::stringstream s;
        s << in.rdbuf();
        if (auto doc = json::parse(s.str())) {
            std::string v = (*doc)["version"].str();
            if (!v.empty())
                return v;
        }
    }
    return versionResource(dir / kLauncherExe);
}

static void writeUninstallCommands(RegKey& u, const fs::path& setup)
{
    u.setString(L"UninstallString", quoted(setup) + L" --uninstall");
    u.setString(L"QuietUninstallString", quoted(setup) + L" --uninstall --quiet");
    u.setString(L"ModifyPath", quoted(setup));
}

void pointUninstallAt(const fs::path& setup)
{
    RegKey u = RegKey::open(kUninstallKey, KEY_READ | KEY_WRITE);
    if (u)
        writeUninstallCommands(u, setup);
}

bool transientPlace(const fs::path& p)
{
    std::vector<fs::path> places_{ places().temp };
    wchar_t temp[MAX_PATH + 1];
    if (DWORD n = GetTempPathW(MAX_PATH + 1, temp); n && n <= MAX_PATH)
        places_.emplace_back(temp);
    PWSTR downloads = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, KF_FLAG_DONT_VERIFY, nullptr, &downloads)))
        places_.emplace_back(downloads);
    CoTaskMemFree(downloads);
    for (const fs::path& t : places_)
        if (!t.empty() && pathWithin(p, t))
            return true;
    return false;
}

std::vector<fs::path> installPlaces(const fs::path& prefer)
{
    std::vector<fs::path> candidates;
    if (!prefer.empty())
        candidates.push_back(prefer);
    if (auto d = RegKey::open(kAppKey).string(L"InstallDir"))
        candidates.emplace_back(*d);
    if (auto d = RegKey::open(kUninstallKey).string(L"InstallLocation"))
        candidates.emplace_back(*d);
    candidates.push_back(places().defaultInstallDir());
    // The folder this copy runs from: an install no entry names (copied, or portable) is settled too.
    candidates.push_back(selfPath().parent_path());
    std::vector<fs::path> out;
    for (const fs::path& c : candidates) {
        bool seen = c.empty() || !c.is_absolute();
        for (const fs::path& o : out)
            seen = seen || (pathWithin(c, o) && pathWithin(o, c));
        if (!seen)
            out.push_back(c);
    }
    return out;
}

std::optional<Installed> findInstalled(const fs::path& prefer)
{
    RegKey uninstall = RegKey::open(kUninstallKey);
    for (const fs::path& dir : installPlaces(prefer)) {
        if (dir.empty() || !fileExists(dir / kLauncherExe))
            continue;
        Installed out;
        out.dir = dir;
        out.version = installedVersion(dir);
        if (out.version.empty()) {
            auto where = uninstall.string(L"InstallLocation");
            if (where && pathWithin(fs::path(*where), dir) && pathWithin(dir, fs::path(*where)))
                out.version = narrow(uninstall.string(L"DisplayVersion").value_or(L""));
        }
        out.byNsis = fileExists(dir / L"uninstall.exe");
        return out;
    }
    return std::nullopt;
}

void setShortcuts(const fs::path& dir, bool startMenu, bool desktop)
{
    if (startMenu)
        makeShortcut(places().startMenu / kShortcut, dir);
    else
        dropShortcut(places().startMenu / kShortcut, dir);
    if (desktop)
        makeShortcut(places().desktop / kShortcut, dir);
    else
        dropShortcut(places().desktop / kShortcut, dir);
}

bool hasStartMenuShortcut()
{
    return fileExists(places().startMenu / kShortcut);
}

bool hasDesktopShortcut()
{
    return fileExists(places().desktop / kShortcut);
}

void registerInstall(const Registration& r)
{
    const fs::path& dir = r.dir;
    fs::path exe = dir / kLauncherExe;
    fs::path setup = dir / kInstallerExe;
    // No copy of the installer in the folder (it could not be put there): the entry keeps the commands it had while
    // their program is there; else it runs this copy, unless this one is in Downloads or the temp folder, where it
    // will not stay. Then it has no commands for now, and the next run of the installer puts its copy in the folder
    // and completes the entry (completeSelfCopy). An entry is never pointed at a file that will vanish.
    enum class Commands { Folder, Kept, Self, None } commands = Commands::Folder;
    if (!fileExists(setup)) {
        RegKey old = RegKey::open(kUninstallKey);
        fs::path had = programOf(old.string(L"QuietUninstallString").value_or(old.string(L"UninstallString").value_or(L"")));
        old = RegKey();
        if (!had.empty() && fileExists(had) && !transientPlace(had)) {
            commands = Commands::Kept;
            logLine(L"no installer in the folder: the uninstall entry keeps " + had.native());
        } else if (!transientPlace(selfPath())) {
            commands = Commands::Self;
            setup = selfPath();
            logLine(L"no installer in the folder: the uninstall entry runs " + setup.native());
        } else {
            commands = Commands::None;
            logLine(L"no installer in the folder, and this copy will not stay where it is: the entry waits for the next run");
        }
    }

    RegKey::create(kAppKey).setString(L"InstallDir", dir.native());

    for (const wchar_t* scheme : { L"curseforge", L"modrinth" })
        if (!r.update || freeLink(scheme, dir))
            writeHandler(scheme, exe, nullptr, false);
    writeHandler(L"portallauncher", exe, nullptr, false);
    writeHandler(L"portal", exe, L"URL:Portal Launcher link", true);

    // The uninstall entry: https://learn.microsoft.com/windows/win32/msi/uninstall-registry-key
    unsigned v[4];
    versionParts(r.version, v);
    wchar_t v4[64];
    swprintf_s(v4, L"%u.%u.%u.%u", v[0], v[1], v[2], v[3]);
    RegKey u = RegKey::create(kUninstallKey);
    u.setString(L"DisplayName", kDisplayName);
    u.setString(L"DisplayIcon", exe.native());
    if (commands == Commands::Folder || commands == Commands::Self)
        writeUninstallCommands(u, setup);
    u.setString(L"InstallLocation", dir.native());
    u.setString(L"Publisher", L"Portal Launcher Contributors");
    u.setString(L"Version", v4);
    u.setString(L"DisplayVersion", widen(r.version));
    u.setString(L"VersionMajor", std::to_wstring(v[0]));
    u.setString(L"VersionMinor", std::to_wstring(v[1]));
    u.setString(L"URLInfoAbout", L"https://portallauncher.com");
    u.setString(L"HelpLink", L"https://github.com/Portal-Launcher/PortalLauncher/issues");
    if (!u.hasValue(L"InstallDate")) {
        std::time_t now = std::time(nullptr);
        std::tm tm{};
        localtime_s(&tm, &now);
        wchar_t date[16];
        wcsftime(date, 16, L"%Y%m%d", &tm);
        u.setString(L"InstallDate", date);
    }
    // The engine's count of Portal's own files (portal-install.json): never a walk of the folder, which in portable
    // mode holds every instance, and runs right before Portal opens again.
    if (r.bytes)
        u.setDword(L"EstimatedSize", static_cast<DWORD>(std::min<uint64_t>(r.bytes / 1024, MAXDWORD)));
    // Modify opens this installer, which also repairs; Windows shows no separate Repair for it.
    u.setDword(L"NoModify", 0);
    u.setDword(L"NoRepair", 1);

    setShortcuts(dir, r.startMenu, r.desktop);

    writeFileTypes(dir, r.update);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_FLUSH, nullptr, nullptr);
}

void unregisterInstall(const fs::path& dir)
{
    // The uninstall entry and the settings key only when they describe this install.
    {
        RegKey u = RegKey::open(kUninstallKey);
        auto where = u.string(L"InstallLocation");
        u = RegKey();
        if (!where || pathWithin(fs::path(*where), dir))
            RegKey::removeTree(kUninstallKey);
        auto installDir = RegKey::open(kAppKey).string(L"InstallDir");
        if (!installDir || pathWithin(fs::path(*installDir), dir))
            RegKey::removeTree(kAppKey);
    }
    dropHandler(L"portal", dir);
    dropHandler(L"portallauncher", dir);
    dropHandler(L"curseforge", dir);
    dropHandler(L"modrinth", dir);
    dropShortcut(places().startMenu / kShortcut, dir);
    dropShortcut(places().desktop / kShortcut, dir);
    dropFileTypes(dir);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_FLUSH, nullptr, nullptr);
}

void clearStaleEntries()
{
    {
        RegKey u = RegKey::open(kUninstallKey);
        std::wstring command = u.string(L"QuietUninstallString").value_or(u.string(L"UninstallString").value_or(L""));
        u = RegKey();
        fs::path program = programOf(command);
        if (!command.empty() && !fileExists(program)) {
            logLine(L"removing a stale uninstall entry for " + program.native());
            RegKey::removeTree(kUninstallKey);
        }
    }
    RegKey legacy = RegKey::open(kLegacyUninstallKey);
    if (!legacy || legacy.string(L"DisplayName").value_or(L"") != kDisplayName)
        return;
    std::wstring command = legacy.string(L"QuietUninstallString").value_or(legacy.string(L"UninstallString").value_or(L""));
    legacy = RegKey();
    if (!command.empty() && !fileExists(programOf(command))) {
        logLine(L"removing a stale uninstall entry of Portal 2.0.1 or earlier");
        RegKey::removeTree(kLegacyUninstallKey);
    }
}

void removeLegacyInstall()
{
    RegKey legacy = RegKey::open(kLegacyUninstallKey);
    if (!legacy || legacy.string(L"DisplayName").value_or(L"") != kDisplayName)
        return;
    std::wstring where = legacy.string(L"InstallLocation").value_or(L"");
    std::wstring command = legacy.string(L"QuietUninstallString").value_or(legacy.string(L"UninstallString").value_or(L""));
    legacy = RegKey();
    fs::path program = programOf(command);
    if (!command.empty() && fileExists(program)) {
        logLine(L"removing Portal 2.0.1 or earlier from " + where);
        DWORD code = 0;
        if (!runAndWait(command, 120000, code) || code != 0)
            logLine(L"its uninstaller did not finish cleanly: " + std::to_wstring(code));
    }
    if (!fileExists(program))
        RegKey::removeTree(kLegacyUninstallKey);
    if (!where.empty()) {
        // That install also claimed prismlauncher:// links, which belong to Prism Launcher: give them back
        // while they still point at the old Portal, never when they point at a real Prism.
        auto value = RegKey::open(classes(L"prismlauncher\\shell\\open\\command")).string(L"");
        if (value && *value == L"\"" + where + L"\\prismlauncher.exe\" \"%1\"")
            RegKey::removeTree(classes(L"prismlauncher"));
    }
}

UpdateSettings readUpdateSettings()
{
    UpdateSettings s;
    RegKey k = RegKey::open(kUpdateKey);
    if (auto a = k.dword(L"Auto"))
        s.autoUpdate = *a != 0;
    std::string channel = narrow(k.string(L"Channel").value_or(L""));
    if (channel == "stable" || channel == "beta")
        s.channel = channel;
    s.pinned = narrow(k.string(L"Pinned").value_or(L""));
    return s;
}

void writeAutoUpdate(bool on)
{
    RegKey::create(kUpdateKey).setDword(L"Auto", on ? 1 : 0);
}

void writePinned(const std::string& version)
{
    RegKey k = RegKey::create(kUpdateKey);
    if (!k.hasValue(L"Channel"))
        k.setString(L"Channel", L"stable");
    if (version.empty())
        k.remove(L"Pinned");
    else
        k.setString(L"Pinned", widen(version));
}

void writeLastCheck()
{
    RegKey::create(kUpdateKey).setQword(L"LastCheck", static_cast<uint64_t>(std::time(nullptr)));
}

bool readStatisticsChoice()
{
    auto on = RegKey::open(kPrivacyKey).dword(L"Statistics");
    return !on || *on != 0;
}

void writeStatisticsChoice(bool on)
{
    RegKey k = RegKey::create(kPrivacyKey);
    k.setDword(L"Statistics", on ? 1 : 0);
    if (on)
        return;
    // A new stamp for each off, so choosing off again on a later install is taken up again. The launcher only
    // compares it with the last one it acted on.
    char stamp[32];
    std::time_t now = std::time(nullptr);
    std::tm utc{};
    gmtime_s(&utc, &now);
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", &utc);
    k.setString(L"StatisticsOffAt", widen(stamp));
}

}  // namespace installer
