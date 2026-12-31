// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QIcon>

/** Puts a count bubble on a toolbar icon, so what waits can be seen while its
 *  panel is closed. Fixed red with white text reads fine on light and dark
 *  toolbars alike. */
QIcon badgedIcon(const QIcon& base, int count);
