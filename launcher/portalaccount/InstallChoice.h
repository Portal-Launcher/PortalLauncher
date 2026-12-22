// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

namespace PortalAccount {

// The play statistics choice made while installing (tools/dev/INSTALLER.md, "Play statistics"). The installer and
// the full installer write it to HKCU\Software\PortalLauncher\Privacy; PlayStats takes it up.
//
// An installer can only ever turn statistics off. Each off it records is stamped, and PlayStats turns statistics
// off on the account once for each stamp, keeping and sending nothing until it has. After that the account's own
// switch is the truth again, and this PC's choice follows it, so the installer's switch starts where the person
// left it. On anything but Windows there is no installer, and nothing is ever pending.
namespace InstallChoice {

// An installer turned statistics off and the account has not been told yet.
bool offPending();
// The account has been told: the stamp that was pending is done.
void markDone();
// The account's own choice, kept as this PC's (Privacy\Statistics).
void follow(bool on);

}  // namespace InstallChoice

}  // namespace PortalAccount
