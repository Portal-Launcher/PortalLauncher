// SPDX-License-Identifier: GPL-3.0-only
// The frameless window both of the installer's windows use: rounded on Windows 11, with the system's shadow,
// painted the page's own window colour.
#pragma once

#include "util.h"

namespace installer {

DWORD windowsBuild();
// Windows 11 (its fonts and its round corners).
bool hasMica();

// Window styles for a frameless window that still minimizes, animates, shows its system menu and casts the
// system shadow. WM_NCCALCSIZE must return 0 for it (see frameNcCalcSize).
inline constexpr DWORD kFrameStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;

void applyFrame(HWND hwnd, bool dark);
// Where a window of `dipW` x `dipH` goes: centred on the monitor the pointer is on, in that monitor's pixels.
// On a work area smaller than that it shrinks, but not below `minW` x `minH`.
RECT placeCentered(int dipW, int dipH, int minW = 0, int minH = 0);
// Paints the client area the page's window colour (backdropColor).
void paintBackdrop(HWND hwnd, HDC dc, bool dark);

}  // namespace installer
