// SPDX-License-Identifier: GPL-3.0-only
// stage(): fetches the changed files of a plan and checks them, into a staging folder. Nothing in the install
// changes here.
//
// The zip's bytes are fetched in pieces of at most 4 MiB, several at once, each written where it belongs in a
// sparse copy of the zip (archive.part). A file is unpacked and checked against its sha256 the moment its last
// piece lands, while the rest are still coming. What has landed is written down (chunks) and what is checked too
// (verified), so a stop, a crash or a lost line loses at most the pieces in flight.
#include "engine.h"

#include <winioctl.h>
#include <zlib.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <deque>

namespace portal::update::detail {

namespace {

constexpr uint64_t kPiece = uint64_t(4) << 20;
constexpr size_t kOut = size_t(1) << 20;  // what is unpacked and written at a time
// A line that drops (Wi-Fi out of range, a laptop lid shut and opened, a router restarting) is waited for, a
// little longer each time, for about two minutes of waiting since the last byte came: the installer is never
// rebuilt, so this has to cover lines no one has met yet. A drop after bytes came starts the count again.
constexpr auto kRetryBudget = std::chrono::milliseconds(120000);
// A server that answers, but with a passing failure (a 5xx, a 429): a few tries over about eight seconds, as the
// line is fine and waiting longer than that is the caller's to decide.
constexpr auto kServerBudget = std::chrono::milliseconds(8000);
constexpr auto kFirstWait = std::chrono::milliseconds(500);
constexpr auto kLongestWait = std::chrono::milliseconds(15000);
constexpr uint64_t kHashStep = uint64_t(64) << 20;  // what is prefetched and hashed at a time

struct Piece {
    uint64_t start = 0, end = 0;
    uint64_t from = 0;  ///< the first byte not landed yet: a piece cut off part way carries on from there
    bool done = false;
    std::vector<uint32_t> jobs;  ///< the files it holds bytes of
};

struct Job {
    uint32_t file = 0;  ///< index into the target manifest
    uint32_t pending = 0;
    bool verified = false;
    bool retried = false;
};

/// A set of byte ranges, from the chunks journal.
class Ranges {
   public:
    void add(uint64_t a, uint64_t b) { m_ranges.push_back({ a, b }); }
    void settle()
    {
        std::sort(m_ranges.begin(), m_ranges.end(), [](const Span& x, const Span& y) { return x.start < y.start; });
        std::vector<Span> merged;
        for (const auto& r : m_ranges) {
            if (!merged.empty() && r.start <= merged.back().end)
                merged.back().end = std::max(merged.back().end, r.end);
            else
                merged.push_back(r);
        }
        m_ranges = std::move(merged);
    }
    bool covers(uint64_t a, uint64_t b) const
    {
        auto it = std::upper_bound(m_ranges.begin(), m_ranges.end(), a, [](uint64_t v, const Span& r) { return v < r.start; });
        if (it == m_ranges.begin())
            return false;
        --it;
        return it->start <= a && b <= it->end;
    }
    /// The end of the landed range that holds `a`, or `a` when none does.
    uint64_t reach(uint64_t a) const
    {
        auto it = std::upper_bound(m_ranges.begin(), m_ranges.end(), a, [](uint64_t v, const Span& r) { return v < r.start; });
        if (it == m_ranges.begin())
            return a;
        --it;
        return it->end > a ? it->end : a;
    }

   private:
    std::vector<Span> m_ranges;
};

class Stager {
   public:
    Stager(EngineState& s, const PlanData& plan, const fs::path& staging, Reporter& report, std::stop_token callerStop)
        : m_s(s), m_plan(plan), m_staging(staging), m_report(report), m_callerStop(callerStop)
    {}

    std::expected<void, Error> run();

   private:
    // the steps of run()
    std::expected<bool, Error> openStaging();
    std::expected<void, Error> openArchive(bool& fresh);
    void loadJournals(bool fresh);
    std::expected<void, Error> checkSpace();
    std::expected<void, Error> needSpace(uint64_t bytes);
    std::expected<void, Error> download();
    std::expected<void, Error> finishLegacy();
    std::expected<void, Error> finish();

    // the workers
    void downloader();
    void wholeStream();
    void extractor();
    bool fetch(uint64_t start, uint64_t end, uint64_t* reached = nullptr);
    bool writeAt(uint64_t at, const uint8_t* data, size_t size);
    void pieceDone(size_t piece);
    void pieceLanded(size_t piece, uint64_t upTo);
    std::expected<Digest, Error> extract(const FileEntry& f, uint32_t* crcOut);
    void fail(Error error);
    bool stopping() const { return m_stop.stop_requested(); }

    EngineState& m_s;
    const PlanData& m_plan;
    fs::path m_staging;
    Reporter& m_report;
    std::stop_token m_callerStop;
    std::stop_source m_stop;
    std::string m_planText;
    win::LockFile m_lock;

    win::Handle m_part, m_mapping, m_chunks, m_verified;
    std::vector<Piece> m_pieces;
    std::vector<Job> m_jobs;
    std::vector<size_t> m_todo;  ///< pieces to fetch
    std::atomic<size_t> m_next{ 0 };
    std::atomic<bool> m_refused{ false };
    bool m_dense = false;                  ///< archive.part is not sparse: it holds the whole zip's space
    std::atomic<bool> m_damaged{ false };  ///< a file did not check out: what chunks says landed is not all good
    std::atomic<uint64_t> m_landed{ 0 };
    std::atomic<int> m_reconnecting{ 0 };  ///< downloaders waiting for the line to come back
    uint64_t m_total = 0, m_before = 0;

    std::mutex m_mutex;  // guards everything below, and the journals
    std::condition_variable m_wake;
    std::deque<uint32_t> m_ready;
    size_t m_jobsLeft = 0, m_piecesLeft = 0;
    unsigned m_downloadersLeft = 0, m_extractorsLeft = 0;
    bool m_closing = false;
    std::optional<Error> m_error;
    std::string m_file;

    std::mutex m_urlMutex;
    std::string m_url;
    uint64_t m_urlGeneration = 0;

    Manifest m_resolved;  ///< a release without a manifest, as unpacked
};

void Stager::fail(Error error)
{
    {
        std::lock_guard guard(m_mutex);
        if (!m_error)
            m_error = std::move(error);
    }
    m_stop.request_stop();
    m_wake.notify_all();
}

std::expected<bool, Error> Stager::openStaging()
{
    unlinkFolder(m_s.workDir());
    unlinkFolder(m_staging);
    const auto denied = [] {
        return failure(codes::denied, "Portal cannot change the files in its folder. Run the installer to put that right.", false,
                       "staging folder");
    };
    if (const DWORD e = win::makeDirs(m_staging))
        return e == ERROR_ACCESS_DENIED ? denied() : diskFailure(e, {}, "make the folder for");
    if (const DWORD e = m_lock.acquire(m_staging / "lock"); e == ERROR_SHARING_VIOLATION)
        return failure(codes::busy, "This update is already downloading.", true);
    else if (e)
        return e == ERROR_ACCESS_DENIED ? denied() : diskFailure(e, {}, "write");
    m_planText = json::write(planJson(m_plan));
    // What was fetched before is kept when it is the same zip, whatever the plan around it: the pieces are bytes
    // of the zip, and a checked file is the file.
    const auto before = readStageFile(m_staging);
    const bool same = before && before->plan.target.version == m_plan.target.version &&
                      before->plan.target.archiveSha256 == m_plan.target.archiveSha256 &&
                      before->plan.target.archiveSize == m_plan.target.archiveSize &&
                      before->plan.target.files.size() == m_plan.target.files.size();
    unlinkFolder(m_staging / "files");
    if (same && before->complete && json::write(planJson(before->plan)) == m_planText) {
        // already done, unless a file went missing since (a virus scanner took it): then just those are fetched again
        const Manifest& target = before->resolved ? *before->resolved : before->plan.target;
        std::vector<std::string> gone;
        for (const uint32_t i : before->plan.fetch) {
            uint64_t size = 0, time = 0;
            if (!win::stat(stagedFile(m_staging, target.files[i].path), size, time) || size != target.files[i].size)
                gone.push_back(target.files[i].path);
        }
        if (gone.empty())
            return true;
        reopenStaging(m_staging, *before, gone);
    }
    // a zip plan() fetched whole, from a server that refuses ranges, is this one: kept, and nothing fetched again
    std::string whole;
    const bool fetchedByPlan = !before && m_plan.target.legacy && win::readFile(m_staging / std::string(kWholeMarker), whole, 128) &&
                               whole == m_plan.target.archiveSha256;
    if (!same && !fetchedByPlan)
        clearStaging(m_staging);
    if (const DWORD e = writeStageFile(m_staging, planJson(m_plan), false, nullptr))
        return diskFailure(e, "stage.json", "write");
    return false;
}

std::expected<void, Error> Stager::openArchive(bool& fresh)
{
    const fs::path path = m_staging / "archive.part";
    m_part = win::Handle(CreateFileW(win::longPath(path).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                                     FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!m_part)
        return diskFailure(GetLastError(), "archive.part", "write");
    LARGE_INTEGER size{};
    GetFileSizeEx(m_part.get(), &size);
    fresh = static_cast<uint64_t>(size.QuadPart) != m_plan.target.archiveSize;
    // sparse: a patch of a few files takes the space of those files, not of the whole zip
    DWORD ignored = 0;
    if (fresh)
        DeviceIoControl(m_part.get(), FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &ignored, nullptr);
    BY_HANDLE_FILE_INFORMATION info{};
    m_dense = !GetFileInformationByHandle(m_part.get(), &info) || !(info.dwFileAttributes & FILE_ATTRIBUTE_SPARSE_FILE);
    if (fresh) {
        if (m_dense) {
            // a drive that cannot (FAT, exFAT): the whole zip's size is taken at once, so that is what must be free
            uint64_t files = 0;
            for (const uint32_t i : m_plan.fetch)
                files += m_plan.target.files[i].size;
            if (auto space = needSpace(m_plan.target.archiveSize + files); !space) {
                m_part.reset();
                win::deleteFile(path);
                return space;
            }
        }
        LARGE_INTEGER end{};
        end.QuadPart = static_cast<LONGLONG>(m_plan.target.archiveSize);
        if (!SetFilePointerEx(m_part.get(), end, nullptr, FILE_BEGIN) || !SetEndOfFile(m_part.get()))
            return diskFailure(GetLastError(), "archive.part", "write");
    }
    m_mapping = win::Handle(CreateFileMappingW(m_part.get(), nullptr, PAGE_READONLY, 0, 0, nullptr));
    if (!m_mapping)
        return diskFailure(GetLastError(), "archive.part", "read");
    return {};
}

void Stager::loadJournals(bool fresh)
{
    const auto& files = m_plan.target.files;
    // checked files: kept when they are still there and the right size
    std::vector<bool> verified(files.size(), false);
    std::string text;
    // a release without a manifest gets every sha256 from the checked zip, so nothing checked before counts
    if (!m_plan.target.legacy && win::readFile(m_staging / "verified", text, uint64_t(16) << 20)) {
        size_t at = 0;
        while (at < text.size()) {
            const size_t newline = text.find('\n', at);
            if (newline == std::string::npos)
                break;  // a line cut off by a crash
            const std::string line = text.substr(at, newline - at);
            at = newline + 1;
            char* end = nullptr;
            const unsigned long long i = std::strtoull(line.c_str(), &end, 10);
            uint64_t size = 0, time = 0;
            if (end && *end == '\0' && i < files.size() && win::stat(stagedFile(m_staging, files[i].path), size, time) &&
                size == files[i].size)
                verified[i] = true;
        }
    }
    // landed pieces: only meaningful for the same archive.part
    Ranges landed;
    if (!fresh && win::readFile(m_staging / "chunks", text, uint64_t(64) << 20)) {
        for (size_t at = 0; at + 16 <= text.size(); at += 16) {
            uint64_t a = 0, b = 0;
            std::memcpy(&a, text.data() + at, 8);
            std::memcpy(&b, text.data() + at + 8, 8);
            if (a < b && b <= m_plan.target.archiveSize)
                landed.add(a, b);
        }
    }
    landed.settle();
    m_chunks = win::Handle(CreateFileW(win::longPath(m_staging / "chunks").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                                       fresh ? CREATE_ALWAYS : OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    m_verified = win::Handle(CreateFileW(win::longPath(m_staging / "verified").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                                         OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));

    // the pieces: every span cut on a 4 MiB grid, so the same bytes are the same pieces from one plan to the next
    for (const auto& span : m_plan.spans) {
        for (uint64_t a = span.start; a < span.end;) {
            const uint64_t b = std::min(span.end, (a / kPiece + 1) * kPiece);
            Piece p;
            p.start = a;
            p.end = b;
            p.done = landed.covers(a, b);
            p.from = p.done ? b : std::min(b, landed.reach(a));
            m_pieces.push_back(std::move(p));
            a = b;
        }
    }
    // the files still to check, and which pieces each waits for
    for (const uint32_t i : m_plan.fetch) {
        if (verified[i])
            continue;
        Job job;
        job.file = i;
        m_jobs.push_back(job);
    }
    size_t first = 0;
    for (uint32_t j = 0; j < m_jobs.size(); ++j) {
        const auto& f = files[m_jobs[j].file];
        if (m_plan.target.legacy || f.csize == 0)
            continue;  // a release without a manifest is unpacked once the whole zip is checked
        const uint64_t a = f.data, b = f.data + f.csize;
        while (first < m_pieces.size() && m_pieces[first].end <= a)
            ++first;
        for (size_t k = first; k < m_pieces.size() && m_pieces[k].start < b; ++k) {
            m_pieces[k].jobs.push_back(j);
            if (!m_pieces[k].done)
                ++m_jobs[j].pending;
        }
    }
    // A piece no file still to check needs is not fetched: after a damaged or missing file, only its own pieces
    // come again. A release without a manifest needs the whole zip, to check it.
    for (size_t k = 0; k < m_pieces.size(); ++k) {
        Piece& p = m_pieces[k];
        if (!m_plan.target.legacy && p.jobs.empty())
            continue;
        m_total += p.end - p.start;
        m_before += p.from - p.start;
        if (!p.done)
            m_todo.push_back(k);
    }
    m_piecesLeft = m_todo.size();
    m_jobsLeft = m_plan.target.legacy ? 0 : m_jobs.size();
    for (uint32_t j = 0; j < m_jobs.size() && !m_plan.target.legacy; ++j) {
        if (m_jobs[j].pending == 0)
            m_ready.push_back(j);
    }
}

std::expected<void, Error> Stager::checkSpace()
{
    uint64_t need = 0;
    if (!m_dense) {  // a zip that is not sparse took all its space when it was made
        for (const size_t k : m_todo)
            need += m_pieces[k].end - m_pieces[k].start;
    }
    for (const auto& job : m_jobs)
        need += m_plan.target.files[job.file].size;
    return needSpace(need);
}

std::expected<void, Error> Stager::needSpace(uint64_t bytes)
{
    const uint64_t need = bytes + (uint64_t(16) << 20);
    const int64_t pretend = testHooks().freeBytes.load();
    const uint64_t free = pretend >= 0 ? static_cast<uint64_t>(pretend) : win::freeBytes(m_staging);
    if (free < need) {
        const auto mb = [](uint64_t b) { return std::to_string((b + (1 << 20) - 1) >> 20); };
        return failure(codes::diskFull,
                       "There is not enough free space on the drive: the update needs " + mb(need) + " MB, and " + mb(free) +
                           " MB is free. Free some up and try again.",
                       true, "need " + mb(need) + " MB, free " + mb(free) + " MB");
    }
    return {};
}

bool Stager::writeAt(uint64_t at, const uint8_t* data, size_t size)
{
    OVERLAPPED where{};
    where.Offset = static_cast<DWORD>(at & 0xFFFFFFFFu);
    where.OffsetHigh = static_cast<DWORD>(at >> 32);
    DWORD wrote = 0;
    if (!WriteFile(m_part.get(), data, static_cast<DWORD>(size), &wrote, &where) || wrote != size) {
        fail(diskFailure(GetLastError(), "archive.part", "write").error());
        return false;
    }
    return true;
}

bool Stager::fetch(uint64_t start, uint64_t end, uint64_t* reached)
{
    uint64_t local = start;
    uint64_t& at = reached ? *reached : local;
    at = start;
    int failures = 0, expiries = 0;
    auto waited = std::chrono::milliseconds(0);
    uint64_t atLastDrop = start;
    const int64_t hook = testHooks().retryBudgetMs.load();
    const auto budget = hook > 0 ? std::chrono::milliseconds(hook) : kRetryBudget;
    // The request failed with `e`. True to try again, after a wait (for the line to come back, when that is what
    // went); false when that is over, and the failure is recorded.
    const auto waitForLine = [&](const Error& e) {
        if (e.code == codes::cancelled)
            return false;
        const bool lineDown = e.code == codes::offline || e.code == codes::timeout;
        if (at > atLastDrop) {
            // bytes came since the last failure: this one is new, and gets its own wait
            failures = 0;
            waited = std::chrono::milliseconds(0);
        }
        atLastDrop = at;
        const auto limit = lineDown ? budget : kServerBudget;
        if (!e.retry || waited >= limit) {
            fail(e);
            return false;
        }
        const auto wait = std::min({ kFirstWait * (1 << std::min(failures, 5)), kLongestWait, limit - waited });
        ++failures;
        waited += wait;
        if (lineDown)
            m_reconnecting.fetch_add(1);
        std::mutex sleeper;
        std::unique_lock lock(sleeper);
        std::condition_variable_any().wait_for(lock, m_stop.get_token(), wait, [] { return false; });
        if (lineDown)
            m_reconnecting.fetch_sub(1);
        return !stopping();
    };
    // the address to fetch from: a probe of the release's own address gives the storage's, signed
    const auto resolve = [&]() -> std::expected<void, Error> {
        const auto probe = m_s.http->probe(m_plan.archiveUrl, m_stop.get_token());
        if (!probe)
            return std::unexpected(probe.error());
        if (probe->total && probe->total != m_plan.target.archiveSize)
            return std::unexpected(Error{ std::string(codes::archiveChanged),
                                          "This version's download changed on the server. Try again later.", true, "size" });
        if (!probe->ranges) {
            m_refused = true;
            return std::unexpected(Error{ std::string(codes::cancelled), {}, false, {} });
        }
        m_url = probe->url;
        ++m_urlGeneration;
        return {};
    };
    // a failure of a probe: a line that went down is waited for, a refusal of ranges ends this fetch, and anything
    // else (the server's answer) is recorded at once
    const auto probeFailed = [&](const Error& e) {
        if (m_refused)
            return false;
        if (e.code == codes::offline || e.code == codes::timeout)
            return waitForLine(e);
        fail(e);
        return false;
    };
    while (at < end) {
        if (stopping())
            return false;
        std::string url;
        uint64_t generation = 0;
        std::optional<Error> probing;
        {
            std::lock_guard guard(m_urlMutex);
            if (m_url.empty()) {
                // every piece had landed before, so nothing has asked for the address yet: a file checked again does
                if (auto resolved = resolve(); !resolved)
                    probing = resolved.error();
            }
            url = m_url;
            generation = m_urlGeneration;
        }
        if (probing) {
            // never waited out under the lock: the other downloaders go on meanwhile
            if (!probeFailed(*probing))
                return false;
            continue;
        }
        bool wroteFailed = false;
        const auto got = m_s.http->range(
            url, at, end, m_plan.target.archiveSize,
            [&](const uint8_t* data, size_t size) {
                if (!writeAt(at, data, size)) {
                    wroteFailed = true;
                    return false;
                }
                at += size;
                m_landed.fetch_add(size, std::memory_order_relaxed);
                return !stopping();
            },
            m_stop.get_token());
        if (wroteFailed || stopping())
            return false;
        if (got) {
            switch (*got) {
                case Http::Outcome::Ok:
                    return true;
                case Http::Outcome::Refused:
                    m_refused = true;
                    return false;
                case Http::Outcome::Changed:
                    fail(Error{ std::string(codes::archiveChanged), "This version's download changed on the server. Try again later.", true,
                                "content range" });
                    return false;
                case Http::Outcome::Expired: {
                    if (++expiries > 3) {
                        fail(Error{ std::string(codes::httpStatus), "The download stopped being available. Try again in a moment.", true,
                                    "expired" });
                        return false;
                    }
                    // the signed address ran out: ask the release address again, once for every thread
                    {
                        std::lock_guard guard(m_urlMutex);
                        if (m_urlGeneration == generation) {
                            if (auto resolved = resolve(); !resolved)
                                probing = resolved.error();
                        }
                    }
                    if (probing && !probeFailed(*probing))
                        return false;
                    continue;
                }
            }
        }
        // the line dropped: wait for it, a little longer each time, then carry on from the byte it stopped at
        if (!waitForLine(got.error()))
            return false;
    }
    return true;
}

void Stager::pieceDone(size_t k)
{
    std::lock_guard guard(m_mutex);
    Piece& p = m_pieces[k];
    if (p.done)
        return;
    p.done = true;
    --m_piecesLeft;
    uint64_t record[2] = { p.start, p.end };
    DWORD wrote = 0;
    if (m_chunks)
        WriteFile(m_chunks.get(), record, sizeof record, &wrote, nullptr);
    for (const uint32_t j : p.jobs) {
        if (m_jobs[j].pending && --m_jobs[j].pending == 0)
            m_ready.push_back(j);
    }
    m_wake.notify_all();
}

void Stager::pieceLanded(size_t k, uint64_t upTo)
{
    // written down, so stopping or a failure does not lose what already came
    std::lock_guard guard(m_mutex);
    Piece& p = m_pieces[k];
    if (p.done || upTo <= p.from)
        return;
    uint64_t record[2] = { p.from, upTo };
    DWORD wrote = 0;
    if (m_chunks)
        WriteFile(m_chunks.get(), record, sizeof record, &wrote, nullptr);
    p.from = upTo;
}

void Stager::downloader()
{
    if (m_s.options.background)
        win::backgroundThread(true);
    for (;;) {
        if (stopping() || m_refused)
            break;
        const size_t t = m_next.fetch_add(1);
        if (t >= m_todo.size())
            break;
        const Piece& p = m_pieces[m_todo[t]];
        if (!p.jobs.empty()) {
            std::lock_guard guard(m_mutex);
            m_file = m_plan.target.files[m_jobs[p.jobs.front()].file].path;
        }
        uint64_t reached = p.from;
        if (!fetch(p.from, p.end, &reached)) {
            pieceLanded(m_todo[t], reached);
            break;
        }
        pieceDone(m_todo[t]);
    }
    std::lock_guard guard(m_mutex);
    --m_downloadersLeft;
    m_wake.notify_all();
}

void Stager::wholeStream()
{
    // A server that sends whole files only: one pass over the zip from its first byte, marking each piece as the
    // stream passes its end. Bytes no piece to fetch holds are written and ignored.
    if (m_s.options.background)
        win::backgroundThread(true);
    uint64_t at = 0;
    size_t k = 0;
    const std::vector<size_t> order = m_todo;  // in the zip's order, as the spans are
    const auto got = m_s.http->whole(
        m_plan.archiveUrl,
        [&](const uint8_t* data, size_t size) {
            if (at + size > m_plan.target.archiveSize) {
                fail(Error{ std::string(codes::archiveChanged), "This version's download changed on the server. Try again later.", true,
                            "longer" });
                return false;
            }
            if (!writeAt(at, data, size))
                return false;
            at += size;
            while (k < order.size() && m_pieces[order[k]].end <= at) {
                if (!m_pieces[order[k]].done) {
                    m_landed.fetch_add(m_pieces[order[k]].end - m_pieces[order[k]].from, std::memory_order_relaxed);
                    pieceDone(order[k]);
                }
                ++k;
            }
            return !stopping();
        },
        m_stop.get_token());
    if (!got && got.error().code != codes::cancelled)
        fail(got.error());
    else if (got && *got != m_plan.target.archiveSize)
        fail(Error{ std::string(codes::archiveChanged), "This version's download changed on the server. Try again later.", true,
                    "shorter" });
    std::lock_guard guard(m_mutex);
    --m_downloadersLeft;
    m_wake.notify_all();
}

std::expected<Digest, Error> Stager::extract(const FileEntry& f, uint32_t* crcOut)
{
    const fs::path out = stagedFile(m_staging, f.path);
    fs::path temporary = out;
    temporary += win::kTempSuffix;
    if (!win::linkOnWay(m_staging, out).empty())
        return failure(codes::diskWrite, "A folder inside Portal's folder points somewhere else. Remove it and try again.", false,
                       "a link in staging: " + f.path);
    if (const DWORD e = win::makeDirs(out.parent_path()))
        return diskFailure(e, f.path, "write");
    DeleteFileW(win::longPath(temporary).c_str());  // one a crash left, or a link: gone, never written through
    win::Handle file(CreateFileW(win::longPath(temporary).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                 FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!file)
        return diskFailure(GetLastError(), f.path, "write");
    if (f.size >= kOut) {
        // the clusters in one go, so a big file is not built up in fragments
        FILE_ALLOCATION_INFO allocation{};
        allocation.AllocationSize.QuadPart = static_cast<LONGLONG>(f.size);
        SetFileInformationByHandle(file.get(), FileAllocationInfo, &allocation, sizeof allocation);
    }
    const auto corrupt = [&f](const char* why) {
        return failure(codes::corrupt, "A downloaded file was damaged. Try again.", true, std::string(why) + ": " + f.path);
    };
    const auto put = [&](const uint8_t* data, size_t size) -> bool {
        DWORD wrote = 0;
        return WriteFile(file.get(), data, static_cast<DWORD>(size), &wrote, nullptr) && wrote == size;
    };

    Sha256 sha;
    uint32_t crc = 0;
    uint64_t written = 0;
    if (f.csize > 0) {
        SYSTEM_INFO system;
        GetSystemInfo(&system);
        const uint64_t base = f.data - f.data % system.dwAllocationGranularity;
        const size_t length = static_cast<size_t>(f.data - base + f.csize);
        void* view = MapViewOfFile(m_mapping.get(), FILE_MAP_READ, DWORD(base >> 32), DWORD(base & 0xFFFFFFFFu), length);
        if (!view)
            return diskFailure(GetLastError(), "archive.part", "read");
        const auto* in = static_cast<const uint8_t*>(view) + (f.data - base);
        // a hint, so a few MiB ahead are enough: the whole of a 200 MB file would only crowd out the other extractors
        WIN32_MEMORY_RANGE_ENTRY range{ const_cast<uint8_t*>(in), static_cast<size_t>(std::min<uint64_t>(f.csize, uint64_t(16) << 20)) };
        PrefetchVirtualMemory(GetCurrentProcess(), 1, &range, 0);
        std::optional<Error> error;
        if (f.method == 0) {
            // stored: copied out through a guard, so a failing disk is an error and not a crash
            thread_local std::vector<uint8_t> chunk(kOut);
            for (uint64_t at = 0; at < f.csize; at += kOut) {
                const size_t n = static_cast<size_t>(std::min<uint64_t>(kOut, f.csize - at));
                if (!copyMapped(chunk.data(), in + at, n)) {
                    error = corrupt("unreadable").error();
                    break;
                }
                sha.update(chunk.data(), n);
                if (crcOut)
                    crc = static_cast<uint32_t>(crc32(crc, chunk.data(), static_cast<uInt>(n)));
                if (!put(chunk.data(), n)) {
                    error = diskFailure(GetLastError(), f.path, "write").error();
                    break;
                }
                written += n;
            }
        } else {
            thread_local std::vector<uint8_t> buffer(kOut);
            z_stream z{};
            if (inflateInit2(&z, -MAX_WBITS) != Z_OK) {
                UnmapViewOfFile(view);
                return failure(codes::internal, "Portal could not unpack a file.", false, "inflateInit2");
            }
            uint64_t fed = 0;
            for (;;) {
                if (z.avail_in == 0 && fed < f.csize) {
                    const uint64_t part = std::min<uint64_t>(f.csize - fed, uint64_t(1) << 30);
                    z.next_in = const_cast<Bytef*>(in + fed);
                    z.avail_in = static_cast<uInt>(part);
                    fed += part;
                }
                z.next_out = buffer.data();
                z.avail_out = static_cast<uInt>(buffer.size());
                const int rc = inflateMapped(&z);
                const size_t produced = buffer.size() - z.avail_out;
                if (written + produced > f.size) {
                    error = corrupt("longer than it should be").error();
                    break;
                }
                if (produced) {
                    sha.update(buffer.data(), produced);
                    if (crcOut)
                        crc = static_cast<uint32_t>(crc32(crc, buffer.data(), static_cast<uInt>(produced)));
                    if (!put(buffer.data(), produced)) {
                        error = diskFailure(GetLastError(), f.path, "write").error();
                        break;
                    }
                    written += produced;
                }
                if (rc == Z_STREAM_END)
                    break;
                if ((rc != Z_OK && rc != Z_BUF_ERROR) || (rc == Z_BUF_ERROR && z.avail_in == 0 && fed >= f.csize)) {
                    error = corrupt("does not unpack").error();
                    break;
                }
                if (stopping()) {
                    error = Error{ std::string(codes::cancelled), "Stopped.", false, {} };
                    break;
                }
            }
            inflateEnd(&z);
        }
        UnmapViewOfFile(view);
        if (error) {
            file.reset();
            win::deleteFile(temporary);
            return std::unexpected(*error);
        }
    }
    const Digest digest = sha.finish();
    // not flushed here, one file at a time: apply's last check flushes them all at once, before "committed"
    file.reset();
    const bool right = written == f.size && (crcOut ? true : digest == f.sha) && (!crcOut || crc == f.crc);
    if (!right) {
        win::deleteFile(temporary);
        return corrupt(written == f.size ? "sha256" : "size");
    }
    if (const DWORD e = win::moveFile(temporary, out, true, std::chrono::milliseconds(2000)))
        return diskFailure(e, f.path, "write");
    if (crcOut)
        *crcOut = crc;
    return digest;
}

void Stager::extractor()
{
    if (m_s.options.background)
        win::backgroundThread(true);
    struct Leaving {
        Stager& s;
        ~Leaving()
        {
            std::lock_guard guard(s.m_mutex);
            --s.m_extractorsLeft;
            s.m_wake.notify_all();
        }
    } leaving{ *this };
    for (;;) {
        uint32_t j = 0;
        {
            std::unique_lock lock(m_mutex);
            while (m_ready.empty() && !m_error && !stopping() && !m_closing && m_jobsLeft > 0)
                m_wake.wait_for(lock, std::chrono::milliseconds(50));
            if (m_error || stopping() || m_closing || m_ready.empty())
                return;
            j = m_ready.front();
            m_ready.pop_front();
        }
        const FileEntry& f = m_plan.target.files[m_jobs[j].file];
        auto got = extract(f, nullptr);
        if (!got && got.error().code == codes::corrupt && !m_jobs[j].retried) {
            // damaged on the way: fetch that one file's bytes once more, then check again
            m_damaged = true;
            m_jobs[j].retried = true;
            if (!fetch(f.data, f.data + f.csize)) {
                // a server that sends whole files only cannot send these bytes again: the damage stands
                if (!stopping())
                    fail(got.error());
                return;
            }
            got = extract(f, nullptr);
        }
        if (!got) {
            if (got.error().code != codes::cancelled)
                fail(got.error());
            return;
        }
        std::lock_guard guard(m_mutex);
        m_jobs[j].verified = true;
        --m_jobsLeft;
        const std::string line = std::to_string(m_jobs[j].file) + "\n";
        DWORD wrote = 0;
        if (m_verified)
            WriteFile(m_verified.get(), line.data(), static_cast<DWORD>(line.size()), &wrote, nullptr);
        m_wake.notify_all();
    }
}

std::expected<void, Error> Stager::download()
{
    const bool legacy = m_plan.target.legacy;
    if (!m_todo.empty()) {
        const auto probe = m_s.http->probe(m_plan.archiveUrl, m_stop.get_token());
        if (!probe)
            return std::unexpected(probe.error());
        if (probe->total && probe->total != m_plan.target.archiveSize)
            return failure(codes::archiveChanged, "This version's download changed on the server. Try again later.", true, "size");
        m_url = probe->url;
        m_refused = !probe->ranges;
    }

    std::vector<std::jthread> downloaders, extractors;
    const auto startDownloads = [&] {
        std::lock_guard guard(m_mutex);
        if (m_refused) {
            m_downloadersLeft = 1;
            downloaders.emplace_back([this] { wholeStream(); });
        } else {
            const unsigned n = static_cast<unsigned>(std::min<size_t>(static_cast<size_t>(m_s.options.connections), m_todo.size()));
            m_downloadersLeft = n;
            for (unsigned i = 0; i < n; ++i)
                downloaders.emplace_back([this] { downloader(); });
        }
    };
    if (!m_todo.empty())
        startDownloads();
    if (!legacy) {
        const unsigned n = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
        {
            std::lock_guard guard(m_mutex);
            m_extractorsLeft = n;
        }
        for (unsigned i = 0; i < n; ++i)
            extractors.emplace_back([this] { extractor(); });
    }

    // the caller's thread: progress, and the switch to one whole download when the server refuses ranges
    auto lastAt = std::chrono::steady_clock::now();
    uint64_t lastLanded = 0;
    double speed = 0;
    bool switched = m_refused;
    for (;;) {
        std::string file;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait_for(lock, std::chrono::milliseconds(50));
            if (m_error || stopping())
                break;
            if (legacy ? m_piecesLeft == 0 : m_jobsLeft == 0)
                break;
            if (m_downloadersLeft == 0 && m_refused && !switched) {
                switched = true;
                lock.unlock();
                downloaders.clear();
                startDownloads();
                continue;
            }
            if (m_downloadersLeft == 0 && m_piecesLeft > 0 && !m_refused) {
                // every downloader is gone with pieces left: only a failure does that, and it is recorded
                break;
            }
            if (!legacy && m_extractorsLeft == 0) {
                // every unpacker is gone with files left: the same
                break;
            }
            file = m_file;
        }
        const auto now = std::chrono::steady_clock::now();
        const double dt = std::chrono::duration<double>(now - lastAt).count();
        if (dt >= 0.25) {
            const uint64_t landed = m_landed.load();
            const double instant = static_cast<double>(landed - lastLanded) / dt;
            // smoothed over about two seconds
            const double weight = std::min(1.0, dt / 2.0);
            speed = speed == 0 ? instant : speed + (instant - speed) * weight;
            lastAt = now;
            lastLanded = landed;
        }
        m_report.reconnecting(m_reconnecting.load() > 0);
        m_report(Phase::Downloading, std::min(m_before + m_landed.load(), m_total), m_total, speed, std::move(file));
    }
    m_report.reconnecting(false);
    {
        std::lock_guard guard(m_mutex);
        m_closing = true;
    }
    // A failure or the caller stops everything, and so does success; but not for a release without a manifest,
    // whose files are unpacked next under this same token.
    if (m_error || m_callerStop.stop_requested() || !legacy)
        m_stop.request_stop();
    m_wake.notify_all();
    downloaders.clear();
    extractors.clear();
    if (m_callerStop.stop_requested())
        return failure(codes::cancelled, "Stopped. What was downloaded is kept for next time.");
    if (m_error && (m_error->code == codes::corrupt || m_damaged)) {
        // the damaged bytes must not count as landed next time, however this run ended; checked files still count
        m_chunks.reset();
        win::deleteFile(m_staging / "chunks");
    }
    if (m_error)
        return std::unexpected(*m_error);
    if (legacy ? m_piecesLeft != 0 : m_jobsLeft != 0)
        return failure(codes::internal, "The download stopped for no reason Portal knows.", true, "workers ended early");
    return {};
}

std::expected<void, Error> Stager::finishLegacy()
{
    // A release from before portal-files.json: nothing but the zip's own sha256 vouches for its files, so the whole
    // zip is checked before a single file is unpacked from it.
    m_report(Phase::Downloading, m_total, m_total, 0, {}, true);
    const uint64_t size = m_plan.target.archiveSize;
    // through the mapping the pieces were written under: the file is still open for writing, and is read once
    const uint8_t* zip = static_cast<const uint8_t*>(MapViewOfFile(m_mapping.get(), FILE_MAP_READ, 0, 0, 0));
    if (!zip)
        return diskFailure(GetLastError(), "archive.part", "read");
    struct Unmap {
        const void* p;
        ~Unmap() { UnmapViewOfFile(p); }
    } unmap{ zip };
    {
        Sha256 sha;
        bool read = true;
        for (uint64_t at = 0; at < size && read; at += kHashStep) {
            const size_t n = static_cast<size_t>(std::min<uint64_t>(kHashStep, size - at));
            WIN32_MEMORY_RANGE_ENTRY range{ const_cast<uint8_t*>(zip + at), n };
            PrefetchVirtualMemory(GetCurrentProcess(), 1, &range, 0);
            read = sha.updateMapped(zip + at, n);
        }
        if (!read)  // the disk could not give the bytes back: not a damaged download, and kept for next time
            return diskFailure(ERROR_READ_FAULT, "archive.part", "read");
        Digest want{};
        if (!fromHex(m_plan.archiveSha256, want) || sha.finish() != want) {
            // every handle on the zip and its journal closed first, so both really go
            unmap.p = nullptr;
            UnmapViewOfFile(zip);
            m_mapping.reset();
            m_part.reset();
            m_chunks.reset();
            win::deleteFile(m_staging / "archive.part");
            win::deleteFile(m_staging / "chunks");
            return failure(codes::corrupt, "The download was damaged. Try again.", true, "archive sha256");
        }
    }
    m_resolved = m_plan.target;
    // the zip's directory again, now from checked bytes: it must be the one the plan was made from
    const uint64_t tailStart = size - std::min<uint64_t>(size, 65535 + 22 + 20 + 56 + 4096);
    const auto end = findZipEnd(std::span<const uint8_t>(zip + tailStart, static_cast<size_t>(size - tailStart)), tailStart, size);
    if (!end)
        return failure(codes::manifestBad, "That version's zip could not be read.", false, "end record");
    const auto listed =
        manifestFromDirectory(std::span<const uint8_t>(zip + end->directoryOffset, static_cast<size_t>(end->directorySize)), *end, size);
    if (!listed || listed->files.size() != m_resolved.files.size())
        return failure(codes::archiveChanged, "This version's download is not the one Portal planned for. Try again.", true, "directory");
    for (size_t i = 0; i < listed->files.size(); ++i) {
        auto& f = m_resolved.files[i];
        const auto& g = listed->files[i];
        if (f.path != g.path || f.offset != g.offset || f.csize != g.csize || f.size != g.size || f.crc != g.crc || f.method != g.method)
            return failure(codes::archiveChanged, "This version's download is not the one Portal planned for. Try again.", true, f.path);
        uint8_t header[30 + 1024 + 2];
        const size_t n = static_cast<size_t>(std::min<uint64_t>(sizeof header, size - f.offset));
        f.data =
            copyMapped(header, zip + f.offset, n) ? dataOffsetFromLocalHeader(std::span<const uint8_t>(header, n), f.offset, f.path) : 0;
        if (f.data == 0 || f.data + f.csize > size)
            return failure(codes::manifestBad, "That version's zip could not be read.", false, "local header: " + f.path);
    }
    // unpack what is fetched, each file checked by its CRC-32 and given its sha256
    std::atomic<size_t> unpacked{ 0 };
    std::mutex errorMutex;
    std::optional<Error> error;
    const unsigned threads = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
    parallel(
        m_jobs.size(), threads, m_s.options.background,
        [&](size_t j) {
            auto& f = m_resolved.files[m_jobs[j].file];
            uint32_t crc = 0;
            const auto got = extract(f, &crc);
            if (!got) {
                std::lock_guard guard(errorMutex);
                if (!error)
                    error = got.error();
                return;
            }
            f.sha = *got;
            f.hasSha = true;
            unpacked.fetch_add(1);
        },
        [&] { m_report(Phase::Downloading, m_total, m_total, 0, {}); });
    if (error)
        return std::unexpected(*error);
    for (const auto& f : m_resolved.files) {
        if (!f.hasSha)
            return failure(codes::internal, "Portal could not check a file.", false, "no sha256: " + f.path);
    }
    m_resolved.legacy = false;
    return {};
}

std::expected<void, Error> Stager::finish()
{
    m_mapping.reset();
    m_part.reset();
    m_chunks.reset();
    m_verified.reset();
    win::deleteFile(m_staging / "archive.part");
    win::deleteFile(m_staging / "chunks");
    win::deleteFile(m_staging / std::string(kWholeMarker));
    // a release without a manifest: what was unpacked has its sha256 now, and what was kept had it from plan()
    if (m_plan.target.legacy && m_resolved.files.empty()) {
        m_resolved = m_plan.target;
        m_resolved.legacy = false;
    }
    if (const DWORD e = writeStageFile(m_staging, planJson(m_plan), true, m_plan.target.legacy ? &m_resolved : nullptr))
        return diskFailure(e, "stage.json", "write");
    m_report(Phase::Downloading, m_total, m_total, 0, {}, true);
    return {};
}

std::expected<void, Error> Stager::run()
{
    std::stop_callback link(m_callerStop, [this] {
        m_stop.request_stop();
        m_wake.notify_all();
    });
    m_report(Phase::Downloading, 0, 0, 0, {}, true);
    const auto opened = openStaging();
    if (!opened)
        return std::unexpected(opened.error());
    if (*opened)
        return {};
    bool fresh = true;
    const bool anything = !m_plan.spans.empty();
    if (anything) {
        if (auto archive = openArchive(fresh); !archive)
            return archive;
    }
    loadJournals(fresh);
    if (m_jobs.empty())
        return finish();
    if (auto space = checkSpace(); !space)
        return space;
    if (!anything) {
        // only empty files are wanted (zip stores them with no bytes at all): nothing to fetch, just to write
        for (const auto& job : m_jobs) {
            if (stopping())
                return failure(codes::cancelled, "Stopped. What was downloaded is kept for next time.");
            const FileEntry& f = m_plan.target.files[job.file];
            if (f.csize != 0 || m_plan.target.legacy)
                return failure(codes::internal, "There is nothing to download for files that need it.", false, "no spans");
            if (auto got = extract(f, nullptr); !got)
                return std::unexpected(got.error());
        }
        return finish();
    }
    m_report(Phase::Downloading, m_before, m_total, 0, {}, true);
    if (auto got = download(); !got)
        return got;
    if (m_plan.target.legacy) {
        if (auto got = finishLegacy(); !got)
            return got;
    }
    return finish();
}

}  // namespace

std::expected<void, Error> stagePlan(EngineState& s, const Plan& plan, const fs::path& staging, Reporter& report, std::stop_token stop)
{
    if (!plan.data)
        return failure(codes::stagingBad, "There is no plan to download.", false, "empty plan");
    if (!sameFolder(fs::path(win::widen(plan.data->installDir)), s.installDir))
        return failure(codes::stagingBad, "That plan is for another install.", false, "install folder");
    Stager stager(s, *plan.data, staging, report, stop);
    return stager.run();
}

}  // namespace portal::update::detail
