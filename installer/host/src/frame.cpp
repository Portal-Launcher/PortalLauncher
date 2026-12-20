// SPDX-License-Identifier: GPL-3.0-only
#include "frame.h"

#include "system_info.h"

#include <dwmapi.h>

namespace installer {

namespace {

// From dwmapi.h, spelled out so an older SDK builds too.
constexpr DWORD kDwmUseImmersiveDarkMode = 20;
constexpr DWORD kDwmUseImmersiveDarkModeOld = 19;
constexpr DWORD kDwmWindowCornerPreference = 33;
constexpr DWORD kDwmSystemBackdropType = 38;
constexpr DWORD kDwmMicaEffect = 1029;
constexpr int kCornerRound = 2;
constexpr int kBackdropMainWindow = 2;

}  // namespace

DWORD windowsBuild()
{
    static DWORD build = [] {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        auto fn = ntdll ? reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion"))) : nullptr;
        OSVERSIONINFOW v{ sizeof(v) };
        return fn && fn(&v) == 0 ? v.dwBuildNumber : 0ul;
    }();
    return build;
}

bool hasMica()
{
    return windowsBuild() >= 22000;
}

void applyFrame(HWND hwnd, bool dark)
{
    BOOL d = dark ? TRUE : FALSE;
    if (FAILED(DwmSetWindowAttribute(hwnd, kDwmUseImmersiveDarkMode, &d, sizeof(d))))
        DwmSetWindowAttribute(hwnd, kDwmUseImmersiveDarkModeOld, &d, sizeof(d));
    if (hasMica()) {
        int corner = kCornerRound;
        DwmSetWindowAttribute(hwnd, kDwmWindowCornerPreference, &corner, sizeof(corner));
        // The whole window is glass, so the backdrop shows wherever the client paints nothing.
        MARGINS all{ -1, -1, -1, -1 };
        DwmExtendFrameIntoClientArea(hwnd, &all);
        if (windowsBuild() >= 22621) {
            int backdrop = kBackdropMainWindow;
            DwmSetWindowAttribute(hwnd, kDwmSystemBackdropType, &backdrop, sizeof(backdrop));
        } else {
            BOOL mica = TRUE;
            DwmSetWindowAttribute(hwnd, kDwmMicaEffect, &mica, sizeof(mica));
        }
    } else {
        // One pixel of frame keeps the system shadow on a window that draws no frame of its own.
        MARGINS shadow{ 0, 0, 0, 1 };
        DwmExtendFrameIntoClientArea(hwnd, &shadow);
    }
}

RECT placeCentered(int dipW, int dipH)
{
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    UINT dpiX = 96, dpiY = 96;
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static HMODULE shcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto fn = shcore ? reinterpret_cast<GetDpiForMonitorFn>(reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor"))) : nullptr;
    if (!fn || FAILED(fn(mon, 0, &dpiX, &dpiY)))
        dpiX = GetDpiForSystem();
    int w = MulDiv(dipW, static_cast<int>(dpiX), 96);
    int h = MulDiv(dipH, static_cast<int>(dpiX), 96);
    const RECT& work = mi.rcWork;
    int x = work.left + ((work.right - work.left) - w) / 2;
    int y = work.top + ((work.bottom - work.top) - h) / 2;
    return RECT{ x, y, x + w, y + h };
}

void paintBackdrop(HWND hwnd, HDC dc, bool dark)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    if (hasMica()) {
        FillRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        return;
    }
    HBRUSH brush = CreateSolidBrush(backdropColor(dark));
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
}

}  // namespace installer
