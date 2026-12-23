// SPDX-License-Identifier: GPL-3.0-only
#include "win.h"

#include <aclapi.h>
#include <sddl.h>
#include <tlhelp32.h>
#include <winioctl.h>

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <set>

namespace portal::update::win {

std::wstring widen(std::string_view utf8)
{
    if (utf8.empty())
        return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    return out;
}

std::string narrow(std::wstring_view wide)
{
    if (wide.empty())
        return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring longPath(const fs::path& path)
{
    std::wstring p = path.native();
    if (p.starts_with(L"\\\\?\\"))
        return p;
    std::error_code ec;
    fs::path absolute = fs::absolute(path, ec);
    if (ec)
        absolute = path;
    p = absolute.lexically_normal().native();
    if (p.starts_with(L"\\\\"))
        return L"\\\\?\\UNC\\" + p.substr(2);
    return L"\\\\?\\" + p;
}

std::string describe(DWORD error)
{
    wchar_t* text = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                                   error, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::string words;
    if (n && text) {
        words = narrow(std::wstring_view(text, n));
        LocalFree(text);
        while (!words.empty() && (words.back() == '\n' || words.back() == '\r' || words.back() == ' ' || words.back() == '.'))
            words.pop_back();
    }
    char head[48];
    std::snprintf(head, sizeof head, "Windows error %lu", static_cast<unsigned long>(error));
    return words.empty() ? std::string(head) : std::string(head) + " (" + words + ")";
}

bool isLockError(DWORD error) noexcept
{
    return error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION || error == ERROR_ACCESS_DENIED ||
           error == ERROR_USER_MAPPED_FILE;
}

DWORD moveFile(const fs::path& from, const fs::path& to, bool replace, std::chrono::milliseconds patience)
{
    const std::wstring a = longPath(from), b = longPath(to);
    const DWORD flags = replace ? MOVEFILE_REPLACE_EXISTING : 0;
    const auto until = std::chrono::steady_clock::now() + patience;
    DWORD wait = 10;
    for (;;) {
        if (MoveFileExW(a.c_str(), b.c_str(), flags))
            return 0;
        const DWORD error = GetLastError();
        if (!isLockError(error) || std::chrono::steady_clock::now() >= until)
            return error;
        Sleep(wait);
        wait = wait < 160 ? wait * 2 : 160;
    }
}

DWORD makeDirs(const fs::path& dir)
{
    const std::wstring full = longPath(dir);
    const DWORD attributes = GetFileAttributesW(full.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES)
        return (attributes & FILE_ATTRIBUTE_DIRECTORY) ? 0 : ERROR_DIRECTORY;
    const fs::path parent = dir.parent_path();
    if (!parent.empty() && parent != dir) {
        if (const DWORD error = makeDirs(parent))
            return error;
    }
    if (CreateDirectoryW(full.c_str(), nullptr))
        return 0;
    const DWORD error = GetLastError();
    return error == ERROR_ALREADY_EXISTS ? 0 : error;
}

DWORD deleteFile(const fs::path& path)
{
    const std::wstring full = longPath(path);
    if (DeleteFileW(full.c_str()))
        return 0;
    DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
        return 0;
    if (error == ERROR_ACCESS_DENIED) {
        const DWORD attributes = GetFileAttributesW(full.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) &&
            SetFileAttributesW(full.c_str(), attributes & ~DWORD(FILE_ATTRIBUTE_READONLY))) {
            if (DeleteFileW(full.c_str()))
                return 0;
            error = GetLastError();
        }
    }
    return error;
}

void pruneEmptyDirs(fs::path dir, const fs::path& stop)
{
    const std::wstring root = longPath(stop);
    for (;;) {
        const std::wstring full = longPath(dir);
        if (full.size() <= root.size() || CompareStringOrdinal(full.c_str(), static_cast<int>(root.size()), root.c_str(),
                                                               static_cast<int>(root.size()), TRUE) != CSTR_EQUAL)
            return;
        if (!RemoveDirectoryW(full.c_str()))
            return;
        dir = dir.parent_path();
    }
}

namespace {
bool linkEntry(const WIN32_FIND_DATAW& found);
}

static bool deleteTreeWide(const std::wstring& dir)
{
    bool ok = true;
    WIN32_FIND_DATAW found;
    HANDLE find =
        FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring_view name = found.cFileName;
            if (name == L"." || name == L"..")
                continue;
            const std::wstring child = dir + L"\\" + found.cFileName;
            // a junction or a link is removed itself, never followed; another kind of reparse point (a OneDrive
            // placeholder) is an ordinary folder
            if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !linkEntry(found)) {
                ok = deleteTreeWide(child) && ok;
            } else if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                ok = RemoveDirectoryW(child.c_str()) && ok;
            } else {
                if (found.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                    SetFileAttributesW(child.c_str(), found.dwFileAttributes & ~DWORD(FILE_ATTRIBUTE_READONLY));
                ok = DeleteFileW(child.c_str()) && ok;
            }
        } while (FindNextFileW(find, &found));
        FindClose(find);
    }
    if (!RemoveDirectoryW(dir.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)
        ok = false;
    return ok;
}

bool deleteTree(const fs::path& dir)
{
    const std::wstring full = longPath(dir);
    const DWORD attributes = GetFileAttributesW(full.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return true;
    if (isLink(dir))
        return (attributes & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(full.c_str()) : DeleteFileW(full.c_str());
    return deleteTreeWide(full);
}

fs::path linkOnWay(const fs::path& root, const fs::path& path)
{
    const fs::path relative = path.lexically_normal().lexically_relative(root.lexically_normal());
    if (relative.empty() || *relative.begin() == L".." || relative.is_absolute())
        return path;  // not inside: nothing there is the engine's to touch
    std::vector<fs::path> parts(relative.begin(), relative.end());
    parts.pop_back();  // the file itself: only the folders on the way are looked at
    fs::path at = root;
    for (const auto& part : parts) {
        at /= part;
        const DWORD attributes = GetFileAttributesW(longPath(at).c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES)
            return {};  // nothing further down is there yet: what is made is made by this engine
        if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) && isLink(at))
            return at;
    }
    return {};
}

bool seeksHurt(const fs::path& dir)
{
    wchar_t volume[MAX_PATH + 1];
    if (!GetVolumePathNameW(longPath(dir).c_str(), volume, MAX_PATH))
        return false;
    // \\?\C:\ -> \\.\C:
    std::wstring device(volume);
    if (device.starts_with(L"\\\\?\\"))
        device.erase(0, 4);
    while (!device.empty() && device.back() == L'\\')
        device.pop_back();
    if (device.size() != 2 || device[1] != L':')
        return false;  // a mounted folder or a network share: assume a modern drive
    Handle volumeHandle(
        CreateFileW((L"\\\\.\\" + device).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
    if (!volumeHandle)
        return false;
    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = StorageDeviceSeekPenaltyProperty;
    query.QueryType = PropertyStandardQuery;
    DEVICE_SEEK_PENALTY_DESCRIPTOR penalty{};
    DWORD returned = 0;
    if (!DeviceIoControl(volumeHandle.get(), IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof query, &penalty, sizeof penalty, &returned,
                         nullptr) ||
        returned < sizeof penalty)
        return false;
    return penalty.IncursSeekPenalty != FALSE;
}

bool elevated()
{
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw))
        return false;
    const Handle token(raw);
    TOKEN_ELEVATION elevation{};
    DWORD length = 0;
    return GetTokenInformation(raw, TokenElevation, &elevation, sizeof elevation, &length) && elevation.TokenIsElevated;
}

namespace {

/// The accounts that may change a folder an elevated engine works in, as whatever they can do an administrator
/// could do anyway: SYSTEM, the administrators, TrustedInstaller, and the creator placeholders, which stand for
/// whoever makes a file (and so only ever for one of these, as no one else can make one there). With UAC off, or
/// in a service, every program of this user is as strong as this one, so this user too.
class Trusted {
   public:
    explicit Trusted(int asIf)
    {
        for (const auto kind :
             { WinLocalSystemSid, WinBuiltinAdministratorsSid, WinCreatorOwnerSid, WinCreatorGroupSid, WinCreatorOwnerRightsSid }) {
            BYTE sid[SECURITY_MAX_SID_SIZE];
            DWORD size = sizeof sid;
            if (!CreateWellKnownSid(kind, nullptr, sid, &size))
                return;
            add(sid);
        }
        PSID installer = nullptr;
        if (!ConvertStringSidToSidW(L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464", &installer))
            return;
        add(installer);
        LocalFree(installer);
        HANDLE raw = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw))
            return;
        const Handle token(raw);
        TOKEN_ELEVATION_TYPE type = TokenElevationTypeDefault;
        DWORD length = 0;
        if (!GetTokenInformation(raw, TokenElevationType, &type, sizeof type, &length))
            return;
        if (asIf)
            type = static_cast<TOKEN_ELEVATION_TYPE>(asIf);
        // With UAC on, this user's programs run with the token's other, unelevated half, which is weaker than this
        // one (TokenElevationTypeFull): its grants count against. With UAC off, or in a service, they are as strong.
        if (type != TokenElevationTypeFull) {
            length = 0;
            GetTokenInformation(raw, TokenUser, nullptr, 0, &length);
            std::vector<BYTE> user(length);
            if (!length || !GetTokenInformation(raw, TokenUser, user.data(), length, &length))
                return;
            add(reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid);
        }
        m_ready = true;
    }

    bool ready() const noexcept { return m_ready; }

    bool has(PSID sid) const
    {
        return std::any_of(m_sids.begin(), m_sids.end(),
                           [&](const std::vector<BYTE>& s) { return EqualSid(const_cast<BYTE*>(s.data()), sid); });
    }

   private:
    void add(PSID sid)
    {
        const auto* bytes = static_cast<const BYTE*>(sid);
        m_sids.emplace_back(bytes, bytes + GetLengthSid(sid));
    }

    std::vector<std::vector<BYTE>> m_sids;
    bool m_ready = false;
};

/// Adding, removing or renaming what is in a folder, or taking it over.
constexpr ACCESS_MASK kChange = FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY | FILE_DELETE_CHILD | FILE_WRITE_ATTRIBUTES | FILE_WRITE_EA | DELETE |
                                WRITE_DAC | WRITE_OWNER | GENERIC_WRITE | GENERIC_ALL;
/// What lets a folder above be swapped for another: removing or renaming what is in it, or taking it over.
constexpr ACCESS_MASK kSwap = FILE_DELETE_CHILD | DELETE | WRITE_DAC | WRITE_OWNER | GENERIC_ALL;

/// Whether anyone but `trusted` owns this folder or file, or is granted any of `rights` on it. With `inherited`,
/// what its access list will grant to what is made inside it counts too. Whatever cannot be read counts as open.
bool othersMay(const fs::path& path, const Trusted& trusted, ACCESS_MASK rights, bool inherited)
{
    const Handle h(CreateFileW(longPath(path).c_str(), READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!h)
        return true;
    PSID owner = nullptr;
    PACL list = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (GetSecurityInfo(h.get(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &list, nullptr,
                        &descriptor) != ERROR_SUCCESS)
        return true;
    struct Free {
        PSECURITY_DESCRIPTOR p;
        ~Free() { LocalFree(p); }
    } free{ descriptor };
    if (!owner || !trusted.has(owner))
        return true;  // an owner can always change who may do what
    if (!list)
        return true;  // no access list at all: everyone may do anything
    for (DWORD i = 0; i < list->AceCount; ++i) {
        void* ace = nullptr;
        if (!GetAce(list, i, &ace))
            return true;
        const auto* header = static_cast<const ACE_HEADER*>(ace);
        const bool here = !(header->AceFlags & INHERIT_ONLY_ACE);
        const bool below = (header->AceFlags & (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)) != 0;
        if (!here && !(inherited && below))
            continue;
        if (header->AceType == ACCESS_ALLOWED_ACE_TYPE || header->AceType == ACCESS_ALLOWED_CALLBACK_ACE_TYPE) {
            // the two share their layout up to the account
            const auto* allowed = static_cast<const ACCESS_ALLOWED_ACE*>(ace);
            if ((allowed->Mask & rights) && !trusted.has(const_cast<DWORD*>(&allowed->SidStart)))
                return true;
        } else if (header->AceType == ACCESS_ALLOWED_OBJECT_ACE_TYPE || header->AceType == ACCESS_ALLOWED_CALLBACK_OBJECT_ACE_TYPE) {
            return true;  // never on a file system: not worth reading, so not trusted
        }
        // a deny entry or an audit entry takes nothing away from this check
    }
    return false;
}

bool linkEntry(const WIN32_FIND_DATAW& found)
{
    return (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(found.dwReserved0);
}

}  // namespace

bool isLink(const fs::path& path)
{
    const std::wstring full = longPath(path);
    const DWORD attributes = GetFileAttributesW(full.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    WIN32_FIND_DATAW found;
    const HANDLE find = FindFirstFileExW(full.c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr, 0);
    if (find == INVALID_HANDLE_VALUE)
        return true;  // a reparse point of a kind that cannot be read counts as a link
    FindClose(find);
    return linkEntry(found);
}

fs::path othersCanChange(const fs::path& dir, const std::vector<std::string>& paths, const std::vector<std::wstring>& trees, int asIf)
{
    if (!elevated())
        return {};
    const Trusted trusted(asIf);
    if (!trusted.ready())
        return dir;
    // the folder, or the nearest above it that is there (where it will be made): no one else may add, remove or
    // take over anything there, or in what the engine makes there
    fs::path at = dir.lexically_normal();
    while (GetFileAttributesW(longPath(at).c_str()) == INVALID_FILE_ATTRIBUTES && at.has_relative_path())
        at = at.parent_path();
    if (othersMay(at, trusted, kChange, true))
        return at;
    const bool there = at == dir.lexically_normal();
    if (there && !isLink(at)) {
        // the folders the manifests name, once each, as Windows compares names; outer ones first
        std::set<std::wstring> named;
        for (const auto& path : paths) {
            for (size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', slash + 1)) {
                std::wstring folder = widen(std::string_view(path).substr(0, slash));
                CharLowerBuffW(folder.data(), static_cast<DWORD>(folder.size()));
                named.insert(std::move(folder));
            }
        }
        for (const auto& folder : named) {
            const fs::path full = at / fs::path(folder);
            if (GetFileAttributesW(longPath(full).c_str()) == INVALID_FILE_ATTRIBUTES)
                continue;  // made by the engine, inside one checked here
            if (!linkOnWay(at, full).empty())
                continue;  // nothing is written through a link, so what is beyond one is not the engine's
            if (othersMay(full, trusted, kChange, true))
                return full;
        }
    }
    // each of the engine's own folders, whole: a link inside is not followed, as nothing is written through one
    std::vector<fs::path> todo;
    if (there && !isLink(at)) {
        for (const auto& tree : trees) {
            if (GetFileAttributesW(longPath(at / tree).c_str()) != INVALID_FILE_ATTRIBUTES)
                todo.push_back(at / tree);
        }
    }
    size_t seen = 0;
    while (!todo.empty()) {
        const fs::path folder = std::move(todo.back());
        todo.pop_back();
        if (++seen > 20000 || othersMay(folder, trusted, kChange, true))
            return folder;
        if (isLink(folder))
            continue;
        WIN32_FIND_DATAW found;
        const HANDLE find = FindFirstFileExW((longPath(folder) + L"\\*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr,
                                             FIND_FIRST_EX_LARGE_FETCH);
        if (find == INVALID_HANDLE_VALUE)
            continue;
        do {
            const std::wstring_view name = found.cFileName;
            if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && name != L"." && name != L"..")
                todo.push_back(folder / found.cFileName);
        } while (FindNextFileW(find, &found));
        FindClose(find);
    }
    // and no folder above can be renamed away, deleted, taken over, or is a link: each would let a folder on the
    // way be put back as something else
    if (isLink(at))
        return at;
    for (fs::path child = at; child.has_relative_path(); child = child.parent_path()) {
        const fs::path parent = child.parent_path();
        if (isLink(parent) || othersMay(parent, trusted, kSwap, false))
            return parent;
    }
    return {};
}

DWORD flushFile(const fs::path& path)
{
    Handle file(CreateFileW(longPath(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file)
        return GetLastError();
    return FlushFileBuffers(file.get()) ? 0 : GetLastError();
}

DWORD writeFileAtomic(const fs::path& path, std::string_view contents)
{
    if (const DWORD error = makeDirs(path.parent_path()))
        return error;
    fs::path temporary = path;
    temporary += kTempSuffix;
    const std::wstring tmp = longPath(temporary);
    {
        DeleteFileW(tmp.c_str());  // one left by a crash, or a link someone put there: gone, not written through
        Handle file(CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!file)
            return GetLastError();
        size_t at = 0;
        while (at < contents.size()) {
            const DWORD part = static_cast<DWORD>(std::min<size_t>(contents.size() - at, 1u << 30));
            DWORD wrote = 0;
            if (!WriteFile(file.get(), contents.data() + at, part, &wrote, nullptr)) {
                const DWORD error = GetLastError();
                file.reset();
                DeleteFileW(tmp.c_str());
                return error;
            }
            at += wrote;
        }
        if (!FlushFileBuffers(file.get())) {
            const DWORD error = GetLastError();
            file.reset();
            DeleteFileW(tmp.c_str());
            return error;
        }
    }
    if (!MoveFileExW(tmp.c_str(), longPath(path).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD error = GetLastError();
        DeleteFileW(tmp.c_str());
        return error;
    }
    return 0;
}

bool readFile(const fs::path& path, std::string& out, uint64_t limit, DWORD* error)
{
    out.clear();
    Handle file(CreateFileW(longPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                            OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!file) {
        if (error)
            *error = GetLastError();
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.get(), &size) || static_cast<uint64_t>(size.QuadPart) > limit) {
        if (error)
            *error = ERROR_FILE_TOO_LARGE;
        return false;
    }
    out.resize(static_cast<size_t>(size.QuadPart));
    size_t at = 0;
    while (at < out.size()) {
        DWORD got = 0;
        const DWORD part = static_cast<DWORD>(std::min<size_t>(out.size() - at, 1u << 30));
        if (!ReadFile(file.get(), out.data() + at, part, &got, nullptr) || got == 0) {
            if (error)
                *error = GetLastError();
            out.clear();
            return false;
        }
        at += got;
    }
    return true;
}

bool stat(const fs::path& path, uint64_t& size, uint64_t& mtime)
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(longPath(path).c_str(), GetFileExInfoStandard, &data) || (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return false;
    size = (uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    mtime = (uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
    return true;
}

uint64_t freeBytes(const fs::path& anywhereOnTheDrive)
{
    std::error_code ec;
    fs::path dir = fs::absolute(anywhereOnTheDrive, ec).lexically_normal();
    for (int i = 0; i < 256 && !dir.empty(); ++i) {
        ULARGE_INTEGER available{};
        std::wstring p = dir.native();
        if (!p.ends_with(L'\\'))
            p += L'\\';
        if (GetDiskFreeSpaceExW(p.c_str(), &available, nullptr, nullptr))
            return available.QuadPart;
        const fs::path parent = dir.parent_path();
        if (parent == dir)
            break;
        dir = parent;
    }
    return 0;
}

/// The folder's path as Windows resolves it, through junctions and substituted drives; empty when it cannot.
static std::wstring finalPath(const fs::path& dir)
{
    Handle h(CreateFileW(longPath(dir).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (!h)
        return {};
    std::wstring out(32768, L'\0');
    const DWORD n = GetFinalPathNameByHandleW(h.get(), out.data(), static_cast<DWORD>(out.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (n == 0 || n >= out.size())
        return {};
    out.resize(n);
    if (out.starts_with(L"\\\\?\\UNC\\"))
        out = L"\\\\" + out.substr(8);
    else if (out.starts_with(L"\\\\?\\"))
        out.erase(0, 4);
    return out;
}

std::vector<DWORD> processesIn(const fs::path& dir)
{
    std::vector<DWORD> found;
    std::error_code ec;
    // the folder as it was named, and as Windows resolves it: Portal may have been started through either
    std::vector<std::wstring> prefixes;
    for (std::wstring prefix : { fs::absolute(dir, ec).lexically_normal().native(), finalPath(dir) }) {
        if (prefix.empty())
            continue;
        if (!prefix.ends_with(L'\\'))
            prefix += L'\\';
        if (prefixes.empty() || CompareStringOrdinal(prefix.c_str(), -1, prefixes.front().c_str(), -1, TRUE) != CSTR_EQUAL)
            prefixes.push_back(std::move(prefix));
    }
    if (prefixes.empty())
        return found;
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot)
        return found;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    const DWORD self = GetCurrentProcessId();
    std::wstring image(32768, L'\0');
    for (BOOL more = Process32FirstW(snapshot.get(), &entry); more; more = Process32NextW(snapshot.get(), &entry)) {
        if (entry.th32ProcessID == self || entry.th32ProcessID == 0)
            continue;
        // the installer copies itself into the folder: another copy of it is not Portal. Nor is another PortalUpdate.exe,
        // which waits for its turn to change this install: waiting for it here would be each waiting for the other
        if (CompareStringOrdinal(entry.szExeFile, -1, L"PortalLauncherInstaller.exe", -1, TRUE) == CSTR_EQUAL ||
            CompareStringOrdinal(entry.szExeFile, -1, L"PortalUpdate.exe", -1, TRUE) == CSTR_EQUAL)
            continue;
        Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID));
        if (!process)
            continue;
        DWORD length = static_cast<DWORD>(image.size());
        if (!QueryFullProcessImageNameW(process.get(), 0, image.data(), &length))
            continue;
        for (const auto& prefix : prefixes) {
            if (length > prefix.size() && CompareStringOrdinal(image.c_str(), static_cast<int>(prefix.size()), prefix.c_str(),
                                                               static_cast<int>(prefix.size()), TRUE) == CSTR_EQUAL) {
                found.push_back(entry.th32ProcessID);
                break;
            }
        }
    }
    return found;
}

DWORD LockFile::acquire(const fs::path& path)
{
    DWORD error = 0;
    for (int attempt = 0; attempt < 5; ++attempt) {
        // another engine may be removing the empty folder between the two steps: then once more
        if (attempt)
            Sleep(10);
        error = makeDirs(path.parent_path());
        if (error)
            continue;
        m_h = Handle(CreateFileW(longPath(path).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                                 FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (m_h)
            return 0;
        error = GetLastError();
        if (error != ERROR_PATH_NOT_FOUND && error != ERROR_ACCESS_DENIED)
            break;
    }
    return error;
}

void backgroundThread(bool on) noexcept
{
    SetThreadPriority(GetCurrentThread(), on ? THREAD_MODE_BACKGROUND_BEGIN : THREAD_MODE_BACKGROUND_END);
}

std::string utcNow()
{
    SYSTEMTIME t;
    GetSystemTime(&t);
    char text[32];
    std::snprintf(text, sizeof text, "%04u-%02u-%02uT%02u:%02u:%02uZ", unsigned(t.wYear), unsigned(t.wMonth), unsigned(t.wDay),
                  unsigned(t.wHour), unsigned(t.wMinute), unsigned(t.wSecond));
    return text;
}

}  // namespace portal::update::win
