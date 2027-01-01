// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QSet>
#include <QString>

// Before new versions go into a mods folder: whether each one still gets along with the mods around it. One that does not
// would start the game all the same and break it later, in the middle of a world, where nobody thinks of the update.
namespace LinkCheck {

struct Change {
    QString key;
    QString oldName;  // the file there now, empty for something new
    QString newPath;  // where the new one waits
    QString newName;
};

struct Hold {
    QString key;
    QString other;  // the name of the mod it does not get along with
    QString file;   // that mod's file in the folder, empty when it is one of the changes itself
    bool asks = false;  // it asks the other for something; else the other asks it
};

// The changes that are better left out, so that what is left breaks nothing that works now. Those in `anyway` go in whatever
// comes of it. Reads every jar of the folder: on a worker.
QList<Hold> holdsFor(const QString& modsFolder, const QList<Change>& changes, const QSet<QString>& anyway = {});

// What the mod in a jar calls itself, else its file name.
QString titleOf(const QString& path);

}  // namespace LinkCheck
