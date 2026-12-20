// SPDX-License-Identifier: GPL-3.0-only
// Stands in for portallauncher.exe in the tests: a top-level window nobody sees that closes on WM_CLOSE, as
// the launcher does. --stubborn ignores WM_CLOSE (so the quiet installer has to end it); --exit-after <ms>
// quits on its own. Each start is noted in the file PORTAL_FAKE_LAUNCHER_LOG names, so a relaunch can be seen.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdlib>
#include <string>

namespace {

bool g_stubborn = false;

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

void note()
{
    wchar_t path[2048];
    DWORD n = GetEnvironmentVariableW(L"PORTAL_FAKE_LAUNCHER_LOG", path, 2048);
    if (n == 0 || n >= 2048)
        return;
    HANDLE f =
        CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return;
    std::string line = "started " + std::to_string(GetCurrentProcessId()) + "\n";
    DWORD written = 0;
    WriteFile(f, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    CloseHandle(f);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR cmd, int)
{
    std::wstring line = cmd ? cmd : L"";
    g_stubborn = line.find(L"--stubborn") != std::wstring::npos;
    UINT exitAfter = 0;
    if (size_t at = line.find(L"--exit-after "); at != std::wstring::npos)
        exitAfter = static_cast<UINT>(std::wcstoul(line.c_str() + at + 13, nullptr, 10));
    note();

    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.lpszClassName = L"PortalFakeLauncher";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"Portal Launcher (test)", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr,
                                instance, nullptr);
    if (!hwnd)
        return 1;
    if (exitAfter)
        SetTimer(hwnd, 1, exitAfter, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
        DispatchMessageW(&msg);
    return 0;
}
