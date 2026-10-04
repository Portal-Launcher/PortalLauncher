// SPDX-License-Identifier: GPL-3.0-only
#include "MemoryAdvice.h"

#include <algorithm>

namespace Onboarding {

namespace {

constexpr int kStep = 512;

int roundDown(quint64 mb)
{
    return static_cast<int>(mb / kStep) * kStep;
}

}  // namespace

MemoryAdvice adviseMemory(quint64 totalMb)
{
    if (totalMb == 0)
        return {};

    const quint64 keep = std::clamp<quint64>(totalMb / 4, 2048, 8192);
    const int top = totalMb > keep ? roundDown(std::min<quint64>(totalMb - keep, 16384)) : 0;
    // A very small PC still gets a slider that moves.
    const int ceiling = std::max(top, kStep * 2);
    const int floor = std::min(1024, ceiling);

    const int half = roundDown(totalMb / 2);
    const int wanted = std::clamp(half, 2048, 8192);
    return { floor, ceiling, std::clamp(wanted, floor, ceiling) };
}

}  // namespace Onboarding
