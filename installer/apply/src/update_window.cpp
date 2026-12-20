// SPDX-License-Identifier: GPL-3.0-only
#include "update_window.h"

#include "frame.h"
#include "json.h"
#include "resource.h"
#include "worker.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;

namespace installer {

namespace {

constexpr wchar_t kClass[] = L"PortalUpdate";
constexpr UINT_PTR kShowTimer = 1, kFrameTimer = 2, kCloseTimer = 3, kSlowTimer = 4, kFadeTimer = 5;
// It fades in over this long, easing out, as it appears (none with animations off).
constexpr double kFadeMs = 120;
constexpr float kMarkSize = 36;
constexpr float kWidth = 400, kTextLeft = 72, kTextRight = 376, kTextRightBesideCancel = 296;
constexpr float kCancelW = 72, kCancelH = 28;
// The second line's pitch at 100%: the window grows by this for each line it wraps onto, up to three.
constexpr float kLinePitch = 17;
constexpr int kMaxLines = 3;
constexpr ULONGLONG kLeastOnScreenMs = 600, kSlowSwapMs = 30000, kNagAfterMs = 120000;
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

// The English the window falls back on, key by key (installer/ui/DESIGN.md, "Words").
const std::pair<const char*, const wchar_t*> kEnglish[] = {
    { "title.updating", L"Updating Portal" },
    { "title.failed", L"Portal didn\u2019t update" },
    { "title.done", L"Portal updated" },
    { "line.swapping", L"Portal {version} \u00b7 putting files in place" },
    { "line.slow", L"Still putting files in place. This can take a while on a slow disk." },
    { "line.opening", L"Opening Portal" },
    { "line.rolledBack", L"Nothing changed. Opening the version you had." },
    { "line.waiting", L"Waiting for {holder} to close" },
    { "line.waitingLong", L"Close {holder} to finish, or cancel to update Portal later" },
    { "holder.minecraft", L"Minecraft" },
    { "holder.other", L"another program" },
    { "button.cancel", L"Cancel" },
    { "line.unchanged", L"Nothing changed." },
    { "line.broken", L"Opening the installer to repair it." },
};

void fill(std::wstring& s, std::wstring_view name, std::wstring_view value)
{
    for (size_t at = s.find(name); at != std::wstring::npos; at = s.find(name, at + value.size()))
        s.replace(at, name.size(), value);
}

}  // namespace

Words Words::load(const fs::path& file)
{
    Words w;
    std::optional<std::string> text = readSmallFile(file, 64 * 1024);
    std::optional<json::Value> doc = text ? json::parse(*text) : std::nullopt;
    if (!doc || !doc->isObject())
        return w;
    for (const auto& [key, value] : doc->members()) {
        // Words for people, a line each: nothing that could break the window.
        if (!value.isString() || value.str().empty() || value.str().size() > 300)
            continue;
        if (key == "lang")
            w.m_lang = widen(value.str());
        else
            w.m_said[key] = widen(value.str());
    }
    return w;
}

std::wstring Words::say(const char* key, std::wstring_view version, std::wstring_view holder) const
{
    std::wstring s;
    if (auto it = m_said.find(std::string_view(key)); it != m_said.end())
        s = it->second;
    else
        for (const auto& [k, english] : kEnglish)
            if (std::string_view(k) == key)
                s = english;
    fill(s, L"{version}", version);
    fill(s, L"{holder}", holder);
    return s;
}

bool Words::rtl() const
{
    std::wstring primary = lower(m_lang.substr(0, m_lang.find_first_of(L"-_")));
    for (const wchar_t* l : { L"ar", L"he", L"iw", L"fa", L"ur", L"ps", L"sd", L"ug", L"yi", L"dv", L"ckb", L"ks" })
        if (primary == l)
            return true;
    return false;
}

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
    if (m_buttonFont)
        DeleteObject(m_buttonFont);
    if (m_backdrop)
        DeleteObject(m_backdrop);
}

bool UpdateNotice::create(HMONITOR monitor, std::wstring version, Words words, UINT showAfterMs)
{
    m_thread = GetCurrentThreadId();
    // The thread's message queue, made now: without a window, the job ends the loop with a message to it.
    MSG peek;
    PeekMessageW(&peek, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    m_version = std::move(version);
    m_words = std::move(words);
    m_rtl = m_words.rtl();
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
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
    makeFormats();
    // On the taskbar with Portal's icon, but with no caption: the frame is there only for the system's shadow.
    m_hwnd =
        CreateWindowExW(WS_EX_APPWINDOW, kClass, title().c_str(), WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                        0, 0, 1, 1, nullptr, nullptr, wc.hInstance, this);
    if (!m_hwnd)
        return false;
    // Cancel, the system's own push button; its focus ring shows only once the keyboard is used.
    m_cancel = CreateWindowExW(0, WC_BUTTONW, m_words.say("button.cancel").c_str(), WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 1, 1,
                               m_hwnd, nullptr, wc.hInstance, nullptr);
    SendMessageW(m_hwnd, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS | UISF_HIDEACCEL), 0);
    // The progress bar as the system's own control, for UI Automation: it covers no pixels (an empty region), and the
    // window draws the bar where it is.
    m_bar = CreateWindowExW(0, PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 1, 1, m_hwnd, nullptr, wc.hInstance, nullptr);
    if (m_bar) {
        SetWindowRgn(m_bar, CreateRectRgn(0, 0, 0, 0), FALSE);
        SendMessageW(m_bar, PBM_SETRANGE32, 0, 1000);
    }
    applyFrame(m_hwnd, m_look.dark);
    place(monitor);
    makeButtonLook();
    refit();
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
    m_height = 104.0f + (14.0f + 19.0f + 13.0f) * (m_text - 1.0f) + m_extra;
    // It stays centred where it is: taller or shorter by as much above as below.
    RECT r;
    GetWindowRect(m_hwnd, &r);
    int w = static_cast<int>(std::lround(dip(kWidth))), h = static_cast<int>(std::lround(dip(m_height)));
    SetWindowPos(m_hwnd, nullptr, (r.left + r.right - w) / 2, (r.top + r.bottom - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    float barTop = 28.0f + 14.0f * m_text + 19.0f * m_text + 13.0f * m_text + m_extra;
    if (m_bar)
        SetWindowPos(m_bar, nullptr, static_cast<int>(dip(kTextLeft)), static_cast<int>(dip(barTop)),
                     static_cast<int>(dip(kTextRight - kTextLeft)), static_cast<int>(dip(4)), SWP_NOZORDER | SWP_NOACTIVATE);
    placeCancel();
    dropResources();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

D2D1_RECT_F UpdateNotice::side(D2D1_RECT_F r) const
{
    return m_rtl ? D2D1::RectF(kWidth - r.right, r.top, kWidth - r.left, r.bottom) : r;
}

void UpdateNotice::placeCancel()
{
    if (!m_cancel)
        return;
    // Right edge at 376, centred on the title and the second line: the title's ascender top to the line's foot.
    const float t = m_text, titleBase = 28.0f + 14.0f * t, lineBase = titleBase + 19.0f * t;
    float top = ((titleBase - 12.0f * t) + (lineBase + 3.0f * t + m_extra)) / 2.0f - kCancelH / 2.0f;
    D2D1_RECT_F b = side(D2D1::RectF(kTextRight - kCancelW, top, kTextRight, top + kCancelH));
    SetWindowPos(m_cancel, nullptr, static_cast<int>(std::lround(dip(b.left))), static_cast<int>(std::lround(dip(b.top))),
                 static_cast<int>(std::lround(dip(kCancelW))), static_cast<int>(std::lround(dip(kCancelH))),
                 SWP_NOZORDER | SWP_NOACTIVATE | (m_visible && closable() && !m_closing ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
}

// Cancel in the window's type at this monitor's scale, and in the system's dark button look on a dark window.
void UpdateNotice::makeButtonLook()
{
    if (!m_cancel)
        return;
    if (m_buttonFont)
        DeleteObject(m_buttonFont);
    m_buttonFont = CreateFontW(-static_cast<int>(std::lround(dip(12.0f))), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                               hasMica() ? L"Segoe UI Variable Text" : L"Segoe UI");
    SendMessageW(m_cancel, WM_SETFONT, reinterpret_cast<WPARAM>(m_buttonFont), TRUE);
    SetWindowTheme(m_cancel, m_look.dark && !m_look.highContrast ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    if (m_backdrop)
        DeleteObject(m_backdrop);
    m_backdrop = CreateSolidBrush(m_look.highContrast ? GetSysColor(COLOR_WINDOW)
                                  : m_look.dark       ? RGB(0x0b, 0x09, 0x11)
                                                      : RGB(0xf3, 0xf0, 0xf8));
    InvalidateRect(m_cancel, nullptr, TRUE);
}

void UpdateNotice::makeFormats()
{
    if (!m_dwrite)
        return;
    const wchar_t* face = hasMica() ? L"Segoe UI Variable Text" : L"Segoe UI";
    const wchar_t* lang = m_words.lang().c_str();
    m_dwrite->CreateTextFormat(face, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                               14.0f * m_text, lang, m_titleFormat.ReleaseAndGetAddressOf());
    m_dwrite->CreateTextFormat(face, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                               12.0f * m_text, lang, m_lineFormat.ReleaseAndGetAddressOf());
    // The title stays on its line and ends with an ellipsis; the second line wraps (translations run long).
    if (m_titleFormat) {
        m_titleFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        ComPtr<IDWriteInlineObject> ellipsis;
        m_dwrite->CreateEllipsisTrimmingSign(m_titleFormat.Get(), ellipsis.GetAddressOf());
        m_titleFormat->SetTrimming(&trim, ellipsis.Get());
    }
    if (m_lineFormat) {
        m_lineFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        // Every line 17 px apart at 100%, as the window grows by.
        m_lineFormat->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, kLinePitch * m_text, 13.5f * m_text);
    }
    // Right to left: the text reads from the right edge of its column.
    for (IDWriteTextFormat* f : { m_titleFormat.Get(), m_lineFormat.Get() })
        if (f && m_rtl)
            f->SetReadingDirection(DWRITE_READING_DIRECTION_RIGHT_TO_LEFT);
}

float UpdateNotice::textRight() const
{
    return closable() ? kTextRightBesideCancel : kTextRight;
}

void UpdateNotice::refit()
{
    if (!m_hwnd || !m_lineFormat)
        return;
    std::wstring s = secondLine();
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(m_dwrite->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), m_lineFormat.Get(), textRight() - kTextLeft, 1000.0f,
                                          &layout)))
        return;
    DWRITE_TEXT_METRICS tm{};
    layout->GetMetrics(&tm);
    // Up to three lines; the window grows by each one past the first.
    int lines = std::clamp(static_cast<int>(tm.lineCount), 1, kMaxLines);
    float extra = static_cast<float>(lines - 1) * kLinePitch * m_text;
    if (std::abs(extra - m_extra) < 0.5f)
        return;
    m_extra = extra;
    relayout();
}

std::wstring UpdateNotice::title() const
{
    // The taskbar title is the title: Portal didn't update after a roll back.
    return m_words.say(titleKey());
}

const char* UpdateNotice::titleKey() const
{
    return failed() ? "title.failed" : m_stage == Stage::Opening ? "title.done" : "title.updating";
}

void UpdateNotice::waitingFor(std::wstring holder)
{
    if (!m_hwnd || m_closing)
        return;
    if (!m_waitSince)
        m_waitSince = GetTickCount64();
    if (holder != m_holder) {
        m_holder = std::move(holder);
        if (m_stage == Stage::WaitingForGame) {
            if (m_bar)
                SetWindowTextW(m_bar, secondLine().c_str());
            refit();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
    }
    setStage(Stage::WaitingForGame);
}

// Once a second while it is up: the words that change with time.
void UpdateNotice::everySecond()
{
    ULONGLONG now = GetTickCount64();
    bool changed = m_stage == Stage::Swapping && m_swapStarted && now - m_swapStarted > kSlowSwapMs;
    if (m_stage == Stage::WaitingForGame && !m_nagged && m_waitSince && now - m_waitSince >= kNagAfterMs) {
        m_nagged = changed = true;
        // Once, on the taskbar: it has been a while, something is asked, and the window never takes focus.
        FLASHWINFO f{ sizeof(f), m_hwnd, FLASHW_TRAY, 1, 0 };
        FlashWindowEx(&f);
    }
    if (!changed)
        return;
    if (m_bar)
        SetWindowTextW(m_bar, secondLine().c_str());
    refit();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

bool UpdateNotice::sweeping() const
{
    bool known = m_stage == Stage::Opening || (m_stage == Stage::Swapping && m_total > 0);
    // The bar shows only while swapping: while it waits nothing is happening yet.
    return m_visible && !m_look.reducedMotion && !known && m_stage == Stage::Swapping;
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

void UpdateNotice::reveal(bool fade)
{
    if (m_visible || m_closing)
        return;
    m_visible = true;
    m_shownAt = GetTickCount64();
    // Fades in, layered only for that long: a layered window has no system shadow.
    if (fade && !m_look.reducedMotion) {
        SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE) | WS_EX_LAYERED);
        SetLayeredWindowAttributes(m_hwnd, 0, 0, LWA_ALPHA);
        m_fadeFrom = GetTickCount64();
        SetTimer(m_hwnd, kFadeTimer, 8, nullptr);
    }
    // Never takes the keyboard from whatever the person is doing, and never sits on top of it.
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    placeCancel();
    animate();
    SetTimer(m_hwnd, kSlowTimer, 1000, nullptr);
}

void UpdateNotice::setStage(Stage s)
{
    if (s == m_stage)
        return;
    if (!m_hwnd) {
        m_stage = s;  // no window to tell
        return;
    }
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
    SetWindowTextW(m_hwnd, title().c_str());
    if (wasClosable != closable())
        placeCancel();
    refit();
    animate();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void UpdateNotice::progress(const up::Progress& p)
{
    if (!m_hwnd || m_closing)
        return;
    if (p.phase == up::Phase::Waiting) {
        if (closable())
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

void UpdateNotice::swapping(bool on)
{
    if (!m_hwnd || on == m_blockingShutdown)
        return;
    m_blockingShutdown = on;
    if (on)
        ShutdownBlockReasonCreate(m_hwnd, m_words.say("line.swapping", m_version).c_str());
    else
        ShutdownBlockReasonDestroy(m_hwnd);
}

void UpdateNotice::closeWhen(std::function<bool()> ready, UINT maxMs)
{
    m_closing = true;
    placeCancel();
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
    for (UINT_PTR t : { kShowTimer, kFrameTimer, kCloseTimer, kSlowTimer, kFadeTimer })
        KillTimer(m_hwnd, t);
    m_framing = false;
    DestroyWindow(m_hwnd);  // WM_DESTROY ends the message loop
}

std::wstring UpdateNotice::secondLine() const
{
    switch (m_stage) {
        case Stage::Waiting:
            return m_words.say("line.waiting", m_version, L"Portal");
        case Stage::WaitingForGame:
            return m_words.say(m_nagged ? "line.waitingLong" : "line.waiting", m_version, m_holder);
        case Stage::Swapping:
            if (m_swapStarted && GetTickCount64() - m_swapStarted > kSlowSwapMs)
                return m_words.say("line.slow", m_version);
            return m_words.say("line.swapping", m_version);
        case Stage::Opening:
            return m_words.say("line.opening", m_version);
        case Stage::RolledBack:
            return m_words.say("line.rolledBack", m_version);
        case Stage::Unchanged:
            return m_words.say("line.unchanged", m_version);
        case Stage::Broken:
            return m_words.say("line.broken", m_version);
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

    // Portal's mark at the size this monitor wants, scaled down from the icon's own pixels so the art stays crisp.
    int px = static_cast<int>(std::lround(dip(kMarkSize)));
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
    COLORREF ink = hc ? GetSysColor(COLOR_WINDOWTEXT) : dark ? RGB(0xf4, 0xf0, 0xfb) : RGB(0x17, 0x11, 0x1f);
    COLORREF line = hc ? GetSysColor(COLOR_WINDOWTEXT) : dark ? RGB(0xb1, 0xa6, 0xca) : RGB(0x55, 0x48, 0x6d);
    COLORREF track = hc ? GetSysColor(COLOR_WINDOW) : dark ? RGB(0x1e, 0x1a, 0x29) : RGB(0xe2, 0xdc, 0xea);
    COLORREF fill = hc     ? GetSysColor(COLOR_HIGHLIGHT)
                    : dark ? m_look.portalAccent.value_or(RGB(0xb4, 0x6c, 0xff))
                           : (m_look.portalAccent ? darkenedForWhite(*m_look.portalAccent) : RGB(0x90, 0x56, 0xcc));

    // Whole device pixels for every edge: a DIP rounded to the pixel it falls on.
    auto snap = [this](float v) { return std::round(v * m_scale) / m_scale; };
    const float t = m_text;
    const float titleBase = 28.0f + 14.0f * t, lineBase = titleBase + 19.0f * t, barTop = snap(lineBase + 13.0f * t + m_extra);
    const float barBottom = barTop + 4.0f, width = kWidth, height = m_height;
    const float right = textRight();

    m_target->BeginDraw();
    m_target->Clear(color(bg));
    ComPtr<ID2D1SolidColorBrush> brush;
    m_target->CreateSolidColorBrush(color(ink), brush.GetAddressOf());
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
        // Centred on the text block as laid out, the title's ascender top to the bar's foot: 30 to 78 at 100%, so top
        // 36, and half a line lower for each line the second one wraps onto. 36 wide at x 24: 12 to the text at 72.
        float textTop = titleBase - 12.0f * t;
        float top = snap((textTop + barBottom) / 2.0f - kMarkSize / 2.0f);
        m_target->DrawBitmap(m_icon.Get(), side(D2D1::RectF(24.0f, top, 24.0f + kMarkSize, top + kMarkSize)), 1.0f,
                             D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    }

    // A column from x 72 to `right`, its first baseline at `baseline`, `lines` lines at most (no more is drawn).
    auto text = [&](const std::wstring& s, IDWriteTextFormat* f, float baseline, COLORREF c, int lines) {
        ComPtr<IDWriteTextLayout> layout;
        if (!f || FAILED(m_dwrite->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), f, right - kTextLeft, 1000.0f, &layout)))
            return;
        DWRITE_LINE_METRICS lm{};
        UINT32 n = 0;
        layout->GetLineMetrics(&lm, 1, &n);
        D2D1_RECT_F col = side(D2D1::RectF(kTextLeft, snap(baseline) - lm.baseline, right, 0));
        col.bottom = col.top + lm.height * static_cast<float>(lines);
        brush->SetColor(color(c));
        m_target->PushAxisAlignedClip(D2D1::RectF(col.left - 8.0f, col.top - 8.0f, col.right + 8.0f, col.bottom),
                                      D2D1_ANTIALIAS_MODE_ALIASED);
        m_target->DrawTextLayout(D2D1::Point2F(col.left, col.top), layout.Get(), brush.Get());
        m_target->PopAxisAlignedClip();
    };
    text(m_words.say(titleKey()), m_titleFormat.Get(), titleBase, ink, 1);
    text(secondLine(), m_lineFormat.Get(), lineBase, line, kMaxLines);

    // The bar, only while swapping and once done: files put in place over files to put in place. Without a total, a
    // segment sweeps across; with animations off, the whole track in the fill colour at 30%, which reads as working
    // and never as part done. Waiting, there is none. Rolled back, a 24 px stub in the error colour where the bar
    // starts, with no track: it reads as "stopped" at a glance, before a word is read.
    D2D1_RECT_F bar = D2D1::RectF(kTextLeft, barTop, kTextRight, barBottom);
    if (m_stage == Stage::RolledBack || m_stage == Stage::Unchanged) {
        brush->SetColor(color(hc ? GetSysColor(COLOR_WINDOWTEXT) : dark ? RGB(0xff, 0x5d, 0x7c) : RGB(0xc1, 0x1f, 0x43)));
        m_target->FillRoundedRectangle(D2D1::RoundedRect(side(D2D1::RectF(bar.left, bar.top, bar.left + 24.0f, bar.bottom)), 2.0f, 2.0f),
                                       brush.Get());
    }
    if (m_stage != Stage::Swapping && m_stage != Stage::Opening) {
        if (m_target->EndDraw() == D2DERR_RECREATE_TARGET)
            dropResources();
        return;
    }
    const D2D1_RECT_F onScreen = side(bar);
    brush->SetColor(color(track));
    m_target->FillRoundedRectangle(D2D1::RoundedRect(onScreen, 2.0f, 2.0f), brush.Get());
    if (hc) {
        brush->SetColor(color(GetSysColor(COLOR_WINDOWTEXT)));
        float half = 0.5f / m_scale;
        m_target->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(onScreen.left - half, onScreen.top - half, onScreen.right + half, onScreen.bottom + half), 2.0f,
                              2.0f),
            brush.Get(), 1.0f / m_scale);
    }
    float w = bar.right - bar.left;
    bool known = m_stage == Stage::Opening || (m_stage == Stage::Swapping && m_total > 0);
    if (known) {
        float f = static_cast<float>(m_fraction);
        if (f > 0) {
            brush->SetColor(color(fill));
            m_target->FillRoundedRectangle(
                D2D1::RoundedRect(side(D2D1::RectF(bar.left, bar.top, bar.left + std::max(4.0f, w * f), bar.bottom)), 2.0f, 2.0f),
                brush.Get());
        }
    } else if (m_look.reducedMotion) {
        brush->SetColor(color(fill, 0.3f));
        m_target->FillRoundedRectangle(D2D1::RoundedRect(onScreen, 2.0f, 2.0f), brush.Get());
    } else {
        float seg = w * 0.26f;
        float x0 = bar.left - seg + (w + seg) * static_cast<float>(ease(m_sweep));
        brush->SetColor(color(fill));
        m_target->PushAxisAlignedClip(onScreen, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        m_target->FillRoundedRectangle(D2D1::RoundedRect(side(D2D1::RectF(x0, bar.top, x0 + seg, bar.bottom)), 2.0f, 2.0f), brush.Get());
        m_target->PopAxisAlignedClip();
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
        case WM_NCHITTEST:
            return HTCAPTION;  // never a sizing edge: the window moves from anywhere (Cancel is its own window)
        case WM_QUERYENDSESSION:
            // Half way through the swap: not yet. Should Windows go on anyway, the journal and the RunOnce entry
            // finish it at the next sign-in. Windows shows the reason beside a window it can see: in the swap's
            // first second the window is still hidden, so it shows now, at once.
            if (m_blockingShutdown && !m_visible) {
                KillTimer(m_hwnd, kShowTimer);
                reveal(false);
            }
            return m_blockingShutdown ? FALSE : TRUE;
        case WM_COMMAND:
            if (reinterpret_cast<HWND>(lp) == m_cancel && HIWORD(wp) == BN_CLICKED)
                PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
            return 0;
        case WM_CTLCOLORBTN:
            return reinterpret_cast<LRESULT>(m_backdrop ? m_backdrop : GetSysColorBrush(COLOR_WINDOW));
        case WM_KEYDOWN:
            // The keyboard reaches Cancel with Tab, and from then on its focus ring shows.
            if (wp == VK_TAB && m_cancel && IsWindowVisible(m_cancel)) {
                SendMessageW(m_hwnd, WM_CHANGEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS), 0);
                SetFocus(m_cancel);
                return 0;
            }
            break;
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
            // Direct2D presents the whole client: Cancel draws itself again on top.
            if (m_cancel && IsWindowVisible(m_cancel))
                RedrawWindow(m_cancel, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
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
            makeButtonLook();
            return 0;
        }
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
        case WM_DWMCOLORIZATIONCOLORCHANGED: {
            m_look = readSystemLook(m_hwnd);
            applyFrame(m_hwnd, m_look.dark);
            makeButtonLook();
            float text = textScale();
            if (text != m_text) {
                m_text = text;
                makeFormats();
                m_extra = 0;
                relayout();
                refit();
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
            } else if (wp == kFadeTimer) {
                double f = std::min(1.0, static_cast<double>(GetTickCount64() - m_fadeFrom) / kFadeMs);
                double eased = 1.0 - std::pow(1.0 - f, 3.0);  // ease-out
                SetLayeredWindowAttributes(m_hwnd, 0, static_cast<BYTE>(std::lround(255.0 * eased)), LWA_ALPHA);
                if (f >= 1.0) {
                    KillTimer(m_hwnd, kFadeTimer);
                    SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE) & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
                    RedrawWindow(m_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
                }
            } else if (wp == kSlowTimer) {
                everySecond();
            } else if (wp == kCloseTimer) {
                tick();
            }
            return 0;
        case WM_DESTROY:
            SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
            m_hwnd = m_bar = m_cancel = nullptr;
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
