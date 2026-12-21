// SPDX-License-Identifier: GPL-3.0-only
// The system's look: dark or light, the accent, motion, contrast, scale, language.
#pragma once

#include "json.h"
#include "util.h"

#include <string>
#include <vector>

namespace installer {

struct SystemLook {
    bool dark = true;
    COLORREF accent = RGB(0x4C, 0xC2, 0xFF);  // Windows' accent
    // Portal's accent, which the launcher mirrors to HKCU\Software\PortalLauncher\Accent; the page is violet
    // without one. (The installer never reads the launcher's data folder.)
    std::optional<COLORREF> portalAccent;
    bool reducedMotion = false;
    bool highContrast = false;
    double scale = 1.0;
    // The regional format (dates, numbers), as BCP 47.
    std::string lang = "en-US";
    // The display languages the person chose in Windows, best first (de-DE, en-US): the words follow these.
    std::vector<std::string> ui;
};

SystemLook readSystemLook(HWND hwnd);
json::Value toJson(const SystemLook& s);
// The page's own window colour (installer/ui/style.css, --window), or the system's in high contrast: what
// the window shows from its first frame until the page, which is the same colour, is drawn over it.
COLORREF backdropColor(bool dark);
// Portal's violet, or its accent when the launcher has one.
COLORREF portalAccent(const SystemLook& s);
// Whether a sound would be heard: not when the sound scheme is No Sounds, or the speakers are muted or
// missing. Asks the audio service, so it runs off the window's thread.
bool soundsOn();

}  // namespace installer
