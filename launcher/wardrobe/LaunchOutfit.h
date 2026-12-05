// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

// An outfit can be tied to instances, so pressing Play on one of them puts the
// outfit on first. This decides whether a launch should do that. It is kept apart
// from the backend so the rules can be tested without an account or a game.
namespace Wardrobe {

enum class LaunchWear {
    Wear,          // put it on
    Wait,          // the skins folder is still being read; ask again once it is
    NoOutfit,      // nothing is tied to this instance
    SkinGone,      // the outfit's skin is no longer in the wardrobe
    Offline,       // an offline launch has no skin to change
    SignedOut,     // the wardrobe has no Microsoft account to dress
    OtherAccount,  // the game plays as an account the wardrobe does not dress
    Busy,          // another skin is already on its way to the account
};

struct LaunchFacts {
    bool hasOutfit = false;
    bool skinSaved = false;
    bool reading = false;
    bool offline = false;
    bool signedIn = false;
    bool busy = false;
    QString launchProfile;    // the profile the game will play as, empty when the launch will ask
    QString wardrobeProfile;  // the profile the wardrobe puts skins on
};

LaunchWear decideLaunchWear(const LaunchFacts& facts);

// Which profile a launch plays as, by the launcher's own rule: an account named for this
// launch, else the one the instance is set to (when that account is still signed in),
// else the default. Empty when none of them is known, and the launch will ask.
QString launchProfile(const QString& namedForLaunch, const QString& instanceProfile, bool instanceProfileSignedIn, const QString& defaultProfile);

}  // namespace Wardrobe
