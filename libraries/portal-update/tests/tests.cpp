// SPDX-License-Identifier: GPL-3.0-only
// The update engine's tests. Each case runs in its own process (ctest runs `portal_update_tests <case>`), with a
// local server playing GitHub and an install folder of its own under %TEMP%\portal-update-tests. A real install or
// data folder is never touched: the harness refuses to run anywhere near them.
#include "fixtures.h"
#include "server.h"

#include "engine.h"
#include "http.h"
#include "internal.h"
#include "json.h"
#include "manifest-keys.h"
#include "releases.h"
#include "win.h"

#include <portal/update.h>

#include <windows.h>

#include <aclapi.h>
#include <sddl.h>
#include <shellapi.h>
#include <wincrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace portal::update;
using namespace portal::update::testing;

namespace {

// ---- checks ----

struct Failure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

[[noreturn]] void fail(const std::string& what, int line)
{
    throw Failure("line " + std::to_string(line) + ": " + what);
}

#define CHECK(cond)                \
    do {                           \
        if (!(cond))               \
            fail(#cond, __LINE__); \
    } while (0)

#define CHECK_MSG(cond, msg)                                         \
    do {                                                             \
        if (!(cond))                                                 \
            fail(std::string(#cond) + " (" + (msg) + ")", __LINE__); \
    } while (0)

std::string describe(const Error& e)
{
    return e.code + ": " + e.message + (e.detail.empty() ? "" : " [" + e.detail + "]");
}

template <class T>
T okOr(std::expected<T, Error>&& r, const char* what, int line)
{
    if (!r)
        fail(std::string(what) + " failed: " + describe(r.error()), line);
    return std::move(*r);
}

void okOr(std::expected<void, Error>&& r, const char* what, int line)
{
    if (!r)
        fail(std::string(what) + " failed: " + describe(r.error()), line);
}

#define OK(expr) okOr((expr), #expr, __LINE__)

std::wstring env(const wchar_t* name);

template <class T>
void failsWith(std::expected<T, Error>&& r, std::string_view code, const char* what, int line)
{
    if (r)
        fail(std::string(what) + " worked, and should have failed with " + std::string(code), line);
    if (r.error().code != code)
        fail(std::string(what) + " failed with " + describe(r.error()) + ", not " + std::string(code), line);
    if (r.error().message.empty())
        fail(std::string(what) + " failed with no words for people", line);
    // what goes to a log never holds a full path, an address (a signed one carries a token) or the user's name
    const std::string& detail = r.error().detail;
    const std::string user = portal::update::win::narrow(env(L"USERNAME"));
    if (detail.find(":\\") != std::string::npos || detail.find("://") != std::string::npos ||
        (user.size() >= 3 && detail.find(user) != std::string::npos))
        fail(std::string(what) + " has a path, an address or a user name in its detail: " + detail, line);
}

#define FAILS(expr, code) failsWith((expr), (code), #expr, __LINE__)

// ---- files ----

fs::path utf8(std::string_view s)
{
    return fs::path(std::u8string(s.begin(), s.end()));
}

std::string slurp(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void spit(const fs::path& path, const std::string& bytes)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::wstring env(const wchar_t* name)
{
    wchar_t buffer[32768];
    const DWORD n = GetEnvironmentVariableW(name, buffer, static_cast<DWORD>(std::size(buffer)));
    return n > 0 && n < std::size(buffer) ? std::wstring(buffer, n) : std::wstring();
}

bool inside(const fs::path& path, const fs::path& dir)
{
    if (dir.empty())
        return false;
    std::wstring p = fs::weakly_canonical(path).native(), d = fs::weakly_canonical(dir).native();
    CharLowerW(p.data());
    CharLowerW(d.data());
    return p == d || (p.size() > d.size() && p.starts_with(d) && (p[d.size()] == L'\\' || d.back() == L'\\'));
}

// ---- the releases every case works with ----

std::vector<FakeFile> filesOf220()
{
    std::vector<FakeFile> f;
    f.push_back({ "portallauncher.exe", fakeBytes(3u << 20, 1) });
    f.push_back({ "portallauncher_updater.exe", fakeBytes(600u << 10, 2) });
    f.push_back({ "Qt6Core.dll", fakeBytes(2u << 20, 3) });
    f.push_back({ "Qt6WebEngineCore.dll", fakeBytes(12u << 20, 4, 0.3) });       // across several 4 MiB pieces
    f.push_back({ "jars/NewLaunch.jar", fakeBytes(300u << 10, 5, 0.0), true });  // stored, as zip does with a jar
    f.push_back({ "old/gone.dll", fakeBytes(100u << 10, 6) });
    f.push_back({ "qml/Portal/Main.qml", fakeBytes(40u << 10, 7, 0.95) });
    f.push_back(
        { "qml/\xC3\x9Cn\xC3\xAF"
          "code/\xC3\x9F.qml",
          fakeBytes(5000, 8) });  // qml/Ünïcode/ß.qml
    f.push_back({ "empty.txt", "" });
    f.push_back({ "empty-stored.txt", "", true });  // as Info-ZIP writes an empty file: stored, no bytes at all
    for (int i = 0; i < 60; ++i)
        f.push_back({ "translations/portal_" + std::to_string(i) + ".qm", fakeBytes(2000 + size_t(i) * 300, 100 + i) });
    return f;
}

FakeRelease make(std::string version, std::string published, std::vector<FakeFile> files)
{
    FakeRelease r;
    r.version = std::move(version);
    r.published = std::move(published);
    r.files = std::move(files);
    return r;
}

FakeRelease v220()
{
    return make("2.2.0", "2026-11-01T10:00:00Z", filesOf220());
}

/// 2.2.0 with the program and a Qt library changed, one file gone and one new.
FakeRelease v221()
{
    auto files = filesOf220();
    std::erase_if(files, [](const FakeFile& f) { return f.path == "old/gone.dll"; });
    for (auto& f : files) {
        if (f.path == "portallauncher.exe")
            f.data = fakeBytes(3u << 20, 11);
        if (f.path == "Qt6Core.dll")
            f.data = fakeBytes(2u << 20, 13);
    }
    files.push_back({ "new/added.dll", fakeBytes(150u << 10, 16) });
    return make("2.2.1", "2026-12-01T10:00:00Z", std::move(files));
}

const FakeFile& fileOf(const FakeRelease& r, std::string_view path)
{
    for (const auto& f : r.files) {
        if (f.path == path)
            return f;
    }
    fail("no file " + std::string(path) + " in " + r.version, __LINE__);
}

// ---- a world: a server, its releases and an install folder ----

class World {
   public:
    explicit World(const std::string& name)
    {
        // never anywhere near a real install or a real data folder
        const fs::path realInstall = fs::path(env(L"LOCALAPPDATA")) / "Programs" / "PortalLauncher";
        const fs::path realData = fs::path(env(L"APPDATA")) / "PortalLauncher";
        root = fs::temp_directory_path() / "portal-update-tests" / (name + "-" + std::to_string(GetCurrentProcessId()));
        if (inside(root, realInstall) || inside(root, realData) || inside(realInstall, root) || inside(realData, root))
            fail("the test folder is too close to a real install", __LINE__);
        std::error_code ec;
        fs::remove_all(root, ec);
        fs::create_directories(root);
        install = root / "Portal Launcher";
    }

    ~World()
    {
        if (env(L"PORTAL_UPDATE_KEEP").empty()) {
            std::error_code ec;
            fs::remove_all(root, ec);
        }
    }

    World(const World&) = delete;
    World& operator=(const World&) = delete;

    FakeRelease& add(FakeRelease r, const ZipStyle& style = {})
    {
        return add(std::move(r), [](FakeRelease&) {}, style);
    }

    /// With its files changed by `edit` after they are made, as a later CI might make them.
    FakeRelease& add(FakeRelease r, const std::function<void(FakeRelease&)>& edit, const ZipStyle& style = {})
    {
        build(r, style);
        edit(r);
        r.manifestSha = sha256Hex(r.manifest);
        publish(server, r);
        releases.push_back(std::make_unique<FakeRelease>(std::move(r)));
        serveList();
        return *releases.back();
    }

    void serveList()
    {
        std::vector<const FakeRelease*> list;
        for (const auto& r : releases)
            list.push_back(r.get());
        server.put("/api/releases", releaseList(server, list));
    }

    Options options() const
    {
        Options o;
        o.releasesUrl = server.url("/api/releases");
        o.mirrorUrl = server.url("/mirror/releases.json");
        o.latestUrl = server.url("/latest/download/portal-latest.txt");
        o.downloadsUrl = server.url("/download/");
        o.allowLoopbackHttp = true;
        o.waitForExit = std::chrono::milliseconds(3000);
        return o;
    }

    Engine engine(Options o) const { return Engine(install, std::move(o)); }
    Engine engine() const { return Engine(install, options()); }

    Release release(std::string_view version)
    {
        auto e = engine();
        const auto list = OK(e.releases(true));
        for (const auto& r : list) {
            if (r.version == version)
                return r;
        }
        fail("release " + std::string(version) + " is not listed", __LINE__);
    }

    /// Plans, stages and applies a version, as the installer does.
    Plan update(std::string_view version, bool repair = false)
    {
        auto e = engine();
        const Plan plan = OK(e.plan(release(version), repair));
        OK(e.stage(plan, e.stagingFor(plan), {}));
        OK(e.apply(e.stagingFor(plan), {}));
        return plan;
    }

    /// Files a person keeps in the install folder, which no update or removal may touch.
    void addOwnFiles()
    {
        spit(install / "instances" / "My World" / "level.dat", "the user's world");
        spit(install / "notes.txt", "the user's notes");
        spit(install / "qml" / "Portal" / "mine.qml", "a file the user put among Portal's");
    }

    void expectOwnFiles() const
    {
        CHECK(slurp(install / "instances" / "My World" / "level.dat") == "the user's world");
        CHECK(slurp(install / "notes.txt") == "the user's notes");
        CHECK(slurp(install / "qml" / "Portal" / "mine.qml") == "a file the user put among Portal's");
    }

    /// The install is exactly this release: every file with its bytes, and portal-install.json saying so.
    void expectInstalled(const FakeRelease& r) const
    {
        for (const auto& f : r.files) {
            const fs::path p = install / utf8(f.path);
            CHECK_MSG(fs::is_regular_file(p), f.path);
            CHECK_MSG(slurp(p) == f.data, f.path + " has the wrong bytes");
        }
        const auto state = OK(engine().installed());
        CHECK(state.has_value());
        CHECK_MSG(state->version == r.version, state->version);
        CHECK(state->files == static_cast<int>(r.files.size()));
        CHECK(!fs::exists(install / ".portal-update" / "apply.json"));
        CHECK(!fs::exists(install / ".portal-update" / "backup"));
    }

    Server server;
    fs::path root, install;
    std::vector<std::unique_ptr<FakeRelease>> releases;
};

/// Every progress report, and whether one came from a thread other than the caller's.
struct Recorder {
    std::vector<Progress> seen;
    std::thread::id caller = std::this_thread::get_id();
    bool otherThread = false;
    std::function<void(const Progress&)> extra;

    ProgressFn fn()
    {
        return [this](const Progress& p) {
            if (std::this_thread::get_id() != caller)
                otherThread = true;
            seen.push_back(p);
            if (extra)
                extra(p);
        };
    }

    uint64_t most(Phase phase) const
    {
        uint64_t m = 0;
        for (const auto& p : seen) {
            if (p.phase == phase)
                m = std::max(m, p.total);
        }
        return m;
    }

    bool saw(Phase phase) const
    {
        return std::any_of(seen.begin(), seen.end(), [phase](const Progress& p) { return p.phase == phase; });
    }
};

// ---- the cases ----

void freshInstall()
{
    World w("fresh_install");
    const auto& r = w.add(v220());
    auto engine = w.engine();
    CHECK(!OK(engine.installed()).has_value());
    CHECK(!engine.running());

    const Release release = w.release("2.2.0");
    CHECK(release.manifestSha256 == r.manifestSha);
    CHECK(release.archiveSha256 == r.zipSha);
    CHECK(release.archiveSize == r.zip->size());
    CHECK_MSG(release.notes == "Notes for 2.2.0.", release.notes);

    const Plan plan = OK(engine.plan(release));
    CHECK(plan.from.empty());
    CHECK(plan.to == "2.2.0");
    CHECK(plan.fetch == static_cast<int>(r.files.size()));
    CHECK(plan.keep == 0 && plan.remove == 0);
    CHECK(!plan.nothingToDo());
    CHECK(plan.downloadBytes > 0 && plan.downloadBytes <= r.zip->size());
    CHECK(plan.needBytes >= plan.downloadBytes);

    const fs::path staging = engine.stagingFor(plan);
    CHECK(inside(staging, w.install));
    Recorder progress;
    w.server.resetCounters();
    OK(engine.stage(plan, staging, progress.fn()));
    CHECK(!progress.otherThread);
    CHECK_MSG(w.server.bodyBytes <= r.zip->size() + 16, std::to_string(w.server.bodyBytes.load()));
    // downloading reports only go up, and never past the total
    uint64_t last = 0;
    for (const auto& p : progress.seen) {
        if (p.phase != Phase::Downloading)
            continue;
        CHECK(p.done >= last && p.done <= p.total);
        last = p.done;
    }
    CHECK(last == plan.downloadBytes);
    // staging changes nothing in the install itself
    for (const auto& entry : fs::directory_iterator(w.install))
        CHECK_MSG(entry.path().filename() == ".portal-update", entry.path().filename().string());

    const Staged staged = OK(engine.staged(staging));
    CHECK(staged.complete && staged.to == "2.2.0" && staged.doneBytes == staged.downloadBytes);

    Recorder applying;
    OK(engine.apply(staging, applying.fn()));
    CHECK(!applying.otherThread);
    CHECK(applying.saw(Phase::Verifying) && applying.saw(Phase::Applying));
    CHECK(!applying.seen.empty() && applying.seen.back().phase == Phase::Done);
    w.expectInstalled(r);
    CHECK(fs::is_regular_file(w.install / "empty.txt") && fs::file_size(w.install / "empty.txt") == 0);
    CHECK(!fs::exists(staging));
    const auto state = OK(engine.installed());
    CHECK(state->by == "installer" && state->channel == "stable" && !state->installedAt.empty());
}

void nothingToDo()
{
    World w("nothing_to_do");
    const auto& r = w.add(v220());
    w.update("2.2.0");
    auto engine = w.engine();
    const Release release = w.release("2.2.0");

    Recorder progress;
    const auto t0 = std::chrono::steady_clock::now();
    Plan plan = OK(engine.plan(release, false, progress.fn()));
    const auto took = std::chrono::steady_clock::now() - t0;
    CHECK(plan.nothingToDo());
    CHECK(plan.downloadBytes == 0 && plan.fetch == 0 && plan.remove == 0);
    CHECK(plan.keep == static_cast<int>(r.files.size()));
    CHECK_MSG(progress.most(Phase::Scanning) == 0, "a plan with nothing to do hashed files");
    CHECK(took < std::chrono::seconds(1));

    // a file touched but not changed is hashed once, kept, and the next plan needs no hashing again
    const fs::path touched = w.install / "Qt6Core.dll";
    fs::last_write_time(touched, fs::file_time_type::clock::now());
    Recorder second;
    plan = OK(engine.plan(release, false, second.fn()));
    CHECK(plan.nothingToDo());
    CHECK(second.most(Phase::Scanning) == fileOf(r, "Qt6Core.dll").data.size());
    Recorder third;
    plan = OK(engine.plan(release, false, third.fn()));
    CHECK(plan.nothingToDo());
    CHECK(third.most(Phase::Scanning) == 0);
}

void patch()
{
    World w("patch");
    const auto& a = w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    w.addOwnFiles();

    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    CHECK(plan.from == "2.2.0" && plan.to == "2.2.1");
    CHECK_MSG(plan.fetch == 3, std::to_string(plan.fetch));
    CHECK(plan.remove == 1);
    CHECK(plan.keep == static_cast<int>(b.files.size()) - 3);
    CHECK(!plan.whole);
    uint64_t packed = 0;
    for (const char* path : { "portallauncher.exe", "Qt6Core.dll", "new/added.dll" })
        packed += fileOf(b, path).packedSize;
    CHECK(plan.downloadBytes >= packed);
    CHECK_MSG(plan.downloadBytes <= packed + (1u << 20), std::to_string(plan.downloadBytes) + " for " + std::to_string(packed));
    CHECK(plan.downloadBytes < b.zip->size() / 2);

    w.server.resetCounters();
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    CHECK_MSG(w.server.bodyBytes <= plan.downloadBytes + 16, std::to_string(w.server.bodyBytes.load()));
    w.expectInstalled(a);  // still: staging is not applying
    OK(engine.apply(engine.stagingFor(plan), {}));
    w.expectInstalled(b);
    CHECK(!fs::exists(w.install / "old" / "gone.dll"));
    CHECK(!fs::exists(w.install / "old"));
    w.expectOwnFiles();
}

void downgrade()
{
    World w("downgrade");
    const auto& a = w.add(v220());
    w.add(v221());
    w.update("2.2.1");
    w.addOwnFiles();
    const Plan plan = w.update("2.2.0");
    CHECK(plan.from == "2.2.1" && plan.to == "2.2.0");
    CHECK(plan.fetch == 3 && plan.remove == 1);
    w.expectInstalled(a);
    CHECK(!fs::exists(w.install / "new" / "added.dll"));
    w.expectOwnFiles();
}

void repair()
{
    World w("repair");
    const auto& a = w.add(v220());
    w.update("2.2.0");
    // damaged in place, same size and time, so only hashing finds it
    const fs::path damaged = w.install / "Qt6Core.dll";
    const auto time = fs::last_write_time(damaged);
    {
        std::fstream f(damaged, std::ios::binary | std::ios::in | std::ios::out);
        f.seekp(12345);
        f.put('\x5A');
    }
    fs::last_write_time(damaged, time);
    fs::remove(w.install / "translations" / "portal_3.qm");

    auto engine = w.engine();
    const Release release = w.release("2.2.0");
    const Plan quick = OK(engine.plan(release));
    CHECK_MSG(quick.fetch == 1, std::to_string(quick.fetch));  // the missing one; the index trusts the other
    Recorder progress;
    const Plan plan = OK(engine.plan(release, true, progress.fn()));
    CHECK(plan.repair);
    CHECK_MSG(plan.fetch == 2, std::to_string(plan.fetch));
    CHECK(plan.from == "2.2.0");
    CHECK(progress.most(Phase::Scanning) > 0);
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    OK(engine.apply(engine.stagingFor(plan), {}));
    w.expectInstalled(a);
    CHECK(OK(engine.plan(release, true)).nothingToDo());
}

void resume()
{
    World w("resume");
    const auto& r = w.add(v220());
    const Release release = w.release("2.2.0");
    w.server.faults.bytesPerSecond = 12e6;
    uint64_t firstRun = 0, total = 0;
    {
        auto engine = w.engine();
        const Plan plan = OK(engine.plan(release));
        total = plan.downloadBytes;
        std::stop_source stop;
        Recorder progress;
        progress.extra = [&](const Progress& p) {
            if (p.phase == Phase::Downloading && p.total && p.done * 10 >= p.total * 4)
                stop.request_stop();
        };
        w.server.resetCounters();
        FAILS(engine.stage(plan, engine.stagingFor(plan), progress.fn(), stop.get_token()), codes::cancelled);
        firstRun = w.server.bodyBytes;
        const Staged staged = OK(engine.staged(engine.stagingFor(plan)));
        CHECK(!staged.complete);
        CHECK_MSG(staged.doneBytes * 10 >= total * 3, std::to_string(staged.doneBytes) + " of " + std::to_string(total));
        CHECK(!fs::exists(w.install / "portallauncher.exe"));
    }
    // a new engine, as after Portal restarts, with a plan made again
    w.server.faults.bytesPerSecond = 0;
    w.server.resetCounters();
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(release));
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    const uint64_t secondRun = w.server.bodyBytes;
    CHECK_MSG(secondRun * 4 < total * 3, std::to_string(secondRun) + " of " + std::to_string(total) + " fetched again");
    CHECK_MSG(firstRun + secondRun <= total + (2u << 20), std::to_string(firstRun + secondRun) + " for " + std::to_string(total));
    OK(engine.apply(engine.stagingFor(plan), {}));
    w.expectInstalled(r);
}

void corrupt()
{
    {
        // damaged every time: the file is fetched once more, then the stage gives up and the install is as it was
        World w("corrupt_always");
        const auto& a = w.add(v220());
        const auto& b = w.add(v221());
        w.update("2.2.0");
        const auto& exe = fileOf(b, "portallauncher.exe");
        w.server.faults.corruptAt = static_cast<int64_t>(exe.dataOffset + exe.packedSize / 2);
        w.server.faults.corruptTimes = -1;
        auto engine = w.engine();
        const Plan plan = OK(engine.plan(w.release("2.2.1")));
        FAILS(engine.stage(plan, engine.stagingFor(plan), {}), codes::corrupt);
        CHECK(!OK(engine.staged(engine.stagingFor(plan))).complete);
        FAILS(engine.apply(engine.stagingFor(plan), {}), codes::stagingBad);
        w.expectInstalled(a);
    }
    {
        // damaged once: fetched again and it is fine
        World w("corrupt_once");
        const auto& a = w.add(v220());
        const auto& big = fileOf(a, "Qt6WebEngineCore.dll");
        w.server.faults.corruptAt = static_cast<int64_t>(big.dataOffset + big.packedSize - 10);
        w.server.faults.corruptTimes = 1;
        w.update("2.2.0");
        CHECK(w.server.faults.corruptTimes == 0);
        w.expectInstalled(a);
    }
    {
        // damaged by a server that sends whole files only: the bytes cannot be fetched again, so the stage stops
        // with the damage (and does not wait forever), and the next stage fetches them afresh
        World w("corrupt_whole");
        const auto& a = w.add(v220());
        const auto& exe = fileOf(a, "portallauncher.exe");
        w.server.faults.refuseRanges = true;
        w.server.faults.corruptAt = static_cast<int64_t>(exe.dataOffset + 100);
        w.server.faults.corruptTimes = -1;
        auto engine = w.engine();
        const Plan plan = OK(engine.plan(w.release("2.2.0")));
        FAILS(engine.stage(plan, engine.stagingFor(plan), {}), codes::corrupt);
        w.server.faults.corruptTimes = 0;
        OK(engine.stage(plan, engine.stagingFor(plan), {}));
        OK(engine.apply(engine.stagingFor(plan), {}));
        w.expectInstalled(a);
    }
}

void rangesRefused()
{
    {
        World w("ranges_refused_fresh");
        const auto& a = w.add(v220());
        w.server.faults.refuseRanges = true;
        w.update("2.2.0");
        w.expectInstalled(a);
    }
    {
        World w("ranges_refused_patch");
        w.add(v220());
        const auto& b = w.add(v221());
        w.update("2.2.0");
        w.server.faults.refuseRanges = true;
        w.server.resetCounters();
        w.update("2.2.1");
        w.expectInstalled(b);
        // the whole zip, once, and what the server wrote of it to the probe before the probe hung up (up to a
        // socket buffer's worth, which can be most of a small zip)
        CHECK(w.server.bodyBytes >= b.zip->size());
        CHECK_MSG(w.server.bodyBytes < b.zip->size() * 3, std::to_string(w.server.bodyBytes) + " of " + std::to_string(b.zip->size()));
    }
}

void expired()
{
    // the signed storage address runs out part way: the engine asks the release address for a new one and goes on
    World w("expired");
    const auto& a = w.add(v220());
    w.server.faults.bytesPerSecond = 30e6;
    Options one = w.options();
    one.connections = 1;  // the pieces one after another, so some start after the address ran out
    auto engine = w.engine(one);
    const Plan plan = OK(engine.plan(w.release("2.2.0")));
    int64_t expiredAt = -1;
    Recorder progress;
    progress.extra = [&](const Progress& p) {
        if (expiredAt < 0 && p.phase == Phase::Downloading && p.total && p.done * 4 >= p.total) {
            expiredAt = w.server.signedSoFar;
            w.server.faults.expireSigned = expiredAt;
        }
    };
    OK(engine.stage(plan, engine.stagingFor(plan), progress.fn()));
    CHECK(expiredAt > 0);
    CHECK_MSG(w.server.signedSoFar > expiredAt, "the engine never asked for a new address");
    OK(engine.apply(engine.stagingFor(plan), {}));
    w.expectInstalled(a);
    // every address it is given has run out: a plain error, not a loop
    w.server.faults.bytesPerSecond = 0;
    auto other = w.engine();
    fs::remove(w.install / "Qt6Core.dll");
    const Plan repair = OK(other.plan(w.release("2.2.0")));
    CHECK(repair.fetch == 1);
    w.server.faults.expireSigned = std::numeric_limits<int64_t>::max();
    const auto staged = other.stage(repair, other.stagingFor(repair), {});
    CHECK(!staged);
    CHECK_MSG(staged.error().code == codes::httpStatus && staged.error().retry, describe(staged.error()));
}

void dropped()
{
    World w("dropped");
    const auto& a = w.add(v220());
    w.server.faults.dropAfter = 300000;
    w.update("2.2.0");
    w.expectInstalled(a);
    CHECK(w.server.faults.dropAfter == -1);
}

void hostile()
{
    World w("hostile");
    const std::vector<std::string> paths = {
        "../evil.dll",
        "a/../../evil.dll",
        "..\\evil.dll",
        "a\\..\\..\\evil.dll",
        "C:/Windows/evil.dll",
        "C:evil.dll",
        "/rooted.dll",
        "\\rooted.dll",
        "//server/share/evil.dll",
        "\\\\server\\share\\evil.dll",
        "\\\\?\\C:\\evil.dll",
        "CON",
        "lpt1.txt",
        "a/aux/b.dll",
        "COM\xC2\xB9.txt",
        "stream.dll:hidden",
        "dot.",
        "space ",
        "a//b.dll",
        "./a.dll",
        "a/./b.dll",
        "nul\x01.dll",
        "portal-install.json",
        ".portal-update/apply.json",
        "",
    };
    int n = 0;
    for (const auto& bad : paths) {
        auto files = std::vector<FakeFile>{ { "portallauncher.exe", "exe" }, { bad, "evil" } };
        w.add(make("3.0." + std::to_string(n++), "2026-10-01T00:00:00Z", std::move(files)));
    }
    // the same file twice in different case, and a name that is both a file and a folder
    w.add(make("3.1.0", "2026-10-01T00:00:00Z", { { "Qt6Core.dll", "a" }, { "qt6core.DLL", "b" } }));
    w.add(make("3.1.1", "2026-10-01T00:00:00Z", { { "plugins", "a" }, { "plugins/x.dll", "b" } }));
    // a release from before portal-files.json, whose zip itself climbs out
    auto legacy = make("3.2.0", "2026-10-01T00:00:00Z", { { "portallauncher.exe", "exe" }, { "../evil.dll", "evil" } });
    legacy.withManifest = false;
    w.add(std::move(legacy));

    auto engine = w.engine();
    for (int i = 0; i < n; ++i) {
        const auto plan = engine.plan(w.release("3.0." + std::to_string(i)));
        CHECK_MSG(!plan, "\"" + paths[size_t(i)] + "\" was accepted");
        CHECK_MSG(plan.error().code == codes::manifestUnsafe || (paths[size_t(i)].empty() && plan.error().code == codes::manifestBad),
                  "\"" + paths[size_t(i)] + "\": " + describe(plan.error()));
    }
    FAILS(engine.plan(w.release("3.1.0")), codes::manifestUnsafe);
    FAILS(engine.plan(w.release("3.1.1")), codes::manifestUnsafe);
    FAILS(engine.plan(w.release("3.2.0")), codes::manifestUnsafe);
    CHECK(!fs::exists(w.root / "evil.dll"));
    CHECK(!fs::exists(w.root.parent_path() / "evil.dll"));
    CHECK(!fs::exists(w.install / "portallauncher.exe"));
}

void manifestTampered()
{
    World w("manifest_tampered");
    const auto& a = w.add(v220());
    // the file list on the server is not the one the release body vouches for
    w.server.put("/blob/2.2.0/portal-files.json", a.manifest + " ");
    auto engine = w.engine();
    FAILS(engine.plan(w.release("2.2.0")), codes::manifestHash);
    // and a release whose two published sums of its zip disagree is not offered at all
    auto lying = v221();
    lying.lyingDigest = true;
    w.add(std::move(lying));
    const auto list = OK(engine.releases(true));
    CHECK(std::none_of(list.begin(), list.end(), [](const Release& r) { return r.version == "2.2.1"; }));
    // nor is a release whose zip on the server is not the one the file list describes
    auto swapped = make("2.2.2", "2026-12-05T00:00:00Z", { { "portallauncher.exe", "one" } });
    auto& published = w.add(std::move(swapped));
    w.server.put("/blob/2.2.2/" + published.zipName, std::string(published.zip->size(), 'x'));
    const Plan plan = OK(engine.plan(w.release("2.2.2")));
    const auto staged = engine.stage(plan, engine.stagingFor(plan), {});
    CHECK(!staged);
    CHECK_MSG(staged.error().code == codes::corrupt || staged.error().code == codes::archiveChanged, describe(staged.error()));
    CHECK(!fs::exists(w.install / "portallauncher.exe"));
}

void diskFull()
{
    World w("disk_full");
    w.add(v220());
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.0")));
    detail::testHooks().freeBytes = int64_t(1) << 20;
    const auto staged = engine.stage(plan, engine.stagingFor(plan), {});
    detail::testHooks().freeBytes = -1;
    CHECK(!staged);
    CHECK_MSG(staged.error().code == codes::diskFull, describe(staged.error()));
    CHECK(staged.error().retry);
    CHECK(staged.error().message.find("MB") != std::string::npos);
    CHECK(!fs::exists(w.install / "portallauncher.exe"));
}

void locked()
{
    World w("locked");
    const auto& a = w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    {
        // held open the way a scanner or a crashed Portal holds it: reading is fine, moving it is not
        win::Handle held(CreateFileW((w.install / "Qt6Core.dll").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                     FILE_ATTRIBUTE_NORMAL, nullptr));
        CHECK(bool(held));
        const auto applied = engine.apply(engine.stagingFor(plan), {});
        CHECK(!applied);
        CHECK_MSG(applied.error().code == codes::locked, describe(applied.error()));
        CHECK(applied.error().retry);
        w.expectInstalled(a);
        CHECK(OK(engine.staged(engine.stagingFor(plan))).complete);  // nothing is lost: apply again later
    }
    OK(engine.apply(engine.stagingFor(plan), {}));
    w.expectInstalled(b);
}

void running()
{
    World w("running");
    const auto& a = w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    // the sleeper built beside these tests, copied into the install and started from there, plays Portal
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const fs::path sleeper = fs::path(self).parent_path() / "portal_update_sleeper.exe";
    const fs::path helper = w.install / "tools" / "helper.exe";
    fs::create_directories(helper.parent_path());
    fs::copy_file(sleeper, helper);
    std::wstring command = L"\"" + helper.native() + L"\" 60000";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    CHECK(CreateProcessW(helper.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi));
    win::Handle process(pi.hProcess), thread(pi.hThread);

    Options o = w.options();
    o.waitForExit = std::chrono::milliseconds(500);
    auto engine = w.engine(o);
    CHECK(engine.running());
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    OK(engine.stage(plan, engine.stagingFor(plan), {}));  // staging is fine while Portal runs
    Recorder progress;
    const auto t0 = std::chrono::steady_clock::now();
    FAILS(engine.apply(engine.stagingFor(plan), progress.fn()), codes::running);
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(5));
    CHECK(progress.saw(Phase::Waiting));
    w.expectInstalled(a);
    FAILS(engine.uninstall({}), codes::running);
    w.expectInstalled(a);

    TerminateProcess(process.get(), 0);
    WaitForSingleObject(process.get(), 10000);
    CHECK(!engine.running());

    // Another PortalUpdate.exe of the install waits for its turn, and is no Portal to wait for
    const fs::path updater = w.install / "PortalUpdate.exe";
    fs::copy_file(sleeper, updater, fs::copy_options::overwrite_existing);
    std::wstring waiting = L"\"" + updater.native() + L"\" 60000";
    PROCESS_INFORMATION other{};
    CHECK(CreateProcessW(updater.c_str(), waiting.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &other));
    win::Handle otherProcess(other.hProcess), otherThread(other.hThread);
    CHECK(!engine.running());
    OK(engine.apply(engine.stagingFor(plan), {}));
    TerminateProcess(otherProcess.get(), 0);
    WaitForSingleObject(otherProcess.get(), 10000);
    w.expectInstalled(b);
}

void crashRecovery()
{
    World w("crash_recovery");
    const auto& a = w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    w.addOwnFiles();
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    const fs::path staging = engine.stagingFor(plan);
    OK(engine.stage(plan, staging, {}));
    // stopped dead at the start, half way through moving the old files aside, after all of them, and half way
    // through moving the new ones in: whatever engine comes next puts the old version back whole
    for (const int at : { 0, 2, 4, 6 }) {
        detail::testHooks().crashAfterMoves = at;
        const auto crashed = engine.apply(staging, {});
        detail::testHooks().crashAfterMoves = -1;
        CHECK_MSG(!crashed && crashed.error().code == codes::internal, "crash at " + std::to_string(at));
        CHECK(fs::exists(w.install / ".portal-update" / "apply.json"));
        auto next = w.engine();
        if (at % 4 == 0) {
            CHECK(OK(next.plan(w.release("2.2.0"))).nothingToDo());
        } else {
            OK(next.uninstall({}));  // removal recovers first too; then put 2.2.0 back for the next round
            w.expectOwnFiles();
            CHECK(!fs::exists(w.install / "portallauncher.exe"));
            w.update("2.2.0");
            const Plan again = OK(next.plan(w.release("2.2.1")));
            OK(next.stage(again, staging, {}));
        }
        w.expectInstalled(a);
        w.expectOwnFiles();
        CHECK(OK(engine.staged(staging)).complete);
    }
    OK(engine.apply(staging, {}));
    w.expectInstalled(b);
    w.expectOwnFiles();
}

void fileToFolder()
{
    // a name that is a file in one version and a folder in the next, both ways, and a crash half way through
    World w("file_to_folder");
    const auto& a = w.add(make("2.2.0", "2026-11-01T00:00:00Z",
                               { { "portallauncher.exe", "one" }, { "tools", "a file called tools" }, { "lib/x.dll", "x" } }));
    const auto& b = w.add(make("2.2.1", "2026-12-01T00:00:00Z",
                               { { "portallauncher.exe", "two" }, { "tools/helper.exe", "in a folder now" }, { "lib", "a file now" } }));
    w.update("2.2.0");
    w.update("2.2.1");
    w.expectInstalled(b);
    CHECK(fs::is_directory(w.install / "tools") && fs::is_regular_file(w.install / "lib"));

    auto engine = w.engine();
    const Plan back = OK(engine.plan(w.release("2.2.0")));
    OK(engine.stage(back, engine.stagingFor(back), {}));
    for (const int at : { 2, 4, 5 }) {
        detail::testHooks().crashAfterMoves = at;
        const auto crashed = engine.apply(engine.stagingFor(back), {});
        detail::testHooks().crashAfterMoves = -1;
        CHECK(!crashed);
        CHECK(OK(w.engine().plan(w.release("2.2.1"))).nothingToDo());  // rolled back whole
        w.expectInstalled(b);
    }
    OK(engine.apply(engine.stagingFor(back), {}));
    w.expectInstalled(a);
    CHECK(fs::is_regular_file(w.install / "tools") && fs::is_directory(w.install / "lib"));
}

void legacy()
{
    World w("legacy");
    auto old = make("2.1.9", "2026-09-01T00:00:00Z", filesOf220());
    old.withManifest = false;
    old.files.push_back({ "manifest.txt", "" });
    std::string list;
    for (const auto& f : old.files)
        list += f.path + "\r\n";
    old.files.back().data = list;
    const auto& o = w.add(std::move(old));
    const auto& b = w.add(v221());

    const Release release = w.release("2.1.9");
    CHECK(release.manifestUrl.empty() && !release.archiveSha256.empty());
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(release));
    CHECK(plan.whole);
    CHECK(plan.fetch == static_cast<int>(o.files.size()));
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    OK(engine.apply(engine.stagingFor(plan), {}));
    w.expectInstalled(o);

    // from there to a release with a file list: only what changed is fetched
    const Plan next = OK(engine.plan(w.release("2.2.1")));
    CHECK(next.from == "2.1.9");
    CHECK_MSG(next.fetch == 3, std::to_string(next.fetch));
    CHECK(next.remove == 2);  // old/gone.dll and manifest.txt
    OK(engine.stage(next, engine.stagingFor(next), {}));
    OK(engine.apply(engine.stagingFor(next), {}));
    w.expectInstalled(b);
    CHECK(!fs::exists(w.install / "manifest.txt"));

    // a legacy zip that is not the one published is refused before anything is unpacked
    World x("legacy_changed");
    auto changed = make("2.1.8", "2026-08-01T00:00:00Z", { { "portallauncher.exe", fakeBytes(100000, 1) } });
    changed.withManifest = false;
    auto& c = x.add(std::move(changed));
    auto tampered = std::string(*c.zip);
    tampered[30] ^= 1;  // a byte of the first name: same size, other bytes
    x.server.put("/blob/2.1.8/" + c.zipName, tampered);
    auto e = x.engine();
    const auto p = e.plan(x.release("2.1.8"));
    if (p) {
        const auto staged = e.stage(*p, e.stagingFor(*p), {});
        CHECK(!staged);
        CHECK_MSG(staged.error().code == codes::archiveChanged || staged.error().code == codes::corrupt, describe(staged.error()));
    }
    CHECK(!fs::exists(x.install / "portallauncher.exe"));
}

void zipVariants()
{
    for (const auto& [name, style] : std::vector<std::pair<std::string, ZipStyle>>{
             { "descriptors", { true, false, 6 } },
             { "zip64", { false, true, 6 } },
             { "both", { true, true, 9 } },
         }) {
        for (const bool manifest : { true, false }) {
            World w("zip_" + name + (manifest ? "" : "_legacy"));
            auto r = v220();
            r.withManifest = manifest;
            const auto& published = w.add(std::move(r), style);
            w.update("2.2.0");
            w.expectInstalled(published);
        }
    }
}

void releasesFallback()
{
    World w("releases_fallback");
    const auto& a = w.add(v220());
    auto draft = v221();
    draft.version = "9.9.9";
    draft.draft = true;
    w.add(std::move(draft));
    auto beta = v221();
    beta.version = "2.3.0-beta.1";
    beta.prerelease = true;
    beta.published = "2026-12-10T00:00:00Z";
    const auto& pre = w.add(std::move(beta));
    w.add(v221());

    auto engine = w.engine();
    auto list = OK(engine.releases(false));
    CHECK(list.size() == 2 && list[0].version == "2.2.1" && list[1].version == "2.2.0");
    list = OK(engine.releases(true));
    CHECK(list.size() == 3 && list[0].version == "2.3.0-beta.1" && list[0].prerelease);

    // GitHub limits the rate: the website's copy is used
    std::vector<const FakeRelease*> mirror{ &a, &pre };
    w.server.put("/mirror/releases.json", releaseList(w.server, mirror));
    w.server.status("/api/releases", 403, true);
    list = OK(engine.releases(true));
    CHECK(list.size() == 2 && list[0].version == "2.3.0-beta.1");

    // the website is down too: portal-latest.txt names the newest, and that is enough to install it
    w.server.status("/mirror/releases.json", 503);
    w.server.put("/latest/download/portal-latest.txt", latestFile(a));
    list = OK(engine.releases(false));
    CHECK(list.size() == 1 && list[0].version == "2.2.0" && list[0].manifestSha256 == a.manifestSha);
    const Plan plan = OK(engine.plan(list[0]));
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    OK(engine.apply(engine.stagingFor(plan), {}));
    w.expectInstalled(a);

    // the newest is from before 2.2.0, whose portal-latest.txt has its first three lines only: no file list, so
    // nothing to install from it alone
    w.server.put("/latest/download/portal-latest.txt", "2.1.2\nPortalLauncher-Setup-2.1.2.exe\n" + std::string(64, 'b') + "\n");
    FAILS(engine.releases(false), codes::releasesUnavailable);

    // nothing answers
    w.server.status("/latest/download/portal-latest.txt", 404);
    const auto none = engine.releases(false);
    CHECK(!none && none.error().code == codes::releasesUnavailable && none.error().retry);
    CHECK_MSG(none.error().detail.find("rate limited") != std::string::npos, none.error().detail);

    // nothing listening at all
    Options o = w.options();
    o.releasesUrl = "http://127.0.0.1:1/releases";
    o.mirrorUrl = "http://127.0.0.1:1/releases.json";
    o.latestUrl = {};
    FAILS(w.engine(o).releases(false), codes::releasesUnavailable);
    // and plain http anywhere but here is refused
    o.releasesUrl = "http://example.com/releases";
    o.mirrorUrl = {};
    FAILS(w.engine(o).releases(false), codes::releasesUnavailable);

    // a proxy set by hand is asked for the way to the server, with its name and password once it wants them. (This
    // server is no proxy: it refuses, and Windows never sends 127.0.0.1 through one.)
    o.releasesUrl = "https://portal.invalid/releases";
    o.proxy = w.server.url("").substr(std::string("http://").size());
    w.server.resetCounters();
    FAILS(w.engine(o).releases(false), codes::releasesUnavailable);
    CHECK(w.server.requests > 0 && w.server.proxySignIn().empty());
    w.server.status("portal.invalid:443", 407);
    o.proxyUser = "portal";
    o.proxyPassword = "secret";
    FAILS(w.engine(o).releases(false), codes::releasesUnavailable);
    CHECK_MSG(w.server.proxySignIn() == "Basic cG9ydGFsOnNlY3JldA==", w.server.proxySignIn());
}

void adopt()
{
    // an install made by the old installer: the files, manifest.txt and no portal-install.json
    World w("adopt");
    const auto& a = w.add(v220());
    std::string list;
    for (const auto& f : a.files) {
        spit(w.install / utf8(f.path), f.data);
        list += f.path + "\n";
    }
    spit(w.install / "plugins" / "stale.dll", "from 2.0");
    list += "plugins/stale.dll\n";
    list += "../outside.txt\n";  // a list that names outside is not followed there
    spit(w.root / "outside.txt", "not Portal's");
    spit(w.install / "manifest.txt", list);
    w.addOwnFiles();

    auto engine = w.engine();
    CHECK(!OK(engine.installed()).has_value());
    const Plan plan = OK(engine.plan(w.release("2.2.0")));
    CHECK(plan.from.empty());  // no version resource in these fake programs
    CHECK(plan.fetch == 0 && plan.keep == static_cast<int>(a.files.size()));
    CHECK(plan.remove == 2);  // plugins/stale.dll and manifest.txt itself
    CHECK(!plan.nothingToDo());
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    OK(engine.apply(engine.stagingFor(plan), {}));
    w.expectInstalled(a);
    CHECK(!fs::exists(w.install / "plugins"));
    CHECK(slurp(w.root / "outside.txt") == "not Portal's");
    w.expectOwnFiles();
    CHECK(OK(engine.plan(w.release("2.2.0"))).nothingToDo());
}

void uninstall()
{
    World w("uninstall");
    const auto& a = w.add(v220());
    w.update("2.2.0");
    w.addOwnFiles();
    auto engine = w.engine();
    // a staged update is removed with it
    w.add(v221());
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    Recorder progress;
    OK(engine.uninstall(progress.fn()));
    for (const auto& f : a.files)
        CHECK_MSG(!fs::exists(w.install / utf8(f.path)), f.path);
    CHECK(!fs::exists(w.install / "portal-install.json"));
    CHECK(!fs::exists(w.install / "translations"));
    CHECK(!fs::exists(w.install / ".portal-update"));
    CHECK(fs::exists(w.install / "qml" / "Portal"));  // the user's file is still in it
    w.expectOwnFiles();
    CHECK(!OK(engine.installed()).has_value());
    CHECK(!progress.seen.empty() && progress.seen.back().phase == Phase::Done);
    FAILS(Engine(w.root / "nowhere", w.options()).uninstall({}), codes::installMissing);
}

/// A junction, made the way a person without administrator rights can.
bool junction(const fs::path& link, const fs::path& target)
{
    std::wstring command = L"cmd.exe /d /c mklink /J \"" + link.native() + L"\" \"" + target.native() + L"\" >nul";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    WaitForSingleObject(pi.hProcess, 30000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0 && (GetFileAttributesW(link.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT);
}

void links()
{
    // a folder of the install that someone turned into a junction to somewhere else: nothing is written or removed there
    World w("links");
    w.add(make("2.2.0", "2026-11-01T00:00:00Z", { { "portallauncher.exe", "one" }, { "lib/x.dll", "x" }, { "lib/y.dll", "y" } }));
    w.add(make("2.2.1", "2026-12-01T00:00:00Z", { { "portallauncher.exe", "two" }, { "lib/x.dll", "x, changed" } }));
    w.update("2.2.0");
    const fs::path elsewhere = w.root / "elsewhere";
    fs::create_directories(elsewhere);
    spit(elsewhere / "x.dll", "not Portal's");
    spit(elsewhere / "y.dll", "not Portal's either");
    fs::remove_all(w.install / "lib");
    CHECK(junction(w.install / "lib", elsewhere));

    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    FAILS(engine.apply(engine.stagingFor(plan), {}), codes::diskWrite);
    CHECK(slurp(elsewhere / "x.dll") == "not Portal's" && slurp(elsewhere / "y.dll") == "not Portal's either");
    CHECK(slurp(w.install / "portallauncher.exe") == "one");  // and nothing else changed either

    OK(engine.uninstall({}));
    CHECK(!fs::exists(w.install / "lib") && !fs::exists(w.install / "portallauncher.exe"));
    CHECK(slurp(elsewhere / "x.dll") == "not Portal's" && slurp(elsewhere / "y.dll") == "not Portal's either");
}

void busyAndDiscard()
{
    World w("busy");
    w.add(v220());
    w.update("2.2.0");
    w.add(v221());
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    {
        // another engine changing the install: nothing else may change it meanwhile
        win::LockFile other;
        fs::create_directories(w.install / ".portal-update");
        CHECK(other.acquire(w.install / ".portal-update" / "lock") == 0);
        FAILS(engine.plan(w.release("2.2.1")), codes::busy);
        FAILS(engine.uninstall({}), codes::busy);
        // staging changes nothing in the install, so it goes on: the launcher downloads while the installer works
        OK(engine.stage(plan, engine.stagingFor(plan), {}));
        FAILS(engine.apply(engine.stagingFor(plan), {}), codes::busy);
    }
    {
        // another engine downloading into the same staging folder
        win::LockFile other;
        CHECK(other.acquire(engine.stagingFor(plan) / "lock") == 0);
        FAILS(engine.stage(plan, engine.stagingFor(plan), {}), codes::busy);
        FAILS(engine.discard(engine.stagingFor(plan)), codes::busy);
        // removing Portal leaves that folder to it
        Engine remover(w.install, w.options());
        OK(remover.uninstall({}));
        CHECK(fs::exists(engine.stagingFor(plan) / "stage.json"));  // what it downloaded is all still there
    }
    w.update("2.2.0");
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    CHECK(fs::exists(engine.stagingFor(plan)));
    OK(engine.discard(engine.stagingFor(plan)));
    CHECK(!fs::exists(engine.stagingFor(plan)));
    FAILS(engine.apply(engine.stagingFor(plan), {}), codes::stagingBad);
    FAILS(engine.apply(w.root, {}), codes::stagingBad);
    // a plan for another install folder is refused
    Engine elsewhere(w.root / "elsewhere", w.options());
    FAILS(elsewhere.stage(plan, elsewhere.stagingFor(plan), {}), codes::stagingBad);
    // and staging anywhere but the install's own folder, where a crash could not be undone
    FAILS(engine.stage(plan, w.root / "elsewhere-staging", {}), codes::stagingBad);
    FAILS(engine.stage(plan, w.install / ".portal-update" / "lock" / "2.2.1", {}), codes::stagingBad);
    FAILS(engine.discard(w.root), codes::stagingBad);
    FAILS(engine.staged(w.install), codes::stagingBad);
    // a release whose files are anywhere but Portal's own release pages is not installed
    Release foreign = w.release("2.2.1");
    foreign.manifestUrl = "http://127.0.0.1:1/download/2.2.1/portal-files.json";
    FAILS(engine.plan(foreign), codes::untrusted);
    Options strict = w.options();
    strict.downloadsUrl = "https://github.com/Portal-Launcher/PortalLauncher/releases/download/";
    // the addresses a list gives are never used: each is made from Portal's own downloads and the tag
    const auto listed = OK(Engine(w.install, strict).releases(true));
    CHECK(!listed.empty());
    for (const auto& r : listed)
        CHECK_MSG(r.manifestUrl == strict.downloadsUrl + r.version + "/portal-files.json", r.manifestUrl);
}

DWORD applyAndDie(const fs::path& install, const fs::path& staging, const wchar_t* where);

void trust()
{
    // what a list can say about a release, and what it cannot
    World w("trust");
    w.add(v220());
    w.add(v221());
    auto engine = w.engine();
    // one release's files under another's version
    Release relabelled = w.release("2.2.1");
    relabelled.version = "9.9.9";
    FAILS(engine.plan(relabelled), codes::untrusted);
    // under its own version they are not there
    relabelled.manifestUrl = w.options().downloadsUrl + "9.9.9/portal-files.json";
    relabelled.archiveUrl.clear();
    FAILS(engine.plan(relabelled), codes::releaseNotFound);
    // a way out of the downloads folder
    Release dotted = w.release("2.2.1");
    dotted.manifestUrl = w.options().downloadsUrl + "2.2.0/../2.2.1/portal-files.json";
    FAILS(engine.plan(dotted), codes::untrusted);
    dotted.manifestUrl = w.options().downloadsUrl + "2.2.1/%2e%2e/2.2.1/portal-files.json";
    FAILS(engine.plan(dotted), codes::untrusted);
    // a list whose addresses point at another release is read for its versions only
    std::vector<const FakeRelease*> both;
    for (const auto& r : w.releases)
        both.push_back(r.get());
    std::string list = releaseList(w.server, both);
    for (size_t at = list.find("/download/2.2.0/"); at != std::string::npos; at = list.find("/download/2.2.0/", at))
        list.replace(at, 16, "/download/2.2.1/");
    const std::string downloads = "https://github.com/Portal-Launcher/PortalLauncher/releases/download/";
    const auto parsed = detail::parseReleaseList(list, true, downloads);
    CHECK(parsed && parsed->size() == 2);
    for (const auto& r : *parsed) {
        CHECK_MSG(r.manifestUrl == downloads + r.version + "/portal-files.json", r.manifestUrl);
        CHECK(detail::downloadable(r, downloads));
    }
    // a list built to take a gigabyte to read is refused
    std::string bomb = "[";
    for (int i = 0; i < 600000; ++i)
        bomb += "[],";
    bomb += "[]]";
    CHECK(!json::parse(bomb));
    // but a manifest of the most files a manifest may have (200,000, about 9 values each) is read
    std::string many = "[0";
    for (int i = 1; i < 1900000; ++i)
        many += ",0";
    many += "]";
    CHECK(!json::parse(many));
    CHECK(json::parse(many, nullptr, json::kManifestValues).has_value());
}

void emptyOnly()
{
    // a repair that needs nothing but an empty file, which a zip stores with no bytes: nothing to download
    World w("empty_only");
    const auto& a = w.add(v220());
    w.update("2.2.0");
    fs::remove(w.install / "empty-stored.txt");
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.0"), true));
    CHECK(!plan.nothingToDo());
    CHECK_MSG(plan.downloadBytes == 0, std::to_string(plan.downloadBytes));
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    OK(engine.apply(engine.stagingFor(plan), {}));
    w.expectInstalled(a);
}

void resumeLanded()
{
    // every piece written down as landed, but the bytes never reached the disk (a power cut): checked, found
    // wrong, and fetched again
    World w("resume_landed");
    w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    const fs::path staging = engine.stagingFor(plan);
    std::stop_source stopped;
    stopped.request_stop();
    FAILS(engine.stage(plan, staging, {}, stopped.get_token()), codes::cancelled);
    CHECK(fs::exists(staging / "archive.part"));
    const uint64_t size = fs::file_size(staging / "archive.part");
    std::string record(16, '\0');
    const uint64_t zero = 0;
    std::memcpy(record.data(), &zero, 8);
    std::memcpy(record.data() + 8, &size, 8);
    spit(staging / "chunks", record);
    OK(engine.stage(plan, staging, {}));
    OK(engine.apply(staging, {}));
    w.expectInstalled(b);
}

void interrupted()
{
    // an apply killed part way, then the staging folder is discarded or staged into again before any plan: the
    // cut-off apply is undone first, by what the journal says each new file is
    World w("interrupted");
    const auto& a = w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    w.addOwnFiles();
    for (const wchar_t* where : { L"1", L"6" }) {
        auto engine = w.engine();
        const Plan plan = OK(engine.plan(w.release("2.2.1")));
        const fs::path staging = engine.stagingFor(plan);
        OK(engine.stage(plan, staging, {}));
        CHECK(applyAndDie(w.install, staging, where) == 77);
        CHECK(fs::exists(w.install / ".portal-update" / "apply.json"));
        OK(w.engine().discard(staging));
        CHECK(!fs::exists(staging));
        w.expectInstalled(a);
        w.expectOwnFiles();
    }
    {
        auto engine = w.engine();
        const Plan plan = OK(engine.plan(w.release("2.2.1")));
        const fs::path staging = engine.stagingFor(plan);
        OK(engine.stage(plan, staging, {}));
        CHECK(applyAndDie(w.install, staging, L"6") == 77);
        // staged into again: the new files that went in come back out first
        auto next = w.engine();
        OK(next.stage(plan, staging, {}));
        w.expectInstalled(a);
        OK(next.apply(staging, {}));
        w.expectInstalled(b);
        w.expectOwnFiles();
    }
    {
        // committed and killed before the clean-up: applying the same folder again finds it done
        w.update("2.2.0");
        auto engine = w.engine();
        const Plan plan = OK(engine.plan(w.release("2.2.1")));
        const fs::path staging = engine.stagingFor(plan);
        OK(engine.stage(plan, staging, {}));
        CHECK(applyAndDie(w.install, staging, L"commit") == 77);
        OK(w.engine().apply(staging, {}));
        w.expectInstalled(b);
        CHECK(!fs::exists(staging));
    }
}

void oddPaths()
{
    // an install folder whose name is not ASCII and whose path is past MAX_PATH
    World w("odd_paths");
    w.install = w.root / fs::path(L"P\u00F6rt\u00E4l L\u00E4unch\u00E9r \u2713") / std::wstring(200, L'x');
    CHECK(w.install.native().size() > 260);
    w.add(v220());
    w.add(v221());
    w.update("2.2.0");
    auto engine = w.engine();
    CHECK(OK(engine.installed())->version == "2.2.0");
    w.update("2.2.1");
    CHECK(OK(engine.plan(w.release("2.2.1"), true)).nothingToDo());  // every file hashed: all of them right
    OK(engine.uninstall({}));
    CHECK(GetFileAttributesW(win::longPath(w.install).c_str()) == INVALID_FILE_ATTRIBUTES);
}

void elevatedGuard()
{
    // Run as administrator, the engine changes no folder a standard user can change. CI runs elevated; a person's
    // own run of the tests usually does not, and then there is nothing to check.
    if (!win::elevated()) {
        // CI runs it as administrator, so a CI run that is not would pass with nothing checked
        if (!env(L"CI").empty())
            fail("CI is not running the tests as administrator, so the elevation guard is not checked", __LINE__);
        std::printf("not elevated: the guard is not in force, nothing to check\n");
        return;
    }
    detail::testHooks().anyFolder = false;
    World w("elevated");
    w.add(v220());
    struct Gone {
        fs::path p;
        ~Gone()
        {
            std::error_code ec;
            fs::remove_all(p, ec);
        }
    };
    // a folder of its own under ProgramData, with exactly these rights
    const auto folder = [](const std::string& name, const wchar_t* sddl) {
        const fs::path dir = fs::path(env(L"ProgramData")) / ("portal-update-test-" + name + "-" + std::to_string(GetCurrentProcessId()));
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &descriptor, nullptr));
        SECURITY_ATTRIBUTES attributes{ sizeof attributes, descriptor, FALSE };
        const BOOL made = CreateDirectoryW(dir.c_str(), &attributes);
        LocalFree(descriptor);
        CHECK(made);
        return dir;
    };
    // one anyone but the administrators may change: refused, whoever that is
    for (const auto& [name, sddl] : { std::pair{ "users", L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;BU)" },
                                      std::pair{ "guest", L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;;0x2;;;LG)" },
                                      std::pair{ "group", L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;CIIO;FA;;;RD)" } }) {
        const fs::path open = folder(name, sddl);
        const Gone openGone{ open };
        CHECK_MSG(!win::othersCanChange(open / "Portal Launcher").empty(), name);
        FAILS(Engine(open / "Portal Launcher", w.options()).plan(w.release("2.2.0")), codes::unsafeFolder);
    }
    {
        // one that is locked down, in one whose contents others may rename
        const fs::path parent = folder("parent", L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;;0x1200e9;;;BU)");
        const Gone parentGone{ parent };
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)", SDDL_REVISION_1, &descriptor,
                                                                   nullptr));
        SECURITY_ATTRIBUTES attributes{ sizeof attributes, descriptor, FALSE };
        CHECK(CreateDirectoryW((parent / "inner").c_str(), &attributes));
        LocalFree(descriptor);
        CHECK(win::othersCanChange(parent / "inner" / "Portal Launcher") == parent);
    }
    // one only administrators can change, under one standard users cannot rename: allowed
    const fs::path safe = folder("safe", L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)");
    const Gone gone{ safe };
    CHECK_MSG(win::othersCanChange(safe / "Portal Launcher").empty(), win::narrow(win::othersCanChange(safe / "Portal Launcher").native()));
    Engine engine(safe / "Portal Launcher", w.options());
    const Plan plan = OK(engine.plan(w.release("2.2.0")));
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    OK(engine.apply(engine.stagingFor(plan), {}));
    CHECK(OK(engine.installed())->version == "2.2.0");
    {
        // a folder of the user's own inside that someone else may change (instances, worlds): the engine writes
        // nothing there, so it does not count
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BAD:(A;OICI;FA;;;BU)", SDDL_REVISION_1, &descriptor, nullptr));
        SECURITY_ATTRIBUTES attributes{ sizeof attributes, descriptor, FALSE };
        fs::create_directories(safe / "Portal Launcher" / "instances");
        CHECK(CreateDirectoryW((safe / "Portal Launcher" / "instances" / "open").c_str(), &attributes));
        LocalFree(descriptor);
        OK(engine.plan(w.release("2.2.0"), true));
        CHECK(RemoveDirectoryW((safe / "Portal Launcher" / "instances" / "open").c_str()));
    }
    {
        // a folder a manifest names that someone else may change: refused from then on
        const auto setAccess = [](const fs::path& p, const wchar_t* sddl) {
            PSECURITY_DESCRIPTOR descriptor = nullptr;
            CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &descriptor, nullptr));
            BOOL present = FALSE, defaulted = FALSE;
            PACL list = nullptr;
            CHECK(GetSecurityDescriptorDacl(descriptor, &present, &list, &defaulted));
            std::wstring name = p.native();
            const DWORD e =
                SetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, nullptr,
                                      nullptr, list, nullptr);
            LocalFree(descriptor);
            CHECK_MSG(e == ERROR_SUCCESS, std::to_string(e));
        };
        const fs::path jars = safe / "Portal Launcher" / "jars";
        setAccess(jars, L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;BU)");
        CHECK(win::othersCanChange(safe / "Portal Launcher", { "jars/NewLaunch.jar" }) == jars);
        CHECK(win::othersCanChange(safe / "Portal Launcher").empty());  // named by nothing: not looked at
        FAILS(engine.plan(w.release("2.2.0"), true), codes::unsafeFolder);
        setAccess(jars, L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)");
        OK(engine.plan(w.release("2.2.0"), true));
    }
    {
        // With UAC on, the engine runs with the elevated half of a split token, and this user's other programs run
        // with the weaker half: a folder this user may change is refused. With UAC off (CI) they are as strong.
        HANDLE raw = nullptr;
        CHECK(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw));
        DWORD length = 0;
        GetTokenInformation(raw, TokenUser, nullptr, 0, &length);
        std::vector<BYTE> user(length);
        CHECK(length && GetTokenInformation(raw, TokenUser, user.data(), length, &length));
        TOKEN_ELEVATION_TYPE type = TokenElevationTypeDefault;
        CHECK(GetTokenInformation(raw, TokenElevationType, &type, sizeof type, &length));
        CloseHandle(raw);
        LPWSTR sid = nullptr;
        CHECK(ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid, &sid));
        const std::wstring sddl = std::wstring(L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;") + sid + L")";
        LocalFree(sid);
        const fs::path mine = folder("mine", sddl.c_str());
        const Gone mineGone{ mine };
        CHECK(win::othersCanChange(mine / "Portal Launcher", {}, {}, TokenElevationTypeDefault).empty());
        CHECK(win::othersCanChange(mine / "Portal Launcher", {}, {}, TokenElevationTypeFull) == mine);
        // and this process takes the branch its own token says
        CHECK(win::othersCanChange(mine / "Portal Launcher").empty() == (type != TokenElevationTypeFull));
        std::printf("elevated: this token is %s\n",
                    type == TokenElevationTypeFull ? "the elevated half of a split one (UAC on)" : "not split (UAC off)");
    }
    OK(engine.uninstall({}));
    detail::testHooks().anyFolder = true;
    std::printf("elevated: checked both sides of the guard\n");
}

void damagedStaging()
{
    World w("damaged_staging");
    w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    const fs::path staging = engine.stagingFor(plan);
    OK(engine.stage(plan, staging, {}));
    // the other staged files, which must not be unpacked again
    const auto others = [&] {
        std::vector<std::pair<fs::path, fs::file_time_type>> found;
        for (const auto& e : fs::recursive_directory_iterator(staging / "files")) {
            if (e.is_regular_file() && e.path().filename() != "portallauncher.exe")
                found.emplace_back(e.path(), e.last_write_time());
        }
        std::sort(found.begin(), found.end());
        return found;
    };
    const auto before = others();
    CHECK(!before.empty());
    // a byte of a staged file changes after the stage finished: apply finds it, and the next stage fetches only it
    const fs::path exe = staging / "files" / "portallauncher.exe";
    std::string bytes = slurp(exe);
    CHECK(bytes.size() > 100);
    bytes[bytes.size() / 2] = static_cast<char>(bytes[bytes.size() / 2] ^ 0x5A);
    spit(exe, bytes);
    FAILS(engine.apply(staging, {}), codes::stagingBad);
    CHECK(!OK(engine.staged(staging)).complete);
    OK(engine.stage(plan, staging, {}));
    CHECK(OK(engine.staged(staging)).complete);
    CHECK(others() == before);  // only the damaged file was fetched and unpacked again
    // a staged file a virus scanner took away: the next stage fetches it again
    fs::remove(exe);
    OK(engine.stage(plan, staging, {}));
    CHECK(fs::exists(exe) && others() == before);
    OK(engine.apply(staging, {}));
    w.expectInstalled(b);
}

/// Runs this test program again, as `--apply-and-die <install> <staging> <where>`, and returns its exit code.
DWORD applyAndDie(const fs::path& install, const fs::path& staging, const wchar_t* where)
{
    std::wstring self(32768, L'\0');
    self.resize(GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size())));
    std::wstring command = L"\"" + self + L"\" --apply-and-die \"" + install.native() + L"\" \"" + staging.native() + L"\" " + where;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
        return 0xFFFFFFFF;
    WaitForSingleObject(pi.hProcess, 120000);
    DWORD code = 0xFFFFFFFF;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

/// The other side of applyAndDie: an apply in a process that ends dead at `where`, as a power cut would.
int applyAndDieChild()
{
    // the paths as Windows passed them, not through the code page
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc != 5)
        return 2;
    const std::string where = win::narrow(argv[4]);
    if (where == "commit")
        detail::testHooks().crashAfterCommit = true;
    else
        detail::testHooks().crashAfterMoves = std::atoi(where.c_str());
    detail::testHooks().kill = true;
    Options o;
    o.waitForExit = std::chrono::milliseconds(1000);
    Engine engine(fs::path(argv[2]), o);
    const auto applied = engine.apply(fs::path(argv[3]), {});
    LocalFree(argv);
    std::printf("the apply returned instead of dying: %s\n", applied ? "done" : applied.error().code.c_str());
    return 1;
}

/// Starts this test program again with these arguments; the caller waits for it and closes the handle.
HANDLE startSelf(const std::wstring& arguments)
{
    std::wstring self(32768, L'\0');
    self.resize(GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size())));
    std::wstring command = L"\"" + self + L"\" " + arguments;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
        return nullptr;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

/// The other side of contended: an engine in a process of its own, changing the install back and forth.
int churnChild()
{
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc != 5)
        return 2;
    const std::string base = win::narrow(argv[3]);
    const int rounds = std::atoi(win::narrow(argv[4]).c_str());
    Options o;
    o.releasesUrl = base + "/api/releases";
    o.mirrorUrl = base + "/mirror/releases.json";
    o.latestUrl = base + "/latest/download/portal-latest.txt";
    o.downloadsUrl = base + "/download/";
    o.allowLoopbackHttp = true;
    o.waitForExit = std::chrono::milliseconds(1000);
    Engine engine(fs::path(argv[2]), o);
    LocalFree(argv);
    int done = 0, turnedAway = 0;
    for (int i = 0; i < rounds; ++i) {
        const auto list = engine.releases(true);
        if (!list) {
            std::printf("releases: %s\n", list.error().code.c_str());
            return 1;
        }
        const std::string want = i % 2 ? "2.2.0" : "2.2.1";
        const auto to = std::find_if(list->begin(), list->end(), [&](const Release& r) { return r.version == want; });
        if (to == list->end())
            return 1;
        // another engine at work is fine, and so is an install that changed under a plan; nothing else is
        const auto settled = [&](const Error& e) {
            if (e.code == codes::busy || e.code == codes::stagingBad) {
                ++turnedAway;
                return true;
            }
            std::printf("round %d: %s: %s [%s]\n", i, e.code.c_str(), e.message.c_str(), e.detail.c_str());
            return false;
        };
        const auto plan = engine.plan(*to);
        if (!plan) {
            if (!settled(plan.error()))
                return 1;
            continue;
        }
        if (plan->nothingToDo())
            continue;
        if (auto staged = engine.stage(*plan, engine.stagingFor(*plan), {}); !staged) {
            if (!settled(staged.error()))
                return 1;
            continue;
        }
        if (auto applied = engine.apply(engine.stagingFor(*plan), {}); !applied) {
            if (!settled(applied.error()))
                return 1;
            continue;
        }
        ++done;
    }
    std::printf("%d applied, %d turned away\n", done, turnedAway);
    return 0;
}

void contended()
{
    // two engines in two processes, and this one, all changing the same install at once: they take turns
    World w("contended");
    const auto& a = w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    w.addOwnFiles();
    const std::string url = w.options().downloadsUrl;
    const std::wstring base = win::widen(url.substr(0, url.size() - std::string("/download/").size()));
    HANDLE one = startSelf(L"--churn \"" + w.install.native() + L"\" " + base + L" 6");
    HANDLE two = startSelf(L"--churn \"" + w.install.native() + L"\" " + base + L" 6");
    CHECK(one && two);
    for (int i = 0; i < 4; ++i) {
        // this process only reads, and plans when it can
        (void)w.engine().installed();
        (void)w.engine().plan(w.release(i % 2 ? "2.2.0" : "2.2.1"));
    }
    HANDLE both[] = { one, two };
    CHECK(WaitForMultipleObjects(2, both, TRUE, 170000) == WAIT_OBJECT_0);
    DWORD codeOne = 1, codeTwo = 1;
    GetExitCodeProcess(one, &codeOne);
    GetExitCodeProcess(two, &codeTwo);
    CloseHandle(one);
    CloseHandle(two);
    CHECK_MSG(codeOne == 0 && codeTwo == 0, std::to_string(codeOne) + ", " + std::to_string(codeTwo));
    // whatever order they went in, the install is one version, whole
    const auto installed = OK(w.engine().installed());
    CHECK(installed.has_value());
    w.expectInstalled(installed->version == "2.2.0" ? a : b);
    w.expectOwnFiles();
    CHECK(OK(w.engine().plan(w.release(installed->version), true)).nothingToDo());
}

std::atomic<DWORD> g_heldOpen{ 0 };

void tryToStart(const fs::path& install)
{
    // what Windows does to run a program: open it to read and run, sharing read and delete
    const HANDLE h = CreateFileW(win::longPath(install / "portallauncher.exe").c_str(), GENERIC_READ | FILE_EXECUTE,
                                 FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    g_heldOpen = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    if (h != INVALID_HANDLE_VALUE)
        CloseHandle(h);
}

void heldPrograms()
{
    // while an apply swaps the files, Portal's programs cannot be started
    World w("held_programs");
    w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    detail::testHooks().afterHold = &tryToStart;
    g_heldOpen = 1;
    w.update("2.2.1");
    detail::testHooks().afterHold = nullptr;
    CHECK_MSG(g_heldOpen.load() == ERROR_SHARING_VIOLATION, std::to_string(g_heldOpen.load()));
    w.expectInstalled(b);
    tryToStart(w.install);
    CHECK(g_heldOpen.load() == 0);  // and let go after
}

void journals()
{
    World w("journals");
    const auto& a = w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    const fs::path journal = w.install / ".portal-update" / "apply.json";
    {
        // an apply cut off in a folder this engine cannot lock (here: a folder where its lock file goes) is not
        // planned over, nor staged beside
        auto engine = w.engine();
        const Plan plan = OK(engine.plan(w.release("2.2.1")));
        const fs::path staging = engine.stagingFor(plan);
        OK(engine.stage(plan, staging, {}));
        CHECK(applyAndDie(w.install, staging, L"4") == 77);
        fs::create_directories(w.install / ".portal-update" / "lock");
        FAILS(w.engine().plan(w.release("2.2.0")), codes::interrupted);
        FAILS(w.engine().stage(plan, staging, {}), codes::interrupted);
        fs::remove(w.install / ".portal-update" / "lock");
        OK(w.engine().discard(staging));
        w.expectInstalled(a);
    }
    {
        // a journal the disk damaged says nothing about what to put back: everything but a repair stops
        spit(journal, "{\"schema\":1,\"state\":\"appl");
        FAILS(w.engine().plan(w.release("2.2.1")), codes::rollbackFailed);
        CHECK(fs::exists(journal));
        const Plan fix = OK(w.engine().plan(w.release("2.2.0"), true));
        CHECK(fs::exists(w.install / ".portal-update" / "apply.json.unreadable"));
        CHECK(!fs::exists(journal));
        CHECK(fix.nothingToDo());
    }
    {
        // applying again a staging folder whose apply finished: done, not "not finished downloading"
        auto engine = w.engine();
        const Plan plan = OK(engine.plan(w.release("2.2.1")));
        OK(engine.stage(plan, engine.stagingFor(plan), {}));
        OK(engine.apply(engine.stagingFor(plan), {}));
        CHECK(!fs::exists(engine.stagingFor(plan)));
        OK(engine.apply(engine.stagingFor(plan), {}));
        w.expectInstalled(b);
        // and the names the engine keeps for itself are no staging folders
        for (const char* name : { "backup", "lock", "apply.json", "APPLY.JSON.failed" })
            FAILS(engine.apply(w.install / ".portal-update" / name, {}), codes::stagingBad);
    }
}

/// A release shaped like 2.1.1 and every release before it: no portal-files.json, the zip's sum only in the body
/// (GitHub's digest null), in GitHub's own order with the web installer's pre-release among the versions.
std::string asGitHubListsIt(const World& w, const std::vector<const FakeRelease*>& oldestFirst)
{
    std::string list = releaseList(w.server, oldestFirst);
    for (const FakeRelease* r : oldestFirst) {
        if (!r->withManifest) {
            const std::string digest = "\"digest\":\"sha256:" + r->zipSha + "\"";
            if (const size_t at = list.find(digest); at != std::string::npos)
                list.replace(at, digest.size(), "\"digest\":null");
        }
    }
    const std::string installer =
        "{\"tag_name\":\"installer\",\"name\":\"Portal "
        "Installer\",\"draft\":false,\"prerelease\":true,\"published_at\":\"2026-12-30T00:00:00Z\","
        "\"html_url\":\"" +
        w.server.url("/releases/installer") +
        "\",\"body\":\"The web installer.\",\"assets\":[{\"name\":\"PortalLauncher-Installer.exe\",\"size\":4000000,\"digest\":null,"
        "\"browser_download_url\":\"" +
        w.server.url("/download/installer/PortalLauncher-Installer.exe") + "\"}]}";
    list.insert(1, installer + ",");
    return list;
}

void legacyReal()
{
    World w("legacy_real");
    // about the size of 2.1.1: a dozen files and a few pieces' worth
    std::vector<FakeFile> files;
    files.push_back({ "portallauncher.exe", fakeBytes(5u << 20, 31) });
    files.push_back({ "Qt6Core.dll", fakeBytes(3u << 20, 32) });
    files.push_back({ "Qt6Gui.dll", fakeBytes(2u << 20, 33, 0.3) });
    files.push_back({ "msvcp140.dll", fakeBytes(600000, 34) });
    files.push_back({ "vcruntime140.dll", fakeBytes(120000, 35) });
    files.push_back({ "qt.conf", "[Paths]\r\nPlugins=plugins\r\n" });
    for (int i = 0; i < 8; ++i)
        files.push_back({ "plugins/platforms/p" + std::to_string(i) + ".dll", fakeBytes(200000 + i * 1000, 40 + i) });
    files.push_back({ "jars/NewLaunch.jar", fakeBytes(90000, 50, 0.1) });
    files.push_back({ "empty.txt", "" });
    auto old = make("2.1.1", "2026-10-15T00:00:00Z", files);
    old.withManifest = false;
    const auto& o = w.add(std::move(old));
    const auto& b = w.add(v221());
    w.server.put("/api/releases", asGitHubListsIt(w, { &o, &b }));

    auto engine = w.engine();
    const auto stable = OK(engine.releases(false));
    CHECK_MSG(stable.size() == 2 && stable[0].version == "2.2.1" && stable[1].version == "2.1.1", std::to_string(stable.size()));
    const auto all = OK(engine.releases(true));
    CHECK(std::none_of(all.begin(), all.end(), [](const Release& r) { return r.version == "installer"; }));
    const Release& release = stable[1];
    CHECK(release.manifestUrl.empty() && release.archiveSha256 == o.zipSha);  // from the body: the digest is null

    const Plan plan = OK(engine.plan(release));
    CHECK(plan.whole && plan.fetch == static_cast<int>(o.files.size()));
    const fs::path staging = engine.stagingFor(plan);
    OK(engine.stage(plan, staging, {}));
    CHECK(OK(engine.staged(staging)).complete);
    CHECK(!fs::exists(staging / "archive.part") && !fs::exists(staging / "chunks"));
    OK(engine.apply(staging, {}));
    w.expectInstalled(o);
    // and on from there by ranges, to the first release with a manifest
    const Plan next = OK(engine.plan(stable[0]));
    CHECK(next.from == "2.1.1");
    OK(engine.stage(next, engine.stagingFor(next), {}));
    OK(engine.apply(engine.stagingFor(next), {}));
    w.expectInstalled(b);
}

void legacyBadSum()
{
    // a whole zip that is not the one whose sum was published: damaged, and nothing of it is kept for next time
    World w("legacy_bad_sum");
    auto old = make("2.1.0", "2026-09-15T00:00:00Z", filesOf220());
    old.withManifest = false;
    auto& o = w.add(std::move(old));
    o.zipSha = sha256Hex("another zip");
    w.serveList();
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.1.0")));
    const fs::path staging = engine.stagingFor(plan);
    FAILS(engine.stage(plan, staging, {}), codes::corrupt);
    CHECK(!fs::exists(staging / "archive.part"));
    CHECK(!fs::exists(staging / "chunks"));
    CHECK(!fs::exists(w.install / "portallauncher.exe"));
}

void lockedStaged()
{
    // a staged file another program holds (a scanner, say) is "in use", not a damaged download
    World w("locked_staged");
    w.add(v220());
    w.add(v221());
    w.update("2.2.0");
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    const fs::path staging = engine.stagingFor(plan);
    OK(engine.stage(plan, staging, {}));
    fs::path held;
    for (const auto& entry : fs::recursive_directory_iterator(staging / "files")) {
        if (entry.is_regular_file()) {
            held = entry.path();
            break;
        }
    }
    CHECK(!held.empty());
    {
        const win::Handle h(CreateFileW(win::longPath(held).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
        CHECK(h);
        FAILS(engine.apply(staging, {}), codes::locked);
    }
    CHECK(OK(engine.staged(staging)).complete);  // nothing was thrown away for it
    OK(engine.apply(staging, {}));
    CHECK(OK(engine.installed())->version == "2.2.1");
}

void formatsLast()
{
    // what later releases may write, read by this engine as it is
    World w("formats_last");
    const auto future = [](std::string text) {
        // fields this engine has never heard of, at every level
        const auto add = [&](std::string_view after, std::string_view field) {
            for (size_t at = text.find(after); at != std::string::npos; at = text.find(after, at + after.size() + field.size()))
                text.insert(at + after.size(), field);
        };
        add("\"files\":[{", "\"signature\":{\"alg\":\"ed25519\",\"sig\":\"AA==\"},");
        add("\"archive\":{", "\"mirrors\":[\"https://example.invalid/a.zip\"],");
        text.insert(1, "\"channels\":[\"stable\",\"beta\"],\"deltas\":[],");
        return text;
    };
    const auto& a = w.add(v220(), [&](FakeRelease& r) { r.manifest = future(r.manifest); });
    // schema 2: a shape this engine cannot read past, but its version and zip are the same as ever
    const auto& b = w.add(v221(), [&](FakeRelease& r) {
        std::string m = future(r.manifest);
        m.replace(m.find("\"schema\":1"), 10, "\"schema\":2");
        const size_t files = m.find("\"files\":");
        m.replace(files, 8, "\"entries\":");
        r.manifest = m;
    });
    // a release list with fields from the future, and assets it does not know
    std::string list = releaseList(w.server, { &a, &b });
    const std::string extra = "\"reactions\":{\"+1\":3},\"mentions_count\":2,";
    for (size_t at = list.find("\"tag_name\""); at != std::string::npos; at = list.find("\"tag_name\"", at + extra.size() + 1))
        list.insert(at, extra);
    w.server.put("/api/releases", list);

    auto engine = w.engine();
    const Plan first = OK(engine.plan(w.release("2.2.0")));
    // (a fresh install is a whole zip anyway; the next plan, of three changed files, would be by ranges)
    OK(engine.stage(first, engine.stagingFor(first), {}));
    OK(engine.apply(engine.stagingFor(first), {}));
    w.expectInstalled(a);
    const Plan second = OK(engine.plan(w.release("2.2.1")));
    CHECK(second.whole);  // from the whole zip, checked by the sum the newer manifest gives
    OK(engine.stage(second, engine.stagingFor(second), {}));
    OK(engine.apply(engine.stagingFor(second), {}));
    w.expectInstalled(b);
    CHECK(OK(engine.plan(w.release("2.2.1"), true)).nothingToDo());

    // a schema-2 file list that names another zip than the release publishes: refused, as ever
    {
        World x("formats_last_lying");
        x.add(v221(), [&](FakeRelease& r) {
            std::string m = r.manifest;
            m.replace(m.find("\"schema\":1"), 10, "\"schema\":2");
            const size_t sum = m.find(r.zipSha);
            m.replace(sum, r.zipSha.size(), sha256Hex("not the zip"));
            r.manifest = m;
        });
        FAILS(x.engine().plan(x.release("2.2.1")), codes::archiveChanged);
    }

    // portal-latest.txt with lines after the fifth
    w.server.put("/latest/download/portal-latest.txt", latestFile(b) + "portal-files.sig\nAAAA\nsomething else\n");
    // GitHub answers in a shape of its own: the website's copy, behind by a release, and portal-latest.txt fills it in
    w.server.put("/api/releases", "{\"message\":\"Moved Permanently\",\"url\":\"https://api.github.com/repositories/1/releases\"}");
    w.server.put("/mirror/releases.json", releaseList(w.server, { &a }));
    auto got = OK(engine.releases(false));
    CHECK_MSG(got.size() == 2 && got[0].version == "2.2.1" && got[0].manifestSha256 == b.manifestSha && got[1].version == "2.2.0",
              std::to_string(got.size()));
    // an empty list from GitHub is no answer either
    w.server.put("/api/releases", "[]");
    got = OK(engine.releases(false));
    CHECK(got.size() == 2 && got[0].version == "2.2.1");
    // and the website's copy up to date: nothing added twice
    w.server.put("/mirror/releases.json", releaseList(w.server, { &a, &b }));
    got = OK(engine.releases(false));
    CHECK(got.size() == 2 && got[0].version == "2.2.1");

    // versions: by number, and only x.y.z
    CHECK(detail::compareVersions("2.10.0", "2.9.9") > 0);
    CHECK(detail::compareVersions("2.2.0", "2.2.0-rc.1") > 0);
    CHECK(detail::compareVersions("2.2.0", "2.2.0") == 0);
    CHECK(detail::compareVersions("2.3.0-beta.10", "2.3.0-beta.9") > 0);
    CHECK(detail::compareVersions("2.3.0-beta.1", "2.3.0-alpha.7") > 0);
    CHECK(detail::compareVersions("2.3.0-rc.1", "2.3.0-rc.1.1") < 0);
    CHECK(detail::compareVersions("2.3.0-1", "2.3.0-beta") < 0);
    for (const char* good : { "2.2.0", "10.0.12", "2.3.0-beta.1" })
        CHECK_MSG(detail::releaseVersion(good), good);
    for (const char* bad : { "installer", "latest", "2.2", "2.2.0.1", "v2.2.0", "2.2.0-", "2..0", "2.2.x", "nightly-2.2.0" })
        CHECK_MSG(!detail::releaseVersion(bad), bad);
}

void deniedFolder()
{
    // a folder this user may only read: "the installer can fix it", never "close another program"
    World w("denied");
    w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    const auto setAcl = [&](const wchar_t* sddl) {
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &descriptor, nullptr));
        BOOL present = FALSE, defaulted = FALSE;
        PACL acl = nullptr;
        GetSecurityDescriptorDacl(descriptor, &present, &acl, &defaulted);
        std::wstring path = w.install.native();
        const DWORD e = SetNamedSecurityInfoW(path.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                              nullptr, nullptr, acl, nullptr);
        LocalFree(descriptor);
        CHECK_MSG(e == 0, std::to_string(e));
    };
    setAcl(L"D:P(A;OICI;0x1200a9;;;WD)");  // read and run, for everyone, and nothing more
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    FAILS(engine.stage(plan, engine.stagingFor(plan), {}), codes::denied);
    setAcl(L"D:P(A;OICI;FA;;;WD)");
    // and a staging folder spelt in other letters is the same folder, used as the engine spells it
    std::wstring upper = engine.stagingFor(plan).native();
    CharUpperBuffW(upper.data(), static_cast<DWORD>(upper.size()));
    OK(engine.stage(plan, fs::path(upper), {}));
    CHECK(OK(engine.staged(fs::path(upper) / L"..\\" / plan.to)).complete);
    OK(engine.apply(fs::path(upper), {}));
    w.expectInstalled(b);
}

void throwingProgress()
{
    // a progress callback that throws never comes out of the middle of a swap: the apply goes on without it
    World w("throwing_progress");
    w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    int calls = 0;
    OK(engine.apply(engine.stagingFor(plan), [&](const Progress& p) {
        ++calls;
        if (p.phase == Phase::Applying)
            throw std::runtime_error("the caller's own bug");
    }));
    w.expectInstalled(b);
    CHECK(calls > 0);
}

void killed()
{
    // the process is ended for real at each point of an apply; the next engine, in another process, sorts it out
    World w("killed");
    const auto& a = w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    w.addOwnFiles();
    for (const wchar_t* where : { L"0", L"1", L"4", L"6", L"commit" }) {
        const std::string name = win::narrow(where);
        auto engine = w.engine();
        const Plan plan = OK(engine.plan(w.release("2.2.1")));
        const fs::path staging = engine.stagingFor(plan);
        OK(engine.stage(plan, staging, {}));
        CHECK_MSG(applyAndDie(w.install, staging, where) == 77, "killed at " + name);
        CHECK_MSG(fs::exists(w.install / ".portal-update" / "apply.json"), name);
        auto next = w.engine();
        if (name == "commit") {
            // committed: the new version stays, and the clean-up the dead process never did is done now
            CHECK(OK(next.plan(w.release("2.2.1"))).nothingToDo());
            w.expectInstalled(b);
            CHECK(!fs::exists(w.install / ".portal-update" / "apply.json"));
            CHECK(!fs::exists(w.install / ".portal-update" / "backup"));
            CHECK(!fs::exists(staging));
        } else {
            CHECK_MSG(OK(next.plan(w.release("2.2.0"))).nothingToDo(), name);
            w.expectInstalled(a);
        }
        w.expectOwnFiles();
    }
}

/// Runs this test program again with these arguments, and returns its exit code.
DWORD runSelf(const std::wstring& arguments)
{
    const HANDLE child = startSelf(arguments);
    if (!child)
        return 0xFFFFFFFF;
    WaitForSingleObject(child, 120000);
    DWORD code = 0xFFFFFFFF;
    GetExitCodeProcess(child, &code);
    CloseHandle(child);
    return code;
}

/// The other side of `--settle-and-die <install> <n>`: a settle whose undo ends dead after n files are moved back.
int settleAndDieChild()
{
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc != 4)
        return 2;
    detail::testHooks().crashAfterUndoMoves = _wtoi(argv[3]);
    detail::testHooks().kill = true;
    Engine engine(fs::path(argv[2]), Options{});
    const auto settled = engine.settle();
    LocalFree(argv);
    std::printf("the settle returned instead of dying: %s\n", settled ? "done" : settled.error().code.c_str());
    return settled ? 0 : 1;
}

void killedUndo()
{
    // An apply is ended for real part way, and so is the undo the next engine makes of it, as a second power cut
    // would: the engine after that still puts every old file back.
    World w("killed_undo");
    const auto& a = w.add(v220());
    w.add(v221());
    w.update("2.2.0");
    w.addOwnFiles();
    const fs::path journal = w.install / ".portal-update" / "apply.json";
    for (const wchar_t* where : { L"4", L"6" }) {
        for (const int undoAt : { 0, 1, 3 }) {
            const std::string name = win::narrow(where) + "/" + std::to_string(undoAt);
            auto engine = w.engine();
            const Plan plan = OK(engine.plan(w.release("2.2.1")));
            const fs::path staging = engine.stagingFor(plan);
            OK(engine.stage(plan, staging, {}));
            CHECK_MSG(applyAndDie(w.install, staging, where) == 77, "apply killed at " + name);
            CHECK_MSG(fs::exists(journal), name);
            CHECK_MSG(runSelf(L"--settle-and-die \"" + w.install.native() + L"\" " + std::to_wstring(undoAt)) == 77,
                      "undo killed at " + name);
            // cut off again: the journal still says what to put back
            CHECK_MSG(fs::exists(journal), name);
            OK(w.engine().settle());
            CHECK_MSG(!fs::exists(journal), name);
            w.expectInstalled(a);
            w.expectOwnFiles();
        }
    }
}

void wrongContentRange()
{
    // A server that answers a range with other bytes than the ones asked for (a proxy that mixes up its cache, a
    // file swapped under the address): nothing it sent is used, and the next stage carries on.
    World w("wrong_content_range");
    const auto& a = w.add(v220());
    const auto& b = w.add(v221());
    w.update("2.2.0");
    for (const int wrong : { 1, 2 }) {
        auto e = w.engine();
        const Plan plan = OK(e.plan(w.release("2.2.1")));
        w.server.faults.wrongContentRange = wrong;
        FAILS(e.stage(plan, e.stagingFor(plan), {}), codes::archiveChanged);
        CHECK_MSG(w.server.faults.wrongContentRange == 0, std::to_string(wrong));
        w.expectInstalled(a);
        OK(e.stage(plan, e.stagingFor(plan), {}));
        OK(e.apply(e.stagingFor(plan), {}));
        w.expectInstalled(b);
        w.update("2.2.0");
    }
}

void revocationVerdict()
{
    // A chain one of whose certificates is revoked is refused; one whose revocation could not be found out is taken.
    using detail::Revocation;
    using detail::revocationVerdict;
    CHECK(revocationVerdict(0) == Revocation::Good);
    CHECK(revocationVerdict(CERT_TRUST_IS_REVOKED) == Revocation::Revoked);
    // revoked, whatever else could not be found out about the rest of the chain
    CHECK(revocationVerdict(CERT_TRUST_IS_REVOKED | CERT_TRUST_REVOCATION_STATUS_UNKNOWN | CERT_TRUST_IS_OFFLINE_REVOCATION) ==
          Revocation::Revoked);
    // no revocation server answered in time, or a certificate names none
    CHECK(revocationVerdict(CERT_TRUST_REVOCATION_STATUS_UNKNOWN | CERT_TRUST_IS_OFFLINE_REVOCATION) == Revocation::Unknown);
    CHECK(revocationVerdict(CERT_TRUST_REVOCATION_STATUS_UNKNOWN) == Revocation::Unknown);
    // an issuer that could not be fetched: its own revocation is not known
    CHECK(revocationVerdict(CERT_TRUST_IS_PARTIAL_CHAIN) == Revocation::Unknown);
    // what WinHTTP refuses in the handshake, before the check: not the check's to decide
    CHECK(revocationVerdict(CERT_TRUST_IS_NOT_TIME_VALID) == Revocation::Good);
    CHECK(revocationVerdict(CERT_TRUST_IS_UNTRUSTED_ROOT) == Revocation::Good);

    // WinHTTP tells a synchronous request when it is about to go, which the check runs from; plain http (the tests'
    // server) has no certificate to check. portal-update.yml checks real chains (--https-probe, --https-revoked).
    World w("revocation_verdict");
    w.server.put("/hello.txt", "hello");
    Options options;
    options.allowLoopbackHttp = true;
    detail::Http http{ options };
    const int sending = detail::testHooks().sendingSeen.load(), checks = detail::testHooks().revocationChecks.load();
    const auto reply = OK(http.get(w.server.url("/hello.txt"), 1024, {}));
    CHECK(reply.status == 200 && reply.body == "hello");
    CHECK(detail::testHooks().sendingSeen.load() > sending);
    CHECK(detail::testHooks().revocationChecks.load() == checks);
}

void longOutage()
{
    // The line drops part way and stays down for 12 seconds (Wi-Fi out of range, a router starting again): the
    // download waits for it, says so, and carries on from the byte it stopped at.
    World w("long_outage");
    const auto& a = w.add(v220());
    auto e = w.engine();
    const Plan plan = OK(e.plan(w.release("2.2.0")));
    w.server.faults.outageMs = 12000;
    w.server.faults.dropAfter = 300000;
    Recorder progress;
    const auto t0 = std::chrono::steady_clock::now();
    OK(e.stage(plan, e.stagingFor(plan), progress.fn()));
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    CHECK_MSG(took >= 11000, std::to_string(took) + " ms: the line was not down");
    CHECK(w.server.faults.dropAfter == -1);
    CHECK(std::any_of(progress.seen.begin(), progress.seen.end(), [](const Progress& p) { return p.reconnecting; }));
    CHECK(!progress.seen.empty() && !progress.seen.back().reconnecting);
    for (const auto& p : progress.seen)
        CHECK(!p.reconnecting || p.phase == Phase::Downloading);
    OK(e.apply(e.stagingFor(plan), {}));
    w.expectInstalled(a);

    // a line that stays down is given up on once the wait is over (three seconds here, two minutes for real)
    detail::testHooks().retryBudgetMs = 3000;
    fs::remove(w.install / "Qt6WebEngineCore.dll");
    const Plan repair = OK(e.plan(w.release("2.2.0")));
    w.server.faults.outageMs = 600000;
    w.server.faults.dropAfter = 1000;
    const auto t1 = std::chrono::steady_clock::now();
    FAILS(e.stage(repair, e.stagingFor(repair), {}), codes::offline);
    const auto gaveUp = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t1).count();
    CHECK_MSG(gaveUp >= 2500 && gaveUp < 30000, std::to_string(gaveUp) + " ms");
    detail::testHooks().retryBudgetMs = -1;
}

void planKeepsSettings()
{
    World w("plan_keeps_settings");
    w.add(v220());
    const auto& b = w.add(v221());
    Options beta = w.options();
    beta.channel = "beta";
    {
        auto e = w.engine(beta);
        const Plan p = OK(e.plan(w.release("2.2.0")));
        OK(e.stage(p, e.stagingFor(p), {}));
        OK(e.apply(e.stagingFor(p), {}));
    }
    CHECK(OK(w.engine().installed())->channel == "beta");
    // a file written again with the same bytes: a plan finds it right and records its new time, and changes no
    // setting while it does
    const fs::path core = w.install / "Qt6Core.dll";
    fs::last_write_time(core, fs::last_write_time(core) + std::chrono::seconds(10));
    CHECK(OK(w.engine().plan(w.release("2.2.0"))).nothingToDo());
    const auto state = detail::readInstallState(w.install);
    CHECK(state.has_value());
    CHECK_MSG(state->channel == "beta", state->channel);
    CHECK(std::any_of(state->index.begin(), state->index.end(), [](const detail::IndexEntry& e) { return e.path == "Qt6Core.dll"; }));

    // a kept file whose time alone moved (FAT32 and exFAT keep local time, and a change of daylight saving moves
    // every file by an hour): hashed again, still the target's, so kept; and written down by its new time
    {
        auto e = w.engine();
        const Plan plan = OK(e.plan(w.release("2.2.1")));
        OK(e.stage(plan, e.stagingFor(plan), {}));
        const fs::path kept = w.install / "Qt6WebEngineCore.dll";
        fs::last_write_time(kept, fs::last_write_time(kept) - std::chrono::hours(1));
        OK(e.apply(e.stagingFor(plan), {}));
        w.expectInstalled(b);
        uint64_t size = 0, time = 0;
        CHECK(win::stat(kept, size, time));
        const auto now = detail::readInstallState(w.install);
        CHECK(now.has_value());
        const auto entry = std::find_if(now->index.begin(), now->index.end(),
                                        [](const detail::IndexEntry& x) { return x.path == "Qt6WebEngineCore.dll"; });
        CHECK(entry != now->index.end() && entry->mtime == time && entry->size == size);
        w.update("2.2.0");
    }
    // a file the plan keeps as it is, written again between the plan and the apply, at the same size: refused, now
    // that its bytes are not the target's either
    {
        auto e = w.engine();
        const Plan plan = OK(e.plan(w.release("2.2.1")));
        OK(e.stage(plan, e.stagingFor(plan), {}));
        const fs::path kept = w.install / "Qt6WebEngineCore.dll";
        const auto size = fs::file_size(kept);
        spit(kept, fakeBytes(static_cast<size_t>(size), 99, 0.3));
        fs::last_write_time(kept, fs::last_write_time(kept) + std::chrono::seconds(10));
        FAILS(e.apply(e.stagingFor(plan), {}), codes::stagingBad);
        CHECK(OK(w.engine().installed())->version == "2.2.0");
        CHECK(!fs::exists(w.install / ".portal-update" / "apply.json"));
    }
    // planned again, it is fetched
    w.update("2.2.1");
    w.expectInstalled(b);

    // a plan of an empty folder, applied after another installer put a version in: refused
    {
        const fs::path other = w.root / "Other";
        Engine first(other, w.options());
        const Plan plan = OK(first.plan(w.release("2.2.0")));
        CHECK(plan.from.empty());
        OK(first.stage(plan, first.stagingFor(plan), {}));
        Engine second(other, w.options());
        const Plan theirs = OK(second.plan(w.release("2.2.1")));
        OK(second.stage(theirs, second.stagingFor(theirs), {}));
        OK(second.apply(second.stagingFor(theirs), {}));
        FAILS(first.apply(first.stagingFor(plan), {}), codes::stagingBad);
        CHECK(OK(first.installed())->version == "2.2.1");
    }
}

void rollbackFailed()
{
    World w("rollback_failed");
    const auto& a = w.add(v220());
    w.add(v221());
    w.update("2.2.0");
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    OK(engine.stage(plan, engine.stagingFor(plan), {}));
    detail::testHooks().crashAfterMoves = 2;
    CHECK(!engine.apply(engine.stagingFor(plan), {}));
    detail::testHooks().crashAfterMoves = -1;
    // a file set aside is held by another program, so the undo cannot put it back
    fs::path held;
    for (const auto& e : fs::recursive_directory_iterator(w.install / ".portal-update" / "backup")) {
        if (e.is_regular_file()) {
            held = e.path();
            break;
        }
    }
    CHECK(!held.empty());
    {
        win::Handle h(CreateFileW(held.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
        CHECK(bool(h));
        FAILS(w.engine().plan(w.release("2.2.0")), codes::rollbackFailed);
        CHECK(fs::exists(w.install / ".portal-update" / "apply.json"));  // kept, so the next engine tries again
        // a repair goes ahead anyway: it puts every file right, whatever the undo got to
        const Plan fix = OK(w.engine().plan(w.release("2.2.0"), true));
        CHECK(!fix.nothingToDo());
        CHECK(fs::exists(w.install / ".portal-update" / "apply.json.failed"));
    }
    auto next = w.engine();
    const Plan fix = OK(next.plan(w.release("2.2.0"), true));
    OK(next.stage(fix, next.stagingFor(fix), {}));
    OK(next.apply(next.stagingFor(fix), {}));
    w.expectInstalled(a);
    CHECK(!fs::exists(w.install / ".portal-update" / "apply.json.failed"));

    // and removing Portal is not stopped by an undo that cannot finish: both versions' files go
    const Plan again = OK(next.plan(w.release("2.2.1")));
    OK(next.stage(again, next.stagingFor(again), {}));
    detail::testHooks().crashAfterMoves = 5;
    CHECK(!next.apply(next.stagingFor(again), {}));
    detail::testHooks().crashAfterMoves = -1;
    fs::path aside;
    for (const auto& e : fs::recursive_directory_iterator(w.install / ".portal-update" / "backup")) {
        if (e.is_regular_file()) {
            aside = e.path();
            break;
        }
    }
    CHECK(!aside.empty());
    {
        win::Handle h(CreateFileW(aside.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
        CHECK(bool(h));
        OK(w.engine().uninstall({}));
    }
    for (const char* path : { "portallauncher.exe", "Qt6Core.dll", "new/added.dll", "empty.txt", "portal-install.json" })
        CHECK_MSG(!fs::exists(w.install / path), path);
}

void cancel()
{
    World w("cancel");
    const auto& a = w.add(v220());
    w.add(v221());
    w.update("2.2.0");
    std::stop_source stopped;
    stopped.request_stop();
    auto engine = w.engine();
    FAILS(engine.releases(true, stopped.get_token()), codes::cancelled);
    FAILS(engine.plan(w.release("2.2.1"), false, {}, stopped.get_token()), codes::cancelled);
    FAILS(engine.plan(w.release("2.2.0"), true, {}, stopped.get_token()), codes::cancelled);
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    const fs::path staging = engine.stagingFor(plan);
    OK(engine.stage(plan, staging, {}));
    FAILS(engine.apply(staging, {}, stopped.get_token()), codes::cancelled);
    w.expectInstalled(a);
    CHECK(OK(engine.staged(staging)).complete);  // still ready
    FAILS(engine.uninstall({}, stopped.get_token()), codes::cancelled);
    w.expectInstalled(a);
    CHECK(!fs::exists(w.install / ".portal-update" / "apply.json"));
}

void hostileOffsets()
{
    const auto parseManifest = [](const std::string& text) { return detail::parseManifest(std::string_view(text)); };
    const std::string zeros(64, '0');
    const auto manifest = [&](const std::string& files, const std::string& archiveSize = "1000") {
        return "{\"schema\":1,\"version\":\"9.0.0\",\"platform\":\"windows-x64\",\"published\":\"2026-01-01T00:00:00Z\","
               "\"archive\":{\"name\":\"PortalLauncher-Windows-MSVC-9.0.0.zip\",\"size\":" +
               archiveSize + ",\"sha256\":\"" + zeros + "\"},\"files\":[" + files + "]}";
    };
    const auto entry = [&](const std::string& path, const std::string& size, const std::string& offset, const std::string& data,
                           const std::string& csize, const std::string& method) {
        return "{\"path\":\"" + path + "\",\"size\":" + size + ",\"sha256\":\"" + zeros + "\",\"offset\":" + offset + ",\"data\":" + data +
               ",\"csize\":" + csize + ",\"method\":" + method + "}";
    };
    const std::string a = entry("a.dll", "10", "0", "35", "10", "0");
    const std::string b = entry("b.dll", "10", "45", "80", "10", "0");
    CHECK(parseManifest(manifest(a + "," + b)).has_value());  // the shape every case below breaks one way
    const std::vector<std::pair<const char*, std::string>> cases = {
        { "data past the end", manifest(a + "," + entry("b.dll", "10", "45", "995", "10", "0")) },
        { "csize past the end", manifest(entry("a.dll", "2000", "0", "35", "2000", "8")) },
        { "offset past the end", manifest(entry("a.dll", "10", "1000", "1035", "10", "0")) },
        { "data inside its own header", manifest(entry("a.dll", "10", "0", "30", "10", "0")) },
        { "data far past its header", manifest(entry("a.dll", "10", "0", "200000", "10", "0"), "300000") },
        { "overlap", manifest(a + "," + entry("b.dll", "10", "40", "75", "10", "0")) },
        { "stored, sizes differ", manifest(entry("a.dll", "11", "0", "35", "10", "0")) },
        { "unknown method", manifest(entry("a.dll", "10", "0", "35", "10", "12")) },
        { "a file over a terabyte", manifest(entry("a.dll", "1099511627777", "0", "35", "10", "8")) },
        { "an archive of 2^63 bytes",
          manifest(entry("a.dll", "10", "9223372036854775000", "9223372036854775035", "10", "0"), "9223372036854775807") },
        { "a number past 2^64", manifest(entry("a.dll", "10", "0", "35", "18446744073709551616", "0")) },
        { "a negative number", manifest(entry("a.dll", "10", "-1", "35", "10", "0")) },
        { "a fraction", manifest(entry("a.dll", "10", "0.5", "35", "10", "0")) },
        { "a number as a string", manifest(entry("a.dll", "\"10\"", "0", "35", "10", "0")) },
        { "the same path twice", manifest(a + "," + entry("A.DLL", "10", "45", "80", "10", "0")) },
        { "no files", manifest("") },
    };
    for (const auto& [why, text] : cases) {
        const auto parsed = parseManifest(text);
        CHECK_MSG(!parsed && (parsed.error().code == codes::manifestBad || parsed.error().code == codes::manifestUnsafe), why);
    }

    // a deflate stream that unpacks to more than its declared size: refused at the declared size, never written
    World w("hostile_offsets");
    w.add(make("2.2.0", "2026-11-01T00:00:00Z", { { "portallauncher.exe", "one" } }));
    w.update("2.2.0");
    auto& r = w.add(make("2.2.1", "2026-12-01T00:00:00Z", { { "portallauncher.exe", fakeBytes(300000, 7) } }));
    const std::string declared = "\"path\":\"portallauncher.exe\",\"size\":300000,";
    const size_t at = r.manifest.find(declared);
    CHECK(at != std::string::npos);
    r.manifest.replace(at, declared.size(), "\"path\":\"portallauncher.exe\",\"size\":299999,");
    r.manifestSha = sha256Hex(r.manifest);
    publish(w.server, r);
    w.serveList();
    auto engine = w.engine();
    const Plan plan = OK(engine.plan(w.release("2.2.1")));
    FAILS(engine.stage(plan, engine.stagingFor(plan), {}), codes::corrupt);
    CHECK(!fs::exists(engine.stagingFor(plan) / "files" / "portallauncher.exe"));
    CHECK(slurp(w.install / "portallauncher.exe") == "one");
}

void fuzz()
{
    // the parsers that read what a server sends, fed damaged copies of good input: they may refuse, never crash
    FakeRelease r =
        make("9.0.0", "2026-01-01T00:00:00Z", { { "a.dll", fakeBytes(5000, 1) }, { "b/c.dll", fakeBytes(3000, 2) }, { "d.txt", "short" } });
    build(r);
    const std::string& zip = *r.zip;
    uint32_t seed = 0x2545F491;
    const auto next = [&] {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed;
    };
    Server server;
    const std::string list = releaseList(server, { &r });
    const std::string latest = latestFile(r);
    static constexpr char kJsonish[] = "{}[]\":,-.0123456789eE\\u \"";
    int accepted = 0, directories = 0;
    for (int round = 0; round < 20000; ++round) {
        std::string m = r.manifest;
        for (uint32_t edits = 1 + next() % 4; edits > 0 && !m.empty(); --edits) {
            const size_t at = next() % m.size();
            switch (next() % 4) {
                case 0:
                    m[at] = static_cast<char>(next());
                    break;
                case 1:
                    m.erase(at, 1 + next() % 8);
                    break;
                case 2:
                    m.insert(at, 1 + next() % 64, kJsonish[next() % (sizeof kJsonish - 1)]);
                    break;
                default:
                    m.resize(at);
                    break;
            }
        }
        if (detail::parseManifest(std::string_view(m)))
            ++accepted;
        // the release list and portal-latest.txt, damaged the same way
        std::string l = list, t = latest;
        for (uint32_t edits = 1 + next() % 4; edits > 0; --edits) {
            l[next() % l.size()] = kJsonish[next() % (sizeof kJsonish - 1)];
            t[next() % t.size()] = static_cast<char>(next());
        }
        (void)detail::parseReleaseList(l, true, "https://github.com/Portal-Launcher/PortalLauncher/releases/download/");
        (void)detail::parseLatestFile(t, "https://github.com/Portal-Launcher/PortalLauncher/releases/latest/download/portal-latest.txt");
        // and the zip's own directory, read as a release from before portal-files.json is
        std::string z = zip;
        for (uint32_t edits = 1 + next() % 3; edits > 0; --edits)
            z[z.size() - 1 - next() % std::min<size_t>(z.size(), 512)] = static_cast<char>(next());
        const auto* bytes = reinterpret_cast<const uint8_t*>(z.data());
        const size_t tail = std::min<size_t>(z.size(), 70000);
        const auto end = detail::findZipEnd(std::span(bytes + z.size() - tail, tail), z.size() - tail, z.size());
        if (end && end->directoryOffset <= z.size() && end->directorySize <= z.size() - end->directoryOffset) {
            ++directories;
            (void)detail::manifestFromDirectory(std::span(bytes + end->directoryOffset, static_cast<size_t>(end->directorySize)), *end,
                                                z.size());
        }
    }
    CHECK(accepted < 20000);
    CHECK(directories > 0);
}

/// Releases without a manifest count as Portal's only when they are on the list of those it published.
struct OnlyKnownUnsigned {
    OnlyKnownUnsigned()
    {
        detail::testHooks().anyUnsignedRelease = false;
        detail::testHooks().onlyKnownUnsigned = true;
    }
    ~OnlyKnownUnsigned()
    {
        detail::testHooks().anyUnsignedRelease = true;
        detail::testHooks().onlyKnownUnsigned = false;
    }
    OnlyKnownUnsigned(const OnlyKnownUnsigned&) = delete;
    OnlyKnownUnsigned& operator=(const OnlyKnownUnsigned&) = delete;
};

void signatures()
{
    World w("signatures");
    const auto& a = w.add(v220());
    auto engine = w.engine();
    // signed by the first key, as every release is
    const Plan good = OK(engine.plan(w.release("2.2.0")));
    CHECK(good.fetch > 0);
    OK(engine.stage(good, engine.stagingFor(good), {}));
    OK(engine.apply(engine.stagingFor(good), {}));
    w.expectInstalled(a);

    // by the backup key, the day the first is lost
    auto byBackup = v221();
    byBackup.signer = Signer::Backup;
    const auto& b = w.add(std::move(byBackup));
    w.update("2.2.1");
    w.expectInstalled(b);

    const auto refused = [&](const std::string& version, const std::string& detail) {
        const auto plan = engine.plan(w.release(version));
        CHECK_MSG(!plan && plan.error().code == codes::untrusted, version + (plan ? " was planned" : ": " + describe(plan.error())));
        CHECK_MSG(plan.error().detail == detail, plan.error().detail);
        CHECK(!plan.error().retry);
        CHECK(plan.error().message.find("signed") != std::string::npos);
    };
    // by a key no engine holds
    auto stranger = make("2.3.0", "2026-12-10T00:00:00Z", { { "portallauncher.exe", "a stranger's" } });
    stranger.signer = Signer::Stranger;
    w.add(std::move(stranger));
    refused("2.3.0", "signature");
    // not signed at all: no portal-files.json.sig
    auto none = make("2.3.1", "2026-12-11T00:00:00Z", { { "portallauncher.exe", "no one's" } });
    none.signer = Signer::None;
    w.add(std::move(none));
    refused("2.3.1", "no signature");
    // a good signature, of other bytes
    auto other = make("2.3.2", "2026-12-12T00:00:00Z", { { "portallauncher.exe", "other bytes" } });
    w.add(std::move(other), [](FakeRelease& r) { r.signature = signManifest(r.manifest + " ", Signer::Primary); });
    refused("2.3.2", "signature");
    // a good signature with one bit turned, garbage, an empty file, and a line too short
    const auto& flipped = w.add(make("2.3.3", "2026-12-13T00:00:00Z", { { "portallauncher.exe", "flipped" } }), [](FakeRelease& r) {
        std::string sig = signManifest(r.manifest, Signer::Primary);
        sig[10] = sig[10] == '0' ? '1' : '0';
        r.signature = sig + "\n";
    });
    refused(flipped.version, "signature");
    for (const std::string junk :
         { std::string("not hex at all\n"), std::string(" \r\n\r\n"), std::string(64, 'a'), std::string(128, 'g') }) {
        w.server.put("/blob/2.3.3/portal-files.json.sig", junk);
        refused("2.3.3", "signature");
    }
    // a signature that is not answered (the server is down) is a failure to try again, not an untrusted release
    w.server.status("/blob/2.3.3/portal-files.json.sig", 503);
    const auto down = engine.plan(w.release("2.3.3"));
    CHECK_MSG(!down && down.error().code != codes::untrusted && down.error().retry, down ? "planned" : describe(down.error()));
    w.server.status("/blob/2.3.3/portal-files.json.sig", 0);

    // several lines, as when the keys change: any one of them by either key will do
    const auto& rotated = w.add(make("2.3.4", "2026-12-14T00:00:00Z", { { "portallauncher.exe", "rotated" } }), [](FakeRelease& r) {
        r.signature = signManifest(r.manifest, Signer::Stranger) + "\r\n" + std::string(128, '0') + "\r\n" +
                      signManifest(r.manifest, Signer::Backup) + "\r\n";
    });
    w.update("2.3.4");
    w.expectInstalled(rotated);
    // but no more than eight lines are read
    w.add(make("2.3.5", "2026-12-15T00:00:00Z", { { "portallauncher.exe", "long" } }), [](FakeRelease& r) {
        for (int i = 0; i < 8; ++i)
            r.signature += signManifest(r.manifest, Signer::Stranger) + "\n";
        r.signature += signManifest(r.manifest, Signer::Primary) + "\n";
    });
    refused("2.3.5", "signature");

    // the check itself, as release.yml's script makes signatures
    const std::string manifest = "{\"schema\":1}";
    CHECK(detail::signedByPortal(manifest, signManifest(manifest, Signer::Primary)));
    CHECK(detail::signedByPortal(manifest, signManifest(manifest, Signer::Backup) + "\n"));
    CHECK(!detail::signedByPortal(manifest, signManifest(manifest, Signer::Stranger)));
    CHECK(!detail::signedByPortal(manifest + "\n", signManifest(manifest, Signer::Primary)));
    CHECK(!detail::signedByPortal(manifest, ""));
    // a test build of the engine holds the tests' keys, whatever manifest-keys.h holds (Portal's own, since bd3e3b084)
    CHECK(detail::manifestKeys()[0] == detail::kTestKeys[0] && detail::manifestKeys()[1] == detail::kTestKeys[1]);
}

// A zip that a program without the engine fetched (the launcher's old updater): the same word on it as plan() has.
void vouched()
{
    const OnlyKnownUnsigned known;
    auto made = v220();
    build(made);
    const std::string signature = signManifest(made.manifest, Signer::Primary) + "\n";
    const FetchedArchive zip{ made.version, made.zipName, made.zip->size(), made.zipSha };
    OK(vouchedFor(zip, made.manifest, signature));
    OK(vouchedFor(zip, made.manifest, signManifest(made.manifest, Signer::Backup)));

    const auto refused = [&](FetchedArchive archive, const std::string& manifest, const std::string& signatures, const std::string& detail) {
        const auto word = vouchedFor(archive, manifest, signatures);
        CHECK_MSG(!word && word.error().code == codes::untrusted && word.error().detail == detail, word ? "vouched for" : describe(word.error()));
    };
    refused(zip, made.manifest, signManifest(made.manifest, Signer::Stranger), "signature");
    refused(zip, made.manifest + " ", signature, "signature");
    refused(zip, made.manifest, "", "signature");
    refused(zip, "", signature, "signature");
    refused(zip, "", "", "no signature");
    // the list is signed, and this is not the zip it is about
    FetchedArchive other = zip;
    other.sha256 = std::string(64, 'a');
    refused(other, made.manifest, signature, "archive");
    other = zip;
    other.size += 1;
    refused(other, made.manifest, signature, "archive");
    other = zip;
    other.name = "Other.zip";
    refused(other, made.manifest, signature, "archive");
    // an older version, served as a newer one with its own good signature
    other = zip;
    other.version = "9.9.9";
    refused(other, made.manifest, signature, "version");
    other = zip;
    other.sha256 = "aa";
    refused(other, made.manifest, signature, "sha256");
    const std::string empty = "{}";
    refused(zip, empty, signManifest(empty, Signer::Primary), "file list");

    // going back to a version from before signing
    const FetchedArchive v211{ "2.1.1", "any.zip", 154338267, "74867701DED218f257a2663a245af9014bd14b3e31149941725a14e36844a7e7" };
    OK(vouchedFor(v211, "", ""));
    other = v211;
    other.version = "2.1.3";
    refused(other, "", "", "no signature");
}

void unsignedReleases()
{
    const OnlyKnownUnsigned known;
    // the list holds every zip Portal published before manifests were signed, by tag, size and sha256
    CHECK(detail::knownUnsignedRelease("2.1.1", 154338267, "74867701ded218f257a2663a245af9014bd14b3e31149941725a14e36844a7e7"));
    CHECK(!detail::knownUnsignedRelease("1.0.0", 20811249, "aa4c9594"));  // the whole sum, never a prefix
    CHECK(!detail::knownUnsignedRelease("2.1.1", 154338268, "74867701ded218f257a2663a245af9014bd14b3e31149941725a14e36844a7e7"));
    CHECK(!detail::knownUnsignedRelease("2.1.2", 154338267, "74867701ded218f257a2663a245af9014bd14b3e31149941725a14e36844a7e7"));
    CHECK(!detail::knownUnsignedRelease("2.2.0", 154338267, "74867701ded218f257a2663a245af9014bd14b3e31149941725a14e36844a7e7"));

    World w("unsigned_releases");
    // a release without a manifest that is not on the list: never listed, and never installed if asked for by hand
    auto made = make("2.1.9", "2026-09-01T00:00:00Z", { { "portallauncher.exe", fakeBytes(100000, 7) } });
    made.withManifest = false;
    const auto& stranger = w.add(std::move(made));
    w.add(v220());
    auto engine = w.engine();
    const auto list = OK(engine.releases(true));
    CHECK(std::none_of(list.begin(), list.end(), [](const Release& r) { return r.version == "2.1.9"; }));
    CHECK(std::any_of(list.begin(), list.end(), [](const Release& r) { return r.version == "2.2.0"; }));
    Release byHand;
    byHand.version = "2.1.9";
    byHand.published = stranger.published;
    byHand.archiveUrl = w.options().downloadsUrl + "2.1.9/" + stranger.zipName;
    byHand.archiveSha256 = stranger.zipSha;
    byHand.archiveSize = stranger.zip->size();
    FAILS(engine.plan(byHand), codes::untrusted);
    CHECK(!fs::exists(w.install / "portallauncher.exe"));

    // one that is on it: listed, and let past the check (this zip is not the real 2.1.1, so it fails after)
    auto real = make("2.1.1", "2026-10-15T00:00:00Z", { { "portallauncher.exe", fakeBytes(100000, 8) } });
    real.withManifest = false;
    const auto& known211 = w.add(std::move(real));
    std::string text = releaseList(w.server, { &known211 });
    const auto swap = [&](const std::string& from, const std::string& to) {
        for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
            text.replace(at, from.size(), to);
    };
    swap(known211.zipSha, "74867701ded218f257a2663a245af9014bd14b3e31149941725a14e36844a7e7");
    swap("\"size\":" + std::to_string(known211.zip->size()), "\"size\":154338267");
    w.server.put("/api/releases", text);
    const auto listed = OK(engine.releases(true));
    CHECK_MSG(listed.size() == 1 && listed[0].version == "2.1.1" && listed[0].archiveSize == 154338267, std::to_string(listed.size()));
    const auto plan = engine.plan(listed[0]);
    CHECK_MSG(!plan || plan->to == "2.1.1", "planned another version");
    if (!plan)
        CHECK_MSG(plan.error().code != codes::untrusted, describe(plan.error()));
}

void noRangesPlan()
{
    // a server, or a proxy on the way, that sends whole files only: a release without a manifest is still read
    World w("no_ranges_plan");
    auto old = make("2.1.9", "2026-09-01T00:00:00Z", filesOf220());
    old.withManifest = false;
    const auto& o = w.add(std::move(old));
    w.server.faults.refuseRanges = true;
    auto engine = w.engine();
    w.server.resetCounters();
    const Plan plan = OK(engine.plan(w.release("2.1.9")));
    CHECK(plan.whole && plan.fetch == static_cast<int>(o.files.size()));
    const uint64_t planned = w.server.bodyBytes;
    // the whole zip, once (and what the server wrote of it to the probe before the probe hung up)
    CHECK_MSG(planned >= o.zip->size() && planned < o.zip->size() * 3, std::to_string(planned));
    // planning again fetches nothing more, and nor does staging: the zip plan() fetched is the one stage() uses
    const Plan again = OK(engine.plan(w.release("2.1.9")));
    CHECK(again.fetch == plan.fetch);
    Recorder progress;
    OK(engine.stage(again, engine.stagingFor(again), progress.fn()));
    CHECK_MSG(w.server.bodyBytes < planned + 65536, std::to_string(w.server.bodyBytes - planned));
    OK(engine.apply(engine.stagingFor(again), {}));
    w.expectInstalled(o);
    CHECK(!fs::exists(engine.stagingFor(again)));

    // a zip on the server that is not the one published is refused, and nothing of it is kept
    {
        World x("no_ranges_changed");
        auto changed = make("2.1.8", "2026-08-01T00:00:00Z", { { "portallauncher.exe", fakeBytes(100000, 1) } });
        changed.withManifest = false;
        auto& c = x.add(std::move(changed));
        std::string tampered = *c.zip;
        tampered[30] ^= 1;
        x.server.put("/blob/2.1.8/" + c.zipName, tampered);
        x.server.faults.refuseRanges = true;
        auto e = x.engine();
        const auto p = e.plan(x.release("2.1.8"));
        CHECK_MSG(!p && p.error().code == codes::corrupt, p ? "planned" : describe(p.error()));
        CHECK(!fs::exists(x.install / ".portal-update" / "2.1.8" / "archive.part"));
        // and a zip longer than it was published is cut off where it should have ended
        x.server.put("/blob/2.1.8/" + c.zipName, *c.zip + "more");
        const auto longer = e.plan(x.release("2.1.8"));
        CHECK_MSG(!longer && longer.error().code == codes::archiveChanged, longer ? "planned" : describe(longer.error()));
        // a staging folder another engine holds is not fetched into
        x.server.put("/blob/2.1.8/" + c.zipName, *c.zip);
        OK(e.plan(x.release("2.1.8")));
    }
    // too little room for the zip: said before it is fetched, and nothing written
    {
        World x("no_ranges_full");
        auto big = make("2.1.7", "2026-07-01T00:00:00Z", { { "portallauncher.exe", fakeBytes(300000, 2) } });
        big.withManifest = false;
        x.add(std::move(big));
        x.server.faults.refuseRanges = true;
        auto e = x.engine();
        detail::testHooks().freeBytes = int64_t(1) << 20;
        const auto p = e.plan(x.release("2.1.7"));
        detail::testHooks().freeBytes = -1;
        CHECK_MSG(!p && p.error().code == codes::diskFull, p ? "planned" : describe(p.error()));
        CHECK(!fs::exists(x.install / ".portal-update" / "2.1.7" / "archive.part"));
    }
}

void settleFolder()
{
    // nothing there, an empty folder: nothing to do, and no network asked
    {
        World w("settle_nothing");
        Options offline = w.options();
        offline.releasesUrl = "http://127.0.0.1:1/api/releases";
        offline.mirrorUrl = offline.latestUrl = offline.downloadsUrl = "http://127.0.0.1:1/";
        OK(w.engine(offline).settle());
        fs::create_directories(w.install);
        OK(w.engine(offline).settle());
        CHECK(fs::is_empty(w.install));
    }
    // a folder that holds nothing but the old files a cut-off clean-up set aside
    {
        World w("settle_backup");
        spit(w.install / ".portal-update" / "backup" / "portallauncher.exe", "old");
        spit(w.install / ".portal-update" / "backup" / "lib" / "x.dll", "old");
        spit(w.install / "instances" / "level.dat", "the user's");
        OK(w.engine().settle());
        CHECK(!fs::exists(w.install / ".portal-update"));
        CHECK(slurp(w.install / "instances" / "level.dat") == "the user's");
        // but not while a journal is kept aside: an undo that could not finish, or a journal that could not be read
        for (const char* aside : { "apply.json.failed", "apply.json.unreadable" }) {
            spit(w.install / ".portal-update" / "backup" / "portallauncher.exe", "old");
            spit(w.install / ".portal-update" / aside, "{}");
            OK(w.engine().settle());
            CHECK_MSG(slurp(w.install / ".portal-update" / "backup" / "portallauncher.exe") == "old", aside);
            CHECK(fs::exists(w.install / ".portal-update" / aside));
            fs::remove_all(w.install / ".portal-update");
        }
    }
    // an apply cut off part way, then a settle with the network gone: the old version is back, whole
    {
        World w("settle_crash");
        const auto& a = w.add(v220());
        w.add(v221());
        w.update("2.2.0");
        w.addOwnFiles();
        auto engine = w.engine();
        const Plan plan = OK(engine.plan(w.release("2.2.1")));
        OK(engine.stage(plan, engine.stagingFor(plan), {}));
        detail::testHooks().crashAfterMoves = 3;
        const auto crashed = engine.apply(engine.stagingFor(plan), {});
        detail::testHooks().crashAfterMoves = -1;
        CHECK(!crashed);
        CHECK(fs::exists(w.install / ".portal-update" / "apply.json"));
        Options offline = w.options();
        offline.releasesUrl = "http://127.0.0.1:1/api/releases";
        offline.mirrorUrl = offline.latestUrl = offline.downloadsUrl = "http://127.0.0.1:1/";
        w.server.resetCounters();
        OK(w.engine(offline).settle());
        CHECK(w.server.requests == 0);
        w.expectInstalled(a);
        w.expectOwnFiles();
        OK(w.engine(offline).settle());  // and again: nothing to do
        // while another engine holds the folder: busy, and nothing touched
        detail::testHooks().crashAfterMoves = 3;
        CHECK(!engine.apply(engine.stagingFor(plan), {}));
        detail::testHooks().crashAfterMoves = -1;
        win::LockFile held;
        CHECK(held.acquire(w.install / ".portal-update" / "lock") == 0);
        FAILS(w.engine(offline).settle(), codes::busy);
        CHECK(fs::exists(w.install / ".portal-update" / "apply.json"));
    }
}

void pathRules()
{
    using detail::unsafeReason;
    // the table CI's portal-files.py checks too
    const std::string text = slurp(fs::path(PORTAL_UPDATE_TESTS_DIR) / "path-rules.json");
    const auto table = json::parse(text);
    CHECK(table && table->find("good") && table->find("bad"));
    if (!table || !table->find("good") || !table->find("bad"))
        return;
    size_t checked = 0;
    for (const auto& v : table->find("good")->array) {
        CHECK_MSG(unsafeReason(v.string).empty(), v.string + ": " + std::string(unsafeReason(v.string)));
        ++checked;
    }
    for (const auto& v : table->find("bad")->array) {
        CHECK_MSG(!unsafeReason(v.string).empty(), "\"" + v.string + "\" was accepted");
        ++checked;
    }
    CHECK(checked > 40);
    CHECK(!unsafeReason(std::string(5000, 'a')).empty());
    CHECK(detail::pathKey("Qt6Core.DLL") == detail::pathKey("qt6core.dll"));
    CHECK(detail::validVersion("2.2.0") && detail::validVersion("2.3.0-beta.1") && !detail::validVersion("../2") &&
          !detail::validVersion("") && !detail::validVersion("2.2.0/x"));
}

struct Case {
    const char* name;
    void (*run)();
};

constexpr Case kCases[] = {
    { "fresh_install", freshInstall },
    { "nothing_to_do", nothingToDo },
    { "patch", patch },
    { "downgrade", downgrade },
    { "repair", repair },
    { "resume", resume },
    { "corrupt", corrupt },
    { "ranges_refused", rangesRefused },
    { "expired", expired },
    { "dropped", dropped },
    { "hostile", hostile },
    { "manifest_tampered", manifestTampered },
    { "disk_full", diskFull },
    { "locked", locked },
    { "running", running },
    { "crash_recovery", crashRecovery },
    { "file_to_folder", fileToFolder },
    { "links", links },
    { "damaged_staging", damagedStaging },
    { "killed", killed },
    { "rollback_failed", rollbackFailed },
    { "cancel", cancel },
    { "hostile_offsets", hostileOffsets },
    { "fuzz", fuzz },
    { "legacy", legacy },
    { "zip_variants", zipVariants },
    { "releases_fallback", releasesFallback },
    { "adopt", adopt },
    { "uninstall", uninstall },
    { "busy_and_discard", busyAndDiscard },
    { "trust", trust },
    { "empty_only", emptyOnly },
    { "resume_landed", resumeLanded },
    { "interrupted", interrupted },
    { "odd_paths", oddPaths },
    { "elevated", elevatedGuard },
    { "contended", contended },
    { "held_programs", heldPrograms },
    { "journals", journals },
    { "legacy_real", legacyReal },
    { "legacy_bad_sum", legacyBadSum },
    { "locked_staged", lockedStaged },
    { "formats_last", formatsLast },
    { "denied", deniedFolder },
    { "throwing_progress", throwingProgress },
    { "path_rules", pathRules },
    { "signatures", signatures },
    { "unsigned_releases", unsignedReleases },
    { "vouched", vouched },
    { "no_ranges_plan", noRangesPlan },
    { "settle", settleFolder },
    { "killed_undo", killedUndo },
    { "wrong_content_range", wrongContentRange },
    { "revocation_verdict", revocationVerdict },
    { "long_outage", longOutage },
    { "plan_keeps_settings", planKeepsSettings },
};

}  // namespace

int main(int argc, char** argv)
{
    const std::string_view first = argc > 1 ? argv[1] : "";
    // the tests' folders are under %TEMP%, which an elevated run would refuse: the elevated case turns this off
    detail::testHooks().anyFolder = true;
    // the fake releases without a manifest are not the ones Portal published: unsigned_releases turns this off
    detail::testHooks().anyUnsignedRelease = true;
    if (first == "--verify-manifest" && argc == 4) {
        // portal-update.yml: a signature manifest-keys.py made is one this engine takes
        std::ifstream manifest(argv[2], std::ios::binary), signature(argv[3], std::ios::binary);
        const std::string m{ std::istreambuf_iterator<char>(manifest), {} }, s{ std::istreambuf_iterator<char>(signature), {} };
        const bool ok = !m.empty() && detail::signedByPortal(m, s);
        std::printf("%s\n", ok ? "signed by Portal's key" : "NOT signed by Portal's key");
        return ok ? 0 : 1;
    }
    if (first == "--apply-and-die")
        return applyAndDieChild();
    if (first == "--settle-and-die")
        return settleAndDieChild();
    if (first == "--https-probe" && argc == 3) {
        // portal-update.yml: a real https download's first byte, through its redirect, every server's chain checked
        // for revocation, and found out
        detail::Http http{ Options{} };
        auto& hooks = detail::testHooks();
        const int checks = hooks.revocationChecks.load(), unknown = hooks.revocationUnknown.load();
        const auto probe = http.probe(argv[2], {});
        if (!probe) {
            std::printf("%s\n", describe(probe.error()).c_str());
            return 1;
        }
        const std::string host = probe->url.substr(0, probe->url.find('/', 8));
        const int checked = hooks.revocationChecks.load() - checks, unknowns = hooks.revocationUnknown.load() - unknown;
        std::printf("reached %s: ranges %s, %llu bytes; %d chains checked for revocation, %d not found out\n", host.c_str(),
                    probe->ranges ? "yes" : "no", static_cast<unsigned long long>(probe->total), checked, unknowns);
        // github.com and the storage it sends the download on to: two servers, two chains
        return probe->ranges && probe->total > 0 && checked >= 2 && unknowns == 0 ? 0 : 1;
    }
    if (first == "--https-revoked" && argc >= 3) {
        // portal-update.yml: CAs' own test sites. Before "--", sites whose certificate is revoked: each is refused, or
        // cannot be reached at all (a test site down), and at least one is refused. After it, the same CAs' sites
        // whose certificate is good: each answers.
        detail::Http http{ Options{} };
        bool ok = true, valid = false;
        int refused = 0;
        for (int i = 2; i < argc; ++i) {
            if (std::string_view(argv[i]) == "--") {
                valid = true;
                continue;
            }
            const auto reply = http.get(argv[i], size_t(1) << 20, {});
            const bool isRevoked = !reply && reply.error().detail == "certificate revoked";
            std::printf("%s: %s\n", argv[i],
                        reply ? ("answered " + std::to_string(reply->status)).c_str() : describe(reply.error()).c_str());
            if (valid)
                ok = ok && reply.has_value();
            else {
                refused += isRevoked ? 1 : 0;
                ok = ok && !reply;
            }
        }
        return ok && refused >= 1 ? 0 : 1;
    }
    if (first == "--https-time" && argc >= 5) {
        // portal-update.yml: real https requests made one engine's way (one Http, in order), each timed with the time
        // its revocation checks took; at most `limit` ms in all, and with (1) or without (0) a chain whose revocation
        // could not be found out
        const long long limit = std::atoll(argv[2]);
        const bool expectUnknown = std::string_view(argv[3]) == "1";
        detail::Http http{ Options{} };
        auto& hooks = detail::testHooks();
        const auto start = std::chrono::steady_clock::now();
        bool reached = true;
        for (int i = 4; i < argc; ++i) {
            const int checks = hooks.revocationChecks.load(), unknown = hooks.revocationUnknown.load();
            const int64_t waited = hooks.revocationWaitMs.load();
            const auto began = std::chrono::steady_clock::now();
            const auto reply = http.probe(argv[i], {});
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count();
            const std::string url = argv[i];
            std::printf("%s: %s in %lld ms; %d chains checked, %d not found out, %lld ms checking\n",
                        url.substr(0, url.find('/', 8)).c_str(), reply ? "answered" : describe(reply.error()).c_str(),
                        static_cast<long long>(ms), hooks.revocationChecks.load() - checks, hooks.revocationUnknown.load() - unknown,
                        static_cast<long long>(hooks.revocationWaitMs.load() - waited));
            reached = reached && reply.has_value();
        }
        const auto all = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        const bool unknown = hooks.revocationUnknown.load() > 0;
        std::printf("all in %lld ms (at most %lld); a chain not found out: %s (expected %s)\n", static_cast<long long>(all), limit,
                    unknown ? "yes" : "no", expectUnknown ? "yes" : "no");
        return reached && all <= limit && unknown == expectUnknown ? 0 : 1;
    }
    if (first == "--churn")
        return churnChild();
    if (first.empty() || first == "--list") {
        for (const auto& c : kCases)
            std::printf("%s\n", c.name);
        return first.empty() ? 2 : 0;
    }
    int failed = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string_view name = argv[i];
        const auto found =
            std::find_if(std::begin(kCases), std::end(kCases), [&](const Case& c) { return name == c.name || name == "all"; });
        if (found == std::end(kCases)) {
            std::printf("no case called %.*s\n", static_cast<int>(name.size()), name.data());
            return 2;
        }
        for (const auto& c : kCases) {
            if (name != "all" && name != c.name)
                continue;
            const auto t0 = std::chrono::steady_clock::now();
            try {
                c.run();
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
                std::printf("PASS %s (%lld ms)\n", c.name, static_cast<long long>(ms));
            } catch (const std::exception& e) {
                ++failed;
                std::printf("FAIL %s: %s\n", c.name, e.what());
            }
            std::fflush(stdout);
        }
    }
    return failed ? 1 : 0;
}
