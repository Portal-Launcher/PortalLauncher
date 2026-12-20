// SPDX-License-Identifier: GPL-3.0-only
#include "frame.h"

#include "system_info.h"

#include <dwmapi.h>

#include <algorithm>

namespace installer {

namespace {

// From dwmapi.h, spelled out so an older SDK builds too.
constexpr DWORD kDwmUseImmersiveDarkMode = 20;
constexpr DWORD kDwmUseImmersiveDarkModeOld = 19;
constexpr DWORD kDwmWindowCornerPreference = 33;
constexpr int kCornerRound = 2;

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
    // Round corners on Windows 11; Windows 10 keeps square ones.
    int corner = kCornerRound;
    DwmSetWindowAttribute(hwnd, kDwmWindowCornerPreference, &corner, sizeof(corner));
    // One pixel of frame keeps the system shadow (and Windows 11's border) on a window that draws no frame
    // of its own. No Mica: the page is opaque to every edge (installer/ui/DESIGN.md), so a translucent
    // backdrop would only show for the moment before it, and then jump to the page's colour.
    MARGINS shadow{ 0, 0, 0, 1 };
    DwmExtendFrameIntoClientArea(hwnd, &shadow);
}

RECT placeCentered(int dipW, int dipH, int minW, int minH)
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
    const RECT& work = mi.rcWork;
    // A small screen (or a large scale) gets a smaller window, down to what the page lays out in.
    int workW = MulDiv(work.right - work.left, 96, static_cast<int>(dpiX)) - 16;
    int workH = MulDiv(work.bottom - work.top, 96, static_cast<int>(dpiX)) - 16;
    dipW = std::max(std::min(dipW, workW), minW ? minW : dipW);
    dipH = std::max(std::min(dipH, workH), minH ? minH : dipH);
    int w = MulDiv(dipW, static_cast<int>(dpiX), 96);
    int h = MulDiv(dipH, static_cast<int>(dpiX), 96);
    int x = work.left + ((work.right - work.left) - w) / 2;
    int y = work.top + ((work.bottom - work.top) - h) / 2;
    return RECT{ x, y, x + w, y + h };
}

void paintBackdrop(HWND hwnd, HDC dc, bool dark)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    HBRUSH brush = CreateSolidBrush(backdropColor(dark));
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
}

}  // namespace installer
