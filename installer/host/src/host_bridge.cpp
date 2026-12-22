// SPDX-License-Identifier: GPL-3.0-only
// The bridge: what the page asks for, and what the program tells it (tools/dev/INSTALLER.md, "The bridge").
// The engine's work runs on the worker thread; its answers come back to this thread through runOnWindow.
#include "host.h"

#include "processes.h"

#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace installer {

namespace {

constexpr UINT_PTR kProgressTimer = 2, kOpenedTimer = 3;
constexpr UINT kOpenedEveryMs = 150;
// At most 30 progress messages a second.
constexpr UINT kProgressEveryMs = 34;

// The page has a screen of its own for these; anything else shows the engine's words.
std::string pageCode(const up::Error& e)
{
    namespace c = up::codes;
    const std::string& code = e.code;
    if (code == c::offline || code == c::timeout || code == c::tls || code == c::releasesUnavailable)
        return "offline";
    if (code == c::httpStatus)
        return "server";
    if (code == c::diskFull)
        return "space";
    if (code == c::running)
        return "running";
    if (code == c::corrupt || code == c::manifestHash || code == c::archiveChanged)
        return "checksum";
    if (code == c::cancelled)
        return "cancelled";
    if (code == codes::folder)
        return "folder";
    return code;
}

json::Value releaseJson(const up::Release& r)
{
    json::Value v = json::Value::object();
    v.set("version", r.version);
    v.set("published", r.published);
    v.set("notes", r.notes);
    v.set("prerelease", r.prerelease);
    v.set("page", r.page);
    return v;
}

json::Value planJson(const up::Plan& p)
{
    json::Value v = json::Value::object();
    v.set("type", "plan");
    v.set("from", p.from);
    v.set("to", p.to);
    v.set("downloadBytes", p.downloadBytes);
    v.set("installBytes", p.installBytes);
    v.set("needBytes", p.needBytes);
    v.set("whole", p.whole);
    v.set("fetch", p.fetch);
    v.set("keep", p.keep);
    v.set("remove", p.remove);
    v.set("repair", p.repair);
    return v;
}

json::Value folderJson(const FolderCheck& f)
{
    json::Value v = json::Value::object();
    v.set("type", "folder");
    v.set("dir", pathUtf8(f.dir));
    v.set("freeBytes", f.freeBytes);
    v.set("ok", f.ok);
    v.set("why", f.why);
    return v;
}

// portallauncher.com and the project's GitHub, nothing else.
bool allowedUrl(const std::string& url)
{
    for (char c : url)
        if (static_cast<unsigned char>(c) <= 0x20 || static_cast<unsigned char>(c) >= 0x7F || c == '"' || c == '\\' || c == '<' || c == '>')
            return false;
    std::string u = url;
    for (char& c : u)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    for (const char* site : { "https://portallauncher.com", "https://www.portallauncher.com" }) {
        size_t n = strlen(site);
        if (u.compare(0, n, site) == 0 && (u.size() == n || u[n] == '/' || u[n] == '?' || u[n] == '#'))
            return true;
    }
    const std::string repo = "https://github.com/portal-launcher/";
    return u.compare(0, repo.size(), repo) == 0 && u.size() > repo.size();
}

}  // namespace

fs::path Host::targetDir() const
{
    return m_choices.dir;
}

void Host::sendError(const up::Error& e)
{
    logLine("error " + e.code + ": " + e.message + (e.detail.empty() ? "" : " (" + e.detail + ")"));
    json::Value v = json::Value::object();
    v.set("type", "error");
    v.set("code", pageCode(e));
    v.set("engine", e.code);
    v.set("message", e.message);
    v.set("retry", e.retry);
    send(v);
}

void Host::onMessage(const std::string& text)
{
    auto doc = json::parse(text);
    if (!doc || !doc->isObject())
        return;
    const json::Value& m = *doc;
    std::string type = m["type"].str();
    if (type == "ready") {
        m_pageReady = true;
        m_everReady = true;
        reveal();
        sendHello();
        // The default folder and its free space, so the page can show them before anything is pressed.
        if (!m_installed && m_mode != Mode::Uninstall)
            sendFolder();
        if (m_releasesLoaded) {
            json::Value list = json::Value::array();
            for (const up::Release& r : m_releases)
                list.push(releaseJson(r));
            const up::Release* latest = newest(m_releases, m_prereleases);
            json::Value msg = json::Value::object();
            msg.set("type", "releases");
            msg.set("list", list);
            msg.set("latest", latest ? latest->version : std::string());
            send(msg);
            if (m_plan)
                send(planJson(*m_plan));
        } else if (m_mode != Mode::Uninstall) {
            fetchReleases(m_prereleases);
        }
    } else if (type == "releases") {
        fetchReleases(m["prereleases"].boolean(m_prereleases));
    } else if (type == "choose") {
        choose(m["version"].str());
    } else if (type == "option") {
        setOption(m["key"].str(), m["value"]);
    } else if (type == "browse") {
        runOnWindow(m_hwnd, [this] { browse(); });
    } else if (type == "start") {
        startAction(m["action"].str(), m["version"].str());
    } else if (type == "cancel") {
        cancel();
    } else if (type == "launch") {
        openPortal(m["safeMode"].boolean(false));
    } else if (type == "close") {
        runOnWindow(m_hwnd, [this] { requestClose(); });
    } else if (type == "minimize") {
        ShowWindow(m_hwnd, SW_MINIMIZE);
    } else if (type == "drag") {
        runOnWindow(m_hwnd, [this] { beginDrag(); });
    } else if (type == "open") {
        openUrl(m["url"].str());
    }
}

void Host::sendHello()
{
    json::Value v = json::Value::object();
    v.set("type", "hello");
    v.set("mode", modeName(m_mode));
    if (m_installed) {
        json::Value inst = json::Value::object();
        inst.set("version", m_installed->version);
        inst.set("dir", pathUtf8(m_installed->dir));
        v.set("installed", inst);
    } else {
        v.set("installed", nullptr);
    }
    json::Value defaults = json::Value::object();
    defaults.set("dir", pathUtf8(m_choices.dir));
    defaults.set("autoUpdate", m_choices.autoUpdate);
    defaults.set("desktopShortcut", m_choices.desktopShortcut);
    defaults.set("startMenu", m_choices.startMenu);
    defaults.set("launchAfter", m_choices.launchAfter);
    defaults.set("statistics", m_choices.statistics);
    v.set("defaults", defaults);
    v.set("system", systemJson());
    m_running = portalRunning(targetDir());
    v.set("running", m_running);
    send(v);
    if (m_notOpened) {
        // --not-opened (installer/ui/README.md, "Hosting the page"): right after hello, what the start that did not
        // come up said, which opens the page on "Portal didn't open".
        json::Value o = json::Value::object();
        o.set("type", "opened");
        o.set("state", m_notOpened->state);
        o.set("doing", m_notOpened->doing);
        o.set("code", m_notOpened->code);
        send(o);
    }
}

void Host::fetchReleases(bool prereleases)
{
    if (m_fetching)
        return;
    m_fetching = true;
    m_prereleases = prereleases;
    HWND h = m_hwnd;
    m_worker.post([this, h, prereleases] {
        auto list = listReleases(prereleases);
        runOnWindow(h, [this, list = std::move(list)]() mutable {
            m_fetching = false;
            if (!list) {
                if (m_startPending)
                    finishJob();
                sendError(list.error());
                return;
            }
            m_releases = std::move(*list);
            m_releasesLoaded = true;
            json::Value items = json::Value::array();
            for (const up::Release& r : m_releases)
                items.push(releaseJson(r));
            const up::Release* latest = newest(m_releases, m_prereleases);
            json::Value msg = json::Value::object();
            msg.set("type", "releases");
            msg.set("list", items);
            msg.set("latest", latest ? latest->version : std::string());
            send(msg);

            if (m_mode == Mode::Uninstall)
                return;
            // What to plan for first: --version, the installed version for a repair, else the newest.
            const up::Release* target = nullptr;
            if (m_target)
                target = findRelease(m_releases, m_target->version);
            else if (!m_args.version.empty())
                target = findRelease(m_releases, m_args.version);
            else if (m_mode == Mode::Repair && m_installed)
                target = findRelease(m_releases, m_installed->version);
            if (!target)
                target = latest;
            if (!m_args.version.empty() && !m_target && !findRelease(m_releases, m_args.version))
                sendError(
                    makeError(up::codes::releaseNotFound, "Portal Launcher " + m_args.version + " is not one of the releases.", false));
            if (target) {
                m_target = *target;
                replan();
            } else if (m_startPending) {
                finishJob();
                sendError(makeError(up::codes::releaseNotFound, "There is no version of Portal Launcher to install yet.", false));
            }
        });
    });
}

void Host::choose(const std::string& version)
{
    const up::Release* r = findRelease(m_releases, version);
    if (!r) {
        sendError(makeError(up::codes::releaseNotFound, "Portal Launcher " + version + " is not one of the releases.", false));
        return;
    }
    m_target = *r;
    replan();
}

void Host::replan()
{
    if (!m_target || m_mode == Mode::Uninstall)
        return;
    unsigned seq = ++m_planSeq;
    fs::path dir = targetDir();
    up::Release release = *m_target;
    bool repair = m_mode == Mode::Repair;
    bool fresh = !m_installed;
    HWND h = m_hwnd;
    m_plan.reset();
    m_worker.post([this, h, seq, dir, release, repair, fresh] {
        up::Engine engine = engineFor(dir);
        // A repair's plan hashes every file: when the work has been asked for already, that is its progress.
        auto plan = engine.plan(release, repair, [this](const up::Progress& p) {
            if (m_startPending) {
                std::lock_guard lock(m_progressLock);
                m_pendingProgress = p;
            }
        });
        std::optional<FolderCheck> folder;
        if (plan && fresh)
            folder = checkFolder(dir, plan->needBytes);
        runOnWindow(h, [this, seq, plan = std::move(plan), folder]() mutable {
            if (seq != m_planSeq)
                return;  // a newer choice was made meanwhile
            if (!plan) {
                if (m_startPending)
                    finishJob();
                sendError(plan.error());
                return;
            }
            m_plan = *plan;
            send(planJson(*plan));
            if (folder)
                send(folderJson(*folder));
            if (m_startPending) {
                finishJob();
                start();
            }
        });
    });
}

void Host::setOption(const std::string& key, const json::Value& value)
{
    if (key == "autoUpdate") {
        m_choices.autoUpdate = value.boolean(m_choices.autoUpdate);
        // One truth: the launcher watches this value and follows at once.
        if (m_installed)
            writeAutoUpdate(m_choices.autoUpdate);
    } else if (key == "desktopShortcut" || key == "startMenu") {
        (key == "startMenu" ? m_choices.startMenu : m_choices.desktopShortcut) = value.boolean();
        if (m_installed && !m_busy)
            setShortcuts(m_installed->dir, m_choices.startMenu, m_choices.desktopShortcut);
    } else if (key == "launchAfter") {
        m_choices.launchAfter = value.boolean(m_choices.launchAfter);
    } else if (key == "statistics") {
        // Written with the install, not now: closing the window before installing changes nothing.
        m_choices.statistics = value.boolean(m_choices.statistics);
    } else if (key == "dir") {
        if (m_installed || m_busy)
            return;  // an install stays where it is; moving goes through uninstall and install
        fs::path chosen = pathFromUtf8(value.str());
        uint64_t need = m_plan ? m_plan->needBytes : 0;
        HWND h = m_hwnd;
        m_worker.post([this, h, chosen, need] {
            FolderCheck f = checkFolder(chosen, need);
            runOnWindow(h, [this, f] {
                send(folderJson(f));
                if (f.ok && f.dir != m_choices.dir) {
                    m_choices.dir = f.dir;
                    replan();
                }
            });
        });
    } else if (key == "mode") {
        std::string v = value.str();
        if (!m_installed || m_busy)
            return;
        if (v == "repair") {
            m_mode = Mode::Repair;
            if (const up::Release* r = findRelease(m_releases, m_installed->version))
                m_target = *r;
            else
                sendError(makeError(up::codes::releaseNotFound,
                                    "Portal Launcher " + m_installed->version + " is not one of the releases, so it cannot be checked.",
                                    false));
            replan();
        } else if (v == "uninstall") {
            m_mode = Mode::Uninstall;
            m_plan.reset();
        } else if (v == "update" || v == "modify") {
            m_mode = v == "update" ? Mode::Update : Mode::Modify;
            if (const up::Release* r = newest(m_releases, m_prereleases))
                m_target = *r;
            replan();
        }
    }
}

void Host::browse()
{
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.GetAddressOf()))))
        return;
    FILEOPENDIALOGOPTIONS opts = 0;
    dialog->GetOptions(&opts);
    dialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
    dialog->SetTitle(L"Choose where Portal Launcher goes");
    fs::path start = targetDir();
    std::error_code ec;
    while (!start.empty() && !fs::is_directory(start, ec) && start.has_parent_path() && start.parent_path() != start)
        start = start.parent_path();
    ComPtr<IShellItem> folder;
    if (!start.empty() && SUCCEEDED(SHCreateItemFromParsingName(start.c_str(), nullptr, IID_PPV_ARGS(folder.GetAddressOf()))))
        dialog->SetFolder(folder.Get());
    ComPtr<IShellItem> picked;
    PWSTR path = nullptr;
    if (SUCCEEDED(dialog->Show(m_hwnd)) && SUCCEEDED(dialog->GetResult(picked.GetAddressOf())) &&
        SUCCEEDED(picked->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
        std::string chosen = pathUtf8(fs::path(path));
        CoTaskMemFree(path);
        setOption("dir", json::Value(chosen));
        return;
    }
    // Nothing chosen: the folder stays what it was, and the page hears so.
    FolderCheck same;
    same.dir = targetDir();
    same.ok = true;
    ULARGE_INTEGER free{};
    fs::path probe = same.dir;
    while (!fs::is_directory(probe, ec) && probe.has_parent_path() && probe.parent_path() != probe)
        probe = probe.parent_path();
    if (GetDiskFreeSpaceExW(probe.c_str(), &free, nullptr, nullptr))
        same.freeBytes = free.QuadPart;
    send(folderJson(same));
}

void Host::startAction(const std::string& action, const std::string& version)
{
    if (m_busy)
        return;
    if (action == "uninstall") {
        m_mode = Mode::Uninstall;
        m_plan.reset();
        start();
        return;
    }
    bool repair = action == "repair";
    bool replanned = false;
    if (repair != (m_mode == Mode::Repair)) {
        m_mode = repair ? Mode::Repair : m_installed ? Mode::Update : Mode::Install;
        replanned = true;
    }
    // The version the work is for: a repair is of what is there; otherwise the page says.
    std::string want = repair && m_installed ? m_installed->version : version;
    if (m_releasesLoaded && !want.empty() && (!m_target || m_target->version != want)) {
        const up::Release* r = findRelease(m_releases, want);
        if (!r) {
            sendError(makeError(up::codes::releaseNotFound, "Portal Launcher " + want + " is not one of the releases.", false));
            return;
        }
        m_target = *r;
        replanned = true;
    }
    if (replanned)
        replan();
    start();
}

void Host::start()
{
    if (m_busy)
        return;
    fs::path dir = m_installed ? m_installed->dir : targetDir();
    if (portalRunning(dir)) {
        sendError(makeError(up::codes::running, "Portal Launcher is open. Close it to continue.", true));
        return;
    }
    HWND h = m_hwnd;
    m_stop = std::stop_source();
    std::stop_token token = m_stop.get_token();
    ProgressFn progress = [this](const up::Progress& p) {
        if (p.phase == up::Phase::Applying)
            m_applying = true;
        std::lock_guard lock(m_progressLock);
        m_pendingProgress = p;
    };

    if (m_mode == Mode::Uninstall) {
        if (!m_installed) {
            sendError(makeError(up::codes::installMissing, "Portal Launcher is not installed.", false));
            return;
        }
        m_busy = true;
        m_applying = true;
        SetTimer(m_hwnd, kProgressTimer, kProgressEveryMs, nullptr);
        std::string version = m_installed->version;
        m_worker.post([this, h, dir, version, progress] {
            auto result = uninstall(dir, progress);
            runOnWindow(h, [this, result, version] {
                finishJob();
                if (!result) {
                    sendError(result.error());
                } else {
                    m_installed.reset();
                    json::Value v = json::Value::object();
                    v.set("type", "done");
                    v.set("version", version);
                    v.set("action", "uninstall");
                    send(v);
                }
                if (m_closing)
                    requestClose();
            });
        });
        return;
    }

    if (!m_target || !m_plan) {
        // Still finding out what to do (the release list, or a repair's hashing): it starts once that is known.
        m_busy = true;
        m_startPending = true;
        SetTimer(m_hwnd, kProgressTimer, kProgressEveryMs, nullptr);
        if (!m_fetching && !m_releasesLoaded)
            fetchReleases(m_prereleases);
        return;
    }
    InstallRequest req;
    req.dir = dir;
    req.release = *m_target;
    req.plan = *m_plan;
    m_verifiedList = dir / kEngineFolder / pathFromUtf8(m_plan->to) / L"verified";
    m_filesTotal = m_plan->whole ? 0 : m_plan->fetch;  // the whole zip is one download: no files to count
    m_filesDone = 0;
    m_filesReadAt = 0;
    req.startMenu = m_choices.startMenu;
    req.desktop = m_choices.desktopShortcut;
    req.autoUpdate = m_choices.autoUpdate;
    // Pinned against the newest of the channel Portal follows (Update\Channel), not of the list the page shows: with
    // pre-releases shown, the newest stable version is no pin for someone on stable.
    const up::Release* latest = newest(m_releases, readUpdateSettings().channel == "beta");
    req.pinned = latest && compareVersions(latest->version, m_target->version) != 0;
    req.keepPin = m_mode == Mode::Repair;
    req.previous = m_installed;
    bool fresh = !m_installed;
    // Only a first install asks; an update, repair or change of version keeps what the person chose before.
    if (fresh)
        req.statistics = m_choices.statistics;
    // The page opens Portal itself when it is done (launchAfter, or its Open button); --relaunch is the
    // launcher's Repair Portal, which wants it back without a press.
    bool launch = m_args.relaunch;

    m_busy = true;
    m_applying = false;
    SetTimer(m_hwnd, kProgressTimer, kProgressEveryMs, nullptr);
    m_worker.post([this, h, req, token, progress, fresh, launch] {
        std::expected<std::string, up::Error> result;
        if (fresh) {
            FolderCheck f = checkFolder(req.dir, req.plan.needBytes);
            if (!f.ok)
                result = std::unexpected(makeError(
                    f.why == "space" ? up::codes::diskFull : codes::folder,
                    f.why == "space" ? "There is not enough room on that drive." : "Portal Launcher cannot go in that folder.", false));
        }
        if (!fresh || result.has_value())
            result = install(req, progress, token);
        runOnWindow(h, [this, req, result, launch] {
            finishJob();
            if (!result) {
                sendError(result.error());
            } else {
                m_installed = Installed{ req.dir, req.release.version, false };
                json::Value v = json::Value::object();
                v.set("type", "done");
                v.set("version", req.release.version);
                v.set("action", *result);
                send(v);
                if (launch && !m_closing)
                    launchPortal(req.dir);
                // A plan for what is there now: nothing left to do. Not a repair's, which would hash every file
                // again for nothing.
                if (m_mode == Mode::Repair || m_mode == Mode::Install)
                    m_mode = Mode::Update;
                replan();
            }
            if (m_closing)
                requestClose();
        });
    });
}

void Host::sendFolder()
{
    fs::path dir = targetDir();
    uint64_t need = m_plan ? m_plan->needBytes : 0;
    HWND h = m_hwnd;
    m_worker.post([this, h, dir, need] {
        FolderCheck f = checkFolder(dir, need);
        runOnWindow(h, [this, f] { send(folderJson(f)); });
    });
}

void Host::cancel()
{
    if (m_closeAskedAt && GetTickCount64() - m_closeAskedAt < 30000)
        m_closing = true;
    m_closeAskedAt = 0;
    if (m_startPending) {
        // Nothing had started: the plan goes on, and the page hears that nothing changed.
        finishJob();
        sendError(makeError(up::codes::cancelled, "Stopped. Nothing was changed."));
        if (m_closing)
            requestClose();
        return;
    }
    if (m_busy && !m_applying)
        m_stop.request_stop();
}

void Host::finishJob()
{
    m_startPending = false;
    m_busy = false;
    m_applying = false;
    KillTimer(m_hwnd, kProgressTimer);
    flushProgress();
}

void Host::flushProgress()
{
    std::optional<up::Progress> p;
    {
        std::lock_guard lock(m_progressLock);
        p.swap(m_pendingProgress);
    }
    if (!p)
        return;
    json::Value v = json::Value::object();
    v.set("type", "progress");
    v.set("phase", std::string(up::phaseName(p->phase)));
    v.set("done", p->done);
    v.set("total", p->total);
    v.set("bytesPerSecond", p->bytesPerSecond);
    v.set("file", p->file);
    if (p->phase == up::Phase::Downloading && m_filesTotal > 0) {
        // A line for each file fetched and checked; read at most four times a second, and never going back.
        ULONGLONG now = GetTickCount64();
        if (now - m_filesReadAt >= 250) {
            m_filesReadAt = now;
            if (std::optional<std::string> list = readSmallFile(m_verifiedList, 16u << 20))
                m_filesDone = std::max<int64_t>(m_filesDone, std::count(list->begin(), list->end(), '\n'));
        }
        v.set("filesDone", std::min(m_filesDone, m_filesTotal));
        v.set("filesTotal", m_filesTotal);
    } else if (p->phase == up::Phase::Applying && p->total) {
        v.set("filesDone", p->done);
        v.set("filesTotal", p->total);
    }
    send(v);
}

void Host::pollRunning()
{
    bool running = portalRunning(m_installed ? m_installed->dir : targetDir());
    if (running == m_running)
        return;
    m_running = running;
    if (m_pageReady) {
        json::Value v = json::Value::object();
        v.set("type", "running");
        v.set("running", running);
        send(v);
    }
}

void Host::openPortal(bool safeMode)
{
    fs::path dir = m_installed ? m_installed->dir : targetDir();
    m_openWatch.begin(dir);
    if (!launchPortal(dir, safeMode ? L"--safe-mode" : L"")) {
        // Not even started: the page says Portal didn't open, and offers to try again.
        m_openWatch.stop();
        wchar_t code[16];
        swprintf_s(code, L"%08lX", GetLastError());
        json::Value v = json::Value::object();
        v.set("type", "opened");
        v.set("state", "crashed");
        v.set("doing", "");
        v.set("code", narrow(code));
        send(v);
        return;
    }
    SetTimer(m_hwnd, kOpenedTimer, kOpenedEveryMs, nullptr);
}

void Host::pollOpened()
{
    std::optional<Opened> o = m_openWatch.poll();
    if (!m_openWatch.watching())
        KillTimer(m_hwnd, kOpenedTimer);
    if (!o)
        return;
    json::Value v = json::Value::object();
    v.set("type", "opened");
    v.set("state", o->state);
    v.set("doing", o->doing);
    v.set("code", o->code);
    send(v);
}

void Host::openUrl(const std::string& url)
{
    if (!allowedUrl(url)) {
        logLine("refused to open " + url.substr(0, 120));
        return;
    }
    openAsPerson(widen(url));
}

void Host::forgetUnfinishedInstall()
{
    // A first install that was stopped part way leaves nothing behind once the window closes.
    if (m_installed)
        return;
    fs::path dir = targetDir();
    std::error_code ec;
    if (dir.empty() || fs::exists(dir / kLauncherExe, ec))
        return;
    // An apply that was cut off keeps the only copy of Portal's own files in the engine's folder: never deleted here.
    if (cutOffUpdateIn(dir)) {
        logLine(L"an update was cut off here: its folder stays for the next run to finish");
        return;
    }
    fs::remove_all(dir / kEngineFolder, ec);
    RemoveDirectoryW(dir.c_str());
}

}  // namespace installer
