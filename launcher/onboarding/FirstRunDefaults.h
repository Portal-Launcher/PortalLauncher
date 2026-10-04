// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QVariantMap>

namespace Onboarding {

// What the launcher knows when the new window starts, to decide which
// settings the widget setup wizard would have asked about.
struct DefaultsFacts {
    bool javaDownloader = false;     // this build can fetch Java
    bool autoJavaDownload = false;   // the setting as it stands
    bool javaUsable = false;         // the configured Java path points at something that runs
    bool userAskedAboutJava = false;
    bool appThemeValid = true;
    bool iconThemeValid = true;
    QString systemAppTheme;          // the widget theme that matches the system: "dark", "bright" or "system"
    QString hostName;
    QString lastHostName;
};

// The settings to write instead of showing the widget wizard, as key to value.
// Language is not in here: the launcher already takes the system language by
// itself while the setting is empty. The widget themes only matter to the
// older dialogs, so they get the same defaults the wizard would have picked.
QVariantMap defaultSettings(const DefaultsFacts& facts);

// Reads those facts from the running launcher and writes the settings. Called
// where the widget wizard would have opened, when the new window is in use.
void applyDefaultsInsteadOfWizard();

}  // namespace Onboarding
