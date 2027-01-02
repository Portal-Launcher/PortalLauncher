// SPDX-License-Identifier: GPL-3.0-only
#pragma once

class QQuickWindow;

namespace Portal {

// The graphics device the window draws with (Direct3D 11; elsewhere these do nothing and Qt makes its own).
//
// Waking the driver and making the device took a good part of the time before the first frame, and the window only
// asks for it once its scene is loaded. warmGraphics() does that on a thread of its own as soon as it is known that a
// window is coming. giveGraphics() hands the device to the window, before the window draws for the first time.
// Made here and not by Qt for a second reason: the driver keeps the copy of every picture that went up to the card,
// 160 MB of them once in a test, until it is told that this is a good moment to let go. The window says so a moment
// after it has stopped drawing (IDXGIDevice3::Trim), and Qt has no way to.
// dropGraphics() lets the device go once the window's scene graph is gone. The driver is unloaded with it, and a thread
// of Nvidia's that wakes a hundred times a second for as long as there is a device.
//
// PORTAL_GPU_WARM=0 leaves all of it to Qt, to compare.
void warmGraphics();
void giveGraphics(QQuickWindow* window);
// Only the device, to a window that had one before.
void handGraphics(QQuickWindow* window);
void dropGraphics();

}  // namespace Portal
