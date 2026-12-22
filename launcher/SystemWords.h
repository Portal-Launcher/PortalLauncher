// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QtGlobal>

// For a sentence that names something only Windows has, or calls it as only Windows does (the recycle bin, a drive's
// letter): both sentences are written out whole, so each can be translated, and this picks one.
#ifdef Q_OS_WIN
inline constexpr bool OnWindows = true;
#else
inline constexpr bool OnWindows = false;
#endif
