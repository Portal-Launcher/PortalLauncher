// SPDX-License-Identifier: GPL-3.0-only
// Small Windows helpers: handles, UTF-8 and UTF-16, long paths, file moves that retry, the free space on a drive,
// and the processes running from a folder.
#pragma once

#include <windows.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace portal::update::win {

namespace fs = std::filesystem;

class Handle {
   public:
    Handle() = default;
    explicit Handle(HANDLE h) noexcept : m_h(h == INVALID_HANDLE_VALUE ? nullptr : h) {}
    ~Handle() { reset(); }
    Handle(Handle&& o) noexcept : m_h(o.m_h) { o.m_h = nullptr; }
    Handle& operator=(Handle&& o) noexcept
    {
        if (this != &o) {
            reset();
            m_h = o.m_h;
            o.m_h = nullptr;
        }
        return *this;
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    void reset() noexcept
    {
        if (m_h)
            CloseHandle(m_h);
        m_h = nullptr;
    }
    HANDLE get() const noexcept { return m_h; }
    explicit operator bool() const noexcept { return m_h != nullptr; }

   private:
    HANDLE m_h = nullptr;
};

std::wstring widen(std::string_view utf8);
std::string narrow(std::wstring_view wide);

/// The absolute path with the \\?\ prefix, so every call works past MAX_PATH.
std::wstring longPath(const fs::path& path);

/// "Windows error 32 (the file is in use)": for Error::detail.
std::string describe(DWORD error);

/// A sharing violation, a lock or access denied on a file another program holds.
bool isLockError(DWORD error) noexcept;

/// Moves a file within one drive, retrying for a moment while another program (a virus scanner, the search indexer)
/// holds it. Never copies: a move to another drive fails with ERROR_NOT_SAME_DEVICE. `replace` overwrites the
/// target. Returns 0 or the last Windows error.
DWORD moveFile(const fs::path& from, const fs::path& to, bool replace, std::chrono::milliseconds patience);

/// Creates every missing folder up to `dir`. Returns 0 or the Windows error.
DWORD makeDirs(const fs::path& dir);

/// Deletes a file, clearing a read-only attribute first. Missing is fine. Returns 0 or the Windows error.
DWORD deleteFile(const fs::path& path);

/// Removes `dir` and each parent up to (not including) `stop` while they are empty.
void pruneEmptyDirs(fs::path dir, const fs::path& stop);

/// Deletes a whole folder tree. Best effort: returns false if anything stayed. A link or junction, `dir` itself
/// included, is removed as a link: what it points to is never listed or deleted.
bool deleteTree(const fs::path& dir);

/// The first folder that is a link or a junction on the way from `root` (not included) to `path` (not included),
/// or empty when there is none; `path` itself when it is not inside `root`. Nothing is written, moved or deleted
/// through one: an installer running as administrator would otherwise reach wherever a link someone else left in
/// the folder points. This looks at the folders as they are now; that no one swaps one in later is what
/// othersCanChange() is for.
fs::path linkOnWay(const fs::path& root, const fs::path& path);

/// Whether this process runs as administrator (elevated).
bool elevated();

/// Whether `path` is a link: a junction, a symbolic link or a mounted folder. Another kind of reparse point (a
/// OneDrive placeholder, a deduplicated file) is the file or folder it looks like.
bool isLink(const fs::path& path);

/// When this process is elevated: the first folder that someone other than SYSTEM, the administrators or
/// TrustedInstaller (and this user, when UAC is off) owns or may change, of the folders an engine writes in:
///   - `dir` itself, or the nearest folder above it when it is not there yet;
///   - every folder on the way to each of `paths` (manifest paths, '/' between folders) that is there, up to the
///     first link (nothing is written through one);
///   - every folder in each of `trees` (folder names in `dir`, walked whole: the engine's own);
///   - and every folder above `dir`, which must not be renamed, deleted, taken over or be a link.
/// A folder of the user's own that no manifest names (instances, worlds) is not looked at: nothing is written in
/// it. Read from each folder's owner and access list. Empty when there is none, and always when this process is
/// not elevated, as then the engine can do nothing its user could not. `asIf`, for the tests, reads the token as
/// this TOKEN_ELEVATION_TYPE (0: as it is).
fs::path othersCanChange(const fs::path& dir,
                         const std::vector<std::string>& paths = {},
                         const std::vector<std::wstring>& trees = {},
                         int asIf = 0);

/// The suffix of the engine's temporary files: "~0" can never be in a manifest's path (it reads as a short name).
inline constexpr std::wstring_view kTempSuffix = L"~0.tmp";

/// Whether reading many files of `dir` at once slows a drive down (a spinning disk): then hashing uses one thread.
bool seeksHurt(const fs::path& dir);

/// Makes sure a file's bytes are on the disk, not only in the cache. Returns 0 or the Windows error.
DWORD flushFile(const fs::path& path);

/// Writes a small file so that it is either the old one or the new one after a crash: a temporary file beside it,
/// flushed, then moved over it with write-through. Returns 0 or the Windows error.
DWORD writeFileAtomic(const fs::path& path, std::string_view contents);

/// Reads a whole small file. False when it cannot be read or is bigger than `limit`.
bool readFile(const fs::path& path, std::string& out, uint64_t limit, DWORD* error = nullptr);

/// Size and last write time (Windows ticks) of a file; false if there is none or it is a folder.
bool stat(const fs::path& path, uint64_t& size, uint64_t& mtime);

uint64_t freeBytes(const fs::path& anywhereOnTheDrive);

/// Ids of the processes, other than this one, whose program file is inside `dir`.
std::vector<DWORD> processesIn(const fs::path& dir);

/// Holds an exclusive lock file until destroyed. Another holder makes acquire() fail with ERROR_SHARING_VIOLATION.
/// The file is opened as itself, never through a link at its name.
class LockFile {
   public:
    DWORD acquire(const fs::path& path);
    bool held() const noexcept { return bool(m_h); }
    void release() noexcept { m_h.reset(); }

   private:
    Handle m_h;
};

/// Lower CPU and disk priority for the calling thread, for the launcher's background fetch.
void backgroundThread(bool on) noexcept;

std::string utcNow();

}  // namespace portal::update::win
