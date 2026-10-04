// SPDX-License-Identifier: GPL-3.0-only
#pragma once

class SettingsObject;

namespace Onboarding {

// The settings the first-run flow owns, and the appearance ones it shares with
// the Settings page (the page reads the same keys):
//   ShellOnboarding    "", "fresh" or "returning": which flow was shown here
//   ShellTheme         "dark", "light" or "system"; empty until chosen
//   ShellAccent        "#rrggbb"; empty until chosen
//   ShellScale         interface scale, 1.0 is normal
//   ShellReduceMotion  true to turn animations off
// A key that is already registered is left alone.
void registerSettings(SettingsObject* settings);

}  // namespace Onboarding
