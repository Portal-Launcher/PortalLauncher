// SPDX-License-Identifier: GPL-3.0-only
// The installer's window: a frameless, rounded window with the system backdrop, the page in WebView2 over it,
// and the bridge between the page and the engine (tools/dev/INSTALLER.md, "The bridge").
#pragma once

#include "args.h"
#include "json.h"
#include "opened.h"
#include "operations.h"
#include "pack.h"
#include "system_info.h"
#include "worker.h"

// objbase.h defines what WebView2.h is written in (interface, COM types); lean windows.h leaves it out.
#include <objbase.h>

#include <WebView2.h>
#include <wrl/client.h>

#include <atomic>
#include <future>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace installer {

inline constexpr wchar_t kHostWindowClass[] = L"PortalLauncherInstaller.Window";
inline constexpr UINT WM_APP_ACTIVATE = WM_APP + 2;  // a second start asks the first to come forward

class Host {
   public:
    Host(const Args& args, Mode mode, std::optional<Installed> installed);
    // --not-opened: the page opens on "Portal didn't open", about this start.
    void notOpened(Opened o) { m_notOpened = std::move(o); }
    // The page never said it was ready (a WebView2 that cannot run it), so the window went: the caller does the
    // work with the native window instead.
    bool fellBack() const { return m_fellBack; }
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    bool create();
    int run();  // the message loop; returns the exit code

   private:
    // window (host_window.cpp)
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);
    void layout();
    void lookChanged();
    // Closes the window, or when work is running: from the page, once it is done (a download stops); from
    // outside (Alt+F4, the taskbar), the page is asked first.
    void requestClose(bool fromPage = true);
    json::Value systemJson() const;
    void sendFolder();
    void beginDrag();
    void bringForward();

    // WebView2 (host_webview.cpp)
    void startWebView();
    HRESULT onEnvironment(HRESULT hr, ICoreWebView2Environment* env);
    HRESULT onController(HRESULT hr, ICoreWebView2Controller* controller);
    HRESULT createController();
    void configure();
    void serve(ICoreWebView2WebResourceRequestedEventArgs* args);
    void reveal();
    // Logs how long after the process started a step of the start-up was reached.
    void mark(const wchar_t* step) const;
    void shutdownWebView();
    void send(const json::Value& message);

    // bridge (host_bridge.cpp)
    void onMessage(const std::string& text);
    void sendHello();
    void fetchReleases(bool prereleases);
    void choose(const std::string& version);
    void replan();
    void setOption(const std::string& key, const json::Value& value);
    void browse();
    // What the page's start asks for: install, update, version, repair or uninstall, and the version.
    void startAction(const std::string& action, const std::string& version);
    void start();
    void cancel();
    void openUrl(const std::string& url);
    void finishJob();
    void pollRunning();
    void flushProgress();
    // The page's Open Portal (and Open in safe mode, Try again): starts it, then tells the page with `opened`
    // whether it came up.
    void openPortal(bool safeMode);
    void pollOpened();
    void sendError(const up::Error& e);
    fs::path targetDir() const;
    void forgetUnfinishedInstall();

    Args m_args;
    Mode m_mode;
    std::optional<Installed> m_installed;
    HWND m_hwnd = nullptr;
    SystemLook m_look;
    bool m_closing = false;
    ULONGLONG m_closeAskedAt = 0;  // the page was asked whether to stop, for a close from outside
    bool m_servedFirst = false;
    bool m_controllerAsked = false;
    bool m_revealed = false;
    ULONGLONG m_startedAt = 0;

    // the page
    UiPack m_pack;
    std::shared_future<bool> m_packReady;
    std::shared_future<bool> m_sounds;
    fs::path m_dataFolder;
    Microsoft::WRL::ComPtr<ICoreWebView2Environment> m_env;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> m_controller;
    Microsoft::WRL::ComPtr<ICoreWebView2> m_web;
    bool m_pageReady = false;
    bool m_everReady = false;      // the page said ready at least once
    bool m_webViewFailed = false;  // its environment could not be made: no page will come
    bool m_fellBack = false;
    void fallBack(const wchar_t* why);
    // No page will come: the native window, at once (the page timer, fired now) once the window is there.
    void webViewFailed()
    {
        m_webViewFailed = true;
        if (m_hwnd && !m_everReady)
            SetTimer(m_hwnd, 4, 0, nullptr);  // kPageTimer (host_window.cpp)
    }
    bool m_browserExited = false;
    int m_webViewTries = 0;

    // what the page chose
    struct Choices {
        fs::path dir;
        bool autoUpdate = true;
        bool desktopShortcut = false;
        bool startMenu = true;
        bool launchAfter = true;
        bool statistics = true;  // asked on a first install only (the welcome screen says so, Options has the switch)
    } m_choices;
    std::vector<up::Release> m_releases;
    bool m_releasesLoaded = false;
    bool m_fetching = false;
    bool m_prereleases = false;
    std::optional<up::Release> m_target;
    std::optional<up::Plan> m_plan;
    unsigned m_planSeq = 0;
    bool m_running = false;  // Portal is open

    // the job
    bool m_busy = false;
    std::atomic<bool> m_startPending = false;  // the page asked to start before the plan was there
    std::atomic<bool> m_applying = false;
    OpenWatch m_openWatch;
    std::optional<Opened> m_notOpened;
    std::stop_source m_stop;
    std::mutex m_progressLock;
    std::optional<up::Progress> m_pendingProgress;
    // Files, for "212 of 415": while downloading, what the staging folder's `verified` list holds (the engine's
    // own record, README "A staging folder") out of the plan's files to fetch; while applying, the engine's count.
    fs::path m_verifiedList;
    int64_t m_filesTotal = 0, m_filesDone = 0;
    ULONGLONG m_filesReadAt = 0;
    int m_exitCode = 0;
    // Last, so it is the first to go: its thread finishes the job in hand before anything it uses is gone.
    Worker m_worker;
};

}  // namespace installer
