// SPDX-License-Identifier: GPL-3.0-only
// The command line (tools/dev/INSTALLER.md, "The command line").
#pragma once

#include "util.h"

#include <string>

namespace installer {

enum class Action {
    Default,  // install, update or modify, as the state of the PC says
    Repair,
    Uninstall,
    Apply,    // --apply <staging> --pid <pid> [--relaunch]
    Cleanup,  // internal: --cleanup <file> --pid <pid>, removes a copy of the installer once its process is gone
    Help,
};

struct Args {
    Action action = Action::Default;
    bool quiet = false;
    std::string version;  // --version, empty for the newest
    fs::path dir;         // --dir
    fs::path staging;     // --apply
    fs::path target;      // --cleanup
    DWORD pid = 0;        // --pid
    bool relaunch = false;
    std::wstring error;  // why the command line was refused, empty when it was fine
};

Args parseArgs(const wchar_t* commandLine);
const wchar_t* usage();

// Exit codes, for --quiet and --apply. They are part of the interface: never renumber them.
namespace exitcode {
inline constexpr int ok = 0;
inline constexpr int failed = 1;  // anything not below
inline constexpr int badArguments = 2;
inline constexpr int cancelled = 3;
inline constexpr int busy = 4;     // another copy of the installer is at work
inline constexpr int offline = 5;  // the releases or the files could not be reached
inline constexpr int noSpace = 6;
inline constexpr int portalRunning = 7;   // Portal Launcher stayed open
inline constexpr int checksum = 8;        // a download did not match its fingerprint, even after retrying
inline constexpr int notInstalled = 9;    // --repair or --uninstall with nothing installed
inline constexpr int noSuchVersion = 10;  // --version names a release that does not exist
inline constexpr int folder = 11;         // the install folder cannot be used (not writable, a system folder)
inline constexpr int sandbox = 12;        // PORTAL_INSTALLER_SANDBOX was set but could not be set up
}  // namespace exitcode

}  // namespace installer
