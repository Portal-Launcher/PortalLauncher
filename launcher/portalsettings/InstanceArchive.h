// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDateTime>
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

// The name archives used to get: one per instance id, so a second archive of the same id took over
// the first one's description. Only for reading what older versions wrote.
QString archiveIdFor(const QString& instanceId);

// A name for a new archive of an instance: its id and when, made unique among what is in `folder`
// already, so archiving a second instance of the same id never writes over the first's description.
// The zip goes beside it as zipPathFor(folder, id).
QString newArchiveId(const QString& folder, const QString& instanceId, const QDateTime& when);
// Whether archiveId is one newArchiveId made for the instance whose archiveIdFor is instanceArchiveId:
// that name, the date and maybe a number, so "ar-foo" never takes "ar-foo-bar-..." for its own.
bool isArchiveOf(const QString& archiveId, const QString& instanceArchiveId);
QString zipPathFor(const QString& folder, const QString& archiveId);

// Links and junctions under instanceRoot, relative to it. A zip cannot hold them, and what
// they point at is not the instance's to pack, so an instance with any is not archived.
QStringList linksIn(const QString& instanceRoot);

// Zips every file under instanceRoot into zipPath, each stored as <folder name>/<path inside>.
// Written under a temporary name and renamed when complete, so a half-written file is never
// taken for an archive. progress(done, total) counts bytes of the files. Refuses an instance
// that has links in it (see linksIn), saying which.
bool writeArchive(const QString& instanceRoot, const QString& zipPath, const std::function<void(qint64, qint64)>& progress,
                  const std::atomic_bool* cancel, QString* error);

bool saveInfo(const ArchiveInfo& info, QString* error);
// Newest first. A dated zip whose description is missing or cannot be read is an archive all the same: its name says which
// instance it was, and it is taken to belong in `instancesDir`.
QList<ArchiveInfo> listArchives(const QString& folder, const QString& instancesDir = {});

// Unpacks the archive into the instances folder it came from, and says yes only when all of it is there. The archive
// itself is left for the caller to let go of. Fails, touching nothing, when something already sits where the instance was.
bool restoreArchive(const ArchiveInfo& info, QString* error);

// The files of an archive, to delete or recycle together.
QStringList filesOfArchive(const ArchiveInfo& info);

}  // namespace PortalSettings
