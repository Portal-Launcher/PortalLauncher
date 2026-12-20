// SPDX-License-Identifier: GPL-3.0-only
#include "update_window.h"

#include "frame.h"
#include "resource.h"
#include "worker.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;

namespace installer {

namespace {

constexpr wchar_t kClass[] = L"PortalUpdate";
constexpr UINT_PTR kShowTimer = 1, kFrameTimer = 2, kCloseTimer = 3, kSlowTimer = 4;
constexpr float kWidth = 400, kTextLeft = 72, kTextRight = 376, kTextRightBesideClose = 346;
constexpr float kCloseW = 46, kCloseH = 32;
constexpr ULONGLONG kLeastOnScreenMs = 600, kSlowSwapMs = 30000;
constexpr double kSweepMs = 1100;

D2D1_COLOR_F color(COLORREF c, float a = 1.0f)
{
    return D2D1::ColorF(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f, a);
}

double luminance(COLORREF c)
{
    auto lin = [](int v) {
        double s = v / 255.0;
        return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * lin(GetRValue(c)) + 0.7152 * lin(GetGValue(c)) + 0.0722 * lin(GetBValue(c));
}

// The accent made darker, at most by a quarter, until white reads on it at 4.5:1.
COLORREF darkenedForWhite(COLORREF c)
{
    COLORREF out = c;
    for (int k = 100; k >= 75; --k) {
        out = RGB(GetRValue(c) * k / 100, GetGValue(c) * k / 100, GetBValue(c) * k / 100);
        if (1.05 / (luminance(out) + 0.05) >= 4.5)
            break;
    }
    return out;
}

// cubic-bezier(.3, 0, .3, 1) at time t.
double ease(double t)
{
    auto bez = [](double a, double b, double u) { return 3 * a * u * (1 - u) * (1 - u) + 3 * b * u * u * (1 - u) + u * u * u; };
    double lo = 0, hi = 1, u = t;
    for (int i = 0; i < 24; ++i) {
        u = (lo + hi) / 2;
        (bez(0.3, 0.3, u) < t ? lo : hi) = u;
    }
    return bez(0.0, 1.0, u);
}

// Windows' text size (Accessibility > Text size), 1.0 to 2.25.
float textScale()
{
    DWORD v = 100, size = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Accessibility", L"TextScaleFactor", RRF_RT_REG_DWORD, nullptr, &v, &size) !=
        ERROR_SUCCESS)
        v = 100;
    return std::clamp(static_cast<float>(v), 100.0f, 225.0f) / 100.0f;
}

}  // namespace

UpdateNotice::UpdateNotice()
{
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_d2d.GetAddressOf());
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf()));
}

UpdateNotice::~UpdateNotice()
{
    if (m_hwnd) {
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
        DestroyWindow(m_hwnd);
    }
}

bool UpdateNotice::create(HMONITOR monitor, std::wstring version, UINT showAfterMs)
{
    m_thread = GetCurrentThreadId();
    m_version = std::move(version);
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&icc);
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = &UpdateNotice::proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    LoadIconWithScaleDown(wc.hInstance, MAKEINTRESOURCEW(IDI_APP), GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), &wc.hIcon);
    LoadIconWithScaleDown(wc.hInstance, MAKEINTRESOURCEW(IDI_APP), GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                          &wc.hIconSm);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);

    m_look = readSystemLook(nullptr);
    m_text = textScale();
    // On the taskbar with Portal's icon, but with no caption: the frame is there only for the system's shadow.
    m_hwnd = CreateWindowExW(WS_EX_APPWINDOW, kClass, L"Updating Portal", WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX, 0, 0, 1,
                             1, nullptr, nullptr, wc.hInstance, this);
    if (!m_hwnd)
        return false;
    // The progress bar as the system's own control, for UI Automation: it covers no pixels (an empty region), and the
    // window draws the bar where it is.
    m_bar = CreateWindowExW(0, PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 1, 1, m_hwnd, nullptr, wc.hInstance, nullptr);
    if (m_bar) {
        SetWindowRgn(m_bar, CreateRectRgn(0, 0, 0, 0), FALSE);
        SendMessageW(m_bar, PBM_SETRANGE32, 0, 1000);
    }
    applyFrame(m_hwnd, m_look.dark);
    place(monitor);
    SetTimer(m_hwnd, kShowTimer, std::max<UINT>(showAfterMs, 1), nullptr);
    return true;
}

void UpdateNotice::place(HMONITOR monitor)
{
    if (!monitor)
        monitor = MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(monitor, &mi);
    const RECT& work = mi.rcWork;
    // Onto that monitor first, so the DPI is its own; then the size that DPI asks for, centred.
    SetWindowPos(m_hwnd, nullptr, (work.left + work.right) / 2, (work.top + work.bottom) / 2, 1, 1, SWP_NOZORDER | SWP_NOACTIVATE);
    m_scale = static_cast<float>(GetDpiForWindow(m_hwnd)) / 96.0f;
    relayout();
    RECT r;
    GetWindowRect(m_hwnd, &r);
    int w = r.right - r.left, h = r.bottom - r.top;
    SetWindowPos(m_hwnd, nullptr, (work.left + work.right - w) / 2, (work.top + work.bottom - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

// The two lines grow with Windows' text size, and the window grows taller by what they need; the width stays.
void UpdateNotice::relayout()
{
    m_height = 104.0f + (14.0f + 19.0f + 13.0f) * (m_text - 1.0f);
    RECT r;
    GetWindowRect(m_hwnd, &r);
    SetWindowPos(m_hwnd, nullptr, 0, 0, static_cast<int>(std::lround(dip(kWidth))), static_cast<int>(std::lround(dip(m_height))),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    float barTop = 28.0f + 14.0f * m_text + 19.0f * m_text + 13.0f * m_text;
    if (m_bar)
        SetWindowPos(m_bar, nullptr, static_cast<int>(dip(kTextLeft)), static_cast<int>(dip(barTop)),
                     static_cast<int>(dip(kTextRight - kTextLeft)), static_cast<int>(dip(4)), SWP_NOZORDER | SWP_NOACTIVATE);
    dropResources();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

bool UpdateNotice::sweeping() const
{
    bool known = m_stage == Stage::Opening || (m_stage == Stage::Swapping && m_total > 0);
    return m_visible && !m_look.reducedMotion && !known && (m_stage == Stage::Waiting || m_stage == Stage::Swapping);
}

void UpdateNotice::animate()
{
    if (!m_hwnd || sweeping() == m_framing)
        return;
    m_framing = !m_framing;
    if (m_framing)
        SetTimer(m_hwnd, kFrameTimer, 16, nullptr);
    else
        KillTimer(m_hwnd, kFrameTimer);
}

void UpdateNotice::reveal()
{
    if (m_visible || m_closing)
        return;
    m_visible = true;
    m_shownAt = GetTickCount64();
    // Never takes the keyboard from whatever the person is doing, and never sits on top of it.
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    animate();
    SetTimer(m_hwnd, kSlowTimer, 1000, nullptr);
}

void UpdateNotice::setStage(Stage s)
{
    if (s == m_stage)
        return;
    bool wasClosable = closable();
    m_stage = s;
    if (s == Stage::Swapping)
        m_swapStarted = GetTickCount64();
    if (s == Stage::Opening)
        m_fraction = 1;
    if (m_bar) {
        SetWindowTextW(m_bar, secondLine().c_str());
        SendMessageW(m_bar, PBM_SETPOS, static_cast<WPARAM>(m_fraction * 1000), 0);
    }
    SetWindowTextW(m_hwnd,
                   s == Stage::RolledBack || s == Stage::Unchanged || s == Stage::Broken ? L"Portal didn’t update" : L"Updating Portal");
    if (wasClosable != closable())
        m_hover = m_pressed = false;
    animate();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void UpdateNotice::progress(const up::Progress& p)
{
    if (!m_hwnd || m_closing)
        return;
    if (p.phase == up::Phase::Waiting) {
        if (m_stage == Stage::Waiting)
            InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    setStage(Stage::Swapping);
    if (p.phase == up::Phase::Applying && p.total) {
        m_done = p.done;
        m_total = p.total;
        m_fraction = std::max(m_fraction, std::clamp(static_cast<double>(p.done) / static_cast<double>(p.total), 0.0, 1.0));
    } else if (p.phase == up::Phase::Done) {
        m_fraction = 1;
    }
    if (m_bar)
        SendMessageW(m_bar, PBM_SETPOS, static_cast<WPARAM>(m_fraction * 1000), 0);
    animate();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void UpdateNotice::show(Stage stage)
{
    setStage(stage);
}

void UpdateNotice::closeWhen(std::function<bool()> ready, UINT maxMs)
{
    m_closing = true;
    if (!m_hwnd) {
        PostThreadMessageW(m_thread, WM_QUIT, 0, 0);
        return;
    }
    if (!m_visible)
        return end();  // it never showed, and the outcome does not bring it up
    m_ready = std::move(ready);
    m_closeBy = std::max(GetTickCount64() + maxMs, m_shownAt + kLeastOnScreenMs);
    SetTimer(m_hwnd, kCloseTimer, 100, nullptr);
    tick();
}

void UpdateNotice::tick()
{
    ULONGLONG now = GetTickCount64();
    if (now < m_shownAt + kLeastOnScreenMs)
        return;
    if (now >= m_closeBy || (m_ready && m_ready()))
        end();
}

void UpdateNotice::end()
{
    if (!m_hwnd)
        return;
    for (UINT_PTR t : { kShowTimer, kFrameTimer, kCloseTimer, kSlowTimer })
        KillTimer(m_hwnd, t);
    m_framing = false;
    DestroyWindow(m_hwnd);  // WM_DESTROY ends the message loop
}

RECT UpdateNotice::closeButton() const
{
    RECT c;
    GetClientRect(m_hwnd, &c);
    return RECT{ c.right - static_cast<LONG>(std::lround(dip(kCloseW))), 0, c.right, static_cast<LONG>(std::lround(dip(kCloseH))) };
}

std::wstring UpdateNotice::secondLine() const
{
    switch (m_stage) {
        case Stage::Waiting:
            return L"Waiting for Portal to close";
        case Stage::Swapping:
            if (m_swapStarted && GetTickCount64() - m_swapStarted > kSlowSwapMs)
                return L"Still putting files in place. This can take a while on a slow disk.";
            return L"Portal " + m_version + L" · putting files in place";
        case Stage::Opening:
            return L"Opening Portal";
        case Stage::RolledBack:
            return L"Nothing changed. Opening the version you had.";
        case Stage::Unchanged:
            return L"Nothing changed.";
        case Stage::Broken:
            return L"Opening the installer to repair it.";
    }
    return {};
}

void UpdateNotice::makeResources()
{
    if (m_target || !m_d2d || !m_dwrite)
        return;
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    props.dpiX = props.dpiY = 96.0f * m_scale;
    if (FAILED(m_d2d->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(m_hwnd, D2D1::SizeU(rc.right, rc.bottom)),
                                             m_target.GetAddressOf())))
        return;

    bool eleven = hasMica();
    const wchar_t* face = eleven ? L"Segoe UI Variable Text" : L"Segoe UI";
    m_dwrite->CreateTextFormat(face, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                               14.0f * m_text, L"", m_titleFormat.ReleaseAndGetAddressOf());
    m_dwrite->CreateTextFormat(face, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                               12.0f * m_text, L"", m_lineFormat.ReleaseAndGetAddressOf());
    m_dwrite->CreateTextFormat(eleven ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                               DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 10.0f, L"", m_glyphFormat.ReleaseAndGetAddressOf());
    for (IDWriteTextFormat* f : { m_titleFormat.Get(), m_lineFormat.Get() }) {
        if (!f)
            continue;
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        ComPtr<IDWriteInlineObject> ellipsis;
        m_dwrite->CreateEllipsisTrimmingSign(f, ellipsis.GetAddressOf());
        f->SetTrimming(&trim, ellipsis.Get());
    }
    if (m_glyphFormat) {
        m_glyphFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_glyphFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    // Portal's mark at the size this monitor wants, scaled down from the icon's own pixels so the art stays crisp.
    int px = static_cast<int>(std::lround(dip(40)));
    HICON icon = nullptr;
    ComPtr<IWICImagingFactory> wic;
    if (SUCCEEDED(LoadIconWithScaleDown(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP), px, px, &icon)) &&
        SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) {
        ComPtr<IWICBitmap> bitmap;
        ComPtr<IWICFormatConverter> converter;
        if (SUCCEEDED(wic->CreateBitmapFromHICON(icon, &bitmap)) && SUCCEEDED(wic->CreateFormatConverter(&converter)) &&
            SUCCEEDED(converter->Initialize(bitmap.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                            WICBitmapPaletteTypeCustom)))
            m_target->CreateBitmapFromWicBitmap(converter.Get(), nullptr, m_icon.ReleaseAndGetAddressOf());
    }
    if (icon)
        DestroyIcon(icon);
}

void UpdateNotice::dropResources()
{
    m_icon.Reset();
    m_target.Reset();
}

void UpdateNotice::paint()
{
    makeResources();
    if (!m_target)
        return;
    const bool hc = m_look.highContrast, dark = m_look.dark;
    COLORREF bg = hc ? GetSysColor(COLOR_WINDOW) : dark ? RGB(0x0b, 0x09, 0x11) : RGB(0xf3, 0xf0, 0xf8);
    COLORREF title = hc ? GetSysColor(COLOR_WINDOWTEXT) : dark ? RGB(0xf4, 0xf0, 0xfb) : RGB(0x17, 0x11, 0x1f);
    COLORREF line = hc ? GetSysColor(COLOR_WINDOWTEXT) : dark ? RGB(0xb1, 0xa6, 0xca) : RGB(0x55, 0x48, 0x6d);
    COLORREF track = hc ? GetSysColor(COLOR_WINDOW) : dark ? RGB(0x1e, 0x1a, 0x29) : RGB(0xe2, 0xdc, 0xea);
    COLORREF fill = hc     ? GetSysColor(COLOR_HIGHLIGHT)
                    : dark ? m_look.portalAccent.value_or(RGB(0xb4, 0x6c, 0xff))
                           : (m_look.portalAccent ? darkenedForWhite(*m_look.portalAccent) : RGB(0x90, 0x56, 0xcc));

    // Whole device pixels for every edge: a DIP rounded to the pixel it falls on.
    auto snap = [this](float v) { return std::round(v * m_scale) / m_scale; };
    const float t = m_text;
    const float titleBase = 28.0f + 14.0f * t, lineBase = titleBase + 19.0f * t, barTop = snap(lineBase + 13.0f * t);
    const float barBottom = barTop + 4.0f, width = kWidth, height = m_height;
    const float textRight = closable() ? kTextRightBesideClose : kTextRight;

    m_target->BeginDraw();
    m_target->Clear(color(bg));
    ComPtr<ID2D1SolidColorBrush> brush;
    m_target->CreateSolidColorBrush(color(title), brush.GetAddressOf());
    if (!brush) {
        m_target->EndDraw();
        return;
    }

    // Windows 10 has no rounded corners or frame to show the edge: a 1 px border does.
    if (!hasMica() && !hc) {
        brush->SetColor(color(dark ? RGB(0x2a, 0x22, 0x38) : RGB(0xd9, 0xd0, 0xe8)));
        float half = 0.5f / m_scale;
        m_target->DrawRectangle(D2D1::RectF(half, half, width - half, height - half), brush.Get(), 1.0f / m_scale);
    }

    if (m_icon) {
        float capTop = titleBase - 12.0f * t;
        float top = snap((capTop + barBottom) / 2.0f - 21.0f);
        m_target->DrawBitmap(m_icon.Get(), D2D1::RectF(24.0f, top, 64.0f, top + 40.0f), 1.0f,
                             D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    }

    auto text = [&](const std::wstring& s, IDWriteTextFormat* f, float baseline, COLORREF c) {
        ComPtr<IDWriteTextLayout> layout;
        if (!f || FAILED(m_dwrite->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), f, textRight - kTextLeft, 200.0f, &layout)))
            return;
        DWRITE_LINE_METRICS lm{};
        UINT32 n = 0;
        layout->GetLineMetrics(&lm, 1, &n);
        brush->SetColor(color(c));
        m_target->DrawTextLayout(D2D1::Point2F(kTextLeft, snap(baseline) - lm.baseline), layout.Get(), brush.Get());
    };
    bool failed = m_stage == Stage::RolledBack || m_stage == Stage::Unchanged || m_stage == Stage::Broken;
    text(failed ? L"Portal didn’t update" : L"Updating Portal", m_titleFormat.Get(), titleBase, title);
    text(secondLine(), m_lineFormat.Get(), lineBase, line);

    // The bar: files put in place over files to put in place. Without a total, a segment sweeps across; with
    // animations off, the whole track in the fill colour at 30%, which reads as working and never as part done.
    D2D1_RECT_F bar = D2D1::RectF(kTextLeft, barTop, kTextRight, barBottom);
    brush->SetColor(color(track));
    m_target->FillRoundedRectangle(D2D1::RoundedRect(bar, 2.0f, 2.0f), brush.Get());
    if (hc) {
        brush->SetColor(color(GetSysColor(COLOR_WINDOWTEXT)));
        float half = 0.5f / m_scale;
        m_target->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(bar.left - half, bar.top - half, bar.right + half, bar.bottom + half), 2.0f, 2.0f), brush.Get(),
            1.0f / m_scale);
    }
    float w = bar.right - bar.left;
    bool known = m_stage == Stage::Opening || (m_stage == Stage::Swapping && m_total > 0);
    if (failed) {
        // nothing more to show on the bar
    } else if (known) {
        float f = static_cast<float>(m_fraction);
        if (f > 0) {
            brush->SetColor(color(fill));
            m_target->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(bar.left, bar.top, bar.left + std::max(4.0f, w * f), bar.bottom), 2.0f, 2.0f), brush.Get());
        }
    } else if (m_look.reducedMotion) {
        brush->SetColor(color(fill, 0.3f));
        m_target->FillRoundedRectangle(D2D1::RoundedRect(bar, 2.0f, 2.0f), brush.Get());
    } else {
        float seg = w * 0.26f;
        float x0 = bar.left - seg + (w + seg) * static_cast<float>(ease(m_sweep));
        brush->SetColor(color(fill));
        m_target->PushAxisAlignedClip(bar, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        m_target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x0, bar.top, x0 + seg, bar.bottom), 2.0f, 2.0f), brush.Get());
        m_target->PopAxisAlignedClip();
    }

    // The close button, the Windows 11 one, only while closing it still stops everything.
    if (closable() && m_glyphFormat) {
        D2D1_RECT_F b = D2D1::RectF(width - kCloseW, 0, width, kCloseH);
        COLORREF glyph = title;
        if (m_hover || m_pressed) {
            brush->SetColor(hc ? color(GetSysColor(COLOR_HIGHLIGHT)) : color(RGB(0xc4, 0x2b, 0x1c), m_pressed ? 0.9f : 1.0f));
            m_target->FillRectangle(b, brush.Get());
            glyph = hc ? GetSysColor(COLOR_HIGHLIGHTTEXT) : RGB(0xff, 0xff, 0xff);
        }
        brush->SetColor(color(glyph, m_pressed && !hc ? 0.7f : 1.0f));
        m_target->DrawText(L"", 1, m_glyphFormat.Get(), b, brush.Get());
    }
    if (m_target->EndDraw() == D2DERR_RECREATE_TARGET)
        dropResources();
}

LRESULT CALLBACK UpdateNotice::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        static_cast<UpdateNotice*>(cs->lpCreateParams)->m_hwnd = h;
    }
    auto* self = reinterpret_cast<UpdateNotice*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!self)
        return msg == WM_APP_RUN ? (runPosted(lp), 0) : DefWindowProcW(h, msg, wp, lp);
    return self->handle(msg, wp, lp);
}

LRESULT UpdateNotice::handle(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wp)
                return 0;  // all client: the thick frame is only for the shadow
            break;
        case WM_NCHITTEST: {
            POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(m_hwnd, &p);
            RECT b = closeButton();
            // Never a sizing edge. The close button is a button; the rest moves the window.
            return closable() && PtInRect(&b, p) ? HTCLIENT : HTCAPTION;
        }
        case WM_MOUSEMOVE: {
            if (!m_tracking) {
                TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, m_hwnd, 0 };
                m_tracking = TrackMouseEvent(&t);
            }
            RECT b = closeButton();
            POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            bool over = closable() && PtInRect(&b, p);
            if (over != m_hover) {
                m_hover = over;
                InvalidateRect(m_hwnd, &b, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            m_tracking = false;
            if (m_hover || m_pressed) {
                m_hover = m_pressed = false;
                InvalidateRect(m_hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (m_hover) {
                m_pressed = true;
                SetCapture(m_hwnd);
                InvalidateRect(m_hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP:
            if (m_pressed) {
                ReleaseCapture();
                m_pressed = false;
                InvalidateRect(m_hwnd, nullptr, FALSE);
                if (m_hover)
                    PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
            }
            return 0;
        case WM_CLOSE:
            // While it waits, nothing has been touched: closing stops the update and opens nothing. Once files move,
            // stopping half way would leave Portal broken, so it is refused.
            if (closable() && !m_closing && m_onCancel)
                m_onCancel();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(m_hwnd, &ps);
            paint();
            EndPaint(m_hwnd, &ps);
            return 0;
        }
        case WM_SIZE:
            if (m_target)
                m_target->Resize(D2D1::SizeU(LOWORD(lp), HIWORD(lp)));
            return 0;
        case WM_DPICHANGED: {
            m_scale = static_cast<float>(HIWORD(wp)) / 96.0f;
            auto* r = reinterpret_cast<RECT*>(lp);
            SetWindowPos(m_hwnd, nullptr, r->left, r->top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            relayout();
            return 0;
        }
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
        case WM_DWMCOLORIZATIONCOLORCHANGED: {
            m_look = readSystemLook(m_hwnd);
            applyFrame(m_hwnd, m_look.dark);
            float text = textScale();
            if (text != m_text) {
                m_text = text;
                relayout();
            }
            animate();
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        }
        case WM_TIMER:
            if (wp == kShowTimer) {
                KillTimer(m_hwnd, kShowTimer);
                reveal();
            } else if (wp == kFrameTimer) {
                static ULONGLONG start = GetTickCount64();
                m_sweep = std::fmod(static_cast<double>(GetTickCount64() - start), kSweepMs) / kSweepMs;
                InvalidateRect(m_hwnd, nullptr, FALSE);
            } else if (wp == kSlowTimer) {
                if (m_stage == Stage::Swapping) {
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                    if (m_bar)
                        SetWindowTextW(m_bar, secondLine().c_str());
                }
            } else if (wp == kCloseTimer) {
                tick();
            }
            return 0;
        case WM_DESTROY:
            SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
            m_hwnd = m_bar = nullptr;
            PostQuitMessage(0);
            return 0;
        case WM_APP_RUN:
            runPosted(lp);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}

}  // namespace installer
