// SPDX-License-Identifier: GPL-3.0-only
#include "WorldBackup.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>

#include <algorithm>

#include "FileSystem.h"
#include "GZip.h"
#include "SafeNames.h"
#include "StringUtils.h"
#include "archive/ArchiveReader.h"
#include "archive/ArchiveWriter.h"
#include "archive/Staging.h"
#include "archive/Unpack.h"

namespace WorldBackup {

namespace {

struct WorldFile {
    QFileInfo file;
    QString within;  // its path in the world
};

/** Every file of a world. What is a link is taken with what it leads to: a
 *  backup holds no links, and without this it would be short of something the
 *  world has. */
QList<WorldFile> filesOf(const QString& worldDir)
{
    struct Folder {
        QString path;
        QString within;
        QStringList above;  // the real folders it lies in, to notice a circle
    };
    QList<WorldFile> files;
    QList<Folder> pending{ { worldDir, {}, {} } };
    while (!pending.isEmpty()) {
        const Folder folder = pending.takeLast();
        const QString real = QFileInfo(folder.path).canonicalFilePath();
        if (real.isEmpty() || folder.above.contains(real))
            continue;
        for (const QFileInfo& entry : QDir(folder.path).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
            const QString within = folder.within + entry.fileName();
            if (entry.isShortcut())
                files.append({ entry, within });
            else if (entry.isDir())
                pending.append({ entry.absoluteFilePath(), within + '/', folder.above + QStringList(real) });
            // The lock file is transient and Windows refuses to read it while
            // the game holds it.
            else if (entry.isFile() && entry.fileName() != QLatin1String("session.lock"))
                files.append({ entry.isSymbolicLink() ? QFileInfo(entry.canonicalFilePath()) : entry, within });
        }
    }
    return files;
}

/** The newest content change of a world. The game rewrites level.dat when it saves, but a
 *  data pack dropped into the world or an edited region file does not touch it, so every
 *  file is asked. */
QDateTime worldChangedAt(const QString& worldDir)
{
    QDateTime newest;
    for (const auto& [file, within] : filesOf(worldDir)) {
        if (const QDateTime changed = file.lastModified(); !newest.isValid() || changed > newest)
            newest = changed;
    }
    return newest.isValid() ? newest : QFileInfo(worldDir).lastModified();
}

// Whether the newest backup has the world as it is now. A backup carries the time at which it was begun, so what changed
// while it was being written counts as changed since.
bool isKept(const QFileInfoList& backups, const QString& worldDir)
{
    return !backups.isEmpty() && backups.first().lastModified() > worldChangedAt(worldDir);
}

bool zipWorld(const QString& worldDir, const QString& zipPath, QString* error, const std::function<QString()>& last = {})
{
    const QString worldName = QFileInfo(worldDir).fileName();
    // Write under a temp name first so a half-written zip is never listed as
    // a valid backup.
    const QString tempPath = zipPath + ".part";
    // By the clock that dates the files of the world, which is not quite the one of the program.
    QDateTime begun;
    if (QFile mark(tempPath); mark.open(QIODevice::WriteOnly)) {
        mark.close();
        begun = QFileInfo(tempPath).lastModified();
    }
    {
        MMCZip::ArchiveWriter writer(tempPath);
        if (!writer.open()) {
            if (error)
                *error = QObject::tr("Could not create %1").arg(tempPath);
            QFile::remove(tempPath);
            return false;
        }
        for (const auto& [file, within] : filesOf(worldDir)) {
            if (!writer.addFile(file.absoluteFilePath(), worldName + '/' + within)) {
                if (error)
                    *error = QObject::tr("Could not add %1 to the backup").arg(within);
                // Failing already; the half-written zip is removed whatever close says.
                (void)writer.close();
                QFile::remove(tempPath);
                return false;
            }
        }
        if (!writer.close()) {
            if (error)
                *error = QObject::tr("Could not finish writing %1").arg(tempPath);
            QFile::remove(tempPath);
            return false;
        }
    }
    if (QFile finished(tempPath); !begun.isValid() || !finished.open(QIODevice::ReadWrite) || !finished.setFileTime(begun, QFileDevice::FileModificationTime))
        qWarning() << "The backup" << zipPath << "is dated by its end";
    if (const QString why = last ? last() : QString(); !why.isEmpty()) {
        if (error)
            *error = why;
        QFile::remove(tempPath);
        return false;
    }
    QFile::remove(zipPath);
    if (!QFile::rename(tempPath, zipPath)) {
        if (error)
            *error = QObject::tr("Could not move the finished backup into place");
        QFile::remove(tempPath);
        return false;
    }
    return true;
}

bool isAutomatic(const QString& name)
{
    return !name.endsWith("-manual.zip") && !name.endsWith("-deleted.zip") && !name.endsWith("-restore.zip") && !name.endsWith("-update.zip") &&
           !name.endsWith("-hunt.zip");
}

void pruneBackups(const QString& worldBackupDir, int keep)
{
    QDir dir(worldBackupDir);
    auto zips = dir.entryInfoList({ "*.zip" }, QDir::Files, QDir::Time);  // newest first
    // The shell names the backups somebody asked for, and the ones made when a world
    // was deleted, replaced, taken to another version or tried for a broken mod, after why they exist. Those are never
    // pruned here.
    QFileInfoList automatic;
    for (const auto& zip : zips) {
        if (isAutomatic(zip.fileName()))
            automatic.append(zip);
    }
    for (int i = automatic.size() - 1; i >= keep && i >= 0; i--)
        QFile::remove(automatic[i].absoluteFilePath());
}

}  // namespace

QString backupsRoot(const QString& instanceRoot)
{
    return FS::PathCombine(instanceRoot, "backups", "worlds");
}

QFileInfoList listBackups(const QString& instanceRoot, const QString& worldFolderName)
{
    QDir dir(FS::PathCombine(backupsRoot(instanceRoot), worldFolderName));
    return dir.entryInfoList({ "*.zip" }, QDir::Files, QDir::Time);  // newest first
}

bool zipTo(const QString& worldDir, const QString& zipPath, QString* error, const std::function<QString()>& last)
{
    return zipWorld(worldDir, zipPath, error, last);
}

bool backupOneWorld(const QString& instanceRoot, const QString& worldDir, int keep, QString* error, const QString& reason)
{
    const QString worldName = QFileInfo(worldDir).fileName();
    const QString backupDir = FS::PathCombine(backupsRoot(instanceRoot), worldName);
    if (!FS::ensureFolderPathExists(backupDir)) {
        if (error)
            *error = QObject::tr("Could not create the backup folder for %1").arg(worldName);
        return false;
    }
    FS::dropLeftParts(backupDir);
    const QString stamp = QDateTime::currentDateTime().toString("yyyy-MM-dd-HHmmss");
    const QString tag = reason.isEmpty() ? QString() : '-' + reason;
    // Two in one second: the second one does not take the place of the first.
    QString zipPath = FS::PathCombine(backupDir, stamp + tag + ".zip");
    for (int n = 2; QFile::exists(zipPath); n++)
        zipPath = FS::PathCombine(backupDir, QString("%1.%2%3.zip").arg(stamp).arg(n).arg(tag));
    if (!zipWorld(worldDir, zipPath, error))
        return false;
    if (keep != KeepAll && reason.isEmpty())
        pruneBackups(backupDir, qMax(1, keep));
    return true;
}

Result backupChangedWorlds(const QString& instanceRoot, const QString& worldsDir, int keep)
{
    settle(worldsDir);
    Result result;
    QDir dir(worldsDir);
    for (const auto& info : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        // Only real worlds; anything without a level.dat is not restorable
        // and probably not a world at all.
        if (!QFile::exists(FS::PathCombine(info.absoluteFilePath(), "level.dat")))
            continue;
        const auto backups = listBackups(instanceRoot, info.fileName());
        if (isKept(backups, info.absoluteFilePath())) {
            result.skipped++;
            continue;
        }
        QString error;
        if (backupOneWorld(instanceRoot, info.absoluteFilePath(), keep, &error))
            result.backedUp++;
        else
            result.errors.append(QObject::tr("%1: %2").arg(info.fileName(), error));
    }
    return result;
}

HuntResult backupForHunt(const QString& instanceRoot, const QString& worldsDir, const std::function<bool(int, int)>& next)
{
    settle(worldsDir);
    HuntResult result;
    QStringList wanted;
    qint64 bytes = 0;
    for (const QFileInfo& info : QDir(worldsDir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString world = info.absoluteFilePath();
        if (!QFile::exists(FS::PathCombine(world, "level.dat")))
            continue;
        result.worlds++;
        const QFileInfoList backups = listBackups(instanceRoot, info.fileName());
        if (!isKept(backups, world)) {
            wanted.append(world);
            for (const WorldFile& one : filesOf(world))
                bytes += one.file.size();
            continue;
        }
        // It is there already. One made before a launch would go when the tests make newer ones, so it gets a name that stays.
        const QFileInfo& newest = backups.first();
        if (!isAutomatic(newest.fileName()))
            continue;
        const QString base = newest.absoluteFilePath().chopped(4);
        if (!QFile::rename(newest.absoluteFilePath(), base + "-hunt.zip"))
            wanted.append(world);
    }
    if (wanted.isEmpty())
        return result;
    // Said before the first minute is spent, not when the disk is full. A world hardly gets smaller in a zip.
    FS::ensureFolderPathExists(backupsRoot(instanceRoot));
    const QStorageInfo disk(backupsRoot(instanceRoot));
    if (disk.isValid() && disk.isReady() && disk.bytesAvailable() < bytes) {
        result.error = QObject::tr("A copy needs about %1, and %2 is free on that drive.")
                           .arg(StringUtils::humanReadableFileSize(bytes), StringUtils::humanReadableFileSize(disk.bytesAvailable()));
        return result;
    }
    for (int i = 0; i < wanted.size(); i++) {
        if (next && !next(i + 1, static_cast<int>(wanted.size()))) {
            result.stopped = true;
            return result;
        }
        const QString name = QFileInfo(wanted.at(i)).fileName();
        QString error;
        if (!backupOneWorld(instanceRoot, wanted.at(i), KeepAll, &error, QStringLiteral("hunt"))) {
            result.error = QObject::tr("%1: %2").arg(name, error);
            return result;
        }
        result.copied++;
        int seen = 0;
        for (const QFileInfo& zip : listBackups(instanceRoot, name)) {
            if (zip.fileName().endsWith("-hunt.zip") && ++seen > HuntCopies)
                QFile::remove(zip.absoluteFilePath());
        }
    }
    return result;
}

namespace {

/** The folders a restore works in: the worlds folder, and wherever a world that
 *  is a link really lies. */
QStringList workFolders(const QString& worldsDir)
{
    QStringList folders{ worldsDir };
    for (const QFileInfo& entry : QDir(worldsDir).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
        const QString target = entry.isJunction() ? entry.junctionTarget() : entry.isSymbolicLink() ? entry.symLinkTarget() : QString();
        if (target.isEmpty())
            continue;
        const QString folder = QFileInfo(target).absolutePath();
        if (!folders.contains(folder))
            folders.append(folder);
    }
    return folders;
}

}  // namespace

bool needsSettling(const QString& worldsDir)
{
    const QStringList folders = workFolders(worldsDir);
    return std::any_of(folders.begin(), folders.end(), MMCZip::Staging::hasLeftovers);
}

void settle(const QString& worldsDir)
{
    for (const QString& folder : workFolders(worldsDir))
        MMCZip::Staging::settle(folder);
}

bool restoreBackup(const QString& instanceRoot, const QString& worldsDir, const QString& worldFolderName, const QString& zipPath, QString* error)
{
    auto failed = [error](const QString& why) {
        if (error)
            *error = why;
        return false;
    };
    if (!SafeNames::isPlain(worldFolderName))
        return failed(QObject::tr("It is not known which world this backup belongs to, so nothing was changed."));
    settle(worldsDir);

    // A world that is a link to another place is restored there, and stays a link.
    const QString worldDir = FS::PathCombine(worldsDir, worldFolderName);
    const QFileInfo place(worldDir);
    MMCZip::Staging work(MMCZip::Staging::folderOf(worldDir));
    if (!work.isValid())
        return failed(MMCZip::Staging::noFolder());
    MMCZip::UnpackJob job;
    job.archive = zipPath;
    job.source = ArchiveRules::Source::OwnBackup;
    const auto unpacked = MMCZip::unpackInto(job, work.fresh());
    if (!unpacked)
        return failed(unpacked.error());
    if (!unpacked->leftOut.isEmpty())
        qWarning() << "Links in the backup" << zipPath << "were not made again:" << unpacked->leftOut;
    // The zip stores everything under "<world folder>/". The folder may have had another name when it was made.
    const QString from = work.folderFor(worldFolderName);
    if (from.isEmpty() || unpacked->files.isEmpty())
        return failed(QObject::tr("There is no world in this backup, so nothing was changed. Try an older one."));

    // The whole of the backup is there. Now the current state is zipped, so restoring is never a one-way door.
    if (!filesOf(worldDir).isEmpty() && !isKept(listBackups(instanceRoot, worldFolderName), worldDir) &&
        !backupOneWorld(instanceRoot, worldDir, KeepAll, error, QStringLiteral("restore")))
        return false;
    if (const auto swapped = work.swapFolder(from, place.exists() ? QFileInfo(place.canonicalFilePath()).fileName() : worldFolderName); !swapped)
        return failed(swapped.error());
    return true;
}

QString newestWhole(const QString& instanceRoot, const QString& worldFolderName)
{
    const QFileInfoList backups = listBackups(instanceRoot, worldFolderName);
    for (const QFileInfo& backup : backups) {
        bool whole = false;
        MMCZip::ArchiveReader reader(backup.absoluteFilePath());
        const auto read = reader.parse([&whole](MMCZip::ArchiveReader::File* file) -> ::Result<bool> {
            if (file->filename().section(QLatin1Char('/'), 1) != QLatin1String("level.dat"))
                return false;
            const auto packed = file->readAll();
            QByteArray level;
            // An NBT compound with something in it, which is what is left of nothing when a PC goes off while the game saves.
            whole = packed && GZip::unzip(*packed, level) && level.size() > 16 && level.startsWith('\x0a');
            return true;
        });
        if (read && whole)
            return backup.absoluteFilePath();
    }
    return backups.isEmpty() ? QString() : backups.first().absoluteFilePath();
}

}  // namespace WorldBackup
