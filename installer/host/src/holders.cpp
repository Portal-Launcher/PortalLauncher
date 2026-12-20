// SPDX-License-Identifier: GPL-3.0-only
#include "holders.h"

#include <restartmanager.h>

#include <cwctype>
#include <vector>

namespace installer {

namespace {

// The FileDescription of a program's version information, in its first language: what people call it.
std::wstring describe(const fs::path& exe)
{
    DWORD ignored = 0;
    DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &ignored);
    if (!size)
        return {};
    std::vector<BYTE> info(size);
    if (!GetFileVersionInfoW(exe.c_str(), 0, size, info.data()))
        return {};
    struct Translation {
        WORD language, codePage;
    }* t = nullptr;
    UINT n = 0;
    if (!VerQueryValueW(info.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&t), &n) || n < sizeof(Translation))
        return {};
    wchar_t key[64];
    swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\FileDescription", t->language, t->codePage);
    wchar_t* text = nullptr;
    if (!VerQueryValueW(info.data(), key, reinterpret_cast<void**>(&text), &n) || !text || n <= 1)
        return {};
    std::wstring s(text, wcsnlen(text, n));
    while (!s.empty() && iswspace(s.back()))
        s.pop_back();
    return s.size() > 80 ? std::wstring() : s;
}

}  // namespace

std::vector<Holder> holdersOf(const std::vector<fs::path>& files)
{
    std::vector<Holder> out;
    if (files.empty())
        return out;
    DWORD session = 0;
    WCHAR key[CCH_RM_SESSION_KEY + 1]{};
    if (RmStartSession(&session, 0, key) != ERROR_SUCCESS)
        return out;
    std::vector<LPCWSTR> names;
    names.reserve(files.size());
    for (const fs::path& f : files)
        names.push_back(f.c_str());
    if (RmRegisterResources(session, static_cast<UINT>(names.size()), names.data(), 0, nullptr, 0, nullptr) == ERROR_SUCCESS) {
        std::vector<RM_PROCESS_INFO> info(8);
        for (int tries = 0; tries < 4; ++tries) {
            UINT needed = 0, count = static_cast<UINT>(info.size());
            DWORD reasons = 0;
            DWORD r = RmGetList(session, &needed, &count, info.data(), &reasons);
            if (r == ERROR_MORE_DATA) {
                info.resize(needed + 4);  // more may open between the two calls
                continue;
            }
            if (r != ERROR_SUCCESS)
                break;
            DWORD self = GetCurrentProcessId();
            for (UINT i = 0; i < count; ++i) {
                const RM_PROCESS_INFO& p = info[i];
                // Only what the person can close: a service, Explorer or Windows itself is not waited for (the
                // swap's own retries outlast a scanner's moment with a file).
                if (p.Process.dwProcessId == self || p.ApplicationType == RmService || p.ApplicationType == RmExplorer ||
                    p.ApplicationType == RmCritical)
                    continue;
                Holder h;
                h.pid = p.Process.dwProcessId;
                if (Handle proc{ OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, h.pid) }) {
                    wchar_t path[MAX_PATH * 2];
                    DWORD n = MAX_PATH * 2;
                    if (QueryFullProcessImageNameW(proc.get(), 0, path, &n)) {
                        fs::path image(std::wstring(path, n));
                        h.exe = lower(image.filename().native());
                        h.description = describe(image);
                    }
                }
                out.push_back(std::move(h));
            }
            break;
        }
    }
    RmEndSession(session);
    return out;
}

}  // namespace installer
