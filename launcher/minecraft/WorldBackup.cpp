// SPDX-License-Identifier: GPL-3.0-only
#include "WorldBackup.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

#include "FileSystem.h"
#include "SafeNames.h"
#include "archive/ArchiveWriter.h"
#include "archive/Staging.h"
#include "archive/Unpack.h"

namespace WorldBackup {

namespace {

/** The newest content change of a world. level.dat is rewritten on every save
 *  and world exit, so it is a reliable, cheap proxy; the folder mtime catches
 *  worlds without one (corrupt or mid-creation). */
QDateTime worldChangedAt(const QString& worldDir)
{
    const QFileInfo levelDat(FS::PathCombine(worldDir, "level.dat"));
    if (levelDat.exists())
        return levelDat.lastModified();
    return QFileInfo(worldDir).lastModified();
}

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

bool zipWorld(const QString& worldDir, const QString& zipPath, QString* error)
{
    const QString worldName = QFileInfo(worldDir).fileName();
    // Write under a temp name first so a half-written zip is never listed as
    // a valid backup.
    const QString tempPath = zipPath + ".part";
    {
        MMCZip::ArchiveWriter writer(tempPath);
        if (!writer.open()) {
            if (error)
                *error = QObject::tr("Could not create %1").arg(tempPath);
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
    QFile::remove(zipPath);
    if (!QFile::rename(tempPath, zipPath)) {
        if (error)
            *error = QObject::tr("Could not move the finished backup into place");
        QFile::remove(tempPath);
        return false;
    }
    return true;
}

void pruneBackups(const QString& worldBackupDir, int keep)
{
    QDir dir(worldBackupDir);
    auto zips = dir.entryInfoList({ "*.zip" }, QDir::Files, QDir::Time);  // newest first
    // The shell names the backups somebody asked for, and the ones made when a world
    // was deleted or replaced, after why they exist. Those are never pruned.
    QFileInfoList automatic;
    for (const auto& zip : zips) {
        const QString name = zip.fileName();
        if (!name.endsWith("-manual.zip") && !name.endsWith("-deleted.zip") && !name.endsWith("-restore.zip"))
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

bool backupOneWorld(const QString& instanceRoot, const QString& worldDir, int keep, QString* error)
{
    const QString worldName = QFileInfo(worldDir).fileName();
    const QString backupDir = FS::PathCombine(backupsRoot(instanceRoot), worldName);
    if (!FS::ensureFolderPathExists(backupDir)) {
        if (error)
            *error = QObject::tr("Could not create the backup folder for %1").arg(worldName);
        return false;
    }
    // Two in one second would be one, and the first of them may be the one that is being restored.
    QDateTime when = QDateTime::currentDateTime();
    auto pathFor = [&backupDir](const QDateTime& time) { return FS::PathCombine(backupDir, time.toString("yyyy-MM-dd-HHmmss") + ".zip"); };
    while (QFile::exists(pathFor(when)))
        when = when.addSecs(1);
    const QString zipPath = pathFor(when);
    if (!zipWorld(worldDir, zipPath, error))
        return false;
    pruneBackups(backupDir, qMax(1, keep));
    return true;
}

Result backupChangedWorlds(const QString& instanceRoot, const QString& worldsDir, int keep)
{
    Result result;
    QDir dir(worldsDir);
    for (const auto& info : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        // Only real worlds; anything without a level.dat is not restorable
        // and probably not a world at all.
        if (!QFile::exists(FS::PathCombine(info.absoluteFilePath(), "level.dat")))
            continue;
        const auto backups = listBackups(instanceRoot, info.fileName());
        if (!backups.isEmpty() && backups.first().lastModified() >= worldChangedAt(info.absoluteFilePath())) {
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

    // Zip the current state first, so restoring is never a one-way door.
    const QString worldDir = FS::PathCombine(worldsDir, worldFolderName);
    const QList<WorldFile> files = filesOf(worldDir);
    if (!files.isEmpty()) {
        const auto backups = listBackups(instanceRoot, worldFolderName);
        const bool kept = !backups.isEmpty() && QFile::exists(FS::PathCombine(worldDir, "level.dat")) &&
                          std::all_of(files.begin(), files.end(), [saved = backups.first().lastModified()](const WorldFile& entry) {
                              return entry.file.lastModified() <= saved;
                          });
        // keep+1 so this safety snapshot cannot evict the one being restored
        if (!kept && !backupOneWorld(instanceRoot, worldDir, backups.size() + 2, error))
            return false;
    }

    // A world that is a link to another place is restored there, and stays a link.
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
    // The zip stores everything under "<world folder>/".
    const QString from = work.folderFor(worldFolderName);
    if (from.isEmpty() || unpacked->files.isEmpty())
        return failed(QObject::tr("There is no world in this backup, so nothing was changed. Try an older one."));
    if (const auto swapped = work.swapFolder(from, place.exists() ? QFileInfo(place.canonicalFilePath()).fileName() : worldFolderName); !swapped)
        return failed(swapped.error());
    return true;
}

}  // namespace WorldBackup
