// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

// What goes into an exported instance and what stays out. The classic dialogs
// show a tree of every file to tick; the new window asks about the few folders
// that matter and leaves out what nobody wants in a pack.
namespace Portal::Export {

struct Rules {
    // "zip" (a whole instance, for this launcher and its relatives), "mrpack" or "curseforge"
    QString format = QStringLiteral("zip");
    bool worlds = true;
    bool screenshots = false;
    // The backups of worlds that the launcher keeps beside the game. Only a whole instance has them.
    bool backups = false;
    // The player's own options and server list.
    bool settings = true;
};

// `path` is relative to the instance folder, with forward slashes. `game` is the
// name of the game folder inside it ("minecraft" or ".minecraft").
bool excluded(const QString& path, const QString& game, const Rules& rules);
// Whether a path in the game folder is one of the player's own settings, or a copy of them: servers.dat_old, or one that
// was damaged.
bool isSettings(const QString& path);
// The launcher's own notes about the instance on this PC. In no export, whichever way it is made.
bool staysHere(const QString& path);

// The file name offered for an export: the pack's name without characters a file
// name cannot have, and the extension of the format.
QString fileName(const QString& name, const QString& format);
// The path with the format's extension, added when the person typed a name without one.
QString withExtension(const QString& path, const QString& format);

}  // namespace Portal::Export
