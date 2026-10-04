// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <atomic>
#include <functional>

namespace PortalSettings {

// An instance packed into one zip file, with a small json file beside it that
// remembers what the library knew about it.
struct ArchiveInfo {
    QString archiveId;
    QString name;
    QString iconKey;
    QString loader;
    QString mcVersion;
    QString group;
    // The instance folder's name, and the instances folder it lived in.
    QString folderName;
    QString instancesDir;
    QString zipPath;
    qint64 bytes = 0;
    qint64 originalBytes = 0;
    qint64 archivedAtMs = 0;
};

// Where archives are kept: a folder under the launcher data folder.
QString archiveFolder(const QString& dataRoot);

QString archiveIdFor(const QString& instanceId);

// Zips every file under instanceRoot into zipPath, each stored as <folder name>/<path inside>.
// Written under a temporary name and renamed when complete, so a half-written file is never
// taken for an archive. progress(done, total) counts bytes of the files.
bool writeArchive(const QString& instanceRoot, const QString& zipPath, const std::function<void(qint64, qint64)>& progress,
                  const std::atomic_bool* cancel, QString* error);

bool saveInfo(const ArchiveInfo& info, QString* error);
QList<ArchiveInfo> listArchives(const QString& folder);

// Unpacks the archive into the instances folder it came from and removes it.
// Fails, touching nothing, when something already sits where the instance was.
bool restoreArchive(const ArchiveInfo& info, QString* error);

// The files of an archive, to delete or recycle together.
QStringList filesOfArchive(const ArchiveInfo& info);

}  // namespace PortalSettings
