// SPDX-License-Identifier: GPL-3.0-only
#include "places.h"

#include <knownfolders.h>
#include <shlobj.h>

namespace installer {

namespace {

Places g_places;

fs::path known(REFKNOWNFOLDERID id)
{
    PWSTR p = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &p)) && p)
        out = p;
    CoTaskMemFree(p);
    return out;
}

}  // namespace

bool initPlaces()
{
#ifdef PORTAL_INSTALLER_TEST_HOOKS
    // The test builds only (core.cmake): a folder of the tests' own in place of this user's HKCU, shortcuts and temp.
    if (auto box = env(L"PORTAL_INSTALLER_SANDBOX")) {
        fs::path root = fs::absolute(fs::path(*box));
        std::error_code ec;
        g_places.sandbox = true;
        g_places.localAppData = root / L"LocalAppData";
        g_places.startMenu = root / L"StartMenu";
        g_places.desktop = root / L"Desktop";
        g_places.temp = root / L"Temp";
        for (const fs::path& p : { g_places.localAppData, g_places.startMenu, g_places.desktop, g_places.temp })
            fs::create_directories(p, ec);
        HKEY hive = nullptr;
        LSTATUS st = RegLoadAppKeyW((root / L"hive.dat").c_str(), &hive, KEY_ALL_ACCESS, 0, 0);
        if (st != ERROR_SUCCESS || !hive) {
            logLine(L"sandbox: the test hive could not be loaded; stopping");
            return false;
        }
        if (RegOverridePredefKey(HKEY_CURRENT_USER, hive) != ERROR_SUCCESS) {
            RegCloseKey(hive);
            logLine(L"sandbox: HKCU could not be pointed at the test hive; stopping");
            return false;
        }
        // The hive stays open for the life of the process: HKCU is it now.
        SetEnvironmentVariableW(L"TEMP", g_places.temp.c_str());
        SetEnvironmentVariableW(L"TMP", g_places.temp.c_str());
        logLine(L"sandbox: " + root.native());
        return true;
    }
#endif
    g_places.localAppData = known(FOLDERID_LocalAppData);
    g_places.startMenu = known(FOLDERID_Programs);
    g_places.desktop = known(FOLDERID_Desktop);
    wchar_t temp[MAX_PATH + 1], full[MAX_PATH + 1];
    DWORD n = GetTempPathW(MAX_PATH + 1, temp);
    DWORD f = n && n <= MAX_PATH ? GetLongPathNameW(temp, full, MAX_PATH + 1) : 0;
    g_places.temp = (f && f <= MAX_PATH) ? fs::path(full) : (n && n <= MAX_PATH) ? fs::path(temp) : g_places.localAppData / L"Temp";
    return !g_places.localAppData.empty();
}

std::wstring installerMutexName()
{
    std::wstring name = L"Local\\PortalLauncherInstaller";
    if (places().sandbox)
        name += L"." + std::to_wstring(std::hash<std::wstring>{}(lower(places().localAppData.native())));
    return name;
}

const Places& places()
{
    return g_places;
}

}  // namespace installer
