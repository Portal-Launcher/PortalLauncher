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

// Starts Portal Launcher from `dir`, as the person (never raised) and with its own folder as the working one.
bool launchPortal(const fs::path& dir);

}  // namespace installer
