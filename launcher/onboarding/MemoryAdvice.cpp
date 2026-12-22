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

bool memoryWasChosen(qint64 ramMb, int currentMb, int stockMb)
{
    return currentMb > 0 && currentMb != stockMb && currentMb != firstRunMemory(ramMb, stockMb, stockMb);
}

}  // namespace Onboarding
