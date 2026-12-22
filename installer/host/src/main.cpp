// SPDX-License-Identifier: GPL-3.0-only
// PortalLauncherInstaller.exe: installs, updates, changes version, repairs and removes Portal Launcher.
// (The launcher's own updates are PortalUpdate.exe's, installer/apply.) tools/dev/INSTALLER.md is the plan;
// installer/host/README.md says how this program is put together.
#include "args.h"
#include "host.h"
#include "operations.h"
#include "places.h"
#include "processes.h"
#include "progress_window.h"
#include "registration.h"

// objbase.h defines what WebView2.h is written in (interface, COM types); lean windows.h leaves it out.
#include <objbase.h>

#include <WebView2.h>
#include <commctrl.h>
#include <shobjidl.h>

#include <cstdio>
#include <thread>

using namespace installer;

namespace {

// --- small helpers ------------------------------------------------------------------------------

bool tellConsole(const std::wstring& text)
{
    // A GUI program has no console of its own; when started from one, it writes there.
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
        return false;
    HANDLE out = GetStdHandle(STD_ERROR_HANDLE);
    DWORD written = 0;
    std::wstring line = L"\r\n" + text + L"\r\n";
    WriteConsoleW(out, line.c_str(), static_cast<DWORD>(line.size()), &written, nullptr);
    FreeConsole();
    return true;
}

// A quiet run asks Portal to close and waits this long: it may be saving an instance.
constexpr DWORD kQuietCloseMs = 30000;

int message(const std::wstring& title, const std::wstring& text, TASKDIALOG_COMMON_BUTTON_FLAGS buttons, PCWSTR icon)
{
    TASKDIALOGCONFIG cfg{ sizeof(cfg) };
    cfg.hInstance = GetModuleHandleW(nullptr);
    cfg.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW | TDF_SIZE_TO_CONTENT;
    cfg.dwCommonButtons = buttons;
    cfg.pszWindowTitle = L"Portal Launcher";
    cfg.pszMainIcon = icon;
    cfg.pszMainInstruction = title.c_str();
    cfg.pszContent = text.c_str();
    int pressed = 0;
    TaskDialogIndirect(&cfg, &pressed, nullptr, nullptr);
    return pressed;
}

HRESULT CALLBACK openLinks(HWND, UINT note, WPARAM, LPARAM l, LONG_PTR)
{
    // The only link is the privacy page; it opens as the person, never as administrator.
    if (note == TDN_HYPERLINK_CLICKED)
        openAsPerson(reinterpret_cast<PCWSTR>(l));
    return S_OK;
}

// The native window's first install: what the page's welcome screen and Options say about play statistics, as one
// dialog. Returns the choice, or nothing when the person cancelled.
std::optional<bool> askFirstInstall(bool statistics)
{
    TASKDIALOG_BUTTON buttons[] = { { 1001, L"Install" } };
    TASKDIALOGCONFIG cfg{ sizeof(cfg) };
    cfg.hInstance = GetModuleHandleW(nullptr);
    cfg.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_ENABLE_HYPERLINKS | TDF_SIZE_TO_CONTENT |
                  (statistics ? TDF_VERIFICATION_FLAG_CHECKED : 0);
    cfg.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    cfg.pszWindowTitle = L"Portal Launcher";
    cfg.pszMainInstruction = L"Install Portal Launcher";
    cfg.pszContent = L"Portal installs in your user folder, with no administrator needed.\n\n"
                     L"If you sign in to a Portal account, it keeps play statistics with the account to show you "
                     L"your year: when and what you played, never chat, seeds or world names. You can turn them "
                     L"off here, or later in Settings. <a href=\"https://portallauncher.com/privacy#statistics\">What\u2019s sent</a>";
    cfg.pszVerificationText = L"Keep play statistics with my Portal account";
    cfg.cButtons = 1;
    cfg.pButtons = buttons;
    cfg.nDefaultButton = 1001;
    cfg.pfCallback = openLinks;
    int pressed = 0;
    BOOL keep = statistics;
    if (FAILED(TaskDialogIndirect(&cfg, &pressed, nullptr, &keep)) || pressed != 1001)
        return std::nullopt;
    return keep != FALSE;
}

std::wstring megabytes(uint64_t bytes)
{
    wchar_t buf[32];
    swprintf_s(buf, L"%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return buf;
}

std::wstring describe(const up::Progress& p)
{
    switch (p.phase) {
        case up::Phase::Resolving:
            return L"Finding the files";
        case up::Phase::Scanning:
            return L"Looking at what is there";
        case up::Phase::Downloading: {
            std::wstring s = L"Downloading, " + megabytes(p.done) + L" of " + megabytes(p.total);
            if (p.bytesPerSecond > 0)
                s += L", " + megabytes(static_cast<uint64_t>(p.bytesPerSecond)) + L"/s";
            return s;
        }
        case up::Phase::Verifying:
            return L"Checking the files";
        case up::Phase::Waiting:
            return L"Waiting for Portal Launcher to close";
        case up::Phase::Applying:
            return L"Putting the files in place";
        case up::Phase::Done:
            return L"Done";
    }
    return {};
}

double fraction(const up::Progress& p)
{
    return p.total ? static_cast<double>(p.done) / static_cast<double>(p.total) : -1.0;
}

bool webViewAvailable()
{
    LPWSTR version = nullptr;
    HRESULT hr = GetAvailableCoreWebView2BrowserVersionString(nullptr, &version);
    bool ok = SUCCEEDED(hr) && version && *version;
    if (version)
        CoTaskMemFree(version);
    return ok;
}

struct Target {
    std::optional<up::Release> release;
    up::Error error;
};

// --version, or the newest of the channel the person is on.
Target pickRelease(const std::string& wanted, bool prereleases, std::vector<up::Release>& list)
{
    auto releases = listReleases(prereleases || !wanted.empty());
    if (!releases)
        return { std::nullopt, releases.error() };
    list = std::move(*releases);
    const up::Release* r = wanted.empty() ? newest(list, prereleases) : findRelease(list, wanted);
    if (!r)
        return { std::nullopt, makeError(up::codes::releaseNotFound, "Portal Launcher " + wanted + " is not one of the releases.") };
    return { *r, {} };
}

// --- --quiet ------------------------------------------------------------------------------------

int runQuiet(const Args& a)
{
    // With --dir somewhere else than the install, the install moves there.
    std::optional<Installed> installed = findInstalled(a.dir);
    auto fail = [](const up::Error& e) {
        logLine("quiet: " + e.code + ": " + e.message + (e.detail.empty() ? "" : " (" + e.detail + ")"));
        tellConsole(widen(e.message));
        return exitCodeFor(e);
    };

    if (a.action == Action::Uninstall) {
        clearStaleEntries();
        if (!installed)
            return exitcode::notInstalled;
        if (!closePortal(installed->dir, kQuietCloseMs))
            return exitcode::portalRunning;
        auto r = uninstall(installed->dir, nullptr);
        return r ? exitcode::ok : fail(r.error());
    }

    clearStaleEntries();
    if (a.action == Action::Repair && !installed)
        return exitcode::notInstalled;
    // --repair --pid: the launcher quits as it starts us; --relaunch opens it again once the repair is done.
    if (a.pid && !waitForProcess(a.pid, 30000))
        return exitcode::portalRunning;
    fs::path dir = !a.dir.empty() ? a.dir : installed ? installed->dir : places().defaultInstallDir();
    // A folder no install can use is said as such (11) before anything is asked of GitHub or the engine.
    if (!installed) {
        FolderCheck f = checkFolder(dir, 0);
        if (!f.ok && f.why != "space") {
            logLine("quiet: the folder will not do: " + f.why);
            return exitcode::folder;
        }
    }
    UpdateSettings settings = readUpdateSettings();
    std::vector<up::Release> list;
    std::string wanted = a.version.empty() && a.action == Action::Repair ? installed->version : a.version;
    Target t = pickRelease(wanted, settings.channel == "beta", list);
    if (!t.release)
        return fail(t.error);

    up::Engine engine = engineFor(dir);
    auto plan = engine.plan(*t.release, a.action == Action::Repair);
    if (!plan)
        return fail(plan.error());
    if (!installed) {
        FolderCheck f = checkFolder(dir, plan->needBytes);
        if (!f.ok) {
            logLine("quiet: the folder will not do: " + f.why);
            return f.why == "space" ? exitcode::noSpace : exitcode::folder;
        }
    }
    InstallRequest req;
    // Asked to close once the download is done, and waited for; never ended by force (7 when it stays open).
    req.closePortal = [](const fs::path& d) { return closePortal(d, kQuietCloseMs); };
    req.dir = dir;
    req.release = *t.release;
    req.plan = *plan;
    req.previous = installed;
    req.startMenu = installed ? hasStartMenuShortcut() : true;
    req.desktop = installed ? hasDesktopShortcut() : false;
    req.autoUpdate = settings.autoUpdate;
    const up::Release* latest = newest(list, settings.channel == "beta");
    req.pinned = !a.version.empty() && latest && compareVersions(latest->version, t.release->version) != 0;
    req.keepPin = a.action == Action::Repair;
    if (!installed && a.noStatistics)
        req.statistics = false;
    std::stop_source never;
    auto r = install(req, nullptr, never.get_token());
    if (!r)
        return fail(r.error());
    logLine("quiet: " + *r + " " + t.release->version);
    if (a.relaunch)
        launchPortal(dir);
    return exitcode::ok;
}

// --- without WebView2 ---------------------------------------------------------------------------

// A PC without the WebView2 runtime (rare: Windows 11 has it, and Edge brings it to Windows 10) gets the
// same install through the small native window instead of the page: the same engine, the same folder and
// registration, so nothing about the result differs. Cleaner than downloading the full Setup, which would
// make a different kind of install and depend on a second file.
int runNative(const Args& a, Mode mode, const std::optional<Installed>& installed)
{
    if (mode == Mode::Modify) {
        TASKDIALOG_BUTTON buttons[] = { { 1001, L"Repair Portal Launcher\nChecks every file and fetches only the broken ones." },
                                        { 1002, L"Uninstall Portal Launcher\nYour instances, worlds and settings stay." } };
        TASKDIALOGCONFIG cfg{ sizeof(cfg) };
        cfg.hInstance = GetModuleHandleW(nullptr);
        cfg.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION;
        cfg.dwCommonButtons = TDCBF_CANCEL_BUTTON;
        cfg.pszWindowTitle = L"Portal Launcher";
        cfg.pszMainInstruction = L"What would you like to do?";
        cfg.cButtons = 2;
        cfg.pButtons = buttons;
        int pressed = 0;
        TaskDialogIndirect(&cfg, &pressed, nullptr, nullptr);
        if (pressed == 1001)
            mode = Mode::Repair;
        else if (pressed == 1002)
            mode = Mode::Uninstall;
        else
            return exitcode::cancelled;
    }
    if (mode == Mode::Uninstall) {
        if (!installed)
            return exitcode::notInstalled;
        if (message(L"Remove Portal Launcher?", L"Your instances, worlds and settings stay.", TDCBF_YES_BUTTON | TDCBF_NO_BUTTON,
                    nullptr) != IDYES)
            return exitcode::cancelled;
    }

    // A first install says what the page says before anything is fetched, and takes the same choice.
    std::optional<bool> statistics;
    if (!installed && mode == Mode::Install) {
        statistics = askFirstInstall(readStatisticsChoice() && !a.noStatistics);
        if (!statistics)
            return exitcode::cancelled;
    }

    int code = exitcode::ok;
    std::wstring failure;
    bool launch = false;
    fs::path dir = installed ? installed->dir : !a.dir.empty() ? a.dir : places().defaultInstallDir();
    DWORD mainThread = GetCurrentThreadId();
    for (;;) {
        ProgressWindow win;
        std::wstring title = mode == Mode::Uninstall ? L"Removing Portal Launcher"
                             : mode == Mode::Repair  ? L"Repairing Portal Launcher"
                             : installed             ? L"Updating Portal Launcher"
                                                     : L"Installing Portal Launcher";
        win.create(title, L"Finding the newest version", 0);
        win.setProgress(-1);
        HWND h = win.hwnd();
        std::stop_source stop;
        win.onCloseRequested([&stop] { stop.request_stop(); });
        failure.clear();
        std::jthread job([&, h] {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            auto progress = [h, &win](const up::Progress& p) {
                std::wstring text = describe(p);
                double f = fraction(p);
                runOnWindow(h, [&win, text, f] {
                    win.setStatus(text);
                    win.setProgress(f);
                });
            };
            auto finish = [&](const up::Error* e) {
                if (e) {
                    code = exitCodeFor(*e);
                    failure = widen(e->message);
                }
                if (h)
                    runOnWindow(h, [&win] { win.finish(); });
                else
                    PostThreadMessageW(mainThread, WM_QUIT, 0, 0);
            };
            if (mode == Mode::Uninstall) {
                if (portalRunning(dir) && !closePortal(dir, 10000)) {
                    up::Error e = makeError(up::codes::running, "Portal Launcher is open. Close it and try again.", true);
                    finish(&e);
                    CoUninitialize();
                    return;
                }
                auto r = uninstall(dir, progress);
                finish(r ? nullptr : &r.error());
                CoUninitialize();
                return;
            }
            UpdateSettings settings = readUpdateSettings();
            std::vector<up::Release> list;
            std::string wanted = !a.version.empty() ? a.version : mode == Mode::Repair && installed ? installed->version : std::string();
            Target t = pickRelease(wanted, settings.channel == "beta", list);
            if (!t.release) {
                finish(&t.error);
                CoUninitialize();
                return;
            }
            runOnWindow(h, [&win, v = t.release->version] { win.setStatus(L"Portal Launcher " + widen(v)); });
            up::Engine engine = engineFor(dir);
            auto plan = engine.plan(*t.release, mode == Mode::Repair, progress);
            if (!plan) {
                finish(&plan.error());
                CoUninitialize();
                return;
            }
            if (!installed) {
                FolderCheck f = checkFolder(dir, plan->needBytes);
                if (!f.ok) {
                    up::Error e = makeError(f.why == "space" ? up::codes::diskFull : codes::folder,
                                            f.why == "space" ? "There is not enough room on the drive for Portal Launcher."
                                                             : "Portal Launcher cannot be installed in " + pathUtf8(dir) + ".");
                    finish(&e);
                    CoUninitialize();
                    return;
                }
            }
            InstallRequest req;
            req.dir = dir;
            req.release = *t.release;
            req.plan = *plan;
            req.previous = installed;
            req.startMenu = installed ? hasStartMenuShortcut() : true;
            req.desktop = installed ? hasDesktopShortcut() : false;
            req.autoUpdate = settings.autoUpdate;
            req.pinned = !a.version.empty();
            req.keepPin = a.action == Action::Repair;
            req.statistics = statistics;
            req.closePortal = [](const fs::path& d) { return closePortal(d, 10000); };
            auto r = install(req, progress, stop.get_token());
            launch = r.has_value();
            finish(r ? nullptr : &r.error());
            CoUninitialize();
        });
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        job.join();
        if (failure.empty() || code == exitcode::cancelled)
            break;
        if (message(L"That did not work", failure, TDCBF_RETRY_BUTTON | TDCBF_CLOSE_BUTTON, TD_WARNING_ICON) != IDRETRY)
            break;
        code = exitcode::ok;
    }
    if (launch)
        launchPortal(dir);
    return code;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    // Run from the Downloads folder: a DLL is only ever loaded from System32 (and the link step does the
    // same for the ones the program imports).
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);
    logInit();
    Args a = parseArgs(GetCommandLineW());
    if (a.action == Action::Cleanup && a.error.empty())
        return cleanupAfter(a.target, a.pid);
    if (a.action == Action::Help) {
        if (!tellConsole(usage()) && !a.quiet)
            message(L"Portal Launcher Installer", usage(), TDCBF_OK_BUTTON, nullptr);
        return exitcode::ok;
    }
    if (!a.error.empty()) {
        logLine(L"bad arguments: " + a.error);
        tellConsole(a.error + L"\r\n\r\n" + usage());
        if (!a.quiet)
            message(L"Portal Launcher Installer", a.error, TDCBF_OK_BUTTON, TD_WARNING_ICON);
        return exitcode::badArguments;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetCurrentProcessExplicitAppUserModelID(L"PortalLauncher.Installer");
    if (!initPlaces())
        return exitcode::sandbox;

    // Run as administrator, with UAC on: the per-user install is the person's, and an elevated engine will not
    // change a folder they can change (install.unsafe). So the same command line runs again as the person, with
    // the desktop shell's token, and its exit code is this one's. Not for a folder under Program Files, which
    // needs these rights.
    if (runningElevated()) {
        std::optional<Installed> there = findInstalled(a.dir.empty() ? selfPath().parent_path() : a.dir);
        fs::path target = !a.dir.empty() ? a.dir : there ? there->dir : places().defaultInstallDir();
        if (!adminOnlyPlace(target))
            if (std::optional<DWORD> code = runAsPerson()) {
                logLine(L"run as administrator: ran again as the person, exit " + std::to_wstring(*code));
                return static_cast<int>(*code);
            }
    }

    // One installer at a time. A second start of the window brings the first forward.
    Handle mutex(CreateMutexW(nullptr, FALSE, installerMutexName().c_str()));
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        bool windowed = !a.quiet;
        HWND other = windowed ? FindWindowW(kHostWindowClass, nullptr) : nullptr;
        if (other) {
            DWORD pid = 0;
            GetWindowThreadProcessId(other, &pid);
            AllowSetForegroundWindow(pid);
            PostMessageW(other, WM_APP_ACTIVATE, 0, 0);
            return exitcode::ok;
        }
        // A quiet run or a launcher update (PortalUpdate.exe) is at work: wait for it a little, then give up. The
        // window never goes without a word: it says so, and opens if the work is done by then.
        if (WaitForSingleObject(mutex.get(), windowed ? 1500 : 60000) == WAIT_TIMEOUT) {
            if (windowed) {
                logLine(L"busy: another run is at work on Portal");
                message(L"Portal is finishing an update", L"Open the installer again once it is done.", TDCBF_OK_BUTTON,
                        TD_INFORMATION_ICON);
            }
            return exitcode::busy;
        }
    } else {
        WaitForSingleObject(mutex.get(), 0);
    }
    logLine(L"started: " + std::wstring(GetCommandLineW()));
    for (const std::wstring& w : a.ignored)
        logLine(L"ignored: " + w);
    // An update that was cut off (the power went mid-swap) is finished or undone before any mode looks at the
    // install: until then Portal's own program may be in the engine's backup, and the install look absent.
    settleInstalls(a.dir);
    // An earlier install whose copy of this program did not go into the folder gets it now (not on the way out).
    if (a.action != Action::Uninstall && a.action != Action::Cleanup && a.action != Action::Help)
        completeSelfCopy(a.dir);
    // Leftovers of earlier runs in the temp folder: nothing waits on them, so the window does not either.
    std::jthread sweep(sweepLeftovers);

    int code = exitcode::ok;
    if (a.quiet) {
        code = runQuiet(a);
    } else {
        fs::path own = selfPath().parent_path();
        std::optional<Installed> installed = findInstalled(a.dir.empty() ? own : a.dir);
        Mode mode = Mode::Install;
        if (a.action == Action::Repair)
            mode = Mode::Repair;
        else if (a.action == Action::Uninstall)
            mode = Mode::Uninstall;
        else if (installed)
            mode = pathWithin(own, installed->dir) ? Mode::Modify : Mode::Update;
        clearStaleEntries();
        // --repair --pid: the launcher is closing as it starts us, so the window opens once it has.
        if (a.pid)
            waitForProcess(a.pid, 30000);
        // --not-opened: as PortalUpdate.exe says it; else as Portal's last start wrote it in startup.txt.
        std::optional<Opened> last;
        if (a.action == Action::NotOpened)
            last = a.openedState.empty() ? lastStart() : Opened{ a.openedState, a.openedDoing, a.openedCode };
        if (a.action == Action::NotOpened && !installed) {
            code = exitcode::notInstalled;
        } else if (a.action == Action::NotOpened && last && (last->state == "open" || last->state == "starting") &&
                   portalWindowUp(installed->dir)) {
            // It came up after all, only later than its watch waited: nothing to say.
            logLine(L"--not-opened: Portal is open");
        } else if (a.action == Action::NotOpened) {
            // With no note (a version that writes none), or one about a start that came up but whose window has gone:
            // still starting while Portal runs, else closed without a word.
            Opened o = last && last->state != "open"
                           ? *last
                           : Opened{ portalRunning(installed->dir) ? "starting" : "crashed", last ? last->doing : std::string(), {} };
            logLine("--not-opened: " + o.state + " while " + o.doing);
            bool asked = false;
            if (webViewAvailable()) {
                Host host(a, mode, installed);
                host.notOpened(o);
                bool shown = host.create();
                if (shown)
                    code = host.run();
                asked = shown && !host.fellBack();
            }
            if (!asked && message(L"Portal didn\u2019t open",
                                  L"The install itself is fine. Safe mode starts Portal with only what it needs: open it that way?",
                                  TDCBF_YES_BUTTON | TDCBF_CLOSE_BUTTON, TD_WARNING_ICON) == IDYES) {
                launchPortal(installed->dir, L"--safe-mode");
            }
        } else if ((mode == Mode::Repair || mode == Mode::Uninstall) && !installed) {
            message(L"Portal Launcher is not installed", L"There is nothing to repair or remove.", TDCBF_OK_BUTTON, TD_INFORMATION_ICON);
            code = exitcode::notInstalled;
        } else if (webViewAvailable()) {
            Host host(a, mode, installed);
            bool shown = host.create();
            if (shown)
                code = host.run();
            if (!shown || host.fellBack())
                code = runNative(a, mode, installed);
        } else {
            logLine(L"no WebView2 runtime: the native window does it");
            code = runNative(a, mode, installed);
        }
    }
    logLine(L"exit " + std::to_wstring(code));
    ReleaseMutex(mutex.get());
    return code;
}
