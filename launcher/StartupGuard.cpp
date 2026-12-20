// SPDX-License-Identifier: GPL-3.0-only
#include "StartupGuard.h"

#include <cstring>

#if defined(_WIN32) && defined(_MSC_VER)
#define PORTAL_STARTUP_GUARD 1
#endif

#ifdef PORTAL_STARTUP_GUARD
#include <windows.h>

#include <tlhelp32.h>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <thread>
#include <vector>
#endif

#include <QtGlobal>
#ifdef PORTAL_STARTUP_GUARD
#include <QtCore/qtenvironmentvariables.h>
#endif

namespace StartupGuard {

namespace {
bool g_safe = false;
}

bool safeMode()
{
    return g_safe;
}

#ifndef PORTAL_STARTUP_GUARD

void begin(int argc, char** argv)
{
    for (int i = 1; i < argc; i++)
        if (std::strcmp(argv[i], "--safe-mode") == 0)
            g_safe = true;
}
void primary() {}
void stage(const char*) {}
void settled() {}
HandOver handOverFailed()
{
    return HandOver::Quit;
}

#else

namespace {

const wchar_t* const kTitle = L"Portal Launcher";

std::wstring g_stateFile;    // %LOCALAPPDATA%\PortalLauncher\startup.txt
std::wstring g_exe;          // this program
std::wstring g_args;         // what it was started with, after the program's name
std::atomic<const char*> g_stage{ "starting up" };
std::atomic<bool> g_settled{ false };
std::atomic<bool> g_primary{ false };
HANDLE g_settledEvent = nullptr;
// Only one thread at a time writes the note; a crash on another thread gives up on it rather than wait.
std::atomic<bool> g_writing{ false };

std::wstring widen(const char* s)
{
    std::wstring out;
    for (; s && *s; ++s)
        out += static_cast<wchar_t>(static_cast<unsigned char>(*s));
    return out;
}

// state, what it was doing, process id
void writeState(const char* state, unsigned long code = 0)
{
    if (g_stateFile.empty() || g_writing.exchange(true))
        return;
    HANDLE h = CreateFileW(g_stateFile.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        char buf[600];
        const int n = _snprintf_s(buf, sizeof buf, _TRUNCATE, "%s\n%s\n%lu\n%08lX\n", state, g_stage.load(), GetCurrentProcessId(), code);
        DWORD written = 0;
        if (n > 0)
            WriteFile(h, buf, static_cast<DWORD>(n), &written, nullptr);
        CloseHandle(h);
    }
    g_writing = false;
}

struct Note {
    std::string state, stage;
    DWORD pid = 0;
    unsigned long code = 0;
};

Note readState()
{
    Note note;
    FILE* f = nullptr;
    if (_wfopen_s(&f, g_stateFile.c_str(), L"rb") != 0 || !f)
        return note;
    char buf[600] = {};
    const size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    std::string lines[4];
    int at = 0;
    for (size_t i = 0; i < n && at < 4; i++) {
        if (buf[i] == '\n')
            at++;
        else if (buf[i] != '\r')
            lines[at] += buf[i];
    }
    note.state = lines[0];
    note.stage = lines[1];
    note.pid = static_cast<DWORD>(strtoul(lines[2].c_str(), nullptr, 10));
    note.code = strtoul(lines[3].c_str(), nullptr, 16);
    return note;
}

std::wstring imageOf(DWORD pid)
{
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p)
        return {};
    wchar_t path[MAX_PATH * 2];
    DWORD size = MAX_PATH * 2;
    std::wstring out;
    if (QueryFullProcessImageNameW(p, 0, path, &size))
        out.assign(path, size);
    CloseHandle(p);
    return out;
}

// Other running copies of this same program, for this user's session.
std::vector<DWORD> otherPortals()
{
    std::vector<DWORD> found;
    const DWORD self = GetCurrentProcessId();
    DWORD session = 0;
    ProcessIdToSessionId(self, &session);
    const wchar_t* name = wcsrchr(g_exe.c_str(), L'\\');
    name = name ? name + 1 : g_exe.c_str();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return found;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    for (BOOL ok = Process32FirstW(snap, &entry); ok; ok = Process32NextW(snap, &entry)) {
        if (entry.th32ProcessID == self || _wcsicmp(entry.szExeFile, name) != 0)
            continue;
        DWORD theirs = 0;
        if (!ProcessIdToSessionId(entry.th32ProcessID, &theirs) || theirs != session)
            continue;
        if (_wcsicmp(imageOf(entry.th32ProcessID).c_str(), g_exe.c_str()) == 0)
            found.push_back(entry.th32ProcessID);
    }
    CloseHandle(snap);
    return found;
}

bool hasVisibleWindow()
{
    struct Look {
        DWORD pid;
        bool seen;
    } look{ GetCurrentProcessId(), false };
    EnumWindows(
        [](HWND w, LPARAM data) -> BOOL {
            auto* l = reinterpret_cast<Look*>(data);
            DWORD pid = 0;
            GetWindowThreadProcessId(w, &pid);
            if (pid == l->pid && IsWindowVisible(w) && !IsIconic(w)) {
                RECT r{};
                if (GetWindowRect(w, &r) && r.right - r.left > 40 && r.bottom - r.top > 40) {
                    l->seen = true;
                    return FALSE;
                }
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&look));
    return look.seen;
}

int ask(const std::wstring& text, UINT buttons)
{
    return MessageBoxW(nullptr, text.c_str(), kTitle, buttons | MB_TOPMOST | MB_SETFOREGROUND | MB_TASKMODAL);
}

bool startAgain(const wchar_t* extra)
{
    std::wstring line = L"\"" + g_exe + L"\"";
    if (extra && *extra)
        line += std::wstring(L" ") + extra;
    if (!g_args.empty())
        line += L" " + g_args;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buf(line.begin(), line.end());
    buf.push_back(0);
    if (!CreateProcessW(g_exe.c_str(), buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
        return false;
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

std::wstring logsPlace()
{
    return L"%APPDATA%\\PortalLauncher\\logs";
}

// A crash before the window is up: noted, and the user is not left with nothing.
void crashedWhileStarting(unsigned long code)
{
    static std::atomic<bool> once{ false };
    if (once.exchange(true))
        return;
    writeState("crashed", code);
    if (!g_safe) {
        // The next start sees the note and offers safe mode.
        if (startAgain(L"--after-crash"))
            return;
    }
    wchar_t text[900];
    _snwprintf_s(text, _TRUNCATE,
                 L"Portal Launcher stopped while it was opening%s, while %s (error %08lX).\n\n"
                 L"What it was doing is written down in %s. Send those files to help@tinsley.dev and we will get you in.",
                 g_safe ? L" in safe mode" : L"", widen(g_stage.load()).c_str(), code, logsPlace().c_str());
    ask(text, MB_OK | MB_ICONERROR);
}

// What was set before begin(), the crash report: every crash is handed on to it, so it is written as well.
LPTOP_LEVEL_EXCEPTION_FILTER g_previousFilter = nullptr;
void (*g_previousAbort)(int) = SIG_DFL;

LONG WINAPI onCrash(EXCEPTION_POINTERS* info)
{
    if (!g_settled)
        crashedWhileStarting(info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionCode : 0);
    return g_previousFilter ? g_previousFilter(info) : EXCEPTION_CONTINUE_SEARCH;
}

void onAbort(int sig)
{
    if (!g_settled)
        crashedWhileStarting(0xAB0127ul);
    if (g_previousAbort != SIG_DFL && g_previousAbort != SIG_IGN && g_previousAbort != SIG_ERR && g_previousAbort != onAbort)
        g_previousAbort(sig);
    std::signal(SIGABRT, SIG_DFL);
    std::abort();
}

void watch()
{
    DWORD wait = 25000;
    for (;;) {
        if (WaitForSingleObject(g_settledEvent, wait) == WAIT_OBJECT_0 || g_settled)
            return;
        // Something of Portal's is on the screen (a question, the copy of old data): it is not stuck, it is waiting.
        if (hasVisibleWindow()) {
            wait = 5000;
            continue;
        }
        wchar_t text[900];
        _snwprintf_s(text, _TRUNCATE,
                     L"Portal Launcher is taking longer than usual to open. It is busy %s.\n\n"
                     L"Keep waiting?\n\n"
                     L"Yes: keep waiting.\n"
                     L"No: close it and open it again in safe mode, which draws more simply and leaves out friends, play statistics "
                     L"and Discord for that start.\n"
                     L"Cancel: close Portal Launcher.",
                     widen(g_stage.load()).c_str());
        const int answer = ask(text, MB_YESNOCANCEL | MB_ICONINFORMATION | MB_DEFBUTTON1);
        if (g_settled)
            return;
        if (answer == IDNO) {
            writeState("stuck");
            if (startAgain(L"--safe-mode"))
                TerminateProcess(GetCurrentProcess(), 3);
        } else if (answer == IDCANCEL) {
            writeState("stuck");
            TerminateProcess(GetCurrentProcess(), 3);
        }
        wait = 60000;
    }
}

bool alive(DWORD pid)
{
    HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!p)
        return false;
    const bool running = WaitForSingleObject(p, 0) == WAIT_TIMEOUT;
    CloseHandle(p);
    return running;
}

}  // namespace

void begin(int argc, char** argv)
{
    bool afterCrash = false;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--safe-mode") == 0)
            g_safe = true;
        if (std::strcmp(argv[i], "--after-crash") == 0)
            afterCrash = true;
    }

    wchar_t path[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH * 2);
    g_exe.assign(path, n);
    // The arguments as given, without the program's name, to start the same way again. The two of our own are left out.
    {
        std::wstring line = GetCommandLineW();
        size_t at = 0;
        if (!line.empty() && line[0] == L'"') {
            at = line.find(L'"', 1);
            at = at == std::wstring::npos ? line.size() : at + 1;
        } else {
            at = line.find(L' ');
            at = at == std::wstring::npos ? line.size() : at;
        }
        std::wstring rest = line.substr(at);
        for (const wchar_t* own : { L"--safe-mode", L"--after-crash" }) {
            for (size_t p; (p = rest.find(own)) != std::wstring::npos;)
                rest.erase(p, wcslen(own));
        }
        const size_t first = rest.find_first_not_of(L' ');
        g_args = first == std::wstring::npos ? std::wstring() : rest.substr(first);
    }

    wchar_t local[MAX_PATH];
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) {
        std::wstring dir = std::wstring(local) + L"\\PortalLauncher";
        CreateDirectoryW(dir.c_str(), nullptr);
        g_stateFile = dir + L"\\startup.txt";
    }

    g_previousFilter = SetUnhandledExceptionFilter(onCrash);
    g_previousAbort = std::signal(SIGABRT, onAbort);

    // How the last start went. Not asked when another Portal is running: this start only hands over to it.
    if (!g_safe && !g_stateFile.empty()) {
        Note last = readState();
        if (afterCrash && last.pid && alive(last.pid)) {
            // the one that crashed is still going down
            HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, last.pid);
            if (p) {
                WaitForSingleObject(p, 5000);
                CloseHandle(p);
            }
        }
        const bool failed = last.state == "starting" || last.state == "crashed" || last.state == "stuck";
        if (failed && !(last.pid && alive(last.pid)) && otherPortals().empty()) {
            wchar_t text[900];
            const std::wstring where = widen(last.stage.empty() ? "starting up" : last.stage.c_str());
            if (last.state == "crashed")
                _snwprintf_s(text, _TRUNCATE,
                             L"Portal Launcher stopped while it was opening last time, while %s (error %08lX).\n\n"
                             L"Open it in safe mode? Safe mode draws more simply and leaves out friends, play statistics and "
                             L"Discord for this start, so you can get back in.\n\n"
                             L"Yes: open in safe mode.\nNo: try the usual way.",
                             where.c_str(), last.code);
            else
                _snwprintf_s(text, _TRUNCATE,
                             L"Portal Launcher did not open last time. It got as far as %s.\n\n"
                             L"Open it in safe mode? Safe mode draws more simply and leaves out friends, play statistics and "
                             L"Discord for this start, so you can get back in.\n\n"
                             L"Yes: open in safe mode.\nNo: try the usual way.",
                             where.c_str());
            if (ask(text, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON1) == IDYES)
                g_safe = true;
        }
    }

    if (g_safe) {
        // Windows' own software renderer (WARP) through Direct3D 11: slower, but it works without a graphics driver.
        qputenv("QSG_RHI_BACKEND", "d3d11");
        qputenv("QSG_RHI_PREFER_SOFTWARE_RENDERER", "1");
    }
}

void primary()
{
    if (g_primary.exchange(true) || g_settled)
        return;
    writeState("starting");
    g_settledEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_settledEvent)
        std::thread(watch).detach();
}

void stage(const char* what)
{
    g_stage = what;
    if (g_primary && !g_settled)
        writeState("starting");
}

void settled()
{
    if (g_settled.exchange(true))
        return;
    if (g_settledEvent)
        SetEvent(g_settledEvent);
    if (g_primary)
        writeState("open");
}

HandOver handOverFailed()
{
    // The other one may only be slow to answer (busy starting): give it a few more seconds.
    for (int i = 0; i < 6; i++) {
        if (otherPortals().empty())
            return HandOver::StartHere;
        Sleep(500);
    }
    const std::vector<DWORD> others = otherPortals();
    if (others.empty())
        return HandOver::StartHere;

    // Still opening: its own watch asks the user soon, if it is stuck. Nothing to add from here.
    const Note note = readState();
    for (DWORD pid : others)
        if (pid == note.pid && note.state == "starting")
            return HandOver::Quit;

    if (ask(L"Portal Launcher is already open, but it is not answering.\n\n"
            L"End it and start Portal Launcher again?",
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON1) != IDYES)
        return HandOver::Quit;
    for (DWORD pid : others) {
        HANDLE p = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        if (!p)
            continue;
        TerminateProcess(p, 3);
        WaitForSingleObject(p, 5000);
        CloseHandle(p);
    }
    return HandOver::StartHere;
}

#endif

}  // namespace StartupGuard
