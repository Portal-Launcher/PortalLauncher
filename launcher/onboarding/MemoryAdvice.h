// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QtGlobal>

namespace Onboarding {

// The memory a first run gives Minecraft, in MiB, or 0 to leave the setting as
// it is. The numbers come from the same advice the settings page shows
// (PortalSettings::memoryAdvice); this only decides whether to write one.
//  - ramMb is the installed memory, 0 when the system would not say: nothing is written.
//  - currentMb is the setting now and stockMb what the launcher starts with. When
//    they differ somebody chose the value, and it stays.
//  - The advice can be more than a small PC has to give, so it is kept under
//    three quarters of the memory and never under 1 GB.
int firstRunMemory(qint64 ramMb, int currentMb, int stockMb);

// What "MemoryByPortal" says when an older Portal set the memory and did not write that down.
constexpr int NotNoted = -1;

// Whether a person set the memory. byPortalMb is the value a first run wrote, 0 once somebody moved the setting.
bool memoryWasChosen(int currentMb, int stockMb, int byPortalMb);

}  // namespace Onboarding
