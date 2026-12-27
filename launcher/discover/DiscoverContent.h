// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include "DiscoverMatch.h"

namespace Discovery {

// A folder of an instance that holds one kind of content.
struct Folder {
    QString type;  // mod, resourcepack, shader, datapack
    QString path;
};

// A file with no .index entry. Its hash is how the sites can be asked what it is.
struct UnknownFile {
    QString type;
    QString path;
    QString fileName;
    QString sha1;
};

struct Scan {
    InstalledSet set;
    QList<UnknownFile> unknown;
};

// Remembers file hashes between runs, keyed by path, size and time, so a folder of
// mods is only read from disk once.
class HashMemo {
   public:
    explicit HashMemo(const QString& file);
    QString sha1(const QString& path);
    void save();

   private:
    QString m_file;
    QHash<QString, QString> m_known;
    bool m_dirty = false;
};

// Reads what the .index folders say is installed. Disk work, so keep it off the GUI thread.
Scan scanFolders(const QList<Folder>& folders);

// Fills in the hashes of the files in `scan.unknown`.
void hashUnknown(Scan& scan, HashMemo& memo);

// A world, and the data packs that were put into it from here. The game reads data packs out of a world's own folder
// and nowhere else.
struct WorldPacks {
    QString folder;
    QString name;
    InstalledSet set;
};
// The worlds in a "saves" folder, the one played last first. Disk work too.
QList<WorldPacks> readWorlds(const QString& saves);
// Where the data packs of one world go. Nothing for a name that is not one of a world in there.
QString worldPacksDir(const QString& saves, const QString& world);

}  // namespace Discovery
