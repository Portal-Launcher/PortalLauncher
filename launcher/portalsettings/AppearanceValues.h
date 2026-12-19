// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QString>

namespace PortalSettings {

// The look of the new window as it is saved, and as it is handed to the
// interface. The settings file is text a person can edit, so everything read
// back goes through here and what reaches the window is always something it
// can draw.

inline constexpr int kScaleMin = 90;
// Up to twice the size, for a television across the room.
inline constexpr int kScaleMax = 200;
inline constexpr int kScaleStep = 5;

QString defaultAccent();

// "dark", "light" or "system"; anything else is "dark", the look Portal was drawn in.
QString cleanTheme(const QString& saved);

// Whether that theme means the dark look right now. "system" follows the operating system.
bool themeIsDark(const QString& theme, bool systemDark);

// A colour the accent can be: the saved one when it reads as a colour, else the default violet.
// Always opaque, a see-through accent would make buttons unreadable.
QColor cleanAccent(const QString& saved);

// The interface size in percent, held to the range the page offers and to its steps.
int cleanScale(int percent);

// "grid" or "list".
QString cleanLibraryView(const QString& saved);

// The classic dialogs are still widgets. This is the widget theme that keeps them readable
// next to the look, or empty when the one in use already matches it.
QString widgetThemeFor(bool dark, const QString& current);

}  // namespace PortalSettings
