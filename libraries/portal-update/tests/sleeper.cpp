// SPDX-License-Identifier: GPL-3.0-only
// Sleeps, for the tests: copied into an install and started from there, it is a Portal that is running.
#include <windows.h>

#include <cstdlib>

int main(int argc, char** argv)
{
    Sleep(argc > 1 ? static_cast<DWORD>(std::strtoul(argv[1], nullptr, 10)) : 60000);
    return 0;
}
