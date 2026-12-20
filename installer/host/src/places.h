// SPDX-License-Identifier: GPL-3.0-only
// Where things go: the install folder, the Start menu, the desktop, the temp folder.
//
// Tests run in a sandbox. With PORTAL_INSTALLER_SANDBOX=<folder>, every folder below is inside it and
// HKEY_CURRENT_USER is a throwaway hive (<folder>\hive.dat), so a test never reaches the real install,
// its registry entries or the data folder. If the hive cannot be swapped in, the run stops: it never falls
// back to the real HKCU.
#pragma once

#include "util.h"

namespace installer {

struct Places {
    fs::path localAppData;  // %LOCALAPPDATA%
    fs::path startMenu;     // the Start menu's Programs folder (NSIS's $SMPROGRAMS)
    fs::path desktop;       // NSIS's $DESKTOP
    fs::path temp;
    bool sandbox = false;

    fs::path defaultInstallDir() const { return localAppData / L"Programs" / L"PortalLauncher"; }
};

// Resolves the folders (and swaps the sandbox hive in) once. False when a sandbox was asked for and could
// not be set up: the caller must stop.
bool initPlaces();
const Places& places();

// The lock that keeps the installer and PortalUpdate.exe to one at a time (one per sandbox in tests).
std::wstring installerMutexName();

}  // namespace installer
