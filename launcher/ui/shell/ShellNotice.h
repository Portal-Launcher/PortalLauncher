// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "ShellApp.h"

namespace Portal {

// A message for the person, shown as a toast by the window.
inline void say(const QString& kind, const QString& title, const QString& detail = QString())
{
    if (App* app = App::current())
        app->toast(kind, title, detail);
}

// After an instance was copied: whether the copy still shares folders with the first one.
void sayWhatACopyShares(const QString& copyGameRoot, const QString& original);

}  // namespace Portal
