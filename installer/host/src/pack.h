// SPDX-License-Identifier: GPL-3.0-only
// The page, carried inside the program as one resource (tools/pack.cpp makes it). Unpacked once, in memory.
#pragma once

#include "util.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace installer {

class UiPack {
   public:
    struct File {
        std::string_view data;
        const wchar_t* mime = L"application/octet-stream";
    };

    // Unpacks the resource. Safe to call from any thread, once.
    bool load();
    const File* find(std::string_view path) const;

   private:
    std::vector<char> m_data;
    std::unordered_map<std::string, File> m_files;
};

}  // namespace installer
