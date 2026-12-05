// SPDX-License-Identifier: GPL-3.0-only
#include "LaunchOutfit.h"

namespace Wardrobe {

LaunchWear decideLaunchWear(const LaunchFacts& facts)
{
    if (!facts.hasOutfit)
        return LaunchWear::NoOutfit;
    // Offline play never sees the account's skin, so changing it would only surprise.
    if (facts.offline)
        return LaunchWear::Offline;
    if (!facts.signedIn || facts.wardrobeProfile.isEmpty())
        return LaunchWear::SignedOut;
    // A launch that will ask which account to use is not known to be this one.
    if (facts.launchProfile.isEmpty() || facts.launchProfile != facts.wardrobeProfile)
        return LaunchWear::OtherAccount;
    if (facts.reading)
        return LaunchWear::Wait;
    if (!facts.skinSaved)
        return LaunchWear::SkinGone;
    if (facts.busy)
        return LaunchWear::Busy;
    return LaunchWear::Wear;
}

QString launchProfile(const QString& namedForLaunch, const QString& instanceProfile, bool instanceProfileSignedIn, const QString& defaultProfile)
{
    if (!namedForLaunch.isEmpty())
        return namedForLaunch;
    if (!instanceProfile.isEmpty() && instanceProfileSignedIn)
        return instanceProfile;
    return defaultProfile;
}

}  // namespace Wardrobe
