// SPDX-License-Identifier: GPL-3.0-only
// PortalUpdate.exe: applies the launcher's own update (tools/dev/INSTALLER.md, "In the launcher").
//
//   PortalUpdate.exe --apply <install>\.portal-update\<version> --pid <launcher pid> [--relaunch]
//
// It ships in Portal's own files and is replaced with every release, so it moves its running file aside first:
// the engine then swaps the new PortalUpdate.exe in like any other file. It waits for the launcher to quit, has the
// engine swap the staged files in (all or nothing), brings the registration up to date and, with --relaunch, opens
// Portal again: the new version, or the one that was there when the swap was undone. Its window shows only when all
// that takes more than a second (update_window.h). The exit codes are the installer's (args.h).
#include "args.h"
#include "operations.h"
#include "places.h"
#include "processes.h"
#include "registration.h"
#include "update_window.h"
#include "worker.h"

#include <shellapi.h>

#include <atomic>
#include <thread>

using namespace installer;

namespace {

struct Options {
    fs::path staging;
    DWORD pid = 0;
    bool relaunch = false;
    bool help = false;
    std::wstring error;
};

constexpr wchar_t kUsage[] =
    L"PortalUpdate.exe --apply <install>\\.portal-update\\<version> --pid <launcher pid> [--relaunch]\r\n"
    L"\r\n"
    L"Exit codes: 0 done, 2 bad arguments, 3 cancelled while waiting, 4 the installer is at work, 7 Portal Launcher\r\n"
    L"stayed open, 8 a staged file did not match, 9 nothing is installed there, 13 it failed half way and was undone,\r\n"
    L"14 it failed and could not be undone (the installer's repair puts it right), 1 anything else.\r\n";

Options parse(const wchar_t* commandLine)
{
    Options o;
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(commandLine, &argc);
    if (!argv) {
        o.error = L"The command line could not be read.";
        return o;
    }
    std::vector<std::wstring> words(argv + 1, argv + argc);
    LocalFree(argv);
    auto refuse = [&](std::wstring why) {
        if (o.error.empty())
            o.error = std::move(why);
    };
    for (size_t i = 0; i < words.size(); ++i) {
        std::wstring w = lower(words[i]);
        auto next = [&]() -> std::wstring { return i + 1 < words.size() ? words[++i] : std::wstring(); };
        if (w == L"--apply") {
            std::wstring s = next();
            if (!s.empty())
                o.staging = fs::path(s).lexically_normal();
        } else if (w == L"--pid") {
            std::wstring p = next();
            wchar_t* end = nullptr;
            unsigned long v = wcstoul(p.c_str(), &end, 10);
            if (p.empty() || !end || *end || v == 0)
                refuse(L"--pid takes a process id.");
            o.pid = static_cast<DWORD>(v);
        } else if (w == L"--relaunch") {
            o.relaunch = true;
        } else if (w == L"--help" || w == L"-h" || w == L"/?") {
            o.help = true;
            return o;
        } else {
            refuse(L"Unknown option: " + words[i]);
        }
    }
    if (o.staging.empty() || !o.staging.is_absolute())
        refuse(L"--apply takes the full path of the folder the update was fetched to.");
    else if (lower(o.staging.parent_path().filename().native()) != lower(std::wstring(kEngineFolder)))
        refuse(L"--apply takes a folder in the install's .portal-update folder.");
    if (!o.pid)
        refuse(L"--pid takes the process id of the launcher to wait for.");
    return o;
}

void tellConsole(const std::wstring& text)
{
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    DWORD written = 0;
    std::wstring line = L"\r\n" + text + L"\r\n";
    WriteConsoleW(GetStdHandle(STD_ERROR_HANDLE), line.c_str(), static_cast<DWORD>(line.size()), &written, nullptr);
    FreeConsole();
}

// This program is one of the files it swaps. A running program cannot be replaced or deleted, but it can be
// renamed on its own drive: it moves itself out of the way (to the temp folder, or the engine's own folder when
// that is another drive) and puts a copy back, so the install is whole until the engine swaps the new one in.
// sweepLeftovers removes the moved one the next time either program runs.
void stepAside(const fs::path& dir)
{
    fs::path self = selfPath();
    if (!pathWithin(self, dir) || pathWithin(self, dir / kEngineFolder))
        return;
    wchar_t name[64];
    swprintf_s(name, L"PortalUpdate-%lu.exe", GetCurrentProcessId());
    for (const fs::path& to : { places().temp / name, dir / kEngineFolder / name }) {
        if (!MoveFileExW(self.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING))
            continue;
        if (!CopyFileW(to.c_str(), self.c_str(), TRUE))
            logLine(L"PortalUpdate.exe could not be put back: " + std::to_wstring(GetLastError()));
        return;
    }
    logLine(L"PortalUpdate.exe could not step aside: " + std::to_wstring(GetLastError()));
}

// After a swap that could not be undone, the installer's repair is the way back: it checks every file.
void startRepair(const fs::path& dir)
{
    fs::path installer = dir / kInstallerExe;
    if (GetFileAttributesW(installer.c_str()) == INVALID_FILE_ATTRIBUTES)
        return;
    std::wstring line = L"\"" + installer.native() + L"\" --repair";
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(installer.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi)) {
        AllowSetForegroundWindow(pi.dwProcessId);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

int apply(const Options& o, const fs::path& dir, HMONITOR monitor, ULONGLONG started)
{
    UpdateWindow win;
    ULONGLONG spent = GetTickCount64() - started;
    // Shown only when the update takes over a second, counted from when the launcher started us.
    win.create(monitor, o.staging.filename().native(), spent >= 1000 ? 1 : static_cast<UINT>(1000 - spent));
    HWND h = win.hwnd();
    std::stop_source stop;
    win.onCancel([&stop] { stop.request_stop(); });

    int code = exitcode::ok;
    std::jthread job([&, h] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        // The launcher quits as it starts us. Until it has, and until the engine starts moving files, nothing is
        // touched and closing the window still stops it all.
        ULONGLONG until = GetTickCount64() + 60000;
        while (!waitForProcess(o.pid, 200) && !stop.stop_requested() && GetTickCount64() < until) {
        }
        std::expected<void, up::Error> r;
        if (stop.stop_requested())
            r = std::unexpected(makeError(up::codes::cancelled, "Stopped. Nothing was changed."));
        else if (!waitForProcess(o.pid, 0))
            r = std::unexpected(makeError(up::codes::running, "Portal Launcher did not close.", true));
        else
            r = applyStaged(
                dir, o.staging,
                [h, &win](const up::Progress& p) {
                    up::Progress copy = p;
                    runOnWindow(h, [&win, copy] { win.progress(copy); });
                },
                stop.get_token());
        if (!r)
            logLine("apply: " + r.error().code + ": " + r.error().message +
                    (r.error().detail.empty() ? "" : " (" + r.error().detail + ")"));
        code = r ? exitcode::ok : exitCodeFor(r.error());
        auto outcome = [&, code] {
            if (code == exitcode::ok) {
                if (!o.relaunch)
                    return win.close();
                launchPortal(dir);
                win.show(UpdateWindow::Stage::Opening);
                return win.closeWhen([dir] { return portalWindowUp(dir); }, 3000);
            }
            if (code == exitcode::cancelled)
                return win.close();
            if (code == exitcode::rollbackFailed) {
                startRepair(dir);
                win.show(UpdateWindow::Stage::Broken);
                return win.closeWhen(nullptr, 3000);
            }
            // Undone, or stopped before anything moved: the version that was there is whole. Back to it.
            if (o.relaunch)
                launchPortal(dir);
            win.show(o.relaunch ? UpdateWindow::Stage::RolledBack : UpdateWindow::Stage::Unchanged);
            win.closeWhen(nullptr, 3000);
        };
        // Without a window (it could not be made), the outcome is acted on here and the loop is told to end.
        if (h)
            runOnWindow(h, outcome);
        else
            outcome();
        CoUninitialize();
    });
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    job.join();
    return code;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    ULONGLONG started = GetTickCount64();
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);
    logInit(L"PortalUpdate.log");
    Options o = parse(GetCommandLineW());
    if (o.help) {
        tellConsole(kUsage);
        return exitcode::ok;
    }
    if (!o.error.empty()) {
        logLine(L"bad arguments: " + o.error);
        tellConsole(o.error + L"\r\n\r\n" + kUsage);
        return exitcode::badArguments;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (!initPlaces())
        return exitcode::sandbox;
    logLine(L"started: " + std::wstring(GetCommandLineW()));

    fs::path dir = o.staging.parent_path().parent_path();
    if (GetFileAttributesW((dir / kLauncherExe).c_str()) == INVALID_FILE_ATTRIBUTES) {
        logLine(L"no Portal Launcher in " + dir.native());
        return exitcode::notInstalled;
    }
    // Where Portal's window was, before it goes: the notice comes up on that monitor.
    HMONITOR monitor = monitorOfProcess(o.pid);

    // One at a time with the installer, which may be at work on the same folder.
    Handle mutex(CreateMutexW(nullptr, FALSE, installerMutexName().c_str()));
    if (mutex && WaitForSingleObject(mutex.get(), 60000) == WAIT_TIMEOUT) {
        logLine(L"the installer is at work");
        return exitcode::busy;
    }
    stepAside(dir);
    sweepLeftovers();
    int code = apply(o, dir, monitor, started);
    logLine(L"exit " + std::to_wstring(code));
    if (mutex)
        ReleaseMutex(mutex.get());
    CoUninitialize();
    return code;
}
