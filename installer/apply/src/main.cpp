// SPDX-License-Identifier: GPL-3.0-only
// PortalUpdate.exe: applies the launcher's own update (tools/dev/INSTALLER.md, "In the launcher").
//
//   PortalUpdate.exe --apply <install>\.portal-update\<version> --pid <launcher pid> [--relaunch]
//
// It ships in Portal's own files and is replaced with every release, so it moves its running file aside first:
// the engine then swaps the new PortalUpdate.exe in like any other file. It waits for the launcher to quit (up to a
// minute), then for anything else that holds the files it replaces (a game, as long as it takes), has the engine swap
// the staged files in (all or nothing), brings the registration up to date and, with --relaunch, opens Portal again
// and watches it come up: if it does not, the installer's "Portal didn't open" screen takes over (--not-opened).
// After a swap that was undone it opens the version that was there. Its window shows only when all that takes more
// than a second (update_window.h). The exit codes are the installer's (args.h).
#include "args.h"
#include "holders.h"
#include "json.h"
#include "opened.h"
#include "operations.h"
#include "places.h"
#include "processes.h"
#include "registration.h"
#include "update_window.h"
#include "worker.h"

#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <thread>
#include <vector>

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
    L"Exit codes: 0 done, 2 bad arguments, 3 cancelled while waiting (the update stays staged), 4 the installer is\r\n"
    L"at work, 7 Portal Launcher stayed open for a minute, 8 a staged file did not match, 9 nothing is installed\r\n"
    L"there, 13 it failed half way and was undone, 14 it failed and could not be undone (the installer's repair puts\r\n"
    L"it right), 1 anything else.\r\n";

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

// What PortalUpdate starts once it has let go of the installer's lock: the installer, which takes that lock itself.
// With NotOpened, `opened` is what the watch saw.
struct After {
    enum class Then { Nothing, Repair, NotOpened } then = Then::Nothing;
    Opened opened;
};

// --not-opened <state> [--code <code>] [--doing "<what Portal was doing>"], as the installer reads it.
std::wstring notOpenedArgs(const Opened& o)
{
    std::wstring line = L"--not-opened " + widen(o.state);
    if (!o.code.empty())
        line += L" --code " + widen(o.code);
    std::wstring doing = widen(o.doing);
    std::erase(doing, L'"');  // Portal's own words; a quote would end the argument
    if (!doing.empty())
        line += L" --doing \"" + doing + L"\"";
    return line;
}

// The installer in the install folder, as the person: its repair after a swap that could not be undone, or its
// "Portal didn't open" screen after a start that did not come up.
void startInstaller(const fs::path& dir, const std::wstring& args)
{
    fs::path installer = dir / kInstallerExe;
    if (GetFileAttributesW(installer.c_str()) == INVALID_FILE_ATTRIBUTES)
        return;
    std::wstring line = L"\"" + installer.native() + L"\" " + args;
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(installer.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi)) {
        AllowSetForegroundWindow(pi.dwProcessId);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        logLine(L"started the installer: " + args);
    }
}

// The install's files the swap replaces or removes: what must not be held open when it starts.
std::vector<fs::path> filesToReplace(const fs::path& dir, const fs::path& staging)
{
    std::vector<fs::path> out;
    std::error_code ec;
    fs::path files = staging / L"files";
    for (fs::recursive_directory_iterator it(files, fs::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec))
            continue;
        fs::path target = dir / it->path().lexically_relative(files);
        if (GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES)
            out.push_back(std::move(target));
    }
    if (std::optional<std::string> text = readSmallFile(staging / L"stage.json", 64u << 20))
        if (std::optional<json::Value> doc = json::parse(*text))
            if (const json::Value& remove = (*doc)["remove"]; remove.isArray())
                for (const json::Value& v : remove.items()) {
                    if (!v.isString() || v.str().empty())
                        continue;
                    fs::path target = dir / pathFromUtf8(v.str());
                    if (GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES)
                        out.push_back(std::move(target));
                }
    return out;
}

// `done` runs on this thread once the window has closed, while the job may still be watching Portal start: the
// lock it holds is for the swap, not for that.
int apply(const Options& o, const fs::path& dir, HMONITOR monitor, ULONGLONG started, After& after, const std::function<void()>& done)
{
    Words words = Words::load(o.staging / L"apply-words.json");
    UpdateNotice win;
    ULONGLONG spent = GetTickCount64() - started;
    // Shown only when the update takes over a second, counted from when the launcher started us.
    win.create(monitor, o.staging.filename().native(), words, spent >= 1000 ? 1 : static_cast<UINT>(1000 - spent));
    HWND h = win.hwnd();
    std::stop_source stop;
    win.onCancel([&stop] { stop.request_stop(); });
    // To the window's thread; without a window (it could not be made), here, where it only ends the loop.
    auto ui = [h](std::function<void()> fn) {
        if (h)
            runOnWindow(h, std::move(fn));
        else
            fn();
    };
    auto pause = [&stop](DWORD ms) {
        for (ULONGLONG until = GetTickCount64() + ms; GetTickCount64() < until && !stop.stop_requested();)
            Sleep(50);
    };

    int code = exitcode::ok;
    std::jthread job([&] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        // The launcher quits as it starts us. Until it has, and until the engine starts moving files, nothing is
        // touched and closing the window still stops it all.
        ULONGLONG until = GetTickCount64() + 60000;
        while (!waitForProcess(o.pid, 200) && !stop.stop_requested() && GetTickCount64() < until) {
        }
        std::expected<void, up::Error> r;
        if (!stop.stop_requested() && !waitForProcess(o.pid, 0))
            r = std::unexpected(makeError(up::codes::running, "Portal Launcher did not close.", true));
        // Then whatever still holds Portal's files (a game's java.exe holds its agent jars): as long as it takes, since
        // it is the person's game. Closing the window leaves the update staged for next time.
        if (r && !stop.stop_requested()) {
            std::vector<fs::path> files = filesToReplace(dir, o.staging);
            std::wstring said;
            for (std::vector<Holder> held = holdersOf(files); !held.empty() && !stop.stop_requested(); held = holdersOf(files)) {
                auto game = std::find_if(held.begin(), held.end(), [](const Holder& x) { return x.game(); });
                const Holder& first = game != held.end() ? *game : held.front();
                // Minecraft for a game, else the program's own name, else "another program" (DESIGN.md).
                std::wstring name = game != held.end()           ? words.say("holder.minecraft")
                                    : !first.description.empty() ? first.description
                                                                 : words.say("holder.other");
                if (name != said) {
                    logLine(L"waiting for " + (first.exe.empty() ? std::wstring(L"a program") : first.exe) +
                            L" to let go of Portal's files");
                    said = name;
                    ui([&win, name] { win.waitingFor(name); });
                }
                pause(1500);
            }
        }
        if (r && stop.stop_requested())
            r = std::unexpected(makeError(up::codes::cancelled, "Stopped. Nothing was changed."));
        if (r)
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
        // The launcher's words are the only file of the staging folder that is not the engine's: once the engine
        // has let go of the update, they go too, and the folders with them when nothing else is left there.
        if (GetFileAttributesW((o.staging / L"stage.json").c_str()) == INVALID_FILE_ATTRIBUTES) {
            DeleteFileW((o.staging / L"apply-words.json").c_str());
            if (RemoveDirectoryW(o.staging.c_str()))
                RemoveDirectoryW(o.staging.parent_path().c_str());
        }

        if (code == exitcode::ok && o.relaunch) {
            // The new version, watched as the installer watches it: if it does not come up, the installer's
            // "Portal didn't open" screen takes over, so the hand-off never ends in silence. The window goes once
            // Portal's is up, or after three seconds (Portal shows its own while it starts); the watch goes on.
            OpenWatch watch;
            watch.begin(dir);
            bool launched = launchPortal(dir);
            ui([&win, dir] {
                win.show(UpdateNotice::Stage::Opening);
                win.closeWhen([dir] { return portalWindowUp(dir); }, 3000);
            });
            std::optional<Opened> opened;
            while (launched && !(opened = watch.poll()))
                Sleep(150);
            if (!opened || opened->state != "open") {
                logLine("the new version did not open: " + (opened ? opened->state : std::string("not started")));
                after.then = After::Then::NotOpened;
                after.opened = opened ? *opened : Opened{ "crashed", {}, {} };
            }
        } else if (code == exitcode::ok || code == exitcode::cancelled) {
            ui([&win] { win.close(); });
        } else if (code == exitcode::rollbackFailed) {
            after.then = After::Then::Repair;
            ui([&win] {
                win.show(UpdateNotice::Stage::Broken);
                win.closeWhen(nullptr, 3000);
            });
        } else {
            // Undone, or stopped before anything moved: the version that was there is whole. Back to it.
            if (o.relaunch)
                launchPortal(dir);
            bool relaunch = o.relaunch;
            ui([&win, relaunch] {
                win.show(relaunch ? UpdateNotice::Stage::RolledBack : UpdateNotice::Stage::Unchanged);
                win.closeWhen(nullptr, 3000);
            });
        }
        CoUninitialize();
    });
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    done();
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
    // Started elevated with UAC on (a Portal run as administrator): an elevated engine changes only an
    // administrator's folder, so for a per-user install the same command line runs again as the person.
    if (runningElevated() && !adminOnlyPlace(dir))
        if (std::optional<DWORD> code = runAsPerson()) {
            logLine(L"run as administrator: ran again as the person, exit " + std::to_wstring(*code));
            return static_cast<int>(*code);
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
    After after;
    int code = apply(o, dir, monitor, started, after, [&mutex] {
        if (mutex)
            ReleaseMutex(mutex.get());
    });
    logLine(L"exit " + std::to_wstring(code));
    if (after.then == After::Then::Repair)
        startInstaller(dir, L"--repair");
    else if (after.then == After::Then::NotOpened)
        startInstaller(dir, notOpenedArgs(after.opened));
    CoUninitialize();
    return code;
}
