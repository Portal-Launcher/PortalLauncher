// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QtGlobal>

namespace Onboarding {

// How much memory Minecraft can sensibly be given on a PC, all in MiB and in
// steps of 512 so a slider lands on round numbers.
struct MemoryAdvice {
    int minMb = 0;
    int maxMb = 0;
    int recommendedMb = 0;

    // False when the PC's memory could not be read; the existing setting stays.
    bool known() const { return recommendedMb > 0; }
};

// totalMb is the installed memory, 0 when unknown.
//  - Windows and the rest of the PC keep at least 2 GB, or a quarter of the
//    memory when that is more, so the slider stops short of the total.
//  - Beyond 16 GB a game heap rarely helps and long garbage collections start
//    to cost more than they save, so the slider stops there.
//  - The recommendation is half the memory, between 2 and 8 GB, and always
//    inside the slider.
MemoryAdvice adviseMemory(quint64 totalMb);

}  // namespace Onboarding
