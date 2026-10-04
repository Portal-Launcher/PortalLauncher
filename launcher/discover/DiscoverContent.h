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

}  // namespace Discovery
