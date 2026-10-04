// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

namespace Onboarding {

// The settings key that remembers which first-run flow this data folder has
// been shown. Empty until one was shown.
inline constexpr const char* kSeenKey = "ShellOnboarding";
// Stored while the full flow is on its way: someone who closes the launcher in
// the middle gets it again, even though an instance may exist by then.
inline constexpr const char* kStarted = "started";

enum class Variant {
    None,       // nothing to show
    Fresh,      // a new user: the full walk through
    Returning,  // someone with instances already: one short screen
};

struct Facts {
    QString seen;  // what the settings remember: "", "started", "fresh" or "returning"
    int instances = 0;
    int accounts = 0;
};

// What the new window should do on its first run here. A flow that has been
// shown is never shown again by itself; the user can ask for it from the palette.
Variant decide(const Facts& facts);

// The value stored in settings for a variant, and back.
QString nameOf(Variant variant);
Variant fromName(const QString& name);

}  // namespace Onboarding
