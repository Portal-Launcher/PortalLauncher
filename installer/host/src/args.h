// SPDX-License-Identifier: GPL-3.0-only
// The command line (tools/dev/INSTALLER.md, "The command line").
#pragma once

#include "util.h"

#include <string>
#include <vector>

namespace installer {

enum class Action {
    Default,  // install, update or modify, as the state of the PC says
    Repair,
    Uninstall,
    Cleanup,    // internal: --cleanup <file> --pid <pid>, removes a copy of the installer once its process is gone
    NotOpened,  // --not-opened [<state>] [--code <code>] [--doing <text>]: straight to "Portal didn't open" (PortalUpdate.exe)
    Help,
};

struct Args {
    Action action = Action::Default;
    bool quiet = false;
    std::string version;  // --version, empty for the newest
    fs::path dir;         // --dir
    fs::path target;      // --cleanup
    DWORD pid = 0;        // --pid
    bool relaunch = false;
    bool noStatistics = false;  // --no-statistics: a first install starts with play statistics off
    // --not-opened: what the start that did not come up said. Empty state: what startup.txt says.
    std::string openedState, openedCode, openedDoing;
    // Options this version does not know, kept for the log: the command line stays open to later ones.
    std::vector<std::wstring> ignored;
    std::wstring error;  // why the command line was refused, empty when it was fine
};

Args parseArgs(const wchar_t* commandLine);
const wchar_t* usage();

// Exit codes, for --quiet, and for PortalUpdate.exe (installer/apply). They are part of the interface: never
// renumber them.
namespace exitcode {
inline constexpr int ok = 0;
inline constexpr int failed = 1;  // anything not below
inline constexpr int badArguments = 2;
inline constexpr int cancelled = 3;
inline constexpr int busy = 4;     // another copy of the installer is at work
inline constexpr int offline = 5;  // the releases or the files could not be reached
inline constexpr int noSpace = 6;
inline constexpr int portalRunning = 7;    // Portal Launcher stayed open
inline constexpr int checksum = 8;         // a download did not match its fingerprint, even after retrying
inline constexpr int notInstalled = 9;     // --repair or --uninstall with nothing installed
inline constexpr int noSuchVersion = 10;   // --version names a release that does not exist
inline constexpr int folder = 11;          // the install folder cannot be used (not writable, a system folder)
inline constexpr int sandbox = 12;         // PORTAL_INSTALLER_SANDBOX was set but could not be set up
inline constexpr int rolledBack = 13;      // the swap failed half way and was undone: the version before is there, whole
inline constexpr int rollbackFailed = 14;  // the swap failed and could not be undone: a repair puts it right
}  // namespace exitcode

}  // namespace installer
