// SPDX-License-Identifier: GPL-3.0-only
// PortalUpdate.exe: applies the launcher's own update (tools/dev/INSTALLER.md, "In the launcher").
//
//   PortalUpdate.exe --apply <install>\.portal-update\<version> --pid <launcher pid> [--relaunch]
//   PortalUpdate.exe --recover <install>       finishes or undoes an apply that was cut off (the RunOnce entry)
//
// It ships in Portal's own files and is replaced with every release, so it moves its running file aside first:
// the engine then swaps the new PortalUpdate.exe in like any other file. It waits for the launcher to quit (up to a
// minute), then for anything else that holds the files it replaces (a game, as long as it takes), has the engine swap
// the staged files in (all or nothing), brings the registration up to date and, with --relaunch, opens Portal again
// and watches it come up: if it does not, the installer's "Portal didn't open" screen takes over (--not-opened).
// After a swap that was undone it opens the version that was there. Its window shows only when all that takes more
// than a second (update_window.h). The exit codes are the installer's (args.h); each run also leaves
// %LOCALAPPDATA%\PortalLauncher\result-<launcher pid>.json for the launcher (writeResult).
//
// Portal opened again meanwhile ends the wait: the update stays staged, and goes in when that Portal closes. With
// --relaunch that Portal is brought forward. One run at a time for each install (Turn): a newer one takes over from one
// that still waits, and waits for one that swaps.
//
// It takes the installer's lock only for the swap itself, so the installer is never shut out while a game runs. While
// files move, Windows is asked to wait before shutting down, and a RunOnce entry finishes the swap at the next sign-in
// should it be cut off anyway; a clean finish removes it.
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
#include <format>
#include <fstream>
#include <functional>
#include <thread>
#include <vector>

using namespace installer;

namespace {

struct Options {
    fs::path staging;
    fs::path recover;  // --recover: the install to settle, and nothing else
    DWORD pid = 0;
    bool relaunch = false;
    bool help = false;
    std::wstring error;
};

constexpr wchar_t kUsage[] =
    L"PortalUpdate.exe --apply <install>\\.portal-update\\<version> --pid <launcher pid> [--relaunch]\r\n"
    L"PortalUpdate.exe --recover <install>\r\n"
    L"\r\n"
    L"Exit codes: 0 done, 2 bad arguments, 3 stopped while waiting: cancelled, Portal opened again, a newer run took\r\n"
    L"over, or Windows is closing (the update stays staged), 4 the installer is at work, 7 Portal Launcher stayed open\r\n"
    L"for a minute, 8 a staged file did not match, 9 nothing is installed there, 13 it failed half way and was undone,\r\n"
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
        } else if (w == L"--recover") {
            std::wstring s = next();
            if (!s.empty())
                o.recover = fs::path(s).lexically_normal();
        } else if (w == L"--help" || w == L"-h" || w == L"/?") {
            o.help = true;
            return o;
        } else {
            // A later launcher may pass more: said in the log, never a reason to leave an update undone.
            logLine(L"ignored an unknown option: " + words[i]);
        }
    }
    if (!o.recover.empty()) {
        if (!o.recover.is_absolute())
            refuse(L"--recover takes the full path of the install.");
        return o;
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
// Returns where the running program is now: a copy that no swap touches.
fs::path stepAside(const fs::path& dir)
{
    fs::path self = selfPath();
    if (!pathWithin(self, dir) || pathWithin(self, dir / kEngineFolder))
        return self;
    wchar_t name[64];
    swprintf_s(name, L"PortalUpdate-%lu.exe", GetCurrentProcessId());
    for (const fs::path& to : { places().temp / name, dir / kEngineFolder / name }) {
        if (!MoveFileExW(self.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING))
            continue;
        if (!CopyFileW(to.c_str(), self.c_str(), TRUE))
            logLine(L"PortalUpdate.exe could not be put back: " + std::to_wstring(GetLastError()));
        return to;
    }
    logLine(L"PortalUpdate.exe could not step aside: " + std::to_wstring(GetLastError()));
    return self;
}

// The RunOnce entry that finishes a swap the power or a shutdown cut off, at the next sign-in. It runs a copy of this
// program kept in the install's own engine folder (`<install>\.portal-update\PortalUpdate-recover.exe`), which no
// swap replaces and no sweep removes while an update is cut off there (settleInstalls removes it once none is): never
// a file in %TEMP%. A folder only an administrator may change is settled from the machine's RunOnce, which runs
// as an administrator; the person's own RunOnce could not.
constexpr wchar_t kRunOnceKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce";
constexpr wchar_t kRecoverValue[] = L"PortalLauncherUpdateRecovery";

bool machineRecovery(const fs::path& dir)
{
    return adminOnlyPlace(dir) && runningElevated();
}

// The attempts the recovery entry has made, read from beside the copy (0 when none).
int recoveryAttempts(const fs::path& dir)
{
    std::ifstream in(recoveryCount(dir));
    int n = 0;
    return in >> n ? std::clamp(n, 0, 1000) : 0;
}

void armRecovery(const fs::path& program, const fs::path& dir, int attempts = 0)
{
    {
        std::ofstream out(recoveryCount(dir), std::ios::trunc);
        out << attempts;
    }
    fs::path copy = recoveryCopy(dir);
    if (!pathWithin(program, copy) && !CopyFileW(program.c_str(), copy.c_str(), FALSE)) {
        logLine(L"the recovery program could not be put in the engine's folder: " + std::to_wstring(GetLastError()));
        return;
    }
    std::wstring line = quoteArgument(copy.native()) + L" --recover " + quoteArgument(dir.native());
    bool written = false;
    if (machineRecovery(dir)) {
        HKEY key = nullptr;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, kRunOnceKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
            written = RegSetValueExW(key, kRecoverValue, 0, REG_SZ, reinterpret_cast<const BYTE*>(line.c_str()),
                                     static_cast<DWORD>((line.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
            RegCloseKey(key);
        }
    } else {
        written = RegKey::create(kRunOnceKey).setString(kRecoverValue, line);
    }
    if (!written)
        logLine(L"the recovery entry could not be written");
}

void disarmRecovery(const fs::path& dir)
{
    if (machineRecovery(dir))
        RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, kRunOnceKey, kRecoverValue);
    RegKey::removeValue(kRunOnceKey, kRecoverValue);
    removeRecoveryCopy(dir);  // fails, harmlessly, for the copy that is running: settleInstalls removes it later
}

// For the launcher, which can no longer read an exit code: %LOCALAPPDATA%\PortalLauncher\result-<launcher pid>.json,
// written whole and then renamed into place, so a reader never sees half of it (tools/dev/INSTALLER.md).
void writeResult(DWORD launcherPid, const std::wstring& version, int code, const std::string& error)
{
    // The launcher's contract: beside StartupGuard's startup.txt, taken only when pid and to match its hand-over and
    // finished comes after it (a reused pid cannot pass), then deleted. Fields are only ever added.
    if (!launcherPid)
        return;
    SYSTEMTIME t;
    GetSystemTime(&t);
    std::string finished = std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    json::Value v = json::Value::object();
    v.set("format", 1);
    v.set("pid", static_cast<int64_t>(launcherPid));
    v.set("to", narrow(version));
    v.set("exit", code);
    v.set("finished", finished);
    v.set("error", error);  // the engine's code, "" when it went through
    fs::path folder = places().localAppData / L"PortalLauncher";
    CreateDirectoryW(folder.c_str(), nullptr);
    fs::path file = folder / (L"result-" + std::to_wstring(launcherPid) + L".json");
    fs::path part = file;
    part += L".part";
    std::string text = v.dump();
    Handle h(CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    DWORD written = 0;
    bool ok = h && WriteFile(h.get(), text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size() &&
              FlushFileBuffers(h.get());
    h.reset();
    if (!ok || !MoveFileExW(part.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(part.c_str());
        logLine(L"the result could not be written");
    }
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
    // Each as CommandLineToArgvW reads it back, whatever Portal wrote: quotes and backslashes included.
    std::wstring line = L"--not-opened " + quoteArgument(widen(o.state));
    if (!o.code.empty())
        line += L" --code " + quoteArgument(widen(o.code));
    if (!o.doing.empty())
        line += L" --doing " + quoteArgument(widen(o.doing));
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

// One run at a time for each install, from here to its end. Portal opened and closed again while a run still waits (for
// a game, say) starts another one, and two that wait at once would each find the other holding PortalUpdate.exe. The
// newest knows which Portal closed last and whether it is to open again, so one that still waits steps back for it; one
// that is putting files in place already finishes, and the newest waits for that.
class Turn {
   public:
    explicit Turn(const fs::path& dir)
    {
        std::error_code ec;
        fs::path folder = fs::weakly_canonical(dir, ec);
        const std::wstring name = installerMutexName() + L".update." +
                                  std::to_wstring(std::hash<std::wstring>{}(lower(ec ? dir.native() : folder.native())));
        m_mutex = Handle(CreateMutexW(nullptr, FALSE, name.c_str()));
        m_shared = Handle(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(LONG), (name + L".newest").c_str()));
        if (m_shared)
            m_newest = static_cast<volatile LONG*>(MapViewOfFile(m_shared.get(), FILE_MAP_ALL_ACCESS, 0, 0, sizeof(LONG)));
        if (m_newest)
            InterlockedExchange(m_newest, static_cast<LONG>(GetCurrentProcessId()));
    }
    ~Turn()
    {
        if (m_held)
            ReleaseMutex(m_mutex.get());
        if (m_newest)
            UnmapViewOfFile(const_cast<LONG*>(m_newest));
    }
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;

    // No run came after this one (or Windows cannot tell: then the engine's own lock keeps them apart).
    bool newest() const { return !m_newest || InterlockedCompareExchange(m_newest, 0, 0) == static_cast<LONG>(GetCurrentProcessId()); }

    // Waits for the run before this one. False when a newer one came meanwhile: this one is not needed any more. After
    // five minutes it goes on without: one that hangs must not keep Portal from opening again, and the engine's lock
    // still guards the files. The mutex is the thread's that called this, which has to outlive its turn.
    bool take()
    {
        for (ULONGLONG until = GetTickCount64() + 5 * 60000; m_mutex && newest() && GetTickCount64() < until;) {
            const DWORD got = WaitForSingleObject(m_mutex.get(), 100);
            if (got == WAIT_OBJECT_0 || got == WAIT_ABANDONED)
                m_held = true;
            if (got != WAIT_TIMEOUT)
                break;
        }
        return newest();
    }

   private:
    Handle m_mutex, m_shared;
    volatile LONG* m_newest = nullptr;  // the process id of the run that started last
    bool m_held = false;
};

// Portal itself, running from this install: its own program, not a game's Java or a tool in the folder.
bool launcherOpen(const fs::path& dir)
{
    for (DWORD pid : portalProcesses(dir)) {
        Handle p(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
        wchar_t path[MAX_PATH * 4];
        DWORD n = MAX_PATH * 4;
        if (p && QueryFullProcessImageNameW(p.get(), 0, path, &n) &&
            lower(fs::path(std::wstring(path, n)).filename().native()) == kLauncherExe)
            return true;
    }
    return false;
}

// The update is in already: another run put it there, so nothing is staged and the install is that version.
bool alreadyIn(const fs::path& dir, const fs::path& staging)
{
    if (GetFileAttributesW((staging / L"stage.json").c_str()) != INVALID_FILE_ATTRIBUTES)
        return false;
    const std::string version = installedVersion(dir);
    return !version.empty() && compareVersions(version, narrow(staging.filename().native())) == 0;
}

// `done` runs on this thread once the window has closed, while the job may still be watching Portal start: the
// lock it holds is for the swap, not for that.
int apply(const Options& o, const fs::path& dir, const Turn& turn, HMONITOR monitor, ULONGLONG started, After& after, std::string& error)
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
    // Cancel was pressed, a newer run took over (Turn), or Windows is logging off or shutting down: that ends the game
    // this may wait for, and a swap begun then would be cut off half way.
    auto halted = [&stop, &turn] {
        if (!turn.newest() && stop.request_stop())
            logLine(L"a newer update run takes over");
        if (GetSystemMetrics(SM_SHUTTINGDOWN) != 0 && stop.request_stop())
            logLine(L"Windows is closing: the update waits for next time");
        return stop.stop_requested();
    };
    auto pause = [&halted](DWORD ms) {
        for (ULONGLONG until = GetTickCount64() + ms; GetTickCount64() < until && !halted();)
            Sleep(50);
    };

    int code = exitcode::ok;
    std::jthread job([&] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        // The launcher quits as it starts us. Until it has, and until the engine starts moving files, nothing is
        // touched and closing the window still stops it all.
        ULONGLONG until = GetTickCount64() + 60000;
        while (!waitForProcess(o.pid, 200) && !halted() && GetTickCount64() < until) {
        }
        std::expected<void, up::Error> r;
        if (!halted() && !waitForProcess(o.pid, 0))
            r = std::unexpected(makeError(up::codes::running, "Portal Launcher did not close.", true));
        bool openAgain = false;  // the wait ended because Portal is open again
        bool in = r && !halted() && alreadyIn(dir, o.staging);
        if (in)
            logLine(L"the update is in already");
        // Then whatever still holds Portal's files (a game's java.exe holds its agent jars): as long as it takes, since
        // it is the person's game. Closing the window leaves the update staged for next time.
        if (r && !in && !halted()) {
            std::vector<fs::path> files = filesToReplace(dir, o.staging);
            std::wstring said;
            // Portal opened again is not waited for: it would be asked to close for as long as it is used. It has the
            // update as ready, and starts this program again when it closes. A start that only hands something over or
            // answers in a terminal is gone within a few seconds.
            constexpr ULONGLONG kOpenAgain = 5000;
            ULONGLONG openSince = 0;
            while (!halted()) {
                if (launcherOpen(dir)) {
                    const ULONGLONG now = GetTickCount64();
                    if (!openSince)
                        openSince = now;
                    if (now - openSince >= kOpenAgain) {
                        openAgain = true;
                        r = std::unexpected(makeError(up::codes::cancelled, "Portal Launcher is open again. Nothing was changed."));
                        break;
                    }
                    pause(250);
                    continue;
                }
                openSince = 0;
                std::vector<Holder> held = holdersOf(files);
                // Another PortalUpdate.exe that holds this install's files waits for its turn, or for the run it started
                // as the person.
                std::erase_if(held, [](const Holder& x) { return x.exe == lower(std::wstring(kUpdateHelperExe)); });
                if (held.empty())
                    break;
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
        if (r && !in && halted())
            r = std::unexpected(makeError(up::codes::cancelled, "Stopped. Nothing was changed."));
        // The installer's lock, only now and only for the swap: while a game runs, the installer is free to open. A
        // mutex is its thread's, so this thread takes it and lets it go.
        Handle mutex;
        if (r && !in) {
            mutex = Handle(CreateMutexW(nullptr, FALSE, installerMutexName().c_str()));
            DWORD got = WAIT_TIMEOUT;
            for (ULONGLONG giveUpAt = GetTickCount64() + 60000;
                 mutex && got == WAIT_TIMEOUT && !halted() && GetTickCount64() < giveUpAt;)
                got = WaitForSingleObject(mutex.get(), 200);
            if (mutex && got != WAIT_OBJECT_0 && got != WAIT_ABANDONED) {
                logLine(L"the installer is at work");
                mutex.reset();
                r = std::unexpected(stop.stop_requested() ? makeError(up::codes::cancelled, "Stopped. Nothing was changed.")
                                                          : makeError(up::codes::busy, "The installer is at work on Portal.", true));
            }
        }
        // Asked again now that nobody else changes the install: the installer may have put this version in meanwhile.
        if (r && !in && alreadyIn(dir, o.staging)) {
            logLine(L"the update came in while this run waited");
            in = true;
        }
        if (r && !in && halted())
            r = std::unexpected(makeError(up::codes::cancelled, "Stopped. Nothing was changed."));
        if (r && !in) {
            fs::path running = stepAside(dir);
            armRecovery(running, dir);
            ui([&win] { win.swapping(true); });
            r = applyStaged(
                dir, o.staging,
                [h, &win](const up::Progress& p) {
                    up::Progress copy = p;
                    runOnWindow(h, [&win, copy] { win.progress(copy); });
                },
                stop.get_token());
            ui([&win] { win.swapping(false); });
            if (!cutOffUpdateIn(dir))
                disarmRecovery(dir);
        }
        if (mutex) {
            ReleaseMutex(mutex.get());
            mutex.reset();
        }
        if (!r) {
            logLine("apply: " + r.error().code + ": " + r.error().message +
                    (r.error().detail.empty() ? "" : " (" + r.error().detail + ")"));
            error = r.error().code;
        }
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
            // What runs from this install may have no window (an export from a terminal, a Portal that hangs as it
            // closes) or use another data folder. An open Portal only comes forward.
            if (openAgain && o.relaunch && !halted())
                launchPortal(dir);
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

    // --recover, from the RunOnce entry: an apply was cut off. Finish or undo it, and that is all.
    if (!o.recover.empty()) {
        settleInstalls(o.recover);
        constexpr int kRecoverTries = 3;
        if (!cutOffUpdateIn(o.recover)) {
            disarmRecovery(o.recover);
        } else if (int tried = recoveryAttempts(o.recover) + 1; tried < kRecoverTries) {
            armRecovery(selfPath(), o.recover, tried);  // Windows took the entry to run it: again at the next sign-in
        } else {
            // Not at every sign-in for ever: the installer and PortalUpdate settle it at their next start anyway.
            logLine(L"recovery: the update could not be settled in " + std::to_wstring(tried) + L" tries; it is left to the next start");
        }
        CoUninitialize();
        return cutOffUpdateIn(o.recover) ? exitcode::failed : exitcode::ok;
    }

    fs::path dir = o.staging.parent_path().parent_path();
    // Started elevated with UAC on (a Portal run as administrator): an elevated engine changes only an
    // administrator's folder, so for a per-user install the same command line runs again as the person.
    if (runningElevated() && !adminOnlyPlace(dir))
        if (std::optional<DWORD> code = runAsPerson()) {
            logLine(L"run as administrator: ran again as the person, exit " + std::to_wstring(*code));
            return static_cast<int>(*code);
        }
    // Where Portal's window was, before it goes: the notice comes up on that monitor.
    HMONITOR monitor = monitorOfProcess(o.pid);
    // Before the install is looked at: while the run before this one swaps files, Portal's own program can be missing.
    Turn turn(dir);
    if (!turn.take()) {
        logLine(L"a newer update run takes over");
        writeResult(o.pid, o.staging.filename().native(), exitcode::cancelled, std::string(up::codes::cancelled));
        CoUninitialize();
        return exitcode::cancelled;
    }
    // An earlier apply that was cut off first: until it is finished or undone, Portal's own program may be in the
    // engine's backup, and the install look absent.
    settleInstalls(dir);
    if (GetFileAttributesW((dir / kLauncherExe).c_str()) == INVALID_FILE_ATTRIBUTES) {
        logLine(L"no Portal Launcher in " + dir.native());
        writeResult(o.pid, o.staging.filename().native(), exitcode::notInstalled, "install.missing");
        return exitcode::notInstalled;
    }

    sweepLeftovers();
    After after;
    std::string error;
    int code = apply(o, dir, turn, monitor, started, after, error);
    logLine(L"exit " + std::to_wstring(code));
    writeResult(o.pid, o.staging.filename().native(), code, error);
    if (after.then == After::Then::Repair)
        startInstaller(dir, L"--repair");
    else if (after.then == After::Then::NotOpened)
        startInstaller(dir, notOpenedArgs(after.opened));
    CoUninitialize();
    return code;
}
