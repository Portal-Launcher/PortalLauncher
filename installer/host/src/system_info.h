// SPDX-License-Identifier: GPL-3.0-only
// The system's look: dark or light, the accent, motion, contrast, scale, language.
#pragma once

#include "json.h"
#include "util.h"

namespace installer {

struct SystemLook {
    bool dark = true;
    COLORREF accent = RGB(0x4C, 0xC2, 0xFF);
    bool reducedMotion = false;
    bool highContrast = false;
    double scale = 1.0;
    std::string lang = "en-US";
};

SystemLook readSystemLook(HWND hwnd);
json::Value toJson(const SystemLook& s);
// The colour the window is painted while the page loads, and on Windows 10 where there is no Mica.
COLORREF backdropColor(bool dark);

}  // namespace installer
