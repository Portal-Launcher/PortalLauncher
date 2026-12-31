// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

namespace PortalSettings {

// The world backups of one instance: the ones Portal makes (backups/worlds) and the ones the FTB Backups 3 mod makes
// in the game folder. A big world is a gigabyte or more each time, and nothing else ever looks at how many there are.
struct BackupFile {
    enum class Maker { Portal, Ftb };

    QString path;
    QString world;
    Maker maker = Maker::Portal;
    qint64 bytes = 0;
    qint64 madeMs = 0;
    // The end of the zip is missing: the game or the computer stopped while it was being written. No program opens it.
    bool whole = true;
    // Never offered for clearing: somebody asked for it by hand, or nothing says which world it is of.
    bool pinned = false;
};

// Where FTB Backups 3 keeps its zips, for each game folder that has one.
QStringList ftbBackupFolders(const QString& instanceRoot);
QList<BackupFile> worldBackupsOf(const QString& instanceRoot, qint64 nowMs);

// What goes when the newest `keep` of each world stay. Broken ones go first and never count as kept, but only where a
// whole one lies beside them.
QList<BackupFile> trimmable(const QList<BackupFile>& files, int keep);

// Whether a zip has its end, which is written last and says where everything is.
bool isWholeZip(const QString& path);

// FTB Backups 3 lists its zips in backups.json and counts by that list. What it says about these file names; the second
// also takes them off it, and the third puts those lines back.
QJsonArray ftbLinesOf(const QString& folder, const QStringList& names);
QJsonArray leaveFtbList(const QString& folder, const QStringList& names);
bool returnToFtbList(const QString& folder, const QJsonArray& lines);

// A backup is written as .zip.part and named once it is complete. One that Portal was closed over keeps that name, and no
// list shows it. A complete one gets its name here; a broken one goes when the world or a whole backup of it is there.
struct Settled {
    int named = 0;
    int removed = 0;
    qint64 bytes = 0;  // of the removed ones
};
Settled settleBackups(const QString& instanceRoot, qint64 nowMs);

// Folders among the instances that an import left without the file that makes them one, so the library never shows them.
struct HalfInstance {
    QString path;
    int worlds = 0;
};
QList<HalfInstance> halfInstances(const QStringList& instanceDirs, qint64 nowMs);
bool isHalfInstance(const QString& path, qint64 nowMs);

}  // namespace PortalSettings
