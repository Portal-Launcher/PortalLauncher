// SPDX-License-Identifier: GPL-3.0-only
// Portal Launcher's processes: is it open, closing it, waiting for it, opening it again.
#pragma once

#include "util.h"

#include <vector>

namespace installer {

// Processes started from a program inside `dir` (this installer excepted).
std::vector<DWORD> portalProcesses(const fs::path& dir);
bool portalRunning(const fs::path& dir);

// Asks every window of Portal's processes to close, then waits up to `waitMs` for them to be gone. With
// `force`, what is still running after that is ended, as the full installer does.
bool closePortal(const fs::path& dir, DWORD waitMs, bool force);

// Waits for a process to end. True when it has (or never existed).
bool waitForProcess(DWORD pid, DWORD waitMs);

// Whether this process has an administrator's full rights (someone started the installer as administrator).
bool runningElevated();

// Starts Portal Launcher from `dir`, as the person, with its own folder as the working one. Never with raised
// rights: from an elevated process it goes through the desktop shell, which starts it with the shell's own token
// (a Portal started as administrator leaves files its normal starts cannot open). `args` such as L"--safe-mode".
bool launchPortal(const fs::path& dir, std::wstring_view args = {});

// Portal's own window is up: a visible top-level window of one of its processes. Not the small PortalOpening
// window 2.1.2 and later show while starting, and not a question it asks while starting.
bool portalWindowUp(const fs::path& dir);

// The monitor a process's window is on, or null when it shows none.
HMONITOR monitorOfProcess(DWORD pid);

}  // namespace installer
