// SPDX-License-Identifier: GPL-3.0-only
#include "OnboardingSettings.h"

#include "FirstRun.h"
#include "settings/SettingsObject.h"

namespace Onboarding {

void registerSettings(SettingsObject* settings)
{
    auto add = [settings](const char* key, const QVariant& value) {
        if (!settings->contains(QString::fromLatin1(key)))
            settings->registerSetting(QString::fromLatin1(key), value);
    };
    add(kSeenKey, QString());
    add("ShellTheme", QString());
    add("ShellAccent", QString());
    add("ShellScale", 1.0);
    add("ShellReduceMotion", false);
}

}  // namespace Onboarding
