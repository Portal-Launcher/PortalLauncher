// SPDX-License-Identifier: GPL-3.0-only
// Stands in for portallauncher.exe in the tests: a top-level window nobody sees that closes on WM_CLOSE, as the
// launcher does. --stubborn ignores WM_CLOSE (so the quiet installer has to end it); --exit-after <ms> quits on its
// own. Each start is noted in fake-launcher.log, so a relaunch can be seen.
//
// Portal may be started through the desktop shell (when the installer runs as administrator), which gives it the
// shell's environment, not the test's. So it finds its files by walking up from its own folder: the nearest
// fake-launcher.log is its log, the nearest fake-launcher.mode says how this start behaves, and the nearest
// LocalAppData folder gets PortalLauncher\startup.txt, as Portal 2.1.2 and later write it (opened.h):
//
//   (no mode)  a hidden window and no startup.txt, as before 2.1.2
//   open       starting, then its window, then open
//   window     its window and no startup.txt (an older Portal that opens)
//   opening    the small PortalOpening window for 1.5 s, then its own window and open
//   stuck      starting, then stuck while "loading your instances"; ends 5 s later
//   crash      starting, then crashed with C0000005, and gone
//   vanish     gone at once, saying nothing
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shellapi.h>

#include <cstdlib>
#include <string>

namespace {

bool g_stubborn = false;
std::wstring g_state;  // startup.txt, or empty

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_CLOSE:
            if (!g_stubborn)
                DestroyWindow(hwnd);
            return 0;
        case WM_TIMER:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

std::wstring ownFolder()
{
    wchar_t path[2048];
    DWORD n = GetModuleFileNameW(nullptr, path, 2048);
    std::wstring s(path, n);
    return s.substr(0, s.find_last_of(L'\\'));
}

bool exists(const std::wstring& p)
{
    return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// The nearest `name` in this folder or one above it.
std::wstring findUp(const std::wstring& name)
{
    std::wstring dir = ownFolder();
    while (!dir.empty()) {
        if (exists(dir + L"\\" + name))
            return dir + L"\\" + name;
        size_t cut = dir.find_last_of(L'\\');
        if (cut == std::wstring::npos)
            break;
        dir.resize(cut);
    }
    return {};
}

std::string readSmall(const std::wstring& path)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return {};
    char buf[256];
    DWORD n = 0;
    ReadFile(f, buf, sizeof(buf), &n, nullptr);
    CloseHandle(f);
    std::string s(buf, n);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' '))
        s.pop_back();
    return s;
}

void append(const std::wstring& path, const std::string& line)
{
    HANDLE f = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return;
    DWORD written = 0;
    WriteFile(f, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    CloseHandle(f);
}

void note()
{
    wchar_t path[2048];
    DWORD n = GetEnvironmentVariableW(L"PORTAL_FAKE_LAUNCHER_LOG", path, 2048);
    std::wstring log = n && n < 2048 ? std::wstring(path, n) : findUp(L"fake-launcher.log");
    if (!log.empty())
        append(log, "started " + std::to_string(GetCurrentProcessId()) + "\n");
}

void writeState(const char* state, const char* doing, unsigned long code)
{
    if (g_state.empty())
        return;
    HANDLE f = CreateFileW(g_state.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return;
    char buf[300];
    int len = wsprintfA(buf, "%s\n%s\n%lu\n%08lX\n", state, doing, GetCurrentProcessId(), code);
    DWORD written = 0;
    WriteFile(f, buf, static_cast<DWORD>(len), &written, nullptr);
    CloseHandle(f);
}

HWND makeWindow(HINSTANCE instance, const wchar_t* cls, bool visible)
{
    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.lpszClassName = cls;
    RegisterClassW(&wc);
    // A visible window far off every screen: a real top-level window to find, that nobody sees.
    return visible ? CreateWindowExW(0, cls, L"Portal Launcher (test)", WS_OVERLAPPEDWINDOW | WS_VISIBLE, -30000, -30000, 320, 240, nullptr,
                                     nullptr, instance, nullptr)
                   : CreateWindowExW(WS_EX_TOOLWINDOW, cls, L"Portal Launcher (test)", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr,
                                     instance, nullptr);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR cmd, int)
{
    std::wstring line = cmd ? cmd : L"";
    // --hold <file>: a game in all but name (run as java.exe), keeping one of Portal's files open until it is ended.
    int argc = 0;
    if (wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i + 1 < argc; ++i)
            if (std::wstring(argv[i]) == L"--hold") {
                HANDLE f = CreateFileW(argv[i + 1], GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
                LocalFree(argv);
                if (f == INVALID_HANDLE_VALUE)
                    return 2;
                Sleep(INFINITE);
            }
        LocalFree(argv);
    }
    g_stubborn = line.find(L"--stubborn") != std::wstring::npos;
    UINT exitAfter = 0;
    if (size_t at = line.find(L"--exit-after "); at != std::wstring::npos)
        exitAfter = static_cast<UINT>(std::wcstoul(line.c_str() + at + 13, nullptr, 10));
    note();

    std::wstring modeFile = findUp(L"fake-launcher.mode");
    std::string mode = modeFile.empty() ? std::string() : readSmall(modeFile);
    if (!mode.empty()) {
        std::wstring local = findUp(L"LocalAppData");
        if (!local.empty()) {
            CreateDirectoryW((local + L"\\PortalLauncher").c_str(), nullptr);
            g_state = local + L"\\PortalLauncher\\startup.txt";
        }
    }
    if (mode == "vanish")
        return 0;
    if (mode == "crash") {
        writeState("starting", "loading your instances", 0);
        Sleep(300);
        writeState("crashed", "loading your instances", 0xC0000005);
        return 3;
    }
    if (mode == "open" || mode == "stuck" || mode == "opening")
        writeState("starting", "loading your instances", 0);
    if (mode == "opening") {
        HWND notice = makeWindow(instance, L"PortalOpening", true);
        Sleep(1500);
        DestroyWindow(notice);
    } else if (mode == "open") {
        Sleep(300);
    }

    bool visible = mode == "open" || mode == "window" || mode == "opening";
    HWND hwnd = makeWindow(instance, L"PortalFakeLauncher", visible);
    if (!hwnd)
        return 1;
    if (mode == "open" || mode == "opening")
        writeState("open", "loading your instances", 0);
    if (mode == "stuck") {
        Sleep(500);
        writeState("stuck", "loading your instances", 0);
        exitAfter = 5000;
    }
    if (exitAfter)
        SetTimer(hwnd, 1, exitAfter, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
        DispatchMessageW(&msg);
    return 0;
}
