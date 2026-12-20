// SPDX-License-Identifier: GPL-3.0-only
// WebView2: the page, served from memory, with everything a browser adds turned off.
#include "host.h"

#include "places.h"

#include <WebView2EnvironmentOptions.h>
#include <shlwapi.h>
#include <wrl.h>

#include <algorithm>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace installer {

namespace {

// Never resolved: every request to it is answered from the pack, and nothing else is allowed.
constexpr wchar_t kOrigin[] = L"https://installer.invalid";
constexpr wchar_t kHeaders[] =
    L"Content-Security-Policy: default-src 'self' data: blob:; style-src 'self' 'unsafe-inline'; script-src 'self'; connect-src 'self'; "
    L"object-src 'none'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
    L"X-Content-Type-Options: nosniff\r\n"
    L"Cache-Control: no-store\r\n";

class CoTaskString {
   public:
    ~CoTaskString() { CoTaskMemFree(m_p); }
    LPWSTR* put() { return &m_p; }
    const wchar_t* get() const { return m_p ? m_p : L""; }

   private:
    LPWSTR m_p = nullptr;
};

bool sameOrigin(const wchar_t* uri)
{
    size_t n = wcslen(kOrigin);
    return _wcsnicmp(uri, kOrigin, n) == 0 && (uri[n] == L'/' || uri[n] == 0);
}

}  // namespace

void Host::startWebView()
{
    wchar_t name[64];
    swprintf_s(name, L"PortalLauncherInstaller.%lu.webview", GetCurrentProcessId());
    m_dataFolder = places().temp / name;
    m_controllerAsked = false;
    mark(L"web view starting");

    // Transparent from the very first frame, before the controller is there to be told.
    SetEnvironmentVariableW(L"WEBVIEW2_DEFAULT_BACKGROUND_COLOR", L"00000000");
    auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    std::wstring lang = widen(m_look.lang);
    options->put_Language(lang.c_str());
    // Nothing the page needs talks to the network, and no Edge sign-in, first-run or crash upload either.
    options->put_AdditionalBrowserArguments(
        L"--disable-background-networking --disable-component-update --disable-sync --no-first-run "
        L"--disable-features=msSmartScreenProtection,msWebOOUI,msPdfOOUI,ElasticOverscroll");
    if (ComPtr<ICoreWebView2EnvironmentOptions2> o2; SUCCEEDED(options.As(&o2)))
        o2->put_ExclusiveUserDataFolderAccess(TRUE);

    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, m_dataFolder.c_str(), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([this](HRESULT result, ICoreWebView2Environment* env) {
            return onEnvironment(result, env);
        }).Get());
    if (FAILED(hr)) {
        logLine(L"WebView2 did not start: " + std::to_wstring(hr));
        webViewFailed();
    }
}

HRESULT Host::onEnvironment(HRESULT hr, ICoreWebView2Environment* env)
{
    if (FAILED(hr) || !env) {
        logLine(L"WebView2 environment failed: " + std::to_wstring(hr));
        webViewFailed();
        return S_OK;
    }
    m_env = env;
    mark(L"browser started");
    if (ComPtr<ICoreWebView2Environment5> env5; SUCCEEDED(m_env.As(&env5))) {
        EventRegistrationToken token;
        env5->add_BrowserProcessExited(
            Callback<ICoreWebView2BrowserProcessExitedEventHandler>([this](ICoreWebView2Environment*,
                                                                           ICoreWebView2BrowserProcessExitedEventArgs*) {
                m_browserExited = true;
                return S_OK;
            }).Get(),
            &token);
    }
    // The window may still be on its way: create() makes the controller once it is there.
    return m_hwnd && !m_controllerAsked ? createController() : S_OK;
}

HRESULT Host::createController()
{
    m_controllerAsked = true;
    return m_env->CreateCoreWebView2Controller(
        m_hwnd,
        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([this](HRESULT result, ICoreWebView2Controller* controller) {
            return onController(result, controller);
        }).Get());
}

HRESULT Host::onController(HRESULT hr, ICoreWebView2Controller* controller)
{
    if (FAILED(hr) || !controller || !m_hwnd) {
        logLine(L"WebView2 controller failed: " + std::to_wstring(hr));
        return S_OK;
    }
    m_controller = controller;
    mark(L"web view made");
    m_controller->get_CoreWebView2(m_web.ReleaseAndGetAddressOf());
    // Hidden until the page has loaded, over a transparent background: the backdrop shows until then, and
    // the page fades itself in. There is never a white frame.
    m_controller->put_IsVisible(FALSE);
    if (ComPtr<ICoreWebView2Controller2> c2; SUCCEEDED(m_controller.As(&c2)))
        c2->put_DefaultBackgroundColor(COREWEBVIEW2_COLOR{ 0, 0, 0, 0 });
    layout();
    configure();
    m_web->Navigate((std::wstring(kOrigin) + L"/index.html").c_str());
    return S_OK;
}

void Host::configure()
{
    ComPtr<ICoreWebView2Settings> s;
    m_web->get_Settings(s.GetAddressOf());
#ifdef PORTAL_INSTALLER_DEVTOOLS
    const BOOL dev = TRUE;
#else
    const BOOL dev = FALSE;
#endif
    s->put_AreDevToolsEnabled(dev);
    s->put_AreDefaultContextMenusEnabled(dev);
    s->put_IsZoomControlEnabled(FALSE);
    s->put_IsStatusBarEnabled(FALSE);
    s->put_IsBuiltInErrorPageEnabled(FALSE);
    s->put_AreDefaultScriptDialogsEnabled(FALSE);
    s->put_AreHostObjectsAllowed(FALSE);
    s->put_IsWebMessageEnabled(TRUE);
    s->put_IsScriptEnabled(TRUE);
    if (ComPtr<ICoreWebView2Settings3> s3; SUCCEEDED(s.As(&s3)))
        s3->put_AreBrowserAcceleratorKeysEnabled(dev);  // F5, Ctrl+F, Ctrl+P, F12 and the rest
    if (ComPtr<ICoreWebView2Settings4> s4; SUCCEEDED(s.As(&s4))) {
        s4->put_IsGeneralAutofillEnabled(FALSE);
        s4->put_IsPasswordAutosaveEnabled(FALSE);
    }
    if (ComPtr<ICoreWebView2Settings5> s5; SUCCEEDED(s.As(&s5)))
        s5->put_IsPinchZoomEnabled(FALSE);
    if (ComPtr<ICoreWebView2Settings6> s6; SUCCEEDED(s.As(&s6)))
        s6->put_IsSwipeNavigationEnabled(FALSE);
    if (ComPtr<ICoreWebView2Settings8> s8; SUCCEEDED(s.As(&s8)))
        s8->put_IsReputationCheckingRequired(FALSE);
    if (ComPtr<ICoreWebView2_13> w13; SUCCEEDED(m_web.As(&w13))) {
        ComPtr<ICoreWebView2Profile> profile;
        if (SUCCEEDED(w13->get_Profile(profile.GetAddressOf())) && profile)
            profile->put_PreferredColorScheme(COREWEBVIEW2_PREFERRED_COLOR_SCHEME_AUTO);
    }

    EventRegistrationToken token;
    m_web->AddWebResourceRequestedFilter((std::wstring(kOrigin) + L"/*").c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    m_web->add_WebResourceRequested(
        Callback<ICoreWebView2WebResourceRequestedEventHandler>([this](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) {
            serve(args);
            return S_OK;
        }).Get(),
        &token);

    // The page never leaves: links go through `open`, which hands them to the person's browser.
    m_web->add_NavigationStarting(
        Callback<ICoreWebView2NavigationStartingEventHandler>([this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) {
            CoTaskString uri;
            args->get_Uri(uri.put());
            if (!sameOrigin(uri.get())) {
                args->put_Cancel(TRUE);
                openUrl(narrow(uri.get()));
            }
            return S_OK;
        }).Get(),
        &token);
    m_web->add_FrameNavigationStarting(
        Callback<ICoreWebView2NavigationStartingEventHandler>([](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) {
            CoTaskString uri;
            args->get_Uri(uri.put());
            if (!sameOrigin(uri.get()) && wcsncmp(uri.get(), L"about:", 6) != 0)
                args->put_Cancel(TRUE);
            return S_OK;
        }).Get(),
        &token);
    m_web->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>([this](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) {
            args->put_Handled(TRUE);
            CoTaskString uri;
            args->get_Uri(uri.put());
            openUrl(narrow(uri.get()));
            return S_OK;
        }).Get(),
        &token);
    m_web->add_WebMessageReceived(
        Callback<ICoreWebView2WebMessageReceivedEventHandler>([this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
            CoTaskString source;
            args->get_Source(source.put());
            if (!sameOrigin(source.get()))
                return S_OK;
            CoTaskString text;
            if (SUCCEEDED(args->get_WebMessageAsJson(text.put())))
                onMessage(narrow(text.get()));
            return S_OK;
        }).Get(),
        &token);
    m_web->add_NavigationCompleted(
        Callback<ICoreWebView2NavigationCompletedEventHandler>([this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) {
            reveal();
            return S_OK;
        }).Get(),
        &token);
    m_web->add_ProcessFailed(
        Callback<ICoreWebView2ProcessFailedEventHandler>([this](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) {
            COREWEBVIEW2_PROCESS_FAILED_KIND kind;
            args->get_ProcessFailedKind(&kind);
            logLine(L"WebView2 process failed: " + std::to_wstring(static_cast<int>(kind)));
            if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED ||
                kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_UNRESPONSIVE) {
                if (++m_webViewTries <= 2) {
                    m_pageReady = false;
                    m_web->Reload();
                }
            } else if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED && !m_closing && ++m_webViewTries <= 2) {
                // Start over with a new browser process; the job, if any, carries on.
                m_pageReady = false;
                runOnWindow(m_hwnd, [this] {
                    m_controller.Reset();
                    m_web.Reset();
                    m_env.Reset();
                    startWebView();
                });
            }
            return S_OK;
        }).Get(),
        &token);
}

void Host::serve(ICoreWebView2WebResourceRequestedEventArgs* args)
{
    ComPtr<ICoreWebView2WebResourceRequest> request;
    args->get_Request(request.GetAddressOf());
    CoTaskString uri;
    request->get_Uri(uri.put());
    std::wstring path = uri.get();
    path = path.substr(std::min(path.size(), wcslen(kOrigin)));
    size_t cut = path.find_first_of(L"?#");
    if (cut != std::wstring::npos)
        path.resize(cut);
    while (!path.empty() && path.front() == L'/')
        path.erase(0, 1);
    if (path.empty())
        path = L"index.html";
    // %20 and friends, as the page's own file names may have them.
    std::wstring decoded(path.size() + 1, L'\0');
    DWORD n = static_cast<DWORD>(decoded.size());
    if (SUCCEEDED(UrlUnescapeW(path.data(), decoded.data(), &n, 0)))
        path = decoded.substr(0, n);

    if (!m_servedFirst) {
        m_servedFirst = true;
        mark(L"first file asked for");
    }
    const UiPack::File* file = m_packReady.get() ? m_pack.find(narrow(path)) : nullptr;
    ComPtr<ICoreWebView2WebResourceResponse> response;
    if (!file && path == L"favicon.ico") {
        // Asked for by every page that names no icon; the window has the program's own.
        m_env->CreateWebResourceResponse(nullptr, 204, L"No Content", kHeaders, response.GetAddressOf());
    } else if (!file) {
        logLine(L"the page asked for " + path + L", which it does not have");
        m_env->CreateWebResourceResponse(nullptr, 404, L"Not Found", kHeaders, response.GetAddressOf());
    } else {
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(file->data.data()), static_cast<UINT>(file->data.size())));
        std::wstring headers = std::wstring(L"Content-Type: ") + file->mime + L"\r\n" + kHeaders;
        m_env->CreateWebResourceResponse(stream.Get(), 200, L"OK", headers.c_str(), response.GetAddressOf());
    }
    args->put_Response(response.Get());
}

void Host::reveal()
{
    if (m_revealed || !m_controller)
        return;
    m_revealed = true;
    m_controller->put_IsVisible(TRUE);
    if (GetForegroundWindow() == m_hwnd)
        m_controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    mark(L"page shown");
}

void Host::mark(const wchar_t* step) const
{
    logLine(std::wstring(step) + L" " + std::to_wstring(GetTickCount64() - m_startedAt) + L" ms after start");
}

void Host::send(const json::Value& message)
{
    if (!m_web)
        return;
    m_web->PostWebMessageAsJson(widen(message.dump()).c_str());
}

void Host::shutdownWebView()
{
    if (m_controller) {
        m_controller->Close();
        m_controller.Reset();
    }
    m_web.Reset();
    // Wait (the window is hidden already) for the browser to go, so its data folder can be removed.
    ULONGLONG until = GetTickCount64() + 5000;
    while (m_env && !m_browserExited && GetTickCount64() < until) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_ALLINPUT);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                PostQuitMessage(static_cast<int>(msg.wParam));
                until = 0;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    m_env.Reset();
    std::error_code ec;
    // Its helper processes can hold files a moment after the browser process has gone.
    for (int i = 0; i < 30 && fs::exists(m_dataFolder, ec); ++i) {
        fs::remove_all(m_dataFolder, ec);
        if (ec)
            Sleep(100);
    }
}

}  // namespace installer
