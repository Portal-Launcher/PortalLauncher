// SPDX-License-Identifier: GPL-3.0-only
// Small things every part of the installer uses: strings, handles, the registry, the log.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace installer {

namespace fs = std::filesystem;

std::wstring widen(std::string_view utf8);
std::string narrow(std::wstring_view wide);
std::string pathUtf8(const fs::path& p);
fs::path pathFromUtf8(std::string_view utf8);
std::wstring lower(std::wstring s);

// True when `inner` is `outer` or inside it (both made absolute and compared without case).
bool pathWithin(const fs::path& inner, const fs::path& outer);

fs::path selfPath();
// One argument, quoted so CommandLineToArgvW gives it back exactly.
std::wstring quoteArgument(const std::wstring& arg);
std::optional<std::wstring> env(const wchar_t* name);
// A small file's bytes, shared with whoever writes it; nothing when it is missing or larger than `max`.
std::optional<std::string> readSmallFile(const fs::path& p, size_t max = 1 << 20);

class Handle {
   public:
    Handle() = default;
    explicit Handle(HANDLE h) : m_h(h == INVALID_HANDLE_VALUE ? nullptr : h) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& o) noexcept : m_h(o.release()) {}
    Handle& operator=(Handle&& o) noexcept
    {
        if (this != &o) {
            reset();
            m_h = o.release();
        }
        return *this;
    }
    ~Handle() { reset(); }
    HANDLE get() const { return m_h; }
    explicit operator bool() const { return m_h != nullptr; }
    HANDLE release()
    {
        HANDLE h = m_h;
        m_h = nullptr;
        return h;
    }
    void reset()
    {
        if (m_h)
            CloseHandle(m_h);
        m_h = nullptr;
    }

   private:
    HANDLE m_h = nullptr;
};

// A key under HKEY_CURRENT_USER (which a test sandbox points at a throwaway hive).
class RegKey {
   public:
    RegKey() = default;
    RegKey(const RegKey&) = delete;
    RegKey& operator=(const RegKey&) = delete;
    RegKey(RegKey&& o) noexcept : m_key(o.m_key) { o.m_key = nullptr; }
    RegKey& operator=(RegKey&& o) noexcept;
    ~RegKey();

    static RegKey open(const std::wstring& path, REGSAM access = KEY_READ);
    static RegKey create(const std::wstring& path);
    static bool exists(const std::wstring& path);
    // Deletes the key and everything under it.
    static void removeTree(const std::wstring& path);
    // Deletes the key only when it has no values and no subkeys left.
    static void removeIfEmpty(const std::wstring& path);
    static void removeValue(const std::wstring& path, const std::wstring& name);

    explicit operator bool() const { return m_key != nullptr; }
    HKEY get() const { return m_key; }

    std::optional<std::wstring> string(const std::wstring& name) const;
    std::optional<DWORD> dword(const std::wstring& name) const;
    std::optional<uint64_t> qword(const std::wstring& name) const;
    bool hasValue(const std::wstring& name) const;
    bool setString(const std::wstring& name, const std::wstring& value);
    bool setDword(const std::wstring& name, DWORD value);
    bool setQword(const std::wstring& name, uint64_t value);
    bool setNone(const std::wstring& name);  // an empty REG_NONE value, as NSIS's WriteRegNone writes
    bool remove(const std::wstring& name);

   private:
    HKEY m_key = nullptr;
};

// The log: %TEMP%\PortalLauncherInstaller.log, kept short. Paths are written with the profile folder as
// %USERPROFILE% and the account name taken out, so a log can be shared.
void logInit(const wchar_t* name = L"PortalLauncherInstaller.log");
void logLine(std::wstring_view line);
void logLine(std::string_view line);
std::wstring redact(std::wstring s);

}  // namespace installer
