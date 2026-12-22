// SPDX-License-Identifier: GPL-3.0-only
#include "MemoryAdvice.h"

#include <algorithm>

#include "portalsettings/MemoryAdvice.h"

namespace Onboarding {

int firstRunMemory(qint64 ramMb, int currentMb, int stockMb)
{
    if (ramMb < 1024 || currentMb != stockMb)
        return 0;
    const PortalSettings::MemoryPlan plan = PortalSettings::memoryAdvice(ramMb);
    const int wanted = std::max(1024, std::min(plan.defaultMb, plan.ceilingMb));
    return wanted == currentMb ? 0 : wanted;
}

bool memoryWasChosen(int currentMb, int stockMb, int byPortalMb)
{
    if (currentMb <= 0 || currentMb == stockMb)
        return false;
    // The advice for 8 to 16, 24 and 32 GB. The PC may have another amount now than it had on the first run, so asking what
    // a first run would write today is no answer.
    if (byPortalMb == NotNoted)
        return currentMb != 3072 && currentMb != 5120 && currentMb != 6144;
    return currentMb != byPortalMb;
}

}  // namespace Onboarding
