// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace Portal {

// Waking the graphics driver (loading it and making its first device) took a good
// part of the time before the window's first frame, and the window only asks for it
// once its scene is loaded. warmGraphics() does that on a thread of its own as soon as
// start-up knows the new window is coming, so it happens beside the scene being read;
// releaseWarmGraphics() lets the spare device go once the window has drawn. Windows
// only; elsewhere both do nothing. PORTAL_GPU_WARM=0 turns it off, to compare.
void warmGraphics();
void releaseWarmGraphics();

}  // namespace Portal
