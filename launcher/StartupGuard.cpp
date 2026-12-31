// SPDX-License-Identifier: GPL-3.0-only
#include "StartupGuard.h"

#include <cstring>

#if defined(_WIN32) && defined(_MSC_VER)
#define PORTAL_STARTUP_GUARD 1
#endif

#ifdef PORTAL_STARTUP_GUARD
// The window that says Portal is opening draws with GDI, which the launcher leaves out of windows.h elsewhere.
#ifdef NOGDI
#undef NOGDI
#endif
#include <windows.h>

#include <wingdi.h>
#include <dwmapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <string>
#include <thread>
#include <vector>
#endif

#include <QtGlobal>
#ifdef PORTAL_STARTUP_GUARD
#include "diag/CrashGuard.h"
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
void closing() {}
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
// The small window that says Portal is opening, while nothing else of Portal's is on the screen
std::atomic<HWND> g_opening{ nullptr };

std::wstring widen(const char* s)
{
    std::wstring out;
    for (; s && *s; ++s)
        out += static_cast<wchar_t>(static_cast<unsigned char>(*s));
    return out;
}

// state, what it was doing, process id
void writeState(const char* state, unsigned long code = 0, const char* more = "")
{
    if (g_stateFile.empty() || g_writing.exchange(true))
        return;
    HANDLE h = CreateFileW(g_stateFile.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        char buf[600];
        const int n = _snprintf_s(buf, sizeof buf, _TRUNCATE, "%s\n%s\n%lu\n%08lX\n%s\n", state, g_stage.load(), GetCurrentProcessId(), code, more);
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
    bool closing = false;  // its window is gone, and it is finishing its work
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
    std::string lines[5];
    int at = 0;
    for (size_t i = 0; i < n && at < 5; i++) {
        if (buf[i] == '\n')
            at++;
        else if (buf[i] != '\r')
            lines[at] += buf[i];
    }
    note.state = lines[0];
    note.stage = lines[1];
    note.pid = static_cast<DWORD>(strtoul(lines[2].c_str(), nullptr, 10));
    note.code = strtoul(lines[3].c_str(), nullptr, 16);
    note.closing = lines[4] == "closing";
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
            if (pid == l->pid && w != g_opening.load() && IsWindowVisible(w) && !IsIconic(w)) {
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

// ---- Opening: shown a moment after a start that has nothing on the screen yet, so a click on Portal is always answered.
// It runs on its own thread, so it keeps moving and stays where it was dragged even while Portal is busy, and it steps aside
// for anything else of Portal's (a question, the copy of old data) and is gone once Portal's own window is up.

constexpr DWORD kOpeningAfter = 700;
constexpr int kOpeningWidth = 400;
constexpr int kOpeningHeight = 128;

struct OpeningLook {
    UINT dpi = 96;
    HICON icon = nullptr;
    HFONT title = nullptr;
    HFONT line = nullptr;
    DWORD began = 0;
    bool motion = true;
};
OpeningLook g_look;  // the opening thread's own

int px(int v)
{
    return MulDiv(v, static_cast<int>(g_look.dpi), 96);
}

COLORREF hex(unsigned v)
{
    return RGB((v >> 16) & 255, (v >> 8) & 255, v & 255);
}

// What it is doing, as a line of its own: "loading your instances" reads "Loading your instances…"; the "its" that
// reads well after "busy" becomes "the".
std::wstring shownStage()
{
    std::wstring s = widen(g_stage.load());
    for (size_t p = 0; (p = s.find(L"its ", p)) != std::wstring::npos; p += 4)
        if (p == 0 || s[p - 1] == L' ')
            s.replace(p, 4, L"the ");
    if (!s.empty())
        s[0] = static_cast<wchar_t>(towupper(s[0]));
    return s + L"\u2026";
}

HICON exeIcon(int size)
{
    struct Find {
        int size;
        HICON icon;
    } find{ size, nullptr };
    EnumResourceNamesW(
        nullptr, RT_GROUP_ICON,
        [](HMODULE module, LPCWSTR, LPWSTR name, LONG_PTR data) -> BOOL {
            auto* f = reinterpret_cast<Find*>(data);
            f->icon = static_cast<HICON>(LoadImageW(module, name, IMAGE_ICON, f->size, f->size, LR_DEFAULTCOLOR));
            return FALSE;
        },
        reinterpret_cast<LONG_PTR>(&find));
    return find.icon;
}

void lookFor(HWND w)
{
    g_look.dpi = GetDpiForWindow(w);
    if (!g_look.dpi)
        g_look.dpi = 96;
    if (g_look.title)
        DeleteObject(g_look.title);
    if (g_look.line)
        DeleteObject(g_look.line);
    if (g_look.icon)
        DestroyIcon(g_look.icon);
    g_look.title = CreateFontW(-px(17), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_look.line = CreateFontW(-px(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_look.icon = exeIcon(px(48));
}

void fill(HDC dc, int l, int t, int r, int b, unsigned colour)
{
    const RECT box{ l, t, r, b };
    HBRUSH brush = CreateSolidBrush(hex(colour));
    FillRect(dc, &box, brush);
    DeleteObject(brush);
}

// Portal's own colours (Theme.qml): the surface, its rim, the accent, pale ink.
void paintOpening(HWND w, HDC dc)
{
    RECT all{};
    GetClientRect(w, &all);
    const int width = all.right, height = all.bottom;
    HDC m = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
    HGDIOBJ oldBitmap = SelectObject(m, bitmap);

    fill(m, 0, 0, width, height, 0x13101b);
    const int pad = px(24), iconSize = px(48);
    const int top = (height - iconSize) / 2 - px(3);
    if (g_look.icon)
        DrawIconEx(m, pad, top, g_look.icon, iconSize, iconSize, 0, nullptr, DI_NORMAL);

    SetBkMode(m, TRANSPARENT);
    const int textLeft = pad + iconSize + px(18), right = width - pad;
    HGDIOBJ oldFont = SelectObject(m, g_look.title);
    SetTextColor(m, hex(0xf4f1fa));
    RECT title{ textLeft, top - px(2), right, top + px(24) };
    DrawTextW(m, g_safe ? L"Portal Launcher \u00b7 safe mode" : L"Portal Launcher", -1, &title,
              DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(m, g_look.line);
    SetTextColor(m, hex(0xbdb3db));
    RECT line{ textLeft, top + px(25), right, top + px(45) };
    const std::wstring doing = shownStage();
    DrawTextW(m, doing.c_str(), -1, &line, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(m, oldFont);

    // A thin bar under the words: a run of the accent that sweeps across, or sits still when Windows is set to show less motion.
    const int barTop = top + iconSize - px(3), barBottom = barTop + px(3);
    fill(m, textLeft, barTop, right, barBottom, 0x241e33);
    const int span = right - textLeft, run = span / 3;
    int from = textLeft, to = textLeft + run;
    if (g_look.motion) {
        const double t = static_cast<double>((GetTickCount() - g_look.began) % 1500) / 1500.0;
        const double eased = t < 0.5 ? 2 * t * t : 1 - std::pow(-2 * t + 2, 2) / 2;
        const int at = textLeft - run + static_cast<int>(eased * (span + run));
        from = std::max(textLeft, at);
        to = std::min(right, at + run);
    }
    if (to > from)
        fill(m, from, barTop, to, barBottom, 0xb46cff);

    BitBlt(dc, 0, 0, width, height, m, 0, 0, SRCCOPY);
    SelectObject(m, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(m);
}

// Anything else of Portal's up on the screen: a question, the copy of old data, its own window.
bool otherWindowUp(HWND self)
{
    struct Look {
        DWORD pid;
        HWND self;
        bool seen;
    } look{ GetCurrentProcessId(), self, false };
    EnumWindows(
        [](HWND w, LPARAM data) -> BOOL {
            auto* l = reinterpret_cast<Look*>(data);
            DWORD pid = 0;
            GetWindowThreadProcessId(w, &pid);
            if (pid == l->pid && w != l->self && IsWindowVisible(w)) {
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

LRESULT CALLBACK openingProc(HWND w, UINT message, WPARAM wp, LPARAM lp)
{
    switch (message) {
        case WM_NCHITTEST:
            return HTCAPTION;  // it can be dragged out of the way
        case WM_NCLBUTTONDBLCLK:
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(w, &ps);
            paintOpening(w, dc);
            EndPaint(w, &ps);
            return 0;
        }
        case WM_TIMER: {
            if (g_settled) {
                DestroyWindow(w);
                return 0;
            }
            static int ticks = 0;
            if (ticks++ % 8 == 0) {
                const bool step = otherWindowUp(w);
                if (step && IsWindowVisible(w))
                    ShowWindow(w, SW_HIDE);
                else if (!step && !IsWindowVisible(w))
                    ShowWindow(w, SW_SHOWNA);
            }
            if (IsWindowVisible(w))
                InvalidateRect(w, nullptr, FALSE);
            return 0;
        }
        case WM_DPICHANGED: {
            lookFor(w);
            const RECT* suggested = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(w, nullptr, suggested->left, suggested->top, suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_CLOSE:
            return 0;  // it goes when Portal's own window is up
        case WM_APP:
            DestroyWindow(w);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(w, message, wp, lp);
}

void opening()
{
    if (!g_settledEvent || WaitForSingleObject(g_settledEvent, kOpeningAfter) == WAIT_OBJECT_0 || g_settled)
        return;
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW kind{};
    kind.cbSize = sizeof kind;
    kind.lpfnWndProc = openingProc;
    kind.hInstance = instance;
    kind.hCursor = LoadCursorW(nullptr, IDC_APPSTARTING);
    kind.hIcon = exeIcon(GetSystemMetrics(SM_CXICON));
    kind.hIconSm = exeIcon(GetSystemMetrics(SM_CXSMICON));
    kind.lpszClassName = L"PortalOpening";
    if (!RegisterClassExW(&kind))
        return;

    // On the screen that was clicked on
    POINT cursor{};
    GetCursorPos(&cursor);
    MONITORINFO screen{};
    screen.cbSize = sizeof screen;
    GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &screen);
    HWND w = CreateWindowExW(WS_EX_APPWINDOW, kind.lpszClassName, kTitle, WS_POPUP, screen.rcWork.left, screen.rcWork.top, 1, 1, nullptr,
                             nullptr, instance, nullptr);
    if (!w)
        return;
    lookFor(w);
    const int width = px(kOpeningWidth), height = px(kOpeningHeight);
    const int x = screen.rcWork.left + (screen.rcWork.right - screen.rcWork.left - width) / 2;
    const int y = screen.rcWork.top + (screen.rcWork.bottom - screen.rcWork.top - height) / 2;
    SetWindowPos(w, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    // Windows 11: round corners and a rim in Portal's colour (ignored where it is not there)
    const DWORD corner = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(w, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof corner);
    const COLORREF rim = hex(0x2d2640);
    DwmSetWindowAttribute(w, 34 /* DWMWA_BORDER_COLOR */, &rim, sizeof rim);

    BOOL motion = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &motion, 0);
    g_look.motion = motion != FALSE;
    g_look.began = GetTickCount();
    g_opening = w;
    if (g_settled) {
        g_opening = nullptr;
        DestroyWindow(w);
        return;
    }
    if (!otherWindowUp(w))
        ShowWindow(w, SW_SHOW);
    SetTimer(w, 1, g_look.motion ? 16 : 250, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_opening = nullptr;
}

#ifdef LAUNCHER_UI_DRIVER
// A lab build run by a script (UiDriver): nobody is there to answer a question.
bool scripted()
{
    return GetEnvironmentVariableW(L"PORTAL_UI_SCRIPT", nullptr, 0) > 1;
}
#endif

int ask(const std::wstring& text, UINT buttons)
{
#ifdef LAUNCHER_UI_DRIVER
    // It is written down instead, and the run goes on: keep waiting, open the usual way, leave other Portals alone.
    if (scripted()) {
        fwprintf(stderr, L"startup question, answered by itself: %ls\n", text.c_str());
        fflush(stderr);
        const UINT kind = buttons & MB_TYPEMASK;
        return kind == MB_YESNOCANCEL ? IDYES : kind == MB_YESNO ? IDNO : IDOK;
    }
#endif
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

// A window of another Portal that its own thread answers for: one of Qt's, the one on the screen first. Never the small
// one that says Portal is opening, which has a thread of its own and answers for a Portal that hangs.
HWND windowOf(const std::vector<DWORD>& pids)
{
    struct Look {
        const std::vector<DWORD>& pids;
        HWND any;
        HWND shown;
    } look{ pids, nullptr, nullptr };
    EnumWindows(
        [](HWND w, LPARAM data) -> BOOL {
            auto* l = reinterpret_cast<Look*>(data);
            DWORD pid = 0;
            GetWindowThreadProcessId(w, &pid);
            wchar_t kind[64] = {};
            if (std::find(l->pids.begin(), l->pids.end(), pid) == l->pids.end() || !GetClassNameW(w, kind, 64) || wcsncmp(kind, L"Qt", 2) != 0)
                return TRUE;
            if (!l->any)
                l->any = w;
            if (!IsWindowVisible(w))
                return TRUE;
            l->shown = w;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&look));
    return look.shown ? look.shown : look.any;
}

bool answers(HWND w)
{
    DWORD_PTR ignored = 0;
    return SendMessageTimeoutW(w, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 500, &ignored) != 0;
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
    // The ways out the crash report catches on its own (an uncaught exception, a pure call, qFatal) come here too.
    CrashGuard::setLastWord([](unsigned long code) {
        if (!g_settled)
            crashedWhileStarting(code);
    });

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

namespace {
// Once a second or so has passed with nothing on the screen.
void showOpening()
{
    if (g_settledEvent)
        return;
    g_settledEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_settledEvent)
        std::thread(opening).detach();
}
}  // namespace

void primary()
{
    if (g_primary.exchange(true) || g_settled)
        return;
    writeState("starting");
    showOpening();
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
    if (HWND w = g_opening.load())
        PostMessageW(w, WM_APP, 0, 0);
    if (g_primary)
        writeState("open");
}

namespace {
HandOver endOthers(const std::vector<DWORD>& others)
{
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
}  // namespace

void closing()
{
    settled();
    if (g_primary)
        writeState("open", 0, "closing");
}

HandOver handOverFailed()
{
    // One that is closing finishes what it was doing to the player's files, and then this start is the launcher.
    for (int i = 0; i < 120; i++) {
        const Note note = readState();
        const std::vector<DWORD> running = otherPortals();
        if (!note.closing || std::find(running.begin(), running.end(), note.pid) == running.end())
            break;
        if (i == 0)
            showOpening();
        Sleep(500);
    }
    if (const Note note = readState(); note.closing && alive(note.pid)) {
        if (ask(L"Portal Launcher is still closing. It may be finishing work on your files, or it may be stuck.\n\n"
                L"End it and start Portal Launcher again?",
                MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            return HandOver::Quit;
        return endOthers(otherPortals());
    }
    // The other one may only be slow to answer (starting, or busy with a big pack): once its window answers, it does what
    // it was asked to as well, and all there is to do here is to bring it forward.
    showOpening();
    for (const ULONGLONG until = GetTickCount64() + 10000; GetTickCount64() < until;) {
        const std::vector<DWORD> running = otherPortals();
        if (running.empty())
            return HandOver::StartHere;
        if (const HWND w = windowOf(running); w && answers(w)) {
            if (IsWindowVisible(w)) {
                if (IsIconic(w))
                    ShowWindowAsync(w, SW_RESTORE);
                SetForegroundWindow(w);
            }
            return HandOver::Quit;
        }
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
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return HandOver::Quit;
    return endOthers(others);
}

#endif

}  // namespace StartupGuard
