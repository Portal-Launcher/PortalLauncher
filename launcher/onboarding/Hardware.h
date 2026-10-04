// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

namespace Onboarding {

// What this PC has, as far as the system will say. A field the system would not
// give stays empty or zero and the interface leaves it out.
struct Hardware {
    QString cpu;
    int cores = 0;    // physical
    int threads = 0;  // logical
    QString gpu;
    int vramMb = 0;   // dedicated video memory of that GPU
    quint64 memoryMb = 0;
};

// Asks the system. Takes a moment (the graphics adapters are enumerated), so
// call it off the interface thread.
Hardware readHardware();

// "AMD Ryzen 7 7800X3D        " -> "AMD Ryzen 7 7800X3D"; some processors pad
// their name, and some put the trademark signs in it.
QString tidyName(const QString& raw);

}  // namespace Onboarding
