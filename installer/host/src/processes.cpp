// SPDX-License-Identifier: GPL-3.0-only
#include "processes.h"

#include "registration.h"

// The shell's COM headers need COM's own first (WIN32_LEAN_AND_MEAN leaves it out of windows.h).
#include <objbase.h>
#include <shellapi.h>

#include <dwmapi.h>
#include <exdisp.h>
#include <shldisp.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <userenv.h>
#include <wrl/client.h>

#include <algorithm>

namespace installer {

std::vector<DWORD> portalProcesses(const fs::path& dir)
{
    std::vector<DWORD> out;
    if (dir.empty())
        return out;
    std::error_code ec;
    std::wstring prefix = lower(fs::weakly_canonical(fs::absolute(dir, ec), ec).native());
    while (!prefix.empty() && prefix.back() == L'\\')
        prefix.pop_back();
    prefix += L'\\';
    Handle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snap)
        return out;
    DWORD self = GetCurrentProcessId();
    PROCESSENTRY32W pe{ sizeof(pe) };
    for (BOOL ok = Process32FirstW(snap.get(), &pe); ok; ok = Process32NextW(snap.get(), &pe)) {
        if (pe.th32ProcessID == self || pe.th32ProcessID == 0)
            continue;
        // Cheap first: only programs Portal ships can be in its folder, and they all end in .exe.
        Handle p(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID));
        if (!p)
            continue;
        wchar_t path[MAX_PATH * 4];
        DWORD n = MAX_PATH * 4;
        if (!QueryFullProcessImageNameW(p.get(), 0, path, &n))
            continue;
        std::wstring image = lower(std::wstring(path, n));
        std::wstring name = lower(std::wstring(pe.szExeFile));
        // The installer and the update helper work on Portal; they are not Portal.
        if (image.size() > prefix.size() && image.compare(0, prefix.size(), prefix) == 0 && name != lower(std::wstring(kInstallerExe)) &&
            name != lower(std::wstring(kUpdateHelperExe)))
            out.push_back(pe.th32ProcessID);
    }
    return out;
}

bool portalRunning(const fs::path& dir)
{
    return !portalProcesses(dir).empty();
}

namespace {

struct CloseRequest {
    const std::vector<DWORD>* pids;
};

BOOL CALLBACK closeWindow(HWND hwnd, LPARAM lp)
{
    auto* req = reinterpret_cast<CloseRequest*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (std::find(req->pids->begin(), req->pids->end(), pid) != req->pids->end() && GetWindow(hwnd, GW_OWNER) == nullptr)
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    return TRUE;
}

}  // namespace

bool closePortal(const fs::path& dir, DWORD waitMs)
{
    std::vector<DWORD> pids = portalProcesses(dir);
    if (pids.empty())
        return true;
    logLine(L"asking Portal Launcher to close");
    CloseRequest req{ &pids };
    EnumWindows(closeWindow, reinterpret_cast<LPARAM>(&req));
    ULONGLONG until = GetTickCount64() + waitMs;
    while (GetTickCount64() < until) {
        if (!portalRunning(dir))
            return true;
        Sleep(100);
    }
    // Never ended by force: Portal may be writing an instance, and a quiet run that finds it busy says so (7).
    if (portalRunning(dir)) {
        logLine(L"Portal Launcher did not close");
        return false;
    }
    return true;
}

bool waitForProcess(DWORD pid, DWORD waitMs)
{
    Handle p(OpenProcess(SYNCHRONIZE, FALSE, pid));
    if (!p)
        return GetLastError() == ERROR_INVALID_PARAMETER;  // no such process: it is gone already
    return WaitForSingleObject(p.get(), waitMs) == WAIT_OBJECT_0;
}

bool runningElevated()
{
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw))
        return false;
    Handle token(raw);
    TOKEN_ELEVATION e{};
    DWORD n = 0;
    return GetTokenInformation(token.get(), TokenElevation, &e, sizeof(e), &n) && e.TokenIsElevated;
}

namespace {

// The desktop shell's token as a primary token: the person's normal rights, whatever this process has. Empty when
// there is no shell to take it from, or the shell is elevated itself (UAC off: there is no other token).
Handle personToken()
{
    DWORD shellPid = 0;
    HWND shellWindow = GetShellWindow();
    if (!shellWindow || !GetWindowThreadProcessId(shellWindow, &shellPid) || !shellPid)
        return {};
    Handle shell(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, shellPid));
    HANDLE raw = nullptr;
    if (!shell || !OpenProcessToken(shell.get(), TOKEN_DUPLICATE | TOKEN_QUERY, &raw))
        return {};
    Handle shellToken(raw);
    TOKEN_ELEVATION e{};
    DWORD n = 0;
    if (!GetTokenInformation(shellToken.get(), TokenElevation, &e, sizeof(e), &n) || e.TokenIsElevated)
        return {};
    raw = nullptr;
    if (!DuplicateTokenEx(shellToken.get(),
                          TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_SESSIONID, nullptr,
                          SecurityImpersonation, TokenPrimary, &raw))
        return {};
    return Handle(raw);
}

// Starts `exe` with `token` and the environment that token's own sign-in has (its profile, its TEMP): never this
// elevated process's, which may hold an administrator's variables.
bool startWithToken(HANDLE token, const fs::path& exe, std::wstring line, const fs::path& dir, PROCESS_INFORMATION& pi)
{
    LPVOID environment = nullptr;
    if (!CreateEnvironmentBlock(&environment, token, FALSE))
        return false;
    STARTUPINFOW si{ sizeof(si) };
    BOOL started = CreateProcessWithTokenW(token, 0, exe.c_str(), line.data(), CREATE_UNICODE_ENVIRONMENT, environment,
                                           dir.empty() ? nullptr : dir.c_str(), &si, &pi);
    DWORD error = GetLastError();
    DestroyEnvironmentBlock(environment);
    SetLastError(error);
    return started != FALSE;
}

}  // namespace

std::optional<DWORD> runAsPerson()
{
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw))
        return std::nullopt;
    Handle own(raw);
    TOKEN_ELEVATION_TYPE type{};
    DWORD n = 0;
    if (!GetTokenInformation(own.get(), TokenElevationType, &type, sizeof(type), &n) || type != TokenElevationTypeFull)
        return std::nullopt;
    Handle person = personToken();
    if (!person)
        return std::nullopt;
    PROCESS_INFORMATION pi{};
    if (!startWithToken(person.get(), selfPath(), GetCommandLineW(), {}, pi)) {
        logLine(L"could not run again as the person: " + std::to_wstring(GetLastError()));
        return std::nullopt;
    }
    CloseHandle(pi.hThread);
    Handle child(pi.hProcess);
    AllowSetForegroundWindow(pi.dwProcessId);
    WaitForSingleObject(child.get(), INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(child.get(), &code);
    return code;
}

namespace {

// The desktop's own shell, asked to start a program: it runs with the shell's token, the person's normal one,
// whatever this process has. (The shell's documented automation: the desktop window's view, its Application.)
bool shellStart(const fs::path& exe, std::wstring_view args, const fs::path& dir)
{
    using Microsoft::WRL::ComPtr;
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows))))
        return false;
    VARIANT none{};
    long hwnd = 0;
    ComPtr<IDispatch> desktop;
    if (windows->FindWindowSW(&none, &none, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &desktop) != S_OK || !desktop)
        return false;
    ComPtr<IServiceProvider> services;
    ComPtr<IShellBrowser> browser;
    ComPtr<IShellView> view;
    ComPtr<IDispatch> background, app;
    ComPtr<IShellFolderViewDual> folderView;
    ComPtr<IShellDispatch2> shell;
    if (FAILED(desktop.As(&services)) || FAILED(services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) ||
        FAILED(browser->QueryActiveShellView(&view)) || FAILED(view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(&background))) ||
        FAILED(background.As(&folderView)) || FAILED(folderView->get_Application(&app)) || FAILED(app.As(&shell)))
        return false;
    auto bstr = [](std::wstring_view s) {
        VARIANT v{};
        v.vt = VT_BSTR;
        v.bstrVal = SysAllocStringLen(s.data(), static_cast<UINT>(s.size()));
        return v;
    };
    BSTR file = SysAllocString(exe.c_str());
    VARIANT vArgs = bstr(args), vDir = bstr(dir.native()), vOp = bstr(L"open"), vShow{};
    vShow.vt = VT_I4;
    vShow.lVal = SW_SHOWNORMAL;
    HRESULT hr = shell->ShellExecute(file, vArgs, vDir, vOp, vShow);
    SysFreeString(file);
    for (VARIANT* v : { &vArgs, &vDir, &vOp })
        VariantClear(v);
    return SUCCEEDED(hr);
}

}  // namespace

bool launchPortal(const fs::path& dir, std::wstring_view args)
{
    fs::path exe = dir / kLauncherExe;
    if (runningElevated()) {
        // Whoever gets the foreground next may take it: Portal, started by the shell.
        AllowSetForegroundWindow(ASFW_ANY);
        if (shellStart(exe, args, dir)) {
            logLine(L"started Portal Launcher through the desktop shell, as the person");
            return true;
        }
        // The shell would not start it: the shell's token itself, which is the person's. Never explorer.exe, which
        // started elevated with no shell running would become an elevated shell.
        if (Handle person = personToken()) {
            std::wstring line = L"\"" + exe.native() + L"\"";
            if (!args.empty())
                line += L" " + std::wstring(args);
            PROCESS_INFORMATION pi{};
            if (startWithToken(person.get(), exe, line, dir, pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                logLine(L"started Portal Launcher with the desktop shell's token, as the person");
                return true;
            }
        }
        DWORD error = GetLastError();
        logLine(L"Portal Launcher could not be started as the person: " + std::to_wstring(error));
        SetLastError(error);
        return false;
    }
    std::wstring line = L"\"" + exe.native() + L"\"";
    if (!args.empty())
        line += L" " + std::wstring(args);
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_DEFAULT_ERROR_MODE | CREATE_BREAKAWAY_FROM_JOB, nullptr,
                        dir.c_str(), &si, &pi)) {
        // Outside a job that allows breaking away, try again inside it.
        if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_DEFAULT_ERROR_MODE, nullptr, dir.c_str(), &si, &pi)) {
            DWORD error = GetLastError();
            logLine(L"Portal Launcher could not be started: " + std::to_wstring(error));
            SetLastError(error);  // for the caller, which reports it
            return false;
        }
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    logLine(L"started Portal Launcher, process " + std::to_wstring(pi.dwProcessId));
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

namespace {

struct WindowSearch {
    std::vector<DWORD> pids;
    HWND found = nullptr;
};

// A window a person would call Portal's: visible, its own (not owned by another), not a tool window, not cloaked,
// with some size. Not the PortalOpening notice of 2.1.2 and later, and not a message box it asks a question in.
bool isMainWindow(HWND hwnd)
{
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) || (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
        return false;
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
        return false;
    RECT r{};
    if (!IsIconic(hwnd) && (!GetWindowRect(hwnd, &r) || r.right - r.left < 64 || r.bottom - r.top < 64))
        return false;
    wchar_t cls[64];
    int n = GetClassNameW(hwnd, cls, 64);
    std::wstring_view name(cls, n > 0 ? static_cast<size_t>(n) : 0);
    return name != L"PortalOpening" && name != L"#32770";
}

BOOL CALLBACK findMainWindow(HWND hwnd, LPARAM lp)
{
    auto* s = reinterpret_cast<WindowSearch*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (std::find(s->pids.begin(), s->pids.end(), pid) == s->pids.end() || !isMainWindow(hwnd))
        return TRUE;
    s->found = hwnd;
    return FALSE;
}

HWND mainWindowOf(std::vector<DWORD> pids)
{
    if (pids.empty())
        return nullptr;
    WindowSearch s{ std::move(pids) };
    EnumWindows(findMainWindow, reinterpret_cast<LPARAM>(&s));
    return s.found;
}

}  // namespace

bool portalWindowUp(const fs::path& dir)
{
    return mainWindowOf(portalProcesses(dir)) != nullptr;
}

HMONITOR monitorOfProcess(DWORD pid)
{
    HWND h = mainWindowOf({ pid });
    return h ? MonitorFromWindow(h, MONITOR_DEFAULTTONULL) : nullptr;
}

bool openAsPerson(const std::wstring& target)
{
    if (!runningElevated())
        return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
    // Elevated: the browser would be too. The desktop shell opens it as the person, or nothing does.
    AllowSetForegroundWindow(ASFW_ANY);
    if (shellStart(fs::path(target), L"", {}))
        return true;
    logLine(L"a link was not opened: this run is elevated and the desktop shell could not open it as the person");
    return false;
}

}  // namespace installer
