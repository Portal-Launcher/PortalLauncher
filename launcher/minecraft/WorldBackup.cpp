// SPDX-License-Identifier: GPL-3.0-only
#include "WorldBackup.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QScopeGuard>
#include <QSet>
#include <QUuid>

#include "FileSystem.h"
#include "GZip.h"
#include "MMCZip.h"
#include "archive/ArchiveReader.h"
#include "archive/ArchiveWriter.h"

namespace WorldBackup {

namespace {

/** The newest content change of a world. The game rewrites level.dat when it saves, but a
 *  data pack dropped into the world or an edited region file does not touch it, so every
 *  file is asked. The lock is touched by just opening the world. */
QDateTime worldChangedAt(const QString& worldDir)
{
    QDateTime newest;
    QDirIterator it(worldDir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        if (info.fileName() == QLatin1String("session.lock"))
            continue;
        if (const QDateTime changed = info.lastModified(); !newest.isValid() || changed > newest)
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
        QDirIterator it(worldDir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            const auto info = it.fileInfo();
            // The lock file is transient and Windows refuses to read it while
            // the game holds it.
            if (info.fileName() == QLatin1String("session.lock"))
                continue;
            const QString rel = QDir(worldDir).relativeFilePath(info.absoluteFilePath());
            if (!writer.addFile(info.absoluteFilePath(), worldName + '/' + rel)) {
                if (error)
                    *error = QObject::tr("Could not add %1 to the backup").arg(rel);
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
    finishInterrupted(worldsDir);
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

// The folder a restore works in, beside the worlds so that nothing has to be copied to another drive. The game and
// the list of worlds pass over it: it has no level.dat of its own.
namespace {
const QString kWorkPrefix = QStringLiteral(".portal-restore-");
QMutex g_workLock;
QSet<QString> g_working;
}  // namespace

bool restoreBackup(const QString& instanceRoot, const QString& worldsDir, const QString& worldFolderName, const QString& zipPath, QString* error)
{
    auto fail = [error](const QString& why) {
        if (error)
            *error = why;
        return false;
    };
    const QDir worlds(worldsDir);
    const QString worldDir = worlds.filePath(worldFolderName);
    const QString work = worlds.filePath(kWorkPrefix + QUuid::createUuid().toString(QUuid::Id128).left(8));
    const QString incoming = QDir(work).filePath(QStringLiteral("new"));
    const QString outgoing = QDir(work).filePath(QStringLiteral("old"));
    {
        QMutexLocker lock(&g_workLock);
        g_working.insert(work);
    }
    const auto cleanUp = qScopeGuard([work, worldsDir] {
        {
            QMutexLocker lock(&g_workLock);
            g_working.remove(work);
        }
        finishInterrupted(worldsDir);
    });
    if (!QDir().mkpath(incoming) || !QDir().mkpath(outgoing))
        return fail(QObject::tr("The worlds folder cannot be written to."));

    // The zip stores everything under "<world folder>/". The folder may have had another name when it was made.
    const auto unpacked = MMCZip::restoreDir(zipPath, incoming);
    const QStringList tops = QDir(incoming).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
    if (!unpacked || unpacked->isEmpty() || tops.isEmpty()) {
        if (!unpacked)
            qWarning() << "Could not unpack the backup" << zipPath << ":" << unpacked.error();
        return fail(QObject::tr("The backup could not be unpacked: it is damaged, or there is no room for it. The world was not changed."));
    }
    const QString top = tops.contains(worldFolderName) ? worldFolderName : tops.first();

    // Zip the current state, so restoring is never a one-way door.
    if (QFile::exists(worldDir)) {
        const bool same = isKept(listBackups(instanceRoot, worldFolderName), worldDir);
        const bool empty = QDir(worldDir).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        if (!same && !empty && !backupOneWorld(instanceRoot, worldDir, KeepAll, error, QStringLiteral("restore")))
            return false;
        if (!QDir().rename(worldDir, QDir(outgoing).filePath(worldFolderName)))
            return fail(QObject::tr("The world is in use (is the game running?). It was not changed."));
    }
    if (!QDir().rename(QDir(incoming).filePath(top), worldDir)) {
        QDir().rename(QDir(outgoing).filePath(worldFolderName), worldDir);
        return fail(QObject::tr("The backup could not be put in place. The world was not changed."));
    }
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

void finishInterrupted(const QString& worldsDir)
{
    const QDir worlds(worldsDir);
    for (const QString& name : worlds.entryList({ kWorkPrefix + QLatin1Char('*') }, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot)) {
        const QString work = worlds.filePath(name);
        QMutexLocker lock(&g_workLock);
        if (g_working.contains(work))
            continue;
        const QDir outgoing(QDir(work).filePath(QStringLiteral("old")));
        bool settled = true;
        for (const QString& world : outgoing.entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot)) {
            // With the new one in place the old one is in the backups; without it, this is the only one.
            if (!QFileInfo::exists(worlds.filePath(world)))
                settled = QDir().rename(outgoing.filePath(world), worlds.filePath(world)) && settled;
        }
        if (settled)
            FS::deletePath(work);
    }
}

}  // namespace WorldBackup
