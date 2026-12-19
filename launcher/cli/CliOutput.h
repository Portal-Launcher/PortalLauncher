// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

// Printing an answer where the person asked. On Windows a program with windows has no console of
// its own: main() attaches to the one it was started from, and this writes to it in a way that
// keeps every letter whole, or to the file or pipe the output was sent to.
namespace Cli::Output {

// Somebody can read what is printed: a terminal, a pipe or a file. False for a start from a
// shortcut or a menu, where words would go nowhere and a window is the way to say something.
bool listening();
void out(const QString& text);
void error(const QString& text);

}  // namespace Cli::Output
