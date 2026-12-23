// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// What a Linux desktop lets a program do, which differs from one to the next. Linux only.
namespace LinuxDesktop {

// Whether the browser that shows project descriptions can shut its pages in: that needs user namespaces, which some systems
// keep from programs they do not know (Ubuntu from 23.10 on), and which root does not get. Without them it either ends the
// whole program or shows strangers' pages unprotected, so the descriptions are then drawn as text instead.
// Asked before anything else has started a thread.
bool canShutPagesIn();

// Asks the desktop whether it has a file chooser of its own (xdg-desktop-portal), and has Qt draw one when it has not:
// otherwise a button that opens a file would do nothing. Does not wait for the answer.
void checkFileChooser();

}  // namespace LinuxDesktop
