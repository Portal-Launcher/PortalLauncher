// SPDX-License-Identifier: GPL-3.0-only
#include "MemoryAdvice.h"

#include <algorithm>
#include <cmath>

namespace PortalSettings {

namespace {

double between(double value, double low, double high)
{
    return std::max(low, std::min(high, value));
}

// Round half up, the way the interface rounds, so a number shown in both places agrees.
double snap(double value, double step)
{
    return std::floor(value / step + 0.5) * step;
}

}  // namespace

MemoryPlan memoryAdvice(qint64 ramMb)
{
    const double ram = static_cast<double>(std::max<qint64>(ramMb, 0));
    const double minMb = snap(between(ram / 8, 2048, 4096), 512);
    const double maxMb = snap(between(ram / 4, 3072, 8192), 512);

    MemoryPlan plan;
    plan.minMb = static_cast<int>(minMb);
    plan.maxMb = static_cast<int>(maxMb);
    plan.defaultMb = static_cast<int>(between(snap((minMb + maxMb) / 2, 1024), minMb, maxMb));
    plan.floorMb = 2048;
    plan.ceilingMb = static_cast<int>(snap(ram * 0.75, 512));
    return plan;
}

}  // namespace PortalSettings
