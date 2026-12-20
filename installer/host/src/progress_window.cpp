// SPDX-License-Identifier: GPL-3.0-only
#include "progress_window.h"

#include "frame.h"
#include "resource.h"
#include "worker.h"

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;

namespace installer {

namespace {

constexpr wchar_t kClass[] = L"PortalLauncherInstaller.Progress";
constexpr int kWidth = 400, kHeight = 116;
constexpr UINT_PTR kShowTimer = 1, kSpinTimer = 2;

D2D1_COLOR_F color(COLORREF c, float a = 1.0f)
{
    return D2D1::ColorF(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f, a);
}

}  // namespace

ProgressWindow::ProgressWindow()
{
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_d2d.GetAddressOf());
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf()));
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(m_wic.GetAddressOf()));
}

ProgressWindow::~ProgressWindow()
{
    if (m_hwnd) {
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
        DestroyWindow(m_hwnd);
    }
}

bool ProgressWindow::create(const std::wstring& title, const std::wstring& status, UINT showAfterMs)
{
    m_title = title;
    m_status = status;
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = &ProgressWindow::proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);

    m_look = readSystemLook(nullptr);
    RECT r = placeCentered(kWidth, kHeight);
    m_hwnd = CreateWindowExW(WS_EX_APPWINDOW, kClass, title.c_str(), kFrameStyle, r.left, r.top, r.right - r.left, r.bottom - r.top,
                             nullptr, nullptr, wc.hInstance, this);
    if (!m_hwnd)
        return false;
    applyFrame(m_hwnd, m_look.dark);
    // The frame changed in WM_NCCALCSIZE: make Windows ask again before anything shows.
    SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (showAfterMs == 0) {
        m_visible = true;
        ShowWindow(m_hwnd, SW_SHOWNORMAL);
    } else {
        SetTimer(m_hwnd, kShowTimer, showAfterMs, nullptr);
    }
    return true;
}

void ProgressWindow::setTitle(const std::wstring& title)
{
    m_title = title;
    updateText();
}

void ProgressWindow::setStatus(const std::wstring& status)
{
    m_status = status;
    updateText();
}

void ProgressWindow::updateText()
{
    if (!m_hwnd)
        return;
    SetWindowTextW(m_hwnd, m_title.c_str());
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void ProgressWindow::setProgress(double fraction)
{
    m_fraction = fraction;
    if (!m_hwnd)
        return;
    if (fraction < 0 && m_visible && !m_look.reducedMotion)
        SetTimer(m_hwnd, kSpinTimer, 16, nullptr);
    else
        KillTimer(m_hwnd, kSpinTimer);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void ProgressWindow::finish()
{
    if (!m_hwnd)
        return;
    HWND h = m_hwnd;
    m_hwnd = nullptr;
    SetWindowLongPtrW(h, GWLP_USERDATA, 0);
    DestroyWindow(h);
    PostQuitMessage(0);
}

void ProgressWindow::makeDeviceResources()
{
    if (m_target || !m_d2d)
        return;
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    UINT dpi = GetDpiForWindow(m_hwnd);
    props.dpiX = props.dpiY = static_cast<float>(dpi);
    if (FAILED(m_d2d->CreateHwndRenderTarget(
            props, D2D1::HwndRenderTargetProperties(m_hwnd, D2D1::SizeU(rc.right - rc.left, rc.bottom - rc.top)), m_target.GetAddressOf())))
        return;
    // Over glass, ClearType has nothing to blend with.
    m_target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    const wchar_t* display = hasMica() ? L"Segoe UI Variable Display" : L"Segoe UI";
    const wchar_t* text = hasMica() ? L"Segoe UI Variable Text" : L"Segoe UI";
    m_titleFormat.Reset();
    m_statusFormat.Reset();
    m_dwrite->CreateTextFormat(display, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 15.0f,
                               L"", m_titleFormat.GetAddressOf());
    m_dwrite->CreateTextFormat(text, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.5f, L"",
                               m_statusFormat.GetAddressOf());
    for (IDWriteTextFormat* f : { m_titleFormat.Get(), m_statusFormat.Get() }) {
        if (!f)
            continue;
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        ComPtr<IDWriteInlineObject> ellipsis;
        m_dwrite->CreateEllipsisTrimmingSign(f, ellipsis.GetAddressOf());
        f->SetTrimming(&trim, ellipsis.Get());
    }

    // The app's icon, at the size this monitor wants.
    int px = MulDiv(32, static_cast<int>(dpi), 96);
    HICON icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, px, px, LR_DEFAULTCOLOR));
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICFormatConverter> converter;
    if (icon && m_wic && SUCCEEDED(m_wic->CreateBitmapFromHICON(icon, bitmap.GetAddressOf())) &&
        SUCCEEDED(m_wic->CreateFormatConverter(converter.GetAddressOf())) &&
        SUCCEEDED(converter->Initialize(bitmap.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                        WICBitmapPaletteTypeCustom)))
        m_target->CreateBitmapFromWicBitmap(converter.Get(), nullptr, m_icon.ReleaseAndGetAddressOf());
    if (icon)
        DestroyIcon(icon);
}

void ProgressWindow::dropDeviceResources()
{
    m_icon.Reset();
    m_target.Reset();
}

void ProgressWindow::paint()
{
    makeDeviceResources();
    if (!m_target)
        return;
    D2D1_SIZE_F size = m_target->GetSize();
    m_target->BeginDraw();
    m_target->Clear(color(backdropColor(m_look.dark)));

    // The page's colours (installer/ui/style.css): --text on --window, and Portal's accent.
    COLORREF ink = m_look.highContrast ? GetSysColor(COLOR_WINDOWTEXT) : m_look.dark ? RGB(0xF4, 0xF0, 0xFB) : RGB(0x17, 0x11, 0x1F);
    ComPtr<ID2D1SolidColorBrush> primary, secondary, track, fill;
    m_target->CreateSolidColorBrush(color(ink, m_look.dark ? 0.95f : 0.9f), primary.GetAddressOf());
    m_target->CreateSolidColorBrush(color(ink, m_look.dark ? 0.66f : 0.6f), secondary.GetAddressOf());
    m_target->CreateSolidColorBrush(color(ink, m_look.dark ? 0.14f : 0.1f), track.GetAddressOf());
    m_target->CreateSolidColorBrush(color(m_look.highContrast ? GetSysColor(COLOR_HIGHLIGHT) : portalAccent(m_look)), fill.GetAddressOf());

    const float pad = 20.0f;
    if (m_icon)
        m_target->DrawBitmap(m_icon.Get(), D2D1::RectF(pad, 22.0f, pad + 32.0f, 54.0f));
    float textX = pad + 32.0f + 14.0f;
    if (m_titleFormat)
        m_target->DrawText(m_title.c_str(), static_cast<UINT32>(m_title.size()), m_titleFormat.Get(),
                           D2D1::RectF(textX, 18.0f, size.width - pad, 40.0f), primary.Get());
    if (m_statusFormat)
        m_target->DrawText(m_status.c_str(), static_cast<UINT32>(m_status.size()), m_statusFormat.Get(),
                           D2D1::RectF(textX, 40.0f, size.width - pad, 60.0f), secondary.Get());

    D2D1_RECT_F bar = D2D1::RectF(pad, size.height - 30.0f, size.width - pad, size.height - 26.0f);
    m_target->FillRoundedRectangle(D2D1::RoundedRect(bar, 2.0f, 2.0f), track.Get());
    float w = bar.right - bar.left;
    if (m_fraction >= 0) {
        float f = static_cast<float>(std::clamp(m_fraction, 0.0, 1.0));
        if (f > 0)
            m_target->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(bar.left, bar.top, bar.left + std::max(4.0f, w * f), bar.bottom), 2.0f, 2.0f), fill.Get());
    } else {
        // A segment that sweeps across, eased at both ends.
        double t = m_look.reducedMotion ? 0.35 : m_spin;
        float head = static_cast<float>(0.5 - 0.5 * std::cos(t * 3.14159265358979 * 2));
        float seg = w * 0.3f;
        float x0 = bar.left - seg + (w + seg) * head;
        D2D1_RECT_F part = D2D1::RectF(std::max(bar.left, x0), bar.top, std::min(bar.right, x0 + seg), bar.bottom);
        if (part.right > part.left)
            m_target->FillRoundedRectangle(D2D1::RoundedRect(part, 2.0f, 2.0f), fill.Get());
    }
    if (m_target->EndDraw() == D2DERR_RECREATE_TARGET)
        dropDeviceResources();
}

LRESULT CALLBACK ProgressWindow::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        static_cast<ProgressWindow*>(cs->lpCreateParams)->m_hwnd = h;
    }
    auto* self = reinterpret_cast<ProgressWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!self)
        return msg == WM_APP_RUN ? (runPosted(lp), 0) : DefWindowProcW(h, msg, wp, lp);
    return self->handle(msg, wp, lp);
}

LRESULT ProgressWindow::handle(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wp)
                return 0;
            break;
        case WM_NCHITTEST:
            // The whole window moves it: there is nothing in it to click.
            return HTCAPTION;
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
            auto* r = reinterpret_cast<RECT*>(lp);
            dropDeviceResources();
            SetWindowPos(m_hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
        case WM_DWMCOLORIZATIONCOLORCHANGED:
            m_look = readSystemLook(m_hwnd);
            applyFrame(m_hwnd, m_look.dark);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        case WM_TIMER:
            if (wp == kShowTimer) {
                KillTimer(m_hwnd, kShowTimer);
                m_visible = true;
                ShowWindow(m_hwnd, SW_SHOWNORMAL);
                setProgress(m_fraction);
            } else if (wp == kSpinTimer) {
                m_spin = std::fmod(m_spin + 16.0 / 1600.0, 1.0);
                InvalidateRect(m_hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE && m_onClose)
                m_onClose();
            return 0;
        case WM_CLOSE:
            if (m_onClose)
                m_onClose();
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
