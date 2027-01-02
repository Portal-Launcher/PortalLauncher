// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

// What the launcher's memory is made of, for a scripted run with PORTAL_UI_HEAP set: a sample of what was asked
// of malloc and not given back, with who asked. The `heap` step writes it down.
namespace Portal::UiHeap {

// As early as can be: what was asked for before is not in it. The number is how many bytes one sample stands for.
void begin();
bool running();
// One line per caller: the stack from the outside in, `;` between, and the bytes it holds.
bool write(const QString& path);

// With PORTAL_UI_CPU set, what the window's thread was doing, looked at once a millisecond from the start. Written
// the same way, for the time between two moments since then.
bool writeBusy(const QString& path, int from, int to);

}  // namespace Portal::UiHeap
