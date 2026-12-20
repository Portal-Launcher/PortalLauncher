// SPDX-License-Identifier: GPL-3.0-only
#include "holders.h"

#include <restartmanager.h>

namespace installer {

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
                h.app = p.strAppName;
                if (Handle proc{ OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, h.pid) }) {
                    wchar_t path[MAX_PATH * 2];
                    DWORD n = MAX_PATH * 2;
                    if (QueryFullProcessImageNameW(proc.get(), 0, path, &n))
                        h.exe = lower(fs::path(std::wstring(path, n)).filename().native());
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
