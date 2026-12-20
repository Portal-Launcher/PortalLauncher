// SPDX-License-Identifier: GPL-3.0-only
// The small native window: the launcher's own update (--apply), and the whole installer on a PC without
// the WebView2 runtime. A title, one line of status and a progress bar, drawn with Direct2D over the
// system backdrop.
#pragma once

#include "system_info.h"
#include "util.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <functional>
#include <string>

namespace installer {

class ProgressWindow {
   public:
    ProgressWindow();
    ~ProgressWindow();
    ProgressWindow(const ProgressWindow&) = delete;
    ProgressWindow& operator=(const ProgressWindow&) = delete;

    // Made hidden. `showAfterMs` = 0 shows it at once.
    bool create(const std::wstring& title, const std::wstring& status, UINT showAfterMs);
    HWND hwnd() const { return m_hwnd; }

    void setTitle(const std::wstring& title);
    void setStatus(const std::wstring& status);
    // 0..1; below 0 runs the bar without a known end.
    void setProgress(double fraction);
    // Called when the person closes it (Esc, Alt+F4). Not set: closing is refused.
    void onCloseRequested(std::function<void()> fn) { m_onClose = std::move(fn); }
    void finish();  // destroys it and ends the message loop

   private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);
    void paint();
    void makeDeviceResources();
    void dropDeviceResources();
    void updateText();

    HWND m_hwnd = nullptr;
    std::wstring m_title, m_status;
    double m_fraction = -1;
    double m_spin = 0;
    bool m_visible = false;
    SystemLook m_look;
    std::function<void()> m_onClose;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2d;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwrite;
    Microsoft::WRL::ComPtr<IWICImagingFactory> m_wic;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_target;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_icon;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_titleFormat, m_statusFormat;
};

}  // namespace installer
