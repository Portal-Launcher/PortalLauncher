// SPDX-License-Identifier: GPL-3.0-only
// apply(): swaps staged files into the install, all or nothing; recover(), which undoes an apply that was cut
// off; and uninstall().
//
// An apply first writes down every move it is about to make (.portal-update/apply.json), then moves each old file
// aside into .portal-update/backup, then moves each new one in, then writes "committed". Each move is a rename on
// the same drive. Whatever happens in between, power included, the journal and the files on disk are enough to
// put every old file back: undoing looks at where each file is, not at how far the apply got.
#include "engine.h"

#include <algorithm>
#include <set>
#include <unordered_map>

namespace portal::update::detail {

namespace {

constexpr auto kPatience = std::chrono::milliseconds(2000);  // for a file a virus scanner holds for a moment
constexpr auto kUndoPatience = std::chrono::milliseconds(5000);

enum class Kind { Put, Remove, State };

struct Op {
    std::string path;
    Kind kind = Kind::Put;
    bool old = false;   ///< there was a file at this path before
    uint64_t size = 0;  ///< the new file's, for Put and State: how undo tells it from any other
    std::string sha;    ///< lowercase hex
};

struct Journal {
    std::string staging;  ///< the staging folder's name in .portal-update: the same whatever the install's path is spelt as
    bool committed = false;
    std::vector<Op> ops;
    std::vector<std::string> dirs;  ///< folders the apply made, outermost first
};

bool present(const fs::path& path)
{
    return GetFileAttributesW(win::longPath(path).c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool isFile(const fs::path& path)
{
    const DWORD a = GetFileAttributesW(win::longPath(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool isDirectory(const fs::path& path)
{
    const DWORD a = GetFileAttributesW(win::longPath(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/// A file move that goes through no link or junction inside the install, on either side: an installer running as
/// administrator would otherwise reach wherever a link someone else left in the folder points. Makes the folders
/// `to` needs first. Returns 0 or the Windows error; ERROR_STOPPED_ON_SYMLINK for a link.
DWORD safeMove(const EngineState& s, const fs::path& from, const fs::path& to, std::chrono::milliseconds patience, bool replace = false)
{
    if (!win::linkOnWay(s.installDir, from).empty() || !win::linkOnWay(s.installDir, to).empty())
        return ERROR_STOPPED_ON_SYMLINK;
    if (const DWORD e = win::makeDirs(to.parent_path()))
        return e;
    return win::moveFile(from, to, replace, patience);
}

/// Whether the file at `path` is the new one an op put there, by its size and sha256.
bool isNew(const fs::path& path, const Op& op)
{
    Digest want{};
    if (!fromHex(op.sha, want))
        return false;
    const FileHash h = hashFile(path, false);
    return h.ok && h.size == op.size && h.sha == want;
}

bool isProgram(std::string_view path)
{
    if (path.size() < 4)
        return false;
    std::string end(path.substr(path.size() - 4));
    for (char& c : end)
        c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return end == ".exe";
}

/// The test hooks' "the power went": ends the process when the test asks for that, else returns as if it had.
std::unexpected<Error> stoppedDead()
{
    if (testHooks().kill.load())
        TerminateProcess(GetCurrentProcess(), 77);
    return failure(codes::internal, "test: stopped dead", false, "crash hook");
}

std::string journalText(const Journal& j)
{
    using json::Value;
    Value doc = Value::newObject();
    doc.set("schema", Value::of(kSchema));
    doc.set("state", Value::of(j.committed ? "committed" : "applying"));
    doc.set("staging", Value::of(j.staging));
    Value& ops = doc.set("ops", Value::newArray());
    for (const auto& op : j.ops) {
        Value& o = ops.push(Value::newObject());
        o.set("path", Value::of(op.path));
        o.set("kind", Value::of(op.kind == Kind::Put ? "put" : op.kind == Kind::Remove ? "remove" : "state"));
        o.set("old", Value::of(op.old));
        if (op.kind != Kind::Remove) {
            o.set("size", Value::of(op.size));
            o.set("sha256", Value::of(op.sha));
        }
    }
    Value& dirs = doc.set("dirs", Value::newArray());
    for (const auto& d : j.dirs)
        dirs.push(Value::of(d));
    return json::write(doc) + "\n";
}

std::optional<Journal> parseJournal(std::string_view text)
{
    const auto doc = json::parse(text, nullptr, json::kManifestValues);
    if (!doc || !doc->isObject() || doc->u64("schema") != uint64_t(kSchema))
        return std::nullopt;
    Journal j;
    const auto state = doc->str("state");
    j.committed = state == "committed";
    if (!j.committed && state != "applying")
        return std::nullopt;
    j.staging = std::string(doc->str("staging").value_or(""));
    const json::Value* ops = doc->find("ops");
    const json::Value* dirs = doc->find("dirs");
    if (!stagingNameOk(j.staging) || !ops || !ops->isArray() || !dirs || !dirs->isArray())
        return std::nullopt;
    for (const auto& o : ops->array) {
        Op op;
        op.path = std::string(o.str("path").value_or(""));
        const auto kind = o.str("kind");
        op.kind = kind == "put" ? Kind::Put : kind == "remove" ? Kind::Remove : Kind::State;
        if (kind != "put" && kind != "remove" && kind != "state")
            return std::nullopt;
        op.old = o.flag("old").value_or(false);
        if (op.kind != Kind::Remove) {
            // what the new file is: without it undo could not tell the new file from the old one
            Digest d{};
            const auto size = o.u64("size");
            op.sha = std::string(o.str("sha256").value_or(""));
            if (!size || !fromHex(op.sha, d))
                return std::nullopt;
            op.size = *size;
        }
        // the state op is the one path a manifest may not name; everything else passes the manifest rules
        if (op.kind == Kind::State ? op.path != kStateFile : !unsafeReason(op.path).empty())
            return std::nullopt;
        j.ops.push_back(std::move(op));
    }
    for (const auto& d : dirs->array) {
        if (!d.isString() || !unsafeReason(d.string).empty())
            return std::nullopt;
        j.dirs.push_back(d.string);
    }
    return j;
}

}  // namespace

std::vector<std::string> journalPaths(const EngineState& s)
{
    std::vector<std::string> paths;
    fs::path failed = s.journalPath();
    failed += L".failed";
    for (const fs::path& path : { s.journalPath(), failed }) {
        std::string text;
        if (!win::readFile(path, text, uint64_t(64) << 20))
            continue;
        const auto j = parseJournal(text);
        if (!j)
            continue;
        for (const auto& op : j->ops) {
            if (op.kind != Kind::State)
                paths.push_back(op.path);
        }
        for (const auto& d : j->dirs)
            paths.push_back(d + "/");
    }
    return paths;
}

namespace {

fs::path freshPath(const fs::path& staging, const Op& op)
{
    return op.kind == Kind::State ? staging / std::string(kStateFile) : stagedFile(staging, op.path);
}

/// Puts every old file back, from wherever each one is now. Safe to run any number of times. `stagingHeld`: the
/// caller holds the staging folder's lock, else undo takes it to move files back in.
std::expected<void, Error> undo(EngineState& s, const Journal& j, bool stagingHeld = false)
{
    const fs::path staging = s.workDir() / win::widen(j.staging);
    const fs::path backup = s.backupDir();
    int failed = 0;
    std::string firstFailed;
    const auto note = [&](const std::string& path) {
        if (failed++ == 0)
            firstFailed = path;
    };
    const auto livePath = [&](const Op& op) {
        return op.kind == Kind::State ? s.installDir / std::string(kStateFile) : under(s.installDir, op.path);
    };
    const auto asidePath = [&](const Op& op) { return op.kind == Kind::State ? backup / std::string(kStateFile) : under(backup, op.path); };
    // the tests' "the power went", part way through putting things back
    const int crashAt = testHooks().crashAfterUndoMoves.load();
    int moved = 0;
    const auto crashed = [&] { return crashAt >= 0 && moved >= crashAt; };
    // 1. every new file that went in back out. A new file is told by its size and sha256 from the journal, never by
    //    what the staging folder holds: that may have been discarded, or downloaded into again, since.
    // into a staging folder no other engine is downloading into: one that is gets nothing moved under it
    win::LockFile hold;
    const bool keepStaged = present(staging / "stage.json") &&
                            (stagingHeld || (isDirectory(staging) && hold.acquire(staging / "lock") != ERROR_SHARING_VIOLATION));
    for (auto it = j.ops.rbegin(); it != j.ops.rend(); ++it) {
        if (it->kind == Kind::Remove)
            continue;
        const fs::path live = livePath(*it);
        if (!isFile(live) || (it->old && !present(asidePath(*it))))
            continue;  // nothing there, or the old file never went aside: it is the one there
        if (!isNew(live, *it))
            continue;
        if (crashed())
            return stoppedDead();
        ++moved;
        // back into the staging folder, ready for the next try; or gone, when that staging was discarded
        DWORD e = ERROR_STOPPED_ON_SYMLINK;
        if (keepStaged)
            e = safeMove(s, live, freshPath(staging, *it), kUndoPatience, true);
        else if (win::linkOnWay(s.installDir, live).empty())
            e = win::deleteFile(live);
        if (e)
            note(it->path);
    }
    // 2. the folders the apply made, deepest first, so a file can take a folder's name back
    for (auto it = j.dirs.rbegin(); it != j.dirs.rend(); ++it)
        RemoveDirectoryW(win::longPath(under(s.installDir, *it)).c_str());
    // 3. every old file back where it was, in a folder made again if the apply took it away
    for (auto it = j.ops.rbegin(); it != j.ops.rend(); ++it) {
        if (!it->old)
            continue;
        const fs::path live = livePath(*it), aside = asidePath(*it);
        if (!present(aside))
            continue;
        if (crashed())
            return stoppedDead();
        ++moved;
        if (present(live) || safeMove(s, aside, live, kUndoPatience))
            note(it->path);  // something else is where it goes: the old file stays aside, for a repair to sort out
    }
    if (failed) {
        // the journal and the backups stay, so the next engine tries again
        return failure(codes::rollbackFailed,
                       "The update failed and some of Portal's files could not be put back. Repair Portal to fix it.", true,
                       std::to_string(failed) + " files, first " + firstFailed);
    }
    win::deleteTree(backup);
    win::deleteFile(s.journalPath());
    return {};
}

/// Whether two staging folder names are the same, as Windows compares names.
bool sameName(std::string_view a, std::string_view b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
               return lower(x) == lower(y);
           });
}

/// After "committed": the old files and the staging folder go; the staging folder only while no other engine is
/// downloading into it again. `stagingHeld`: the caller holds its lock.
void cleanUp(EngineState& s, const Journal& j, bool stagingHeld = false)
{
    win::deleteTree(s.backupDir());
    for (const auto& op : j.ops) {
        if (op.kind == Kind::Remove)
            win::pruneEmptyDirs(under(s.installDir, op.path).parent_path(), s.installDir);
    }
    const fs::path staging = s.workDir() / win::widen(j.staging);
    {
        win::LockFile hold;
        if (win::linkOnWay(s.installDir, staging / "stage.json").empty() &&
            (stagingHeld || (isDirectory(staging) && hold.acquire(staging / "lock") != ERROR_SHARING_VIOLATION)))
            clearStaging(staging);
    }
    RemoveDirectoryW(win::longPath(staging).c_str());  // a link there goes as a link
    fs::path failed = s.journalPath();
    failed += L".failed";
    win::deleteFile(failed);  // an undo that could not finish, now put right
    win::deleteFile(s.journalPath());
}

}  // namespace

std::expected<void, Error> recover(EngineState& s, bool force, std::string_view held)
{
    std::string text;
    if (!win::readFile(s.journalPath(), text, uint64_t(64) << 20))
        return {};
    const auto journal = parseJournal(text);
    if (!journal) {
        // Not one this engine wrote whole (the disk let it down): nothing says what to put back. A repair, which
        // puts every file right, keeps it aside for a person to look at; anything else stops here.
        if (!force)
            return failure(codes::rollbackFailed, "An update of Portal was cut off and cannot be undone. Repair Portal to fix it.", true,
                           "journal unreadable");
        fs::path aside = s.journalPath();
        aside += L".unreadable";
        win::moveFile(s.journalPath(), aside, true, kPatience);
        return {};
    }
    const bool mine = !held.empty() && sameName(held, journal->staging);
    if (journal->committed) {
        cleanUp(s, *journal, mine);
        return {};
    }
    auto undone = undo(s, *journal, mine);
    if (!undone && force) {
        // a repair fetches every file that is not right, so it can start from wherever the undo got to
        fs::path aside = s.journalPath();
        aside += L".failed";
        if (!win::moveFile(s.journalPath(), aside, true, kPatience))
            return {};
    }
    return undone;
}

std::expected<void, Error> waitForExit(EngineState& s, Reporter& report, std::stop_token stop)
{
    auto pids = win::processesIn(s.installDir);
    if (pids.empty())
        return {};
    const auto start = std::chrono::steady_clock::now();
    const auto limit = s.options.waitForExit;
    const auto total = static_cast<uint64_t>(limit.count());
    while (!pids.empty()) {
        const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
        report(Phase::Waiting, std::min<uint64_t>(static_cast<uint64_t>(waited.count()), total), total);
        if (stop.stop_requested())
            return failure(codes::cancelled, "Stopped. Nothing was changed.");
        if (waited >= limit)
            return failure(codes::running, "Portal is still open. Close it, then try again.", true);
        std::vector<win::Handle> handles;
        std::vector<HANDLE> raw;
        for (const DWORD pid : pids) {
            win::Handle h(OpenProcess(SYNCHRONIZE, FALSE, pid));
            if (h && raw.size() < MAXIMUM_WAIT_OBJECTS) {
                raw.push_back(h.get());
                handles.push_back(std::move(h));
            }
        }
        if (raw.empty())
            Sleep(100);
        else
            WaitForMultipleObjects(static_cast<DWORD>(raw.size()), raw.data(), FALSE, 100);
        pids = win::processesIn(s.installDir);
    }
    return {};
}

std::expected<void, Error> applyStaged(EngineState& s, const fs::path& staging, Reporter& report, std::stop_token stop)
{
    report(Phase::Verifying, 0, 0, 0, {}, true);
    if (auto guarded = guardFolder(s); !guarded)
        return guarded;
    if (auto checked = checkStaging(s, staging); !checked)
        return checked;
    if (!present(staging) && !present(s.journalPath())) {
        // a staging folder goes once its apply is done: applying it again finds its version in
        const auto state = readInstallState(s.installDir);
        if (state && state->manifest.version == stagingName(staging)) {
            report(Phase::Done, 1, 1, 0, {}, true);
            return {};
        }
    }
    if (!isDirectory(staging) || !win::linkOnWay(s.installDir, staging / "stage.json").empty())
        return failure(codes::stagingBad, "The update has not finished downloading.", true, "no staging folder");
    // a stage() into the same folder must not change it under the apply
    win::LockFile stagingLock;
    if (stagingLock.acquire(staging / "lock") == ERROR_SHARING_VIOLATION)
        return failure(codes::busy, "That update is still downloading.", true);
    Error why;
    auto file = readStageFile(staging, &why);
    if (!file || !file->complete)
        return failure(codes::stagingBad, "The update has not finished downloading.", true, why.detail);
    const PlanData& plan = file->plan;
    if (!sameFolder(fs::path(win::widen(plan.installDir)), s.installDir))
        return failure(codes::stagingBad, "That update was downloaded for Portal in another folder.", false, "install folder");
    const Manifest& target = file->resolved ? *file->resolved : plan.target;
    if (target.legacy || std::any_of(target.files.begin(), target.files.end(), [](const FileEntry& f) { return !f.hasSha; }))
        return failure(codes::stagingBad, "The update has not finished downloading.", true, "unchecked files");
    {
        // and the folders of what goes in and comes out
        std::vector<std::string> paths = plan.remove;
        for (const auto& f : target.files)
            paths.push_back(f.path);
        if (auto guarded = guardFolder(s, paths); !guarded)
            return guarded;
    }

    if (const DWORD e = win::makeDirs(s.installDir))
        return diskFailure(e, {}, "make the folder for");
    win::LockFile lock;
    if (auto locked = lockInstall(s, lock); !locked)
        return locked;
    if (!lock.held())
        return failure(codes::denied, "Portal cannot change the files in its folder. Run the installer to put that right.", false,
                       "no lock");
    if (auto recovered = recover(s, false, stagingName(staging)); !recovered)
        return recovered;
    if (!present(staging / "stage.json")) {
        // an apply of this very staging committed and was cut off before its clean-up, which recovery just did
        const auto now = readInstallState(s.installDir);
        stagingLock.release();
        RemoveDirectoryW(win::longPath(staging).c_str());
        if (now && now->manifest.version == target.version) {
            report(Phase::Done, 1, 1, 0, {}, true);
            return {};
        }
        return failure(codes::stagingBad, "The update has not finished downloading.", true, "gone after recovery");
    }

    // nothing goes in or comes out through a link inside the install
    {
        const auto refuse = [&](const fs::path& link) {
            return failure(codes::diskWrite,
                           "A folder inside Portal's folder points somewhere else, so nothing was changed. Remove it and try again.", false,
                           "a link: " + win::narrow(link.lexically_relative(s.installDir).generic_wstring()));
        };
        for (const uint32_t i : plan.fetch) {
            if (const fs::path link = win::linkOnWay(s.installDir, under(s.installDir, target.files[i].path)); !link.empty())
                return refuse(link);
        }
        for (const auto& path : plan.remove) {
            if (const fs::path link = win::linkOnWay(s.installDir, under(s.installDir, path)); !link.empty())
                return refuse(link);
        }
        if (const fs::path link = win::linkOnWay(s.installDir, s.backupDir() / "x"); !link.empty())
            return refuse(link);
    }

    // the install must still be the one the plan was made from
    const auto state = readInstallState(s.installDir);
    const std::string now = state ? state->manifest.version : exeVersion(s.installDir);
    // An empty `from` is a plan of a folder with nothing of Portal's in it, which must still hold nothing: another
    // installer may have put a version in since
    if (now != plan.from)
        return failure(codes::stagingBad, "Portal changed since this update was downloaded. It will be downloaded again.", true,
                       "installed " + (now.empty() ? std::string("nothing") : now) + ", planned from " +
                           (plan.from.empty() ? std::string("nothing") : plan.from));

    // every staged file once more, against its sha256: nothing goes in unchecked
    uint64_t totalBytes = 0;
    for (const uint32_t i : plan.fetch)
        totalBytes += target.files[i].size;
    // And each flushed once checked: on the disk before "committed" says they are in, so a power cut after it
    // finds these bytes. Sixteen files at a time, so the drive can write them in the order that suits it and one
    // file's wait overlaps the next one's hashing; one at a time on a spinning disk, whose head would thrash.
    std::vector<FileHash> hashes(plan.fetch.size());
    std::vector<DWORD> flushed(plan.fetch.size(), 0);
    std::atomic<uint64_t> hashed{ 0 };
    parallel(
        plan.fetch.size(), hashThreads(staging) == 1 ? 1u : 16u, false,
        [&](size_t k) {
            if (stop.stop_requested())
                return;
            const fs::path path = stagedFile(staging, target.files[plan.fetch[k]].path);
            hashes[k] = hashFile(path, false, &hashed);
            if (hashes[k].ok)
                flushed[k] = win::flushFile(path);
        },
        [&] { report(Phase::Verifying, hashed.load(), totalBytes); });
    if (stop.stop_requested())
        return failure(codes::cancelled, "Stopped. Nothing was changed.");
    for (size_t k = 0; k < plan.fetch.size(); ++k) {
        if (flushed[k])
            return diskFailure(flushed[k], target.files[plan.fetch[k]].path, "write");
    }
    std::vector<std::string> damaged;
    for (size_t k = 0; k < plan.fetch.size(); ++k) {
        const auto& f = target.files[plan.fetch[k]];
        // one that is there but cannot be opened or read (a scanner holds it) is not damaged: say what it is
        const DWORD e = hashes[k].ok ? 0 : hashes[k].error;
        if (e && e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND && e != ERROR_DIRECTORY)
            return diskFailure(e, f.path, "read");
        if (!hashes[k].ok || hashes[k].size != f.size || hashes[k].sha != f.sha)
            damaged.push_back(f.path);
    }
    if (!damaged.empty()) {
        // a scanner took a file, or the disk let one down: the next stage() fetches just those again
        reopenStaging(staging, *file, damaged);
        return failure(codes::stagingBad, "The downloaded update is damaged. It will be downloaded again.", true,
                       std::to_string(damaged.size()) + " files, first " + damaged.front());
    }
    // A file kept as it is must be the one the plan checked: the same size and the same time it was last written. A
    // time that alone moved is hashed again, and the file is still kept when it is the target's: on FAT32 and exFAT,
    // which keep local time, a change to or from daylight saving moves every file's time by an hour.
    std::vector<IndexEntry> kept = plan.keep;
    std::unordered_map<std::string, const FileEntry*> targetByKey;
    for (auto& keep : kept) {
        uint64_t size = 0, time = 0;
        const fs::path path = under(s.installDir, keep.path);
        const auto changed = [&] {
            return failure(codes::stagingBad, "Portal changed since this update was downloaded. It will be downloaded again.", true,
                           keep.path);
        };
        if (!win::stat(path, size, time) || size != keep.size)
            return changed();
        if (time == keep.mtime)
            continue;
        if (targetByKey.empty()) {
            for (const auto& f : target.files)
                targetByKey.emplace(f.key, &f);
        }
        const auto wanted = targetByKey.find(pathKey(keep.path));
        if (wanted == targetByKey.end() || stop.stop_requested())
            return stop.stop_requested() ? failure(codes::cancelled, "Stopped. Nothing was changed.") : changed();
        const FileHash again = hashFile(path, false);
        if (!again.ok || again.size != wanted->second->size || again.sha != wanted->second->sha)
            return changed();
        keep.mtime = again.mtime;  // so the next plan knows it by its time again
    }
    report(Phase::Verifying, totalBytes, totalBytes, 0, {}, true);

    // Nothing of Portal may start while its files are swapped: each of its programs, old and new, is held open
    // without read sharing, which Windows needs to run one. One that starts in between is waited for again.
    std::vector<win::Handle> held;
    for (int attempt = 0;; ++attempt) {
        if (auto waited = waitForExit(s, report, stop); !waited)
            return waited;
        const auto hold = [&](const fs::path& path) {
            win::Handle h(CreateFileW(win::longPath(path).c_str(), GENERIC_READ, FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
            if (h)
                held.push_back(std::move(h));  // one another program holds is left as it is: best effort
        };
        for (const auto& f : target.files) {
            if (isProgram(f.path))
                hold(under(s.installDir, f.path));
        }
        for (const uint32_t i : plan.fetch) {
            if (isProgram(target.files[i].path))
                hold(stagedFile(staging, target.files[i].path));
        }
        for (const auto& path : plan.remove) {
            if (isProgram(path))
                hold(under(s.installDir, path));
        }
        if (win::processesIn(s.installDir).empty())
            break;
        held.clear();
        if (attempt == 2)
            return failure(codes::running, "Portal is still open. Close it, then try again.", true, "started again");
    }
    if (const auto hook = testHooks().afterHold.load())
        hook(s.installDir);
    if (stop.stop_requested())
        return failure(codes::cancelled, "Stopped. Nothing was changed.");

    // what portal-install.json will say: the target, with each file as it is on disk after the swap
    InstallState next;
    next.manifest = target;
    next.manifest.legacy = false;
    next.installedAt = win::utcNow();
    next.by = s.options.by;
    next.channel = s.options.channel;
    next.index = kept;
    for (size_t k = 0; k < plan.fetch.size(); ++k)
        next.index.push_back({ target.files[plan.fetch[k]].path, hashes[k].size, hashes[k].mtime });
    const std::string nextText = installStateJson(next);
    if (const DWORD e = win::writeFileAtomic(staging / std::string(kStateFile), nextText))
        return diskFailure(e, kStateFile, "write");

    // the moves, written down before the first one
    Journal journal;
    journal.staging = stagingName(staging);
    std::set<std::string> dirs;
    for (const uint32_t i : plan.fetch) {
        const auto& path = target.files[i].path;
        journal.ops.push_back({ path, Kind::Put, isFile(under(s.installDir, path)), target.files[i].size, toHex(target.files[i].sha) });
        for (size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', slash + 1)) {
            const std::string dir = path.substr(0, slash);
            if (!dirs.contains(dir) && !isDirectory(under(s.installDir, dir)))
                dirs.insert(dir);
        }
    }
    for (const auto& path : plan.remove) {
        if (isFile(under(s.installDir, path)))
            journal.ops.push_back({ path, Kind::Remove, true, 0, {} });
    }
    journal.ops.push_back({ std::string(kStateFile), Kind::State, isFile(s.installDir / std::string(kStateFile)), nextText.size(),
                            toHex(sha256(nextText.data(), nextText.size())) });
    journal.dirs.assign(dirs.begin(), dirs.end());
    std::sort(journal.dirs.begin(), journal.dirs.end(), [](const std::string& a, const std::string& b) {
        return std::count(a.begin(), a.end(), '/') < std::count(b.begin(), b.end(), '/');
    });
    // what an earlier apply left aside must be gone first: a file of it still there would look like this apply's
    if (!win::deleteTree(s.backupDir()) && present(s.backupDir()))
        return failure(codes::locked, "Another program is using one of Portal's files. Close it and try again.", true, "backup");
    if (const DWORD e = win::writeFileAtomic(s.journalPath(), journalText(journal)))
        return diskFailure(e, "apply.json", "write");

    const size_t moves = journal.ops.size() + static_cast<size_t>(std::count_if(journal.ops.begin(), journal.ops.end(), [](const Op& op) {
                             return op.old && op.kind != Kind::Remove;
                         }));
    size_t moved = 0;
    const int crashAt = testHooks().crashAfterMoves.load();
    const auto crashed = [&] { return crashAt >= 0 && moved >= static_cast<size_t>(crashAt); };
    std::optional<std::pair<DWORD, std::string>> broke;

    // 1. every old file aside: a file another program holds stops the apply here, before anything new is in
    for (const auto& op : journal.ops) {
        if (!op.old)
            continue;
        if (crashed())
            return stoppedDead();
        const fs::path live = op.kind == Kind::State ? s.installDir / std::string(kStateFile) : under(s.installDir, op.path);
        const fs::path aside = op.kind == Kind::State ? s.backupDir() / std::string(kStateFile) : under(s.backupDir(), op.path);
        if (const DWORD e = safeMove(s, live, aside, kPatience)) {
            broke.emplace(e, op.path);
            break;
        }
        report(Phase::Applying, ++moved, moves, 0, op.path);
    }
    // 2. every new file in
    if (!broke) {
        for (const auto& dir : journal.dirs) {
            // a file of the old version where the new one has a folder is aside by now
            const fs::path made = under(s.installDir, dir);
            DWORD e = win::linkOnWay(s.installDir, made / "x").empty() ? win::makeDirs(made) : DWORD(ERROR_STOPPED_ON_SYMLINK);
            if (e) {
                broke.emplace(e, dir);
                break;
            }
        }
    }
    if (!broke) {
        for (const auto& op : journal.ops) {
            if (op.kind == Kind::Remove)
                continue;
            if (crashed())
                return stoppedDead();
            const fs::path live = op.kind == Kind::State ? s.installDir / std::string(kStateFile) : under(s.installDir, op.path);
            // a folder of the old version where the new one has a file: empty now that its files are aside
            if (isDirectory(live) && !RemoveDirectoryW(win::longPath(live).c_str())) {
                broke.emplace(ERROR_DIR_NOT_EMPTY, op.path);
                break;
            }
            if (const DWORD e = safeMove(s, freshPath(staging, op), live, kPatience)) {
                broke.emplace(e, op.path);
                break;
            }
            report(Phase::Applying, ++moved, moves, 0, op.path);
        }
    }
    if (broke) {
        held.clear();  // undo reads the new programs to know them
        const auto undone = undo(s, journal, true);
        if (!undone)
            return undone;
        const DWORD e = broke->first;
        const std::string detail = win::describe(e) + ": " + broke->second;
        if (win::isLockError(e))
            return failure(codes::locked, "Another program is using one of Portal's files, so nothing was changed. Close it and try again.",
                           true, detail);
        if (e == ERROR_DISK_FULL || e == ERROR_HANDLE_DISK_FULL)
            return failure(codes::diskFull, "There is not enough free space on the drive, so nothing was changed.", true, detail);
        if (e == ERROR_STOPPED_ON_SYMLINK)
            return failure(codes::diskWrite,
                           "A folder inside Portal's folder points somewhere else, so nothing was changed. Remove it and try again.", false,
                           detail);
        if (e == ERROR_DIR_NOT_EMPTY)
            return failure(codes::diskWrite,
                           "This version puts a file where a folder with your own files in it is, so nothing was changed. Move that "
                           "folder and try again.",
                           false, detail);
        return failure(codes::rolledBack, "The update could not be put in place, so nothing was changed.", true, detail);
    }

    // 3. committed: from here the new version stays, whatever happens
    journal.committed = true;
    if (const DWORD e = win::writeFileAtomic(s.journalPath(), journalText(journal))) {
        journal.committed = false;
        held.clear();
        if (auto undone = undo(s, journal, true); !undone)
            return undone;
        return diskFailure(e, "apply.json", "write");
    }
    if (testHooks().crashAfterCommit.load())
        return stoppedDead();
    held.clear();
    cleanUp(s, journal, true);
    stagingLock.release();
    RemoveDirectoryW(win::longPath(staging).c_str());
    report(Phase::Done, moves, moves, 0, {}, true);
    return {};
}

std::expected<void, Error> removeInstall(EngineState& s, Reporter& report, std::stop_token stop)
{
    if (!present(s.installDir))
        return failure(codes::installMissing, "Portal is not installed in that folder.", false);
    if (auto guarded = guardFolder(s); !guarded)
        return guarded;
    win::LockFile lock;
    if (auto locked = lockInstall(s, lock); !locked)
        return locked;
    if (!lock.held())
        return failure(codes::denied, "Portal cannot change the files in its folder. Run the installer to put that right.", false,
                       "no lock");
    // everything goes, so an undo that cannot finish does not stop it: what it left aside goes with the rest
    if (auto recovered = recover(s, true); !recovered && recovered.error().code != codes::rollbackFailed)
        return recovered;
    if (auto waited = waitForExit(s, report, stop); !waited)
        return waited;

    std::vector<std::string> files;
    {
        // an apply whose undo could not finish: the files it put in go too
        fs::path failedJournal = s.journalPath();
        failedJournal += L".failed";
        std::string text;
        if (win::readFile(failedJournal, text, uint64_t(64) << 20)) {
            if (const auto journal = parseJournal(text)) {
                for (const auto& op : journal->ops) {
                    if (op.kind == Kind::Put)
                        files.push_back(op.path);
                }
            }
        }
    }
    const auto state = readInstallState(s.installDir);
    if (state) {
        for (const auto& f : state->manifest.files)
            files.push_back(f.path);
    } else {
        std::string list;
        if (!win::readFile(s.installDir / std::string(kLegacyList), list, uint64_t(16) << 20))
            return failure(codes::installMissing, "Portal's list of its own files is missing, so nothing was removed.", false);
        for (auto& path : parseLegacyList(list))
            files.push_back(std::move(path));
        files.emplace_back(kLegacyList);
    }
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());
    size_t done = 0, locked = 0, failed = 0;
    std::string first;
    std::set<fs::path> linked;
    for (const auto& path : files) {
        if (stop.stop_requested())
            return failure(codes::cancelled, "Stopped. Some of Portal's files are still there: remove it again to finish.", false);
        const fs::path live = under(s.installDir, path);
        // what a link points to is not Portal's to remove: the link itself goes, below
        if (fs::path link = win::linkOnWay(s.installDir, live); !link.empty()) {
            linked.insert(std::move(link));
            report(Phase::Applying, ++done, files.size(), 0, path);
            continue;
        }
        if (const DWORD e = win::deleteFile(live)) {
            ++(win::isLockError(e) ? locked : failed);
            if (first.empty())
                first = win::describe(e) + ": " + path;
        } else {
            win::pruneEmptyDirs(live.parent_path(), s.installDir);
        }
        report(Phase::Applying, ++done, files.size(), 0, path);
    }
    for (auto it = linked.rbegin(); it != linked.rend(); ++it) {
        // removing a link or a junction removes only the link
        const fs::path& link = *it;
        if (RemoveDirectoryW(win::longPath(link).c_str()) || DeleteFileW(win::longPath(link).c_str()))
            win::pruneEmptyDirs(link.parent_path(), s.installDir);
    }
    if (locked || failed) {
        // portal-install.json stays, so removing again knows what is left
        if (locked)
            return failure(codes::locked, "Another program is using some of Portal's files. Close it and remove Portal again.", true,
                           first);
        return failure(codes::diskWrite, "Some of Portal's files could not be removed.", true, first);
    }
    win::deleteFile(s.installDir / std::string(kStateFile));
    // and the engine's own folder: staged updates, then the lock, which goes when it is let go
    std::error_code ec;
    const bool workIsLink = !win::linkOnWay(s.installDir, s.workDir() / "x").empty();
    for (fs::directory_iterator it(s.workDir(), ec), end; !workIsLink && !ec && it != end; it.increment(ec)) {
        if (it->path().filename() == L"lock")
            continue;
        const DWORD attributes = GetFileAttributesW(win::longPath(it->path()).c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && win::isLink(it->path())) {
            // a link goes as a link
            if (!RemoveDirectoryW(win::longPath(it->path()).c_str()))
                DeleteFileW(win::longPath(it->path()).c_str());
        } else if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            // a staging folder another engine is still downloading into is left to it
            win::LockFile staging;
            if (staging.acquire(it->path() / "lock") == ERROR_SHARING_VIOLATION)
                continue;
            win::deleteTree(it->path());
            staging.release();
            RemoveDirectoryW(win::longPath(it->path()).c_str());
        } else {
            win::deleteFile(it->path());
        }
    }
    lock.release();
    RemoveDirectoryW(win::longPath(s.workDir()).c_str());
    report(Phase::Done, done, files.size(), 0, {}, true);
    return {};
}

}  // namespace portal::update::detail
