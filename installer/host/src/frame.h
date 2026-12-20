// SPDX-License-Identifier: GPL-3.0-only
// The frameless window both of the installer's windows use: rounded, with the system's shadow, Mica on
// Windows 11 and a matching solid colour on Windows 10.
#pragma once

#include "util.h"

namespace installer {

DWORD windowsBuild();
bool hasMica();

// Window styles for a frameless window that still minimizes, animates, shows its system menu and casts the
// system shadow. WM_NCCALCSIZE must return 0 for it (see frameNcCalcSize).
inline constexpr DWORD kFrameStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;

void applyFrame(HWND hwnd, bool dark);
// Where a window of `dipW` x `dipH` goes: centred on the monitor the pointer is on, in that monitor's pixels.
RECT placeCentered(int dipW, int dipH);
// Paints the client area as the backdrop: transparent over Mica, the solid colour elsewhere.
void paintBackdrop(HWND hwnd, HDC dc, bool dark);

}  // namespace installer
