// SPDX-License-Identifier: GPL-3.0-only
// Portal Launcher's processes: is it open, closing it, waiting for it, opening it again.
#pragma once

#include "util.h"

#include <optional>
#include <vector>

namespace installer {

// Processes started from a program inside `dir` (this installer excepted).
std::vector<DWORD> portalProcesses(const fs::path& dir);
bool portalRunning(const fs::path& dir);

// Asks every window of Portal's processes to close, then waits up to `waitMs` for them to be gone. Never ends one:
// false when Portal is still open after that.
bool closePortal(const fs::path& dir, DWORD waitMs);

// Waits for a process to end. True when it has (or never existed).
bool waitForProcess(DWORD pid, DWORD waitMs);

// Whether this process has an administrator's full rights (someone started the installer as administrator).
bool runningElevated();

// Elevated with UAC on: starts this program again, its command line and environment unchanged, as the person (the
// desktop shell's token), waits for it and gives its exit code. Nothing when that cannot be: UAC off (the person's
// programs have these rights anyway), no shell, a shell that is elevated too, or no Secondary Logon service.
std::optional<DWORD> runAsPerson();

// Opens a web address (or a file) with the person's rights: through the desktop shell when this process is elevated,
// so the browser never runs as administrator.
bool openAsPerson(const std::wstring& target);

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
