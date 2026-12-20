// SPDX-License-Identifier: GPL-3.0-only
// The Engine itself, and plan(): what going to a version takes.
#include "engine.h"

#include "releases.h"

#include <winver.h>

#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace portal::update {

std::string_view engineVersion() noexcept
{
    return "1.0.0";
}

std::string_view phaseName(Phase phase) noexcept
{
    switch (phase) {
        case Phase::Resolving:
            return "resolving";
        case Phase::Scanning:
            return "scanning";
        case Phase::Downloading:
            return "downloading";
        case Phase::Verifying:
            return "verifying";
        case Phase::Waiting:
            return "waiting";
        case Phase::Applying:
            return "applying";
        case Phase::Done:
            return "done";
    }
    return "done";
}

bool Plan::nothingToDo() const noexcept
{
    return fetch == 0 && remove == 0 && !from.empty() && from == to;
}

}  // namespace portal::update

namespace portal::update::detail {

TestHooks& testHooks()
{
    static TestHooks hooks;
    return hooks;
}

void parallel(size_t count, unsigned threads, bool background, const std::function<void(size_t)>& work, const std::function<void()>& tick)
{
    if (count == 0)
        return;
    threads = static_cast<unsigned>(std::clamp<size_t>(threads, 1, count));
    std::atomic<size_t> next{ 0 };
    unsigned running = threads;
    std::mutex mutex;
    std::condition_variable done;
    {
        std::vector<std::jthread> pool;
        pool.reserve(threads);
        for (unsigned t = 0; t < threads; ++t) {
            pool.emplace_back([&] {
                if (background)
                    win::backgroundThread(true);
                for (size_t i = next.fetch_add(1); i < count; i = next.fetch_add(1))
                    work(i);
                std::lock_guard guard(mutex);
                --running;
                done.notify_all();
            });
        }
        std::unique_lock lock(mutex);
        while (running > 0) {
            done.wait_for(lock, std::chrono::milliseconds(50));
            lock.unlock();
            if (tick)
                tick();
            lock.lock();
        }
    }
}

std::string exeVersion(const fs::path& installDir)
{
    const std::wstring exe = win::longPath(installDir / std::string(kLauncherExe));
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &ignored);
    if (size == 0)
        return {};
    std::vector<uint8_t> block(size);
    VS_FIXEDFILEINFO* info = nullptr;
    UINT length = 0;
    if (!GetFileVersionInfoW(exe.c_str(), 0, size, block.data()) ||
        !VerQueryValueW(block.data(), L"\\", reinterpret_cast<void**>(&info), &length) || !info || length < sizeof *info)
        return {};
    const unsigned a = HIWORD(info->dwFileVersionMS), b = LOWORD(info->dwFileVersionMS);
    const unsigned c = HIWORD(info->dwFileVersionLS), d = LOWORD(info->dwFileVersionLS);
    std::string version = std::to_string(a) + "." + std::to_string(b) + "." + std::to_string(c);
    if (d)
        version += "." + std::to_string(d);
    return a == 0 && b == 0 && c == 0 ? std::string() : version;
}

void unlinkFolder(const fs::path& dir)
{
    if (win::isLink(dir)) {
        const std::wstring full = win::longPath(dir);
        if (!RemoveDirectoryW(full.c_str()))
            DeleteFileW(full.c_str());
    }
}

std::string stagingName(const fs::path& staging)
{
    std::error_code ec;
    const fs::path normal = fs::absolute(staging, ec).lexically_normal();
    const fs::path name = normal.filename().empty() ? normal.parent_path().filename() : normal.filename();
    return win::narrow(name.native());
}

std::expected<void, Error> lockInstall(EngineState& s, win::LockFile& lock)
{
    unlinkFolder(s.workDir());  // the engine's own folder is never a link: nothing it writes may land elsewhere
    const DWORD error = lock.acquire(s.lockPath());
    if (error == ERROR_SHARING_VIOLATION)
        return failure(codes::busy, "Portal is already being updated. Wait for that to finish, then try again.", true);
    return {};
}

std::expected<void, Error> guardFolder(const EngineState& s)
{
    if (testHooks().anyFolder.load())
        return {};
    if (!win::othersCanChange(s.installDir).empty())
        return failure(codes::unsafeFolder,
                       "Programs that do not run as administrator can change Portal's folder, so the installer will not change it "
                       "as administrator. Run the installer without administrator rights.",
                       false, "standard users can change a folder on the way");
    return {};
}

std::expected<void, Error> settle(EngineState& s)
{
    if (GetFileAttributesW(win::longPath(s.journalPath()).c_str()) == INVALID_FILE_ATTRIBUTES)
        return {};
    win::LockFile lock;
    if (auto locked = lockInstall(s, lock); !locked)
        return locked;
    if (!lock.held())
        return failure(codes::interrupted, "An update of Portal was cut off. Open the installer to finish it.", true, "no lock");
    return recover(s);
}

namespace {

bool isDir(const fs::path& path)
{
    const DWORD a = GetFileAttributesW(win::longPath(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

std::unexpected<Error> statusFailure(int status)
{
    if (status == 404 || status == 410)
        return failure(codes::releaseNotFound, "That version is not published any more.", false, "status " + std::to_string(status));
    return failure(codes::httpStatus, "The server could not send that version. Try again in a moment.", status == 429 || status >= 500,
                   "status " + std::to_string(status));
}

/// Reads a release's file list from its zip's own directory: a release from before portal-files.json.
std::expected<Manifest, Error> legacyManifest(EngineState& s, const Release& to, std::stop_token stop)
{
    if (to.archiveUrl.empty() || to.archiveSha256.empty() || to.archiveSize == 0)
        return failure(codes::releaseNotFound, "That version cannot be installed: its download is missing.", false, "no zip");
    const auto probe = s.http->probe(to.archiveUrl, stop);
    if (!probe)
        return std::unexpected(probe.error());
    if (probe->total != to.archiveSize)
        return failure(codes::archiveChanged, "That version's download is not the one that was published.", false, "size");
    if (!probe->ranges)
        return failure(codes::httpStatus, "That version cannot be installed from this server.", true, "no ranges");
    const uint64_t size = to.archiveSize;
    const uint64_t tailLength = std::min<uint64_t>(size, 65535 + 22 + 20 + 56 + 4096);
    const uint64_t tailStart = size - tailLength;
    std::string tail;
    const auto grab = [&](uint64_t from, uint64_t until, std::string& into) -> std::expected<void, Error> {
        into.clear();
        into.reserve(static_cast<size_t>(until - from));
        auto got = s.http->range(
            probe->url, from, until, size,
            [&](const uint8_t* d, size_t n) {
                into.append(reinterpret_cast<const char*>(d), n);
                return true;
            },
            stop);
        if (!got)
            return std::unexpected(got.error());
        if (*got != Http::Outcome::Ok)
            return failure(codes::archiveChanged, "That version's download is not the one that was published.", false, "directory");
        return {};
    };
    if (auto got = grab(tailStart, size, tail); !got)
        return std::unexpected(got.error());
    const auto bytes = [](const std::string& s) { return std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(s.data()), s.size()); };
    const auto end = findZipEnd(bytes(tail), tailStart, size);
    if (!end || end->directorySize > (uint64_t(64) << 20))
        return failure(codes::manifestBad, "That version's zip could not be read.", false, "end record");
    std::string directory;
    if (end->directoryOffset >= tailStart) {
        directory = tail.substr(static_cast<size_t>(end->directoryOffset - tailStart), static_cast<size_t>(end->directorySize));
    } else if (auto got = grab(end->directoryOffset, end->directoryOffset + end->directorySize, directory); !got) {
        return std::unexpected(got.error());
    }
    auto m = manifestFromDirectory(bytes(directory), *end, size);
    if (!m)
        return std::unexpected(m.error());
    m->version = to.version;
    m->published = to.published;
    m->archiveSha256 = to.archiveSha256;
    m->archiveName = to.archiveUrl.substr(to.archiveUrl.rfind('/') + 1);
    if (!unsafeReason(m->archiveName).empty() || m->archiveName.find('/') != std::string::npos)
        m->archiveName = "PortalLauncher-Windows-MSVC-" + to.version + ".zip";
    return m;
}

}  // namespace

std::expected<Plan, Error> makePlan(EngineState& s, const Release& to, bool repair, Reporter& report, std::stop_token stop)
{
    if (!validVersion(to.version))
        return failure(codes::releaseNotFound, "That is not a version Portal can install.", false, "version");
    const auto untrusted = [] {
        return failure(codes::untrusted, "That version is not on Portal's own release page, so Portal will not install it.", false);
    };
    if (!downloadable(to, s.options.downloadsUrl))
        return untrusted();
    if (auto guarded = guardFolder(s); !guarded)
        return std::unexpected(guarded.error());

    // Only an install that is there can hold the lock, or an apply that was cut off
    const bool exists = isDir(s.installDir);
    win::LockFile lock;
    if (exists) {
        if (auto locked = lockInstall(s, lock); !locked)
            return std::unexpected(locked.error());
        if (lock.held()) {
            // a repair puts every file right, so an undo that cannot finish does not stop it
            if (auto recovered = recover(s, repair); !recovered)
                return std::unexpected(recovered.error());
        } else if (GetFileAttributesW(win::longPath(s.journalPath()).c_str()) != INVALID_FILE_ATTRIBUTES) {
            // a folder this engine cannot write, with an apply cut off in it: a plan of it now would be of half of each
            return failure(codes::interrupted, "An update of Portal was cut off. Open the installer to finish it.", true, "no lock");
        }
    }

    report(Phase::Resolving, 0, 0, 0, {}, true);
    PlanData data;
    data.installDir = win::narrow(s.installDir.native());
    data.archiveUrl = to.archiveUrl;
    if (!to.manifestUrl.empty()) {
        Digest want{};
        if (!fromHex(to.manifestSha256, want))
            return failure(codes::manifestHash, "This version's file list cannot be checked, so Portal will not install it.", false,
                           "no sha256");
        const auto reply = s.http->get(to.manifestUrl, size_t(64) << 20, stop);
        if (!reply)
            return std::unexpected(reply.error());
        if (reply->status != 200)
            return statusFailure(reply->status);
        if (sha256(reply->body.data(), reply->body.size()) != want)
            return failure(codes::manifestHash, "This version's file list is not the one that was published. Try again later.", true);
        std::string why;
        const auto doc = json::parse(reply->body, &why);
        if (!doc)
            return failure(codes::manifestBad, "This version's file list could not be read.", false, why);
        if (const auto newer = newerSchema(*doc)) {
            // A file list from a later engine than this one: its version and zip are all it is sure to share, and
            // enough to install the release from its whole zip, checked by the zip's sum from the checked list.
            if (newer->version != to.version)
                return failure(codes::manifestBad, "This version's file list is for another version.", false, newer->version);
            if ((to.archiveSize && to.archiveSize != newer->archiveSize) ||
                (!to.archiveSha256.empty() && to.archiveSha256 != newer->archiveSha256))
                return failure(codes::archiveChanged, "This version's download is not the one its file list describes.", false);
            if (!plainFileName(newer->archiveName))
                return failure(codes::manifestBad, "This version's file list could not be read.", false, "archive name");
            Release whole = to;
            whole.manifestUrl.clear();
            whole.archiveSha256 = newer->archiveSha256;
            whole.archiveSize = newer->archiveSize;
            whole.archiveUrl = s.options.downloadsUrl.empty() ? to.manifestUrl.substr(0, to.manifestUrl.rfind('/') + 1) + newer->archiveName
                                                              : releaseFileUrl(s.options.downloadsUrl, to.version, newer->archiveName);
            auto m = legacyManifest(s, whole, stop);
            if (!m)
                return std::unexpected(m.error());
            m->archiveName = newer->archiveName;
            data.archiveUrl = whole.archiveUrl;
            data.target = std::move(*m);
        } else {
            auto m = parseManifest(*doc);
            if (!m)
                return std::unexpected(m.error());
            if (m->version != to.version)
                return failure(codes::manifestBad, "This version's file list is for another version.", false, m->version);
            if ((to.archiveSize && to.archiveSize != m->archiveSize) || (!to.archiveSha256.empty() && to.archiveSha256 != m->archiveSha256))
                return failure(codes::archiveChanged, "This version's download is not the one its file list describes.", false);
            if (!s.options.downloadsUrl.empty()) {
                // beside the manifest, under the release's own tag: never an address a list gave
                if (!plainFileName(m->archiveName))
                    return failure(codes::manifestBad, "This version's file list could not be read.", false, "archive name");
                data.archiveUrl = releaseFileUrl(s.options.downloadsUrl, to.version, m->archiveName);
            } else if (data.archiveUrl.empty()) {
                data.archiveUrl = to.manifestUrl.substr(0, to.manifestUrl.rfind('/') + 1) + m->archiveName;
            }
            data.target = std::move(*m);
        }
    } else {
        auto m = legacyManifest(s, to, stop);
        if (!m)
            return std::unexpected(m.error());
        data.target = std::move(*m);
    }
    data.archiveSha256 = data.target.archiveSha256;
    auto& files = data.target.files;
    const size_t n = files.size();

    // What is there now
    report(Phase::Scanning, 0, 0, 0, {}, true);
    const auto state = exists ? readInstallState(s.installDir) : std::nullopt;
    data.from = state ? state->manifest.version : (exists ? exeVersion(s.installDir) : std::string());
    std::vector<std::string> oldPaths;
    std::unordered_map<std::string, const FileEntry*> oldByKey;
    std::unordered_map<std::string, const IndexEntry*> indexByKey;
    if (state) {
        for (const auto& f : state->manifest.files) {
            oldPaths.push_back(f.path);
            oldByKey.emplace(f.key, &f);
        }
        for (const auto& e : state->index)
            indexByKey.emplace(pathKey(e.path), &e);
    } else if (exists) {
        std::string list;
        if (win::readFile(s.installDir / std::string(kLegacyList), list, uint64_t(16) << 20)) {
            oldPaths = parseLegacyList(list);
            oldPaths.emplace_back(kLegacyList);  // the list is Portal's own file too
        }
    }

    enum class Verdict : uint8_t { Fetch, Keep, Hash };
    std::vector<Verdict> verdict(n, Verdict::Fetch);
    std::vector<uint64_t> diskSize(n, 0), diskTime(n, 0);
    std::vector<size_t> toHash;
    uint64_t hashBytes = 0;
    for (size_t i = 0; i < n && exists; ++i) {
        const auto& f = files[i];
        if (!win::stat(under(s.installDir, f.path), diskSize[i], diskTime[i]) || diskSize[i] != f.size)
            continue;  // missing, or the wrong size: no need to read it to know
        if (!repair && f.hasSha) {
            const auto old = oldByKey.find(f.key);
            const auto seen = indexByKey.find(f.key);
            if (old != oldByKey.end() && seen != indexByKey.end() && old->second->hasSha && old->second->sha == f.sha &&
                old->second->size == f.size && seen->second->size == diskSize[i] && seen->second->mtime == diskTime[i]) {
                verdict[i] = Verdict::Keep;
                continue;
            }
        }
        verdict[i] = Verdict::Hash;
        toHash.push_back(i);
        hashBytes += f.size;
    }

    if (!toHash.empty()) {
        // the biggest first, so the threads finish together
        std::sort(toHash.begin(), toHash.end(), [&](size_t a, size_t b) { return files[a].size > files[b].size; });
        std::vector<FileHash> hashes(toHash.size());
        std::atomic<uint64_t> hashed{ 0 };
        parallel(
            toHash.size(), hashThreads(s.installDir), s.options.background,
            [&](size_t k) {
                if (!stop.stop_requested())
                    hashes[k] = hashFile(under(s.installDir, files[toHash[k]].path), data.target.legacy, &hashed);
            },
            [&] { report(Phase::Scanning, hashed.load(), hashBytes); });
        if (stop.stop_requested())
            return failure(codes::cancelled, "Stopped.");
        for (size_t k = 0; k < toHash.size(); ++k) {
            const size_t i = toHash[k];
            auto& f = files[i];
            const auto& h = hashes[k];
            if (!h.ok || h.size != f.size)
                continue;
            if (data.target.legacy ? h.crc == f.crc : h.sha == f.sha) {
                verdict[i] = Verdict::Keep;
                diskTime[i] = h.mtime;
                if (!f.hasSha) {
                    // a release without a manifest: the file on disk matches the zip's CRC, so its sha256 is the file's
                    f.sha = h.sha;
                    f.hasSha = true;
                }
            }
        }
        report(Phase::Scanning, hashBytes, hashBytes, 0, {}, true);
    }

    uint64_t fetchBytes = 0;
    std::unordered_set<std::string> targetKeys;
    targetKeys.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) {
        targetKeys.insert(files[i].key);
        if (verdict[i] == Verdict::Keep) {
            data.keep.push_back({ files[i].path, diskSize[i], diskTime[i] });
        } else {
            data.fetch.push_back(static_cast<uint32_t>(i));
            fetchBytes += files[i].size;
        }
    }
    std::unordered_set<std::string> removing;
    for (const auto& p : oldPaths) {
        const std::string key = pathKey(p);
        uint64_t size = 0, time = 0;
        if (!targetKeys.contains(key) && removing.insert(key).second && win::stat(under(s.installDir, p), size, time))
            data.remove.push_back(p);
    }

    bool whole = false;
    data.spans = coalesce(data.target, data.fetch, whole);
    uint64_t downloadBytes = 0;
    for (const auto& span : data.spans)
        downloadBytes += span.end - span.start;

    // Every file is right already: say so in portal-install.json, so the next plan has nothing to hash
    if (lock.held() && data.fetch.empty() && data.remove.empty()) {
        bool changed = !state || state->manifest.version != to.version || state->index.size() != data.keep.size() ||
                       state->manifest.files.size() != files.size();
        for (size_t i = 0; !changed && i < data.keep.size(); ++i) {
            const auto seen = indexByKey.find(pathKey(data.keep[i].path));
            const auto old = oldByKey.find(files[i].key);
            changed = seen == indexByKey.end() || seen->second->mtime != data.keep[i].mtime || seen->second->size != data.keep[i].size ||
                      old == oldByKey.end() || old->second->sha != files[i].sha;
        }
        if (changed) {
            InstallState record;
            record.manifest = data.target;
            record.manifest.legacy = false;
            record.installedAt = state ? state->installedAt : win::utcNow();
            record.by = state ? state->by : s.options.by;
            record.channel = s.options.channel;
            record.index = data.keep;
            if (win::writeFileAtomic(s.installDir / std::string(kStateFile), installStateJson(record)) == 0)
                data.from = to.version;
        } else {
            data.from = to.version;
        }
    }

    Plan plan;
    plan.from = data.from;
    plan.to = to.version;
    plan.downloadBytes = downloadBytes;
    plan.installBytes = data.target.installBytes();
    plan.needBytes = downloadBytes + fetchBytes + (uint64_t(64) << 20);
    plan.fetch = static_cast<int>(data.fetch.size());
    plan.keep = static_cast<int>(data.keep.size());
    plan.remove = static_cast<int>(data.remove.size());
    plan.repair = repair;
    plan.whole = whole;
    plan.data = std::make_shared<const PlanData>(std::move(data));
    return plan;
}

// ---- a staging folder's own files ----

std::optional<StageFile> readStageFile(const fs::path& staging, Error* why)
{
    std::string text;
    if (!win::readFile(staging / "stage.json", text, uint64_t(64) << 20))
        return std::nullopt;
    const auto doc = json::parse(text);
    if (!doc || !doc->isObject() || doc->u64("schema") != uint64_t(kSchema))
        return std::nullopt;
    const json::Value* plan = doc->find("plan");
    if (!plan)
        return std::nullopt;
    auto parsed = parsePlan(*plan);
    if (!parsed) {
        if (why)
            *why = parsed.error();
        return std::nullopt;
    }
    StageFile out;
    out.complete = doc->flag("complete").value_or(false);
    out.plan = std::move(*parsed);
    if (const json::Value* resolved = doc->find("resolved")) {
        auto m = parseManifest(*resolved, true);
        if (!m)
            return std::nullopt;
        out.resolved = std::move(*m);
    }
    return out;
}

DWORD writeStageFile(const fs::path& staging, const json::Value& plan, bool complete, const Manifest* resolved)
{
    std::string text = "{\"schema\":1,\"complete\":";
    text += complete ? "true" : "false";
    text += ",\"plan\":";
    json::write(text, plan);
    if (resolved) {
        text += ",\"resolved\":";
        json::write(text, manifestJson(*resolved));
    }
    text += "}\n";
    return win::writeFileAtomic(staging / "stage.json", text);
}

void clearStaging(const fs::path& staging)
{
    win::deleteTree(staging / "files");
    for (const char* name : { "archive.part", "chunks", "verified", "stage.json", "portal-install.json" })
        win::deleteFile(staging / name);
}

void reopenStaging(const fs::path& staging, const StageFile& file, const std::vector<std::string>& paths)
{
    // stage.json first: should anything after it be cut off, the folder is no longer called complete
    writeStageFile(staging, planJson(file.plan), false, file.resolved ? &*file.resolved : nullptr);
    for (const auto& path : paths)
        win::deleteFile(stagedFile(staging, path));
}

bool sameFolder(const fs::path& a, const fs::path& b)
{
    std::error_code ec;
    std::wstring x = fs::absolute(a, ec).lexically_normal().native(), y = fs::absolute(b, ec).lexically_normal().native();
    while (x.size() > 3 && (x.back() == L'\\' || x.back() == L'/'))
        x.pop_back();
    while (y.size() > 3 && (y.back() == L'\\' || y.back() == L'/'))
        y.pop_back();
    return CompareStringOrdinal(x.c_str(), static_cast<int>(x.size()), y.c_str(), static_cast<int>(y.size()), TRUE) == CSTR_EQUAL;
}

fs::path ownStaging(const EngineState& s, const fs::path& staging)
{
    return s.workDir() / win::widen(stagingName(staging));
}

bool stagingNameOk(std::string_view name)
{
    // a version, and none of the names the engine keeps for itself beside the staging folders
    std::string lower(name);
    for (char& c : lower)
        c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return validVersion(name) && lower != "backup" && lower != "lock" && !lower.starts_with("apply.json");
}

std::expected<void, Error> checkStaging(const EngineState& s, const fs::path& staging)
{
    std::error_code ec;
    const fs::path normal = fs::absolute(staging, ec).lexically_normal();
    const fs::path parent = normal.filename().empty() ? normal.parent_path().parent_path() : normal.parent_path();
    if (!sameFolder(parent, s.workDir()) || !stagingNameOk(stagingName(staging)))
        return failure(codes::stagingBad, "That is not a folder Portal downloads its updates into.", false, "not a staging folder");
    return {};
}

unsigned hashThreads(const fs::path& dir)
{
    return win::seeksHurt(dir) ? 1u : std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
}

}  // namespace portal::update::detail

namespace portal::update {

using namespace detail;

Engine::Engine(std::filesystem::path installDir, Options options) : m_state(std::make_unique<EngineState>())
{
    std::error_code ec;
    fs::path dir = fs::absolute(installDir, ec).lexically_normal();
    if (!dir.has_filename() && dir.has_parent_path() && dir.parent_path() != dir.root_path())
        dir = dir.parent_path();
    m_state->installDir = dir;
    options.connections = std::clamp(options.connections, 1, 8);
    m_state->options = std::move(options);
    m_state->http = std::make_unique<Http>(m_state->options);
}

Engine::~Engine() = default;
Engine::Engine(Engine&&) noexcept = default;
Engine& Engine::operator=(Engine&&) noexcept = default;

const std::filesystem::path& Engine::installDir() const noexcept
{
    return m_state->installDir;
}

std::expected<std::vector<Release>, Error> Engine::releases(bool prereleases, std::stop_token stop)
{
    return fetchReleases(*m_state->http, m_state->options, prereleases, stop);
}

std::expected<std::optional<Installed>, Error> Engine::installed() const
{
    const auto state = readInstallState(m_state->installDir);
    if (!state)
        return std::optional<Installed>();
    Installed out;
    out.version = state->manifest.version;
    out.channel = state->channel;
    out.by = state->by;
    out.installedAt = state->installedAt;
    out.files = static_cast<int>(state->manifest.files.size());
    out.bytes = state->manifest.installBytes();
    return std::optional<Installed>(std::move(out));
}

bool Engine::running() const
{
    return !win::processesIn(m_state->installDir).empty();
}

std::expected<Plan, Error> Engine::plan(const Release& to, bool repair, ProgressFn progress, std::stop_token stop)
{
    Reporter report(std::move(progress));
    auto plan = makePlan(*m_state, to, repair, report, stop);
    // the lock is gone now: a work folder with nothing else in it goes too
    RemoveDirectoryW(win::longPath(m_state->workDir()).c_str());
    return plan;
}

std::filesystem::path Engine::stagingFor(const Plan& plan) const
{
    return m_state->workDir() / (validVersion(plan.to) ? plan.to : std::string("next"));
}

std::expected<void, Error> Engine::stage(const Plan& plan, const std::filesystem::path& given, ProgressFn progress, std::stop_token stop)
{
    if (auto checked = checkStaging(*m_state, given); !checked)
        return checked;
    const fs::path staging = ownStaging(*m_state, given);
    if (auto guarded = guardFolder(*m_state); !guarded)
        return guarded;
    if (auto settled = settle(*m_state); !settled)
        return settled;
    Reporter report(std::move(progress));
    return stagePlan(*m_state, plan, staging, report, stop);
}

std::expected<Staged, Error> Engine::staged(const std::filesystem::path& given) const
{
    if (auto checked = checkStaging(*m_state, given); !checked)
        return std::unexpected(checked.error());
    const fs::path staging = ownStaging(*m_state, given);
    Error why;
    const auto file = readStageFile(staging, &why);
    if (!file)
        return failure(codes::stagingBad, "There is no downloaded update here.", false, why.detail);
    Staged out;
    out.from = file->plan.from;
    out.to = file->plan.target.version;
    out.complete = file->complete;
    for (const auto& span : file->plan.spans)
        out.downloadBytes += span.end - span.start;
    if (out.complete) {
        out.doneBytes = out.downloadBytes;
    } else {
        std::string chunks;
        if (win::readFile(staging / "chunks", chunks, uint64_t(16) << 20)) {
            // a piece cut off part way and finished later is written down twice: count each byte once
            std::vector<std::pair<uint64_t, uint64_t>> landed;
            landed.reserve(chunks.size() / 16);
            for (size_t at = 0; at + 16 <= chunks.size(); at += 16) {
                uint64_t start = 0, end = 0;
                std::memcpy(&start, chunks.data() + at, 8);
                std::memcpy(&end, chunks.data() + at + 8, 8);
                if (end > start)
                    landed.emplace_back(start, end);
            }
            std::sort(landed.begin(), landed.end());
            uint64_t reached = 0;
            for (const auto& [start, end] : landed) {
                const uint64_t from = std::max(start, reached);
                if (end > from)
                    out.doneBytes += end - from;
                reached = std::max(reached, end);
            }
        }
        out.doneBytes = std::min(out.doneBytes, out.downloadBytes);
    }
    return out;
}

std::expected<void, Error> Engine::apply(const std::filesystem::path& given, ProgressFn progress, std::stop_token stop)
{
    if (auto checked = checkStaging(*m_state, given); !checked)
        return checked;
    Reporter report(std::move(progress));
    auto result = applyStaged(*m_state, ownStaging(*m_state, given), report, stop);
    // the lock is gone now: an empty work folder goes too
    RemoveDirectoryW(win::longPath(m_state->workDir()).c_str());
    return result;
}

std::expected<void, Error> Engine::discard(const std::filesystem::path& given)
{
    if (auto checked = checkStaging(*m_state, given); !checked)
        return checked;
    const fs::path staging = ownStaging(*m_state, given);
    if (auto guarded = guardFolder(*m_state); !guarded)
        return guarded;
    if (auto settled = settle(*m_state); !settled)
        return settled;
    unlinkFolder(m_state->workDir());
    unlinkFolder(staging);
    {
        win::LockFile lock;
        if (lock.acquire(staging / "lock") == ERROR_SHARING_VIOLATION)
            return failure(codes::busy, "That update is still downloading.", true);
        clearStaging(staging);
    }
    RemoveDirectoryW(win::longPath(staging).c_str());
    RemoveDirectoryW(win::longPath(m_state->workDir()).c_str());
    return {};
}

std::expected<void, Error> Engine::uninstall(ProgressFn progress, std::stop_token stop)
{
    Reporter report(std::move(progress));
    auto result = removeInstall(*m_state, report, stop);
    if (result)
        RemoveDirectoryW(win::longPath(m_state->installDir).c_str());
    return result;
}

}  // namespace portal::update
