// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <atomic>
#include <functional>
#include <memory>

#include "ArchiveSources.h"

namespace MMCZip {
class Staging;
}

namespace PortalSettings {

// An instance packed into one zip file, with a small json file beside it that
// remembers what the library knew about it.
//
// Format 1 holds every file of the instance, and every Portal can restore it. Format 2 leaves out files a site still has.
// A Portal from before it knew that would bring such an instance back without its mods and not say so, so it is built to be
// refused there: the description says no folder, the zip holds the instance under a name that cannot be an instance's, and
// the name in the older Portal's list says which Portal can restore it. The zip has the whole description in it as well.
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

    int format = 1;
    // What the zip does not hold, and where it is to be had.
    QList<ElsewhereFile> elsewhere;
    // The Portal that made it, for the ones that are too old to restore it.
    QString madeBy;
    // The description, when it does not lie beside the zip: an archive on another drive is still known here.
    QString infoFile;
    // The zip is on a drive that is not connected.
    bool away = false;
};

// The newest format this Portal can restore.
constexpr int NewestArchiveFormat = 2;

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

// The same for info.zipPath, without the files of info.elsewhere that have an address and are still what they were: those are
// only listed. Fills in what became of it (format, elsewhere, sizes). The zip is on the disk and was read back whole before
// this says yes; otherwise there is none. progress goes from 0 to 1.
bool packInstance(const QString& instanceRoot, ArchiveInfo& info, const std::function<void(double)>& progress,
                  const std::atomic_bool* cancel, QString* error);

bool saveInfo(const ArchiveInfo& info, QString* error);
// Newest first. A dated zip whose description is missing or cannot be read is an archive all the same: it says itself what it
// is, or its name says which instance it was, and it is taken to belong in `instancesDir`. One on a drive that is not
// connected is listed as away. Asks the disk, so better on a worker.
QList<ArchiveInfo> listArchives(const QString& folder, const QString& instancesDir = {});

// Brings an instance back in steps, because what the archive only lists may have to come from the internet in between.
// Everything is put together in a work folder beside the instance's place, so half of it is never seen. Let go of before
// finish() it leaves nothing behind, and the archive is untouched all along.
class ArchiveRestore {
   public:
    explicit ArchiveRestore(ArchiveInfo info);
    ~ArchiveRestore();
    ArchiveRestore(const ArchiveRestore&) = delete;
    ArchiveRestore& operator=(const ArchiveRestore&) = delete;

    const ArchiveInfo& info() const { return m_info; }
    // Unpacks, and takes what it can from the files other instances share. On a worker. `step` hears how far it is, from 0 to
    // 1, and answers whether to go on.
    bool unpack(QString* error, const std::function<bool(double)>& step = {});
    // What is still to be had, and where each file goes.
    const QList<ElsewhereFile>& missing() const { return m_missing; }
    QString placeOf(const ElsewhereFile& file) const;
    // Holds what came against its hash, notes in the instance what did not, and puts the instance in its place in one step.
    // Afterwards missing() is what it is without. On a worker.
    bool finish(QString* error);
    // Clears what was put together so far. On a worker: it can be as big as the instance.
    void drop();

   private:
    ArchiveInfo m_info;
    std::unique_ptr<MMCZip::Staging> m_work;
    QString m_folder;  // of the instance, within the work folder
    QList<ElsewhereFile> m_missing;
};

// Unpacks the archive into the instances folder it came from, with nothing from the internet. The archive itself is left for
// the caller to let go of. Fails, touching nothing, when something already sits where the instance was.
bool restoreArchive(const ArchiveInfo& info, QString* error);

// The files of an archive, to delete or recycle together. Only the description when the zip is away.
QStringList filesOfArchive(const ArchiveInfo& info);

}  // namespace PortalSettings
