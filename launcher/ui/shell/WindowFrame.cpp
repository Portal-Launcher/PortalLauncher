// SPDX-License-Identifier: GPL-3.0-only
#include "WindowFrame.h"

#include <QGuiApplication>
#include <QPlatformSurfaceEvent>
#include <QWindow>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>

// The one call needed from dwmapi.h, which cannot be included here: it pulls in uxtheme.h, and that needs the
// GDI headers the launcher is built without (NOGDI).
extern "C" __declspec(dllimport) HRESULT WINAPI DwmSetWindowAttribute(HWND hwnd, DWORD attribute, LPCVOID value, DWORD size);

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif
#endif

namespace Portal {

#ifdef Q_OS_WIN
namespace {

// With the title bar given to the interface, a maximized window's content
// covers its screen exactly when the taskbar is set to hide itself. Windows
// takes such a window for a full screen program and keeps the taskbar away
// from it. One pixel left to Windows on the taskbar's edge is enough to stay
// an ordinary maximized window.
void leaveHiddenTaskbarItsEdge(HWND hwnd, RECT& client)
{
    APPBARDATA state{};
    state.cbSize = sizeof(state);
    if (!(SHAppBarMessage(ABM_GETSTATE, &state) & ABS_AUTOHIDE))
        return;
    MONITORINFO screen{};
    screen.cbSize = sizeof(screen);
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &screen))
        return;
    const auto waitsAt = [&screen](UINT edge) {
        APPBARDATA bar{};
        bar.cbSize = sizeof(bar);
        bar.uEdge = edge;
        bar.rc = screen.rcMonitor;
        return SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &bar) != 0;
    };
    if (waitsAt(ABE_BOTTOM))
        client.bottom -= 1;
    else if (waitsAt(ABE_TOP))
        client.top += 1;
    else if (waitsAt(ABE_LEFT))
        client.left += 1;
    else if (waitsAt(ABE_RIGHT))
        client.right -= 1;
}

}  // namespace
#endif

WindowFrame::WindowFrame(QWindow* window, QObject* parent) : QObject(parent), m_window(window)
{
#ifdef Q_OS_WIN
    qApp->installNativeEventFilter(this);
    window->installEventFilter(this);
    m_active = true;
    if (window->handle())
        adopt();
#endif
}

WindowFrame::~WindowFrame()
{
#ifdef Q_OS_WIN
    qApp->removeNativeEventFilter(this);
#endif
}

bool WindowFrame::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_window && event->type() == QEvent::PlatformSurface) {
        const auto type = static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType();
        if (type == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
            m_hwnd = nullptr;
        else if (type == QPlatformSurfaceEvent::SurfaceCreated)
            adopt();
    }
    return QObject::eventFilter(watched, event);
}

void WindowFrame::adopt()
{
#ifdef Q_OS_WIN
    // Only ever called with the system window there, so winId() has nothing to make.
    if (!m_window || !m_window->handle())
        return;
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    m_hwnd = hwnd;
    // The frame is recalculated the next time Windows asks, so ask now.
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    paintBorder();
#endif
}

void WindowFrame::setBorderColor(const QColor& color, bool dark)
{
    m_border = color;
    m_dark = dark;
    m_hasBorder = true;
    paintBorder();
}

void WindowFrame::paintBorder()
{
#ifdef Q_OS_WIN
    if (!m_hwnd || !m_hasBorder)
        return;
    const HWND hwnd = static_cast<HWND>(m_hwnd);
    const BOOL useDark = m_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDark, sizeof(useDark));
    // Windows 11 only; older builds ignore attributes they do not know.
    // What RGB() makes, spelled out: the launcher is built without the GDI headers that define it.
    const COLORREF ref = static_cast<COLORREF>(m_border.red()) | (static_cast<COLORREF>(m_border.green()) << 8) |
                         (static_cast<COLORREF>(m_border.blue()) << 16);
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &ref, sizeof(ref));
    DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &ref, sizeof(ref));
#endif
}

bool WindowFrame::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    if (!m_hwnd || eventType != "windows_generic_MSG")
        return false;
    const MSG* msg = static_cast<MSG*>(message);
    const HWND hwnd = static_cast<HWND>(m_hwnd);
    if (msg->hwnd != hwnd)
        return false;
    switch (msg->message) {
        case WM_NCCALCSIZE: {
            if (!msg->wParam)
                return false;
            // Let Windows carve out the standard frame, then give the title
            // bar strip back to the client area. Left, right and bottom keep
            // their native resize borders.
            auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam);
            const LONG top = params->rgrc[0].top;
            const LRESULT ret = DefWindowProcW(hwnd, WM_NCCALCSIZE, msg->wParam, msg->lParam);
            if (ret != 0) {
                *result = ret;
                return true;
            }
            params->rgrc[0].top = top;
            if (IsZoomed(hwnd)) {
                // A maximized window hangs over the screen edge by its frame
                // thickness; pull the content back so nothing is cut off.
                const UINT dpi = GetDpiForWindow(hwnd);
                params->rgrc[0].top += GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                leaveHiddenTaskbarItsEdge(hwnd, params->rgrc[0]);
            }
            *result = 0;
            return true;
        }
        case WM_NCHITTEST: {
            const LRESULT hit = DefWindowProcW(hwnd, WM_NCHITTEST, msg->wParam, msg->lParam);
            if (hit != HTCLIENT) {
                *result = hit;
                return true;
            }
            if (IsZoomed(hwnd))
                return false;
            // The top edge has no native border any more, so make the first
            // few pixels of the client area behave like one.
            POINT point{ GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam) };
            ScreenToClient(hwnd, &point);
            const UINT dpi = GetDpiForWindow(hwnd);
            const int grip = GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
            if (point.y >= 0 && point.y < grip) {
                RECT client{};
                GetClientRect(hwnd, &client);
                if (point.x < grip * 2)
                    *result = HTTOPLEFT;
                else if (point.x >= client.right - grip * 2)
                    *result = HTTOPRIGHT;
                else
                    *result = HTTOP;
                return true;
            }
            return false;
        }
        default:
            return false;
    }
#else
    Q_UNUSED(eventType)
    Q_UNUSED(message)
    Q_UNUSED(result)
    return false;
#endif
}

}  // namespace Portal
