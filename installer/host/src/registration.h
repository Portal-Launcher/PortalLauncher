// SPDX-License-Identifier: GPL-3.0-only
// What an install writes outside its folder, exactly as program_info/win_install.nsi.in writes it, so an
// install made by either installer is the same install and either one updates or removes the other's.
#pragma once

#include "util.h"

#include <optional>
#include <string>
#include <vector>

namespace installer {

inline constexpr wchar_t kDisplayName[] = L"Portal Launcher";
inline constexpr wchar_t kLauncherExe[] = L"portallauncher.exe";
inline constexpr wchar_t kInstallerExe[] = L"PortalLauncherInstaller.exe";
// The launcher's update helper (installer/apply), which ships in Portal's own files.
inline constexpr wchar_t kUpdateHelperExe[] = L"PortalUpdate.exe";
inline constexpr wchar_t kAppKey[] = L"Software\\PortalLauncher";
inline constexpr wchar_t kUpdateKey[] = L"Software\\PortalLauncher\\Update";
// The play statistics choice made while installing, which the launcher takes up (launcher/portalaccount/InstallChoice.h).
inline constexpr wchar_t kPrivacyKey[] = L"Software\\PortalLauncher\\Privacy";
inline constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\PortalLauncher";
// Portal 2.0.1 and earlier registered under upstream's name. Real Prism Launcher uses this key too, so it
// is only ever touched when its DisplayName says Portal.
inline constexpr wchar_t kLegacyUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\PrismLauncher";

struct Installed {
    fs::path dir;
    std::string version;  // empty when it cannot be told
    bool byNsis = false;  // the full installer's uninstall.exe is there
};

// The install on this PC: the one the registry names, else one in the default folder. `prefer` is looked
// at first (the folder this copy of the installer runs from, or --dir).
std::optional<Installed> findInstalled(const fs::path& prefer = {});
// Every folder an install of Portal may be in, whether or not its files are there now: `prefer`, InstallDir, the
// uninstall entry's InstallLocation and the default folder, each once.
std::vector<fs::path> installPlaces(const fs::path& prefer = {});

// The version an install folder holds: portal-install.json, else the launcher's own version resource.
std::string installedVersion(const fs::path& dir);

struct Registration {
    fs::path dir;
    std::string version;
    bool startMenu = true;
    bool desktop = false;
    uint64_t bytes = 0;  // the install's size, from portal-install.json; 0 leaves EstimatedSize as it was
    // The launcher's own update, which nobody chose links in: curseforge and modrinth links and .mrpack files that
    // another program has by now stay with it.
    bool update = false;
};

void registerInstall(const Registration& r);
// Takes everything registerInstall wrote back out. Link handlers and file types are only removed while they
// still point into `dir`.
void unregisterInstall(const fs::path& dir);

// Makes or removes the two shortcuts, for the options in the window of an install that is there already.
void setShortcuts(const fs::path& dir, bool startMenu, bool desktop);
bool hasStartMenuShortcut();
bool hasDesktopShortcut();

// 2.1.1: an uninstall entry whose program is gone is removed instead of being left for Windows to report as
// "failed to uninstall". Only reads and deletes keys: quick enough for before the window shows.
void clearStaleEntries();
// Points the uninstall entry's Uninstall and Modify commands at `setup`.
void pointUninstallAt(const fs::path& setup);
// Downloads or a temp folder: a copy there will not stay, so no entry is ever pointed at it.
bool transientPlace(const fs::path& p);
// A 2.0.1-era install under the PrismLauncher key (it sits in another folder) is removed through its own
// uninstaller, and the prismlauncher:// handler it claimed is given back. Part of an install.
void removeLegacyInstall();

struct UpdateSettings {
    bool autoUpdate = true;
    std::string channel = "stable";
    std::string pinned;
};
UpdateSettings readUpdateSettings();
void writeAutoUpdate(bool on);
// Pinned is set when someone installs a version other than the newest on purpose, and cleared when they go
// back to the newest.
void writePinned(const std::string& version);
void writeLastCheck();

// Play statistics. On is what a Portal account starts with; the installer only ever turns them off. Statistics is
// this PC's last known choice: the installer writes it, and the launcher keeps it in step with the account, so the
// switch in Options starts where the person left it. An off chosen here is stamped (StatisticsOffAt), and the
// launcher turns statistics off on the account once for each stamp, before anything is sent.
bool readStatisticsChoice();
void writeStatisticsChoice(bool on);

}  // namespace installer
