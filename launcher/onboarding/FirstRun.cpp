// SPDX-License-Identifier: GPL-3.0-only
#include "FirstRun.h"

namespace Onboarding {

Variant decide(const Facts& facts)
{
    if (facts.seen == QLatin1String(kStarted))
        return Variant::Fresh;
    if (fromName(facts.seen) != Variant::None)
        return Variant::None;
    // Instances are what make someone an existing user. An account alone is
    // not: the flow's sign-in step simply shows it as done.
    return facts.instances > 0 ? Variant::Returning : Variant::Fresh;
}

QString nameOf(Variant variant)
{
    switch (variant) {
        case Variant::Fresh:
            return QStringLiteral("fresh");
        case Variant::Returning:
            return QStringLiteral("returning");
        case Variant::None:
            break;
    }
    return {};
}

Variant fromName(const QString& name)
{
    if (name == QLatin1String("fresh"))
        return Variant::Fresh;
    if (name == QLatin1String("returning"))
        return Variant::Returning;
    return Variant::None;
}

}  // namespace Onboarding
