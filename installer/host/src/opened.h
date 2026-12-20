// SPDX-License-Identifier: GPL-3.0-only
// Whether Portal really opened after it was started (tools/dev/INSTALLER.md, "Opening Portal afterwards").
//
// Portal 2.1.2 and later write %LOCALAPPDATA%\PortalLauncher\startup.txt while they start: the state (starting,
// open, stuck or crashed), what the start was doing, its pid and an error code. Older ones write nothing, so their
// window is what tells. The small PortalOpening window 2.1.2 and later show while starting is never taken for it.
#pragma once

#include "util.h"

#include <string>

namespace installer {

struct Opened {
    std::string state;  // open, stuck, crashed, or starting when a minute went by without an answer
    std::string doing;  // what the start was busy with, in words that follow "while"
    std::string code;   // an error code in hex, empty when there is none
};

// What Portal's last start wrote in startup.txt, whenever it wrote it; nothing when there is no note.
std::optional<Opened> lastStart();

class OpenWatch {
   public:
    // Right before Portal is started from `dir`.
    void begin(const fs::path& dir);
    bool watching() const { return m_watching; }
    // Looked at a few times a second. The answer, once there is one (then it stops watching).
    std::optional<Opened> poll();
    void stop() { m_watching = false; }

   private:
    std::optional<Opened> finish(Opened o);

    fs::path m_dir, m_file;
    std::optional<FILETIME> m_before;  // when the note there before this start was written
    ULONGLONG m_started = 0, m_goneSince = 0;
    std::string m_doing;
    bool m_watching = false;
};

}  // namespace installer
