// SPDX-License-Identifier: GPL-3.0-only
// PortalUpdate.exe's window (installer/ui/DESIGN.md, "PortalUpdate.exe: the window for a launcher update"): a notice,
// not a decision. Portal's mark, two lines and a bar, in the page's colours, drawn with Direct2D. It shows only when
// the update takes more than a second, never takes the keyboard and is never on top, and once up stays at least
// 600 ms so it never flickers. While it waits for Portal to close it can be closed, which stops the update; once
// files move it cannot.
#pragma once

#include "system_info.h"
#include "util.h"

#include <portal/update.h>

#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <functional>
#include <string>

namespace installer {

namespace up = portal::update;

class UpdateNotice {
   public:
    enum class Stage { Waiting, Swapping, Opening, RolledBack, Unchanged, Broken };

    UpdateNotice();
    ~UpdateNotice();
    UpdateNotice(const UpdateNotice&) = delete;
    UpdateNotice& operator=(const UpdateNotice&) = delete;

    // Made hidden, centred on `monitor` (the primary one when null), shown after `showAfterMs` if still there.
    // `version` is the one being put in, for the second line.
    bool create(HMONITOR monitor, std::wstring version, UINT showAfterMs);
    HWND hwnd() const { return m_hwnd; }

    // The engine's progress: Waiting while Portal closes, Applying while files move.
    void progress(const up::Progress& p);
    // A last word. Shown only if the window is up already: the outcome never brings it up by itself.
    void show(Stage stage);
    // Closing it while it waits (its close button, Alt+F4) calls this.
    void onCancel(std::function<void()> fn) { m_onCancel = std::move(fn); }

    // Goes now if it never showed, else after its 600 ms, once `ready` says so or `maxMs` went by; then the message
    // loop ends.
    void closeWhen(std::function<bool()> ready, UINT maxMs);
    void close() { closeWhen(nullptr, 0); }

   private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);
    void setStage(Stage s);
    void reveal();
    void place(HMONITOR monitor);
    void relayout();
    void paint();
    void makeResources();
    void dropResources();
    void tick();
    void end();
    // The sweep runs only while it is on the screen and there is no total to show (and animations are on).
    bool sweeping() const;
    void animate();
    bool closable() const { return m_stage == Stage::Waiting; }
    RECT closeButton() const;  // in pixels
    std::wstring secondLine() const;
    float dip(float v) const { return v * m_scale; }

    HWND m_hwnd = nullptr, m_bar = nullptr;
    DWORD m_thread = 0;
    Stage m_stage = Stage::Waiting;
    std::wstring m_version;
    uint64_t m_done = 0, m_total = 0;
    double m_fraction = 0;  // never goes back
    ULONGLONG m_swapStarted = 0, m_shownAt = 0, m_closeBy = 0;
    bool m_visible = false, m_closing = false, m_hover = false, m_pressed = false, m_tracking = false, m_framing = false;
    double m_sweep = 0;             // 0..1 through the 1.1 s sweep
    float m_scale = 1, m_text = 1;  // device pixels per DIP; Windows' text size
    float m_height = 104;           // in DIPs, taller with larger text
    SystemLook m_look;
    std::function<void()> m_onCancel;
    std::function<bool()> m_ready;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2d;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwrite;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_target;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_icon;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_titleFormat, m_lineFormat, m_glyphFormat;
};

}  // namespace installer
