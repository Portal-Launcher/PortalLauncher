// SPDX-License-Identifier: GPL-3.0-only
// The window itself: frame, backdrop, size, theme, moving, closing.
#include "host.h"

#include "frame.h"
#include "places.h"
#include "processes.h"
#include "resource.h"

namespace installer {

namespace {

// The page is laid out for this size, in device-independent pixels, and down to the smaller one on a small
// screen (installer/ui/README.md).
constexpr int kWidth = 800, kHeight = 520, kMinWidth = 640, kMinHeight = 440;
constexpr UINT_PTR kRunningTimer = 1, kProgressTimer = 2, kOpenedTimer = 3, kPageTimer = 4;
// How long the page has to say it is ready. The page is built into this program and never changes; a WebView2 years
// from now might not run it, and the person still gets Portal installed: the native window takes over.
constexpr UINT kPageReadyMs = 10000;

ULONGLONG processStartTick()
{
    FILETIME created, exited, kernel, user, now;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return GetTickCount64();
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER c{ { created.dwLowDateTime, created.dwHighDateTime } }, n{ { now.dwLowDateTime, now.dwHighDateTime } };
    ULONGLONG ago = (n.QuadPart - c.QuadPart) / 10000;
    return GetTickCount64() - ago;
}

// The resize frame Windows keeps on the left, right and bottom of a sizable window: invisible on Windows 10 and
// 11 (it is where the shadow is), so the window looks as wide as its client while its edges still resize it.
SIZE resizeFrame(UINT dpi)
{
    int pad = GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
    return SIZE{ GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + pad, GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + pad };
}

constexpr DWORD kHostStyle = kFrameStyle | WS_THICKFRAME;

}  // namespace

Host::Host(const Args& args, Mode mode, std::optional<Installed> installed) : m_args(args), m_mode(mode), m_installed(std::move(installed))
{
    m_startedAt = processStartTick();
    // The page unpacks while the window and WebView2 start.
    m_packReady = std::async(std::launch::async, [this] { return m_pack.load(); }).share();
    // The audio service can take a moment to answer, so it is asked now, well before the page says hello.
    m_sounds = std::async(std::launch::async, [] {
                   HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                   bool on = soundsOn();
                   if (SUCCEEDED(com))
                       CoUninitialize();
                   return on;
               }).share();

    UpdateSettings settings = readUpdateSettings();
    m_choices.autoUpdate = settings.autoUpdate;
    m_choices.statistics = readStatisticsChoice() && !args.noStatistics;
    m_prereleases = settings.channel == "beta";
    if (!args.dir.empty())
        m_choices.dir = args.dir;
    else if (m_installed)
        m_choices.dir = m_installed->dir;
    else
        m_choices.dir = places().defaultInstallDir();
    if (m_installed) {
        m_choices.startMenu = hasStartMenuShortcut();
        m_choices.desktopShortcut = hasDesktopShortcut();
    }
}

Host::~Host()
{
    m_stop.request_stop();
    if (m_hwnd) {
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
        DestroyWindow(m_hwnd);
    }
}

bool Host::create()
{
    mark(L"window asked for");
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = &Host::proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP));
    wc.hIconSm = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                               GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kHostWindowClass;
    if (!RegisterClassExW(&wc))
        return false;

    m_look = readSystemLook(nullptr);
    RECT r = placeCentered(kWidth, kHeight, kMinWidth, kMinHeight);
    m_hwnd = CreateWindowExW(0, kHostWindowClass, L"Portal Launcher Installer", kHostStyle, r.left, r.top, r.right - r.left,
                             r.bottom - r.top, nullptr, nullptr, wc.hInstance, this);
    if (!m_hwnd)
        return false;
    mark(L"window made");
    m_look = readSystemLook(m_hwnd);
    applyFrame(m_hwnd, m_look.dark);
    // The page's size is the client's: the invisible resize frame goes round it, on its own monitor's scale.
    SIZE f = resizeFrame(GetDpiForWindow(m_hwnd));
    SetWindowPos(m_hwnd, nullptr, r.left - f.cx, r.top, (r.right - r.left) + 2 * f.cx, (r.bottom - r.top) + f.cy,
                 SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(m_hwnd, SW_SHOWNORMAL);
    UpdateWindow(m_hwnd);
    mark(L"backdrop painted");
    // Only now the browser: creating its environment holds this thread until the browser process is up (a third
    // of a second on a slow machine), and the window is to be there before that.
    startWebView();
    if (m_env && !m_controllerAsked)
        createController();
    SetTimer(m_hwnd, kRunningTimer, 1500, nullptr);
    SetTimer(m_hwnd, kPageTimer, m_webViewFailed ? 0 : kPageReadyMs, nullptr);
    return true;
}

void Host::fallBack(const wchar_t* why)
{
    if (m_fellBack || !m_hwnd)
        return;
    logLine(std::wstring(why) + L": the native window takes over");
    m_fellBack = true;
    m_closing = true;
    ShowWindow(m_hwnd, SW_HIDE);
    shutdownWebView();
    DestroyWindow(m_hwnd);
}

int Host::run()
{
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return m_exitCode;
}

void Host::layout()
{
    if (!m_controller)
        return;
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    m_controller->put_Bounds(rc);
}

void Host::lookChanged()
{
    SystemLook look = readSystemLook(m_hwnd);
    bool frame = look.dark != m_look.dark;
    m_look = look;
    if (frame)
        applyFrame(m_hwnd, m_look.dark);
    InvalidateRect(m_hwnd, nullptr, FALSE);
    if (m_pageReady) {
        json::Value msg = systemJson();
        msg.set("type", "system");
        send(msg);
    }
}

void Host::bringForward()
{
    if (IsIconic(m_hwnd))
        ShowWindow(m_hwnd, SW_RESTORE);
    if (!SetForegroundWindow(m_hwnd)) {
        FLASHWINFO fi{ sizeof(fi), m_hwnd, FLASHW_ALL | FLASHW_TIMERNOFG, 0, 0 };
        FlashWindowEx(&fi);
    }
}

void Host::beginDrag()
{
    // The page sends drag on mouse-down; by the time it arrives the button may be up again (a click), and
    // a move with no button held would follow the pointer until the next click.
    int button = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
    if (!(GetAsyncKeyState(button) & 0x8000))
        return;
    POINT pt;
    GetCursorPos(&pt);
    ReleaseCapture();
    // Windows' own move: snapping, shake, moving between monitors of another scale.
    SendMessageW(m_hwnd, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(pt.x, pt.y));
}

json::Value Host::systemJson() const
{
    json::Value v = toJson(m_look);
    v.set("sounds", m_sounds.valid() ? m_sounds.get() : true);
    return v;
}

void Host::requestClose(bool fromPage)
{
    if (m_busy && !fromPage && m_pageReady && !m_applying) {
        // The page asks "Stop now?"; a stop within the next half minute closes the window too.
        m_closeAskedAt = GetTickCount64();
        json::Value v = json::Value::object();
        v.set("type", "closing");
        send(v);
        bringForward();
        return;
    }
    if (m_busy) {
        // A download stops and is picked up next time; files going in are never stopped half way.
        m_closing = true;
        if (!m_applying)
            cancel();
        return;
    }
    m_closing = true;
    ShowWindow(m_hwnd, SW_HIDE);
    shutdownWebView();
    forgetUnfinishedInstall();
    DestroyWindow(m_hwnd);
}

LRESULT CALLBACK Host::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        static_cast<Host*>(cs->lpCreateParams)->m_hwnd = h;
    }
    auto* self = reinterpret_cast<Host*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!self)
        return msg == WM_APP_RUN ? (runPosted(lp), 0) : DefWindowProcW(h, msg, wp, lp);
    return self->handle(msg, wp, lp);
}

LRESULT Host::handle(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_NCCALCSIZE:
            // The page draws its own title bar, so the client reaches the top; Windows keeps its (invisible) resize
            // frame on the other three sides, outside what the page covers.
            if (wp) {
                auto* p = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
                LONG top = p->rgrc[0].top;
                DefWindowProcW(m_hwnd, msg, wp, lp);
                p->rgrc[0].top = top;
                return 0;
            }
            break;
        case WM_NCHITTEST: {
            // The resize frame resizes; everything else is the page's (it moves the window with `drag`).
            LRESULT hit = DefWindowProcW(m_hwnd, msg, wp, lp);
            return hit >= HTLEFT && hit <= HTBOTTOMRIGHT ? hit : HTCLIENT;
        }
        case WM_GETMINMAXINFO: {
            // Down to what the page lays out in: 640 x 440 of client.
            UINT dpi = GetDpiForWindow(m_hwnd);
            SIZE f = resizeFrame(dpi);
            auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
            mm->ptMinTrackSize.x = MulDiv(kMinWidth, static_cast<int>(dpi), 96) + 2 * f.cx;
            mm->ptMinTrackSize.y = MulDiv(kMinHeight, static_cast<int>(dpi), 96) + f.cy;
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(m_hwnd, &ps);
            paintBackdrop(m_hwnd, dc, m_look.dark);
            EndPaint(m_hwnd, &ps);
            return 0;
        }
        case WM_SIZE:
            layout();
            return 0;
        case WM_MOVE:
        case WM_MOVING:
            if (m_controller)
                m_controller->NotifyParentWindowPositionChanged();
            break;
        case WM_DPICHANGED: {
            auto* r = reinterpret_cast<RECT*>(lp);
            SetWindowPos(m_hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            lookChanged();
            return 0;
        }
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
        case WM_SYSCOLORCHANGE:
        case WM_DWMCOLORIZATIONCOLORCHANGED:
            lookChanged();
            break;
        case WM_SETFOCUS:
        case WM_ACTIVATE:
            if (m_controller && (msg == WM_SETFOCUS || LOWORD(wp) != WA_INACTIVE))
                m_controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
            break;
        case WM_TIMER:
            if (wp == kRunningTimer)
                pollRunning();
            else if (wp == kProgressTimer)
                flushProgress();
            else if (wp == kOpenedTimer)
                pollOpened();
            else if (wp == kPageTimer) {
                KillTimer(m_hwnd, kPageTimer);
                if (!m_everReady)
                    fallBack(m_webViewFailed ? L"WebView2 did not start" : L"the page did not say it was ready in 10 s");
            }
            return 0;
        case WM_CLOSE:
            requestClose(false);
            return 0;
        case WM_DESTROY:
            KillTimer(m_hwnd, kRunningTimer);
            KillTimer(m_hwnd, kProgressTimer);
            KillTimer(m_hwnd, kOpenedTimer);
            KillTimer(m_hwnd, kPageTimer);
            SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
            m_hwnd = nullptr;
            PostQuitMessage(0);
            return 0;
        case WM_APP_RUN:
            runPosted(lp);
            return 0;
        case WM_APP_ACTIVATE:
            bringForward();
            return 0;
        default:
            break;
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}

}  // namespace installer
