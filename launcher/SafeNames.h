// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

#include <optional>

// File names and folders that somebody else wrote down: a mod site, a pack, a file inside an instance that may have
// come out of a zip. Whatever such a name is used for (a move, a copy, a delete, a download), it goes through here first,
// so it can only ever mean a file in the folder the launcher chose.
namespace SafeNames {

// A name of one file or folder and nothing more: no way into another folder, no drive, no device.
// True for every name a file on this system can have.
bool isPlain(const QString& name);

// The same for a path within a folder, "mods/a.jar": every part of it is a plain name.
bool isPlainPath(const QString& path);

// The looser question, for a path that is put behind a folder: whether it stays in there. "a//b" does, and so does a name
// this system could not give a file.
bool staysWithin(const QString& path);

// The name to save a file under when a site or a pack names it. A plain name stays as it is; anything a file cannot be
// called is replaced, so "../../a.jar" becomes "..-..-a.jar", a file in the folder it was meant for.
QString plain(const QString& name);

// Where an entry of an archive goes within the folder it is unpacked into, each part made plain and a slash at the end
// kept. Empty for the folder itself; nothing for an entry that leads out of it.
std::optional<QString> inArchive(const QString& entry);

// Whether `path` is `root` or lies inside it. Links and junctions are followed on both sides, and the end of the path
// need not exist yet.
bool isInside(const QString& root, const QString& path);

// The same folder, whatever way the two are written.
bool sameFolder(const QString& a, const QString& b);

// What Portal writes into an instance about things it was in the middle of. It means something on the PC and in the
// folder it was written for, and nothing in an instance that comes out of somebody's zip.
QStringList ownWorkFiles();
// And the ones in the game folder of an instance.
QStringList ownGameWorkFiles();
// Takes them out of an unpacked instance. False when one could not be removed; `found` says which there were.
bool removeOwnWorkFiles(const QString& instanceRoot, QStringList* found = nullptr);

}  // namespace SafeNames
