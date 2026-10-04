// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QtGlobal>

namespace PortalSettings {

// What "how much RAM this PC has" means for the game. The settings page, the
// instance page and setup read these numbers and keep none of their own.
struct MemoryPlan {
    // The range that suits most modpacks; defaultMb sits inside it.
    int minMb = 0;
    int maxMb = 0;
    int defaultMb = 0;
    // Below this most modpacks will not start.
    int floorMb = 0;
    // The most it suggests handing to the game: a quarter of the RAM stays free.
    int ceilingMb = 0;
};

MemoryPlan memoryAdvice(qint64 ramMb);

}  // namespace PortalSettings
