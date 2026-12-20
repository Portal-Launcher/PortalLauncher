// SPDX-License-Identifier: GPL-3.0-only
#include "StorageMath.h"

#include <algorithm>

namespace PortalSettings {

namespace {

constexpr qint64 DAY_MS = 86400000;

qint64 since(const InstanceUse& use)
{
    return use.lastPlayedMs > 0 ? use.lastPlayedMs : use.createdMs;
}

}  // namespace

int idleDays(const InstanceUse& use, qint64 nowMs)
{
    // Never started and no known time it was added: nothing says it has been idle.
    if (since(use) <= 0)
        return 0;
    const qint64 idle = std::max<qint64>(0, nowMs - since(use));
    return static_cast<int>(idle / DAY_MS);
}

bool isStale(const InstanceUse& use, qint64 nowMs, int months)
{
    if (since(use) <= 0)
        return false;
    // A month is 30.44 days, so "6 months" is the same wherever it is said.
    const double limit = months * 30.44 * static_cast<double>(DAY_MS);
    return static_cast<double>(nowMs - since(use)) > limit;
}

void sortBiggestFirst(QList<InstanceUse>& uses)
{
    std::stable_sort(uses.begin(), uses.end(), [](const InstanceUse& a, const InstanceUse& b) { return a.bytes > b.bytes; });
}

QList<Part> partsInOrder(qint64 instances, qint64 pool, qint64 caches, qint64 java, qint64 backups, qint64 archives)
{
    QList<Part> parts = { { QStringLiteral("instances"), instances },
                          { QStringLiteral("pool"), pool },
                          { QStringLiteral("caches"), caches },
                          { QStringLiteral("java"), java },
                          { QStringLiteral("backups"), backups } };
    if (archives > 0)
        parts.append({ QStringLiteral("archives"), archives });
    return parts;
}

qint64 totalOf(const QList<Part>& parts)
{
    qint64 total = 0;
    for (const Part& part : parts)
        total += part.bytes;
    return total;
}

qint64 staleBytes(const QList<InstanceUse>& uses, qint64 nowMs, int months)
{
    qint64 total = 0;
    for (const InstanceUse& use : uses) {
        if (isStale(use, nowMs, months))
            total += use.bytes;
    }
    return total;
}

}  // namespace PortalSettings
