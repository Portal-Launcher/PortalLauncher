// SPDX-License-Identifier: GPL-3.0-only
#include "util.h"

#include <lmcons.h>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <vector>

namespace installer {

std::wstring widen(std::string_view utf8)
{
    if (utf8.empty())
        return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    return out;
}

std::string narrow(std::wstring_view wide)
{
    if (wide.empty())
        return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string pathUtf8(const fs::path& p)
{
    return narrow(p.native());
}

fs::path pathFromUtf8(std::string_view utf8)
{
    return fs::path(widen(utf8));
}

std::wstring lower(std::wstring s)
{
    if (!s.empty())
        CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
    return s;
}

bool pathWithin(const fs::path& inner, const fs::path& outer)
{
    std::error_code ec;
    std::wstring a = lower(fs::weakly_canonical(fs::absolute(inner, ec), ec).native());
    std::wstring b = lower(fs::weakly_canonical(fs::absolute(outer, ec), ec).native());
    while (b.size() > 3 && (b.back() == L'\\' || b.back() == L'/'))
        b.pop_back();
    if (b.empty())
        return false;
    if (a == b)
        return true;
    if (a.size() <= b.size() || a.compare(0, b.size(), b) != 0)
        return false;
    return b.back() == L'\\' || a[b.size()] == L'\\';
}

fs::path selfPath()
{
    std::vector<wchar_t> buffer(MAX_PATH);
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (n < buffer.size())
            return fs::path(std::wstring(buffer.data(), n));
        buffer.resize(buffer.size() * 2);
    }
}

std::optional<std::string> readSmallFile(const fs::path& p, size_t max)
{
    HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return std::nullopt;
    LARGE_INTEGER size{};
    std::optional<std::string> out;
    if (GetFileSizeEx(f, &size) && static_cast<uint64_t>(size.QuadPart) <= max) {
        std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
        DWORD got = 0;
        if (bytes.empty() || ReadFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &got, nullptr)) {
            bytes.resize(got);
            out = std::move(bytes);
        }
    }
    CloseHandle(f);
    return out;
}

std::wstring quoteArgument(const std::wstring& arg)
{
    // The rules CommandLineToArgvW reads by: backslashes are plain unless they come before a quote, where each one
    // is doubled and the quote escaped; so are those before the closing quote.
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        if (c == L'"') {
            out.append(slashes * 2 + 1, L'\\');
            out += L'"';
        } else {
            out.append(slashes, L'\\');
            out += c;
        }
        slashes = 0;
    }
    out.append(slashes * 2, L'\\');
    out += L'"';
    return out;
}

std::optional<std::wstring> env(const wchar_t* name)
{
    DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (n == 0)
        return std::nullopt;
    std::wstring out(n, L'\0');
    n = GetEnvironmentVariableW(name, out.data(), n);
    out.resize(n);
    if (out.empty())
        return std::nullopt;
    return out;
}

// --- registry ---------------------------------------------------------------------------------

RegKey& RegKey::operator=(RegKey&& o) noexcept
{
    if (this != &o) {
        if (m_key)
            RegCloseKey(m_key);
        m_key = o.m_key;
        o.m_key = nullptr;
    }
    return *this;
}

RegKey::~RegKey()
{
    if (m_key)
        RegCloseKey(m_key);
}

RegKey RegKey::open(const std::wstring& path, REGSAM access)
{
    RegKey k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, access, &k.m_key) != ERROR_SUCCESS)
        k.m_key = nullptr;
    return k;
}

RegKey RegKey::create(const std::wstring& path)
{
    RegKey k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &k.m_key, nullptr) != ERROR_SUCCESS)
        k.m_key = nullptr;
    return k;
}

bool RegKey::exists(const std::wstring& path)
{
    return static_cast<bool>(open(path));
}

void RegKey::removeTree(const std::wstring& path)
{
    RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, path.c_str());
}

void RegKey::removeIfEmpty(const std::wstring& path)
{
    RegKey k = open(path);
    if (!k)
        return;
    DWORD subkeys = 0, values = 0;
    if (RegQueryInfoKeyW(k.m_key, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, &values, nullptr, nullptr, nullptr, nullptr) !=
        ERROR_SUCCESS)
        return;
    k = RegKey();
    if (subkeys == 0 && values == 0)
        RegDeleteKeyW(HKEY_CURRENT_USER, path.c_str());
}

void RegKey::removeValue(const std::wstring& path, const std::wstring& name)
{
    RegKey k = open(path, KEY_SET_VALUE);
    if (k)
        k.remove(name);
}

std::optional<std::wstring> RegKey::string(const std::wstring& name) const
{
    if (!m_key)
        return std::nullopt;
    DWORD type = 0, bytes = 0;
    if (RegQueryValueExW(m_key, name.c_str(), nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ))
        return std::nullopt;
    std::wstring out(bytes / sizeof(wchar_t) + 1, L'\0');
    bytes = static_cast<DWORD>(out.size() * sizeof(wchar_t));
    if (RegQueryValueExW(m_key, name.c_str(), nullptr, &type, reinterpret_cast<BYTE*>(out.data()), &bytes) != ERROR_SUCCESS)
        return std::nullopt;
    out.resize(wcsnlen(out.c_str(), out.size()));
    return out;
}

std::optional<DWORD> RegKey::dword(const std::wstring& name) const
{
    DWORD type = 0, value = 0, bytes = sizeof(value);
    if (!m_key || RegQueryValueExW(m_key, name.c_str(), nullptr, &type, reinterpret_cast<BYTE*>(&value), &bytes) != ERROR_SUCCESS ||
        type != REG_DWORD)
        return std::nullopt;
    return value;
}

std::optional<uint64_t> RegKey::qword(const std::wstring& name) const
{
    DWORD type = 0, bytes = sizeof(uint64_t);
    uint64_t value = 0;
    if (!m_key || RegQueryValueExW(m_key, name.c_str(), nullptr, &type, reinterpret_cast<BYTE*>(&value), &bytes) != ERROR_SUCCESS ||
        type != REG_QWORD)
        return std::nullopt;
    return value;
}

bool RegKey::hasValue(const std::wstring& name) const
{
    return m_key && RegQueryValueExW(m_key, name.c_str(), nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

bool RegKey::setString(const std::wstring& name, const std::wstring& value)
{
    return m_key && RegSetValueExW(m_key, name.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                                   static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool RegKey::setDword(const std::wstring& name, DWORD value)
{
    return m_key &&
           RegSetValueExW(m_key, name.c_str(), 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)) == ERROR_SUCCESS;
}

bool RegKey::setQword(const std::wstring& name, uint64_t value)
{
    return m_key &&
           RegSetValueExW(m_key, name.c_str(), 0, REG_QWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)) == ERROR_SUCCESS;
}

bool RegKey::setNone(const std::wstring& name)
{
    return m_key && RegSetValueExW(m_key, name.c_str(), 0, REG_NONE, nullptr, 0) == ERROR_SUCCESS;
}

bool RegKey::remove(const std::wstring& name)
{
    return m_key && RegDeleteValueW(m_key, name.c_str()) == ERROR_SUCCESS;
}

// --- log --------------------------------------------------------------------------------------

namespace {

std::mutex g_logLock;
HANDLE g_log = nullptr;
std::wstring g_profile, g_profileShort;  // C:\Users\name, and its 8.3 spelling (C:\Users\NAME~1) that TEMP may use
std::wstring g_user;

void replaceAll(std::wstring& s, const std::wstring& what, const std::wstring& with)
{
    if (what.size() < 2)
        return;
    std::wstring low = lower(s);
    std::wstring key = lower(what);
    std::wstring out;
    size_t from = 0;
    for (size_t at = low.find(key); at != std::wstring::npos; at = low.find(key, from)) {
        out.append(s, from, at - from);
        out += with;
        from = at + key.size();
    }
    if (from == 0)
        return;
    out.append(s, from);
    s = std::move(out);
}

}  // namespace

std::wstring redact(std::wstring s)
{
    replaceAll(s, g_profile, L"%USERPROFILE%");
    replaceAll(s, g_profileShort, L"%USERPROFILE%");
    replaceAll(s, g_user, L"<user>");
    return s;
}

void logInit(const wchar_t* name)
{
    std::lock_guard lock(g_logLock);
    if (g_log)
        return;
    g_profile = env(L"USERPROFILE").value_or(L"");
    if (!g_profile.empty()) {
        wchar_t shortName[MAX_PATH];
        DWORD sn = GetShortPathNameW(g_profile.c_str(), shortName, MAX_PATH);
        if (sn && sn < MAX_PATH && lower(std::wstring(shortName, sn)) != lower(g_profile))
            g_profileShort.assign(shortName, sn);
    }
    wchar_t user[UNLEN + 1];
    DWORD n = UNLEN + 1;
    if (GetUserNameW(user, &n))
        g_user = user;
    std::wstring path;
#ifdef PORTAL_INSTALLER_TEST_HOOKS
    if (auto box = env(L"PORTAL_INSTALLER_SANDBOX")) {
        // A test run keeps its log in its own folder, beside everything else it touches.
        std::wstring dir = *box + L"\\Temp";
        CreateDirectoryW(box->c_str(), nullptr);
        CreateDirectoryW(dir.c_str(), nullptr);
        path = dir + L"\\" + name;
    } else
#endif
    {
        wchar_t temp[MAX_PATH + 1], full[MAX_PATH + 1];
        DWORD t = GetTempPathW(MAX_PATH + 1, temp);
        if (t == 0 || t > MAX_PATH)
            return;
        // the long spelling: an 8.3 TEMP (C:\Users\NAME~1\...) holds part of the user name
        DWORD f = GetLongPathNameW(temp, full, MAX_PATH + 1);
        path = std::wstring(f && f <= MAX_PATH ? full : temp) + name;
    }
    // Kept to the last few runs: start over past 256 KB.
    WIN32_FILE_ATTRIBUTE_DATA data{};
    bool fresh = !GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) || data.nFileSizeHigh || data.nFileSizeLow > 256 * 1024;
    g_log = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, fresh ? CREATE_ALWAYS : OPEN_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (g_log == INVALID_HANDLE_VALUE)
        g_log = nullptr;
}

void logLine(std::wstring_view line)
{
    std::lock_guard lock(g_logLock);
    if (!g_log)
        return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t stamp[64];
    swprintf_s(stamp, L"%04u-%02u-%02u %02u:%02u:%02u.%03u [%lu] ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
               t.wMilliseconds, GetCurrentProcessId());
    std::string out = narrow(stamp) + narrow(redact(std::wstring(line))) + "\r\n";
    DWORD written = 0;
    WriteFile(g_log, out.data(), static_cast<DWORD>(out.size()), &written, nullptr);
}

void logLine(std::string_view line)
{
    logLine(std::wstring_view(widen(line)));
}

}  // namespace installer
