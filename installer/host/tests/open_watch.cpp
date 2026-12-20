// SPDX-License-Identifier: GPL-3.0-only
// portal-open-watch <install dir> [--safe-mode]: opens Portal from that folder the way the installer's Open Portal
// does (launchPortal) and watches whether it came up (OpenWatch), then prints "state|doing|code|milliseconds".
// For tests/run.ps1, inside a sandbox (PORTAL_INSTALLER_SANDBOX), like the installer itself.
#include "opened.h"
#include "places.h"
#include "processes.h"

#include <objbase.h>

#include <cstdio>
#include <optional>
#include <string>

using namespace installer;

int wmain(int argc, wchar_t** argv)
{
    if (argc < 2)
        return 2;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (!initPlaces() || !places().sandbox)
        return 12;
    fs::path dir = argv[1];
    bool safe = argc > 2 && std::wstring(argv[2]) == L"--safe-mode";
    OpenWatch watch;
    ULONGLONG started = GetTickCount64();
    watch.begin(dir);
    if (!launchPortal(dir, safe ? L"--safe-mode" : L""))
        return 1;
    std::optional<Opened> o;
    while (!(o = watch.poll()))
        Sleep(100);
    std::printf("%s|%s|%s|%llu\n", o->state.c_str(), o->doing.c_str(), o->code.c_str(), GetTickCount64() - started);
    CoUninitialize();
    return 0;
}
