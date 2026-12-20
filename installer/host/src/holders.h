// SPDX-License-Identifier: GPL-3.0-only
// Which programs hold files open, from Windows' Restart Manager: the question every installer asks before it
// replaces files that may be in use (Minecraft's java.exe keeps Portal's agent jars open while a game runs).
#pragma once

#include "util.h"

#include <vector>

namespace installer {

struct Holder {
    DWORD pid = 0;
    std::wstring description;  // the program's own name, its version information's FileDescription; may be empty
    std::wstring exe;          // its program's file name, in lower case
    // A Minecraft game: Java, which is what holds Portal's files while a game runs.
    bool game() const { return exe == L"java.exe" || exe == L"javaw.exe"; }
};

// Every other process that has one of `files` open. Empty when none does, or when Windows cannot tell.
std::vector<Holder> holdersOf(const std::vector<fs::path>& files);

}  // namespace installer
