// SPDX-License-Identifier: GPL-3.0-only
#include "processes.h"

#include "registration.h"

#include <tlhelp32.h>

#include <algorithm>

namespace installer {

std::vector<DWORD> portalProcesses(const fs::path& dir)
{
    std::vector<DWORD> out;
    if (dir.empty())
        return out;
    std::error_code ec;
    std::wstring prefix = lower(fs::weakly_canonical(fs::absolute(dir, ec), ec).native());
    while (!prefix.empty() && prefix.back() == L'\\')
        prefix.pop_back();
    prefix += L'\\';
    Handle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snap)
        return out;
    DWORD self = GetCurrentProcessId();
    PROCESSENTRY32W pe{ sizeof(pe) };
    for (BOOL ok = Process32FirstW(snap.get(), &pe); ok; ok = Process32NextW(snap.get(), &pe)) {
        if (pe.th32ProcessID == self || pe.th32ProcessID == 0)
            continue;
        // Cheap first: only programs Portal ships can be in its folder, and they all end in .exe.
        Handle p(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID));
        if (!p)
            continue;
        wchar_t path[MAX_PATH * 4];
        DWORD n = MAX_PATH * 4;
        if (!QueryFullProcessImageNameW(p.get(), 0, path, &n))
            continue;
        std::wstring image = lower(std::wstring(path, n));
        if (image.size() > prefix.size() && image.compare(0, prefix.size(), prefix) == 0 &&
            lower(std::wstring(pe.szExeFile)) != lower(std::wstring(kInstallerExe)))
            out.push_back(pe.th32ProcessID);
    }
    return out;
}

bool portalRunning(const fs::path& dir)
{
    return !portalProcesses(dir).empty();
}

namespace {

struct CloseRequest {
    const std::vector<DWORD>* pids;
};

BOOL CALLBACK closeWindow(HWND hwnd, LPARAM lp)
{
    auto* req = reinterpret_cast<CloseRequest*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (std::find(req->pids->begin(), req->pids->end(), pid) != req->pids->end() && GetWindow(hwnd, GW_OWNER) == nullptr)
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    return TRUE;
}

}  // namespace

bool closePortal(const fs::path& dir, DWORD waitMs, bool force)
{
    std::vector<DWORD> pids = portalProcesses(dir);
    if (pids.empty())
        return true;
    logLine(L"asking Portal Launcher to close");
    CloseRequest req{ &pids };
    EnumWindows(closeWindow, reinterpret_cast<LPARAM>(&req));
    ULONGLONG until = GetTickCount64() + waitMs;
    while (GetTickCount64() < until) {
        if (!portalRunning(dir))
            return true;
        Sleep(100);
    }
    if (!force)
        return !portalRunning(dir);
    for (DWORD pid : portalProcesses(dir)) {
        Handle p(OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid));
        if (p) {
            logLine(L"ending a Portal Launcher process that did not close");
            TerminateProcess(p.get(), 1);
            WaitForSingleObject(p.get(), 5000);
        }
    }
    return !portalRunning(dir);
}

bool waitForProcess(DWORD pid, DWORD waitMs)
{
    Handle p(OpenProcess(SYNCHRONIZE, FALSE, pid));
    if (!p)
        return GetLastError() == ERROR_INVALID_PARAMETER;  // no such process: it is gone already
    return WaitForSingleObject(p.get(), waitMs) == WAIT_OBJECT_0;
}

bool launchPortal(const fs::path& dir)
{
    fs::path exe = dir / kLauncherExe;
    std::wstring line = L"\"" + exe.native() + L"\"";
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_DEFAULT_ERROR_MODE | CREATE_BREAKAWAY_FROM_JOB, nullptr,
                        dir.c_str(), &si, &pi)) {
        // Outside a job that allows breaking away, try again inside it.
        if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_DEFAULT_ERROR_MODE, nullptr, dir.c_str(), &si, &pi)) {
            logLine(L"Portal Launcher could not be started: " + std::to_wstring(GetLastError()));
            return false;
        }
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    logLine(L"started Portal Launcher, process " + std::to_wstring(pi.dwProcessId));
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

}  // namespace installer
