// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDateTime>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <atomic>
#include <optional>

namespace PortalSettings {

// Which file on which volume, so two names for the same bytes are told apart
// from two files that happen to be the same size.
struct FileKey {
    quint64 volume = 0;
    quint64 index = 0;

    bool operator==(const FileKey& other) const { return volume == other.volume && index == other.index; }
};

inline size_t qHash(const FileKey& key, size_t seed = 0)
{
    return qHashMulti(seed, key.volume, key.index);
}

struct FileIdentity {
    FileKey key;
    quint32 links = 1;
};

// Needs to open the file, so ask only about files that can be linked.
std::optional<FileIdentity> identityOf(const QString& path);

struct DriveInfo {
    // The drive or mount point the folder is on, as a person would name it: "C:" or "/home".
    QString drive;
    qint64 freeBytes = 0;
    qint64 totalBytes = 0;
    bool valid = false;
};

DriveInfo driveOf(const QString& folder);

// What the disk holds under a folder. Symbolic links are not followed. A file
// that has more than one name counts once: files in `shared` are left out (their
// bytes are counted where they live), and linked files in the flat resource
// folders are looked up so the same bytes are not added twice.
struct ScanOptions {
    const std::atomic_bool* cancel = nullptr;
    // File keys already accounted for elsewhere (the shared pool).
    const QSet<FileKey>* alreadyCounted = nullptr;
    // When set, linked files seen under this root are recorded here.
    QSet<FileKey>* seen = nullptr;
    // Only files modified before this moment (for clearing old logs); invalid means all of them.
    QDateTime olderThan;
    // Skip these top level folder names under the root.
    QStringList skipFolders;
    // Look up the identity of files directly inside folders with these names, to catch linked copies.
    QStringList linkedFolders;
};

// From now on sizes are what a file takes on the drive, not how long it is. Set once files are kept packed; asking costs a
// little for each file, so not before.
void measureOnDisk(bool on);
bool measuresOnDisk();
// What this file counts for.
qint64 countedSize(const QFileInfo& info);

qint64 sizeOf(const QString& root, const ScanOptions& options = {});

// Files the same measure would count, for deleting them afterwards.
QStringList filesOf(const QString& root, const ScanOptions& options = {});

}  // namespace PortalSettings
