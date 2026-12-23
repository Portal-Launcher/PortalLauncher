// SPDX-License-Identifier: GPL-3.0-only
#include "WorldBackup.h"

#include <QDateTime>
#include <QDeadlineTimer>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QPair>
#include <QThread>
#include <QWaitCondition>

#include <algorithm>

#include "FileSystem.h"
#include "GZip.h"
#include "SafeNames.h"
#include "WorldEdit.h"
#include "archive/ArchiveReader.h"
#include "archive/ArchiveWriter.h"
#include "archive/Staging.h"
#include "archive/Unpack.h"
#include "worldspace/PackTighter.h"
#include "worldspace/WorldFiles.h"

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

/** Size and date of every file of a world, by its path in it. */
using State = QHash<QString, QPair<qint64, QDateTime>>;

State stateOf(const QString& worldDir)
{
    State state;
    for (const auto& [file, within] : filesOf(worldDir))
        state.insert(within, { file.size(), file.lastModified() });
    return state;
}

/** Whether a backup has the world as it is now: the same files, each as big and as old as the zip says. The date of the
 *  zip alone does not tell, since the clock can have been wrong, and a world that came in under the folder name of
 *  another brings its old dates along. */
bool holds(const QFileInfo& backup, const State& world)
{
    qsizetype seen = 0;
    bool same = true;
    MMCZip::ArchiveReader reader(backup.absoluteFilePath());
    const auto read = reader.parse([&world, &seen, &same](MMCZip::ArchiveReader::File* file) -> ::Result<bool> {
        const auto now = world.constFind(file->filename().section(QLatin1Char('/'), 1));
        // A zip keeps dates to a second or two, and says nothing about the size of an empty file.
        same = now != world.cend() && now->first == std::max<qint64>(0, file->entry().size) && qAbs(now->second.secsTo(file->dateTime())) <= 2;
        seen++;
        return !same;
    });
    return read && same && seen == world.size();
}

/** Whether any of these backups has the world as it is now. After a restore that is an older one. A backup carries the
 *  time at which it was begun, so what changed while it was being written counts as changed since, and most of the zips
 *  need not be opened. */
bool isHeld(const QFileInfoList& backups, const State& world)
{
    if (world.isEmpty())
        return false;
    const QDateTime newest = std::max_element(world.cbegin(), world.cend(), [](const auto& a, const auto& b) { return a.second < b.second; })->second;
    return std::any_of(backups.begin(), backups.end(), [&world, &newest](const QFileInfo& zip) { return zip.lastModified() > newest && holds(zip, world); });
}

/** Whether a backup makes room for newer ones. The shell names the backups somebody asked for, and the ones made when a
 *  world was deleted, replaced or taken to another version, after why they exist. Those are never pruned. */
bool isAutomatic(const QFileInfo& backup)
{
    const QString name = backup.fileName();
    return !name.endsWith("-manual.zip") && !name.endsWith("-deleted.zip") && !name.endsWith("-restore.zip") && !name.endsWith("-update.zip");
}

/** What is dated later than this comes from a clock that was wrong. The clock of a network drive is not quite the one of
 *  the PC. */
QDateTime latest()
{
    return QDateTime::currentDateTime().addSecs(60);
}

/** The backups in a folder, newest first. One from a time that is still to come was made while the clock was wrong and
 *  says nothing about being new, so it goes last. */
QFileInfoList newestFirst(const QString& worldBackupDir)
{
    QFileInfoList zips = QDir(worldBackupDir).entryInfoList({ "*.zip" }, QDir::Files, QDir::Time);
    const QDateTime now = latest();
    std::stable_sort(zips.begin(), zips.end(), [&now](const QFileInfo& a, const QFileInfo& b) {
        const QDateTime first = madeAt(a);
        const QDateTime second = madeAt(b);
        return (first > now) != (second > now) ? second > now : first > second;
    });
    return zips;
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
    {
        QFile finished(tempPath);
        const bool opened = finished.open(QIODevice::ReadWrite);
        if (!opened || !begun.isValid() || !finished.setFileTime(begun, QFileDevice::FileModificationTime))
            qWarning() << "The backup" << zipPath << "is dated by its end";
        // The world may be deleted or replaced as soon as this is there, and a zip that is only on its way to the disk can
        // be empty after a power cut.
        if (!opened || !WorldSpace::toDisk(finished)) {
            if (error)
                *error = QObject::tr("Could not finish writing %1").arg(tempPath);
            finished.close();
            QFile::remove(tempPath);
            return false;
        }
    }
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
    // And its name with it, since the world can lie on another drive.
    if (QFile named(zipPath); !named.open(QIODevice::ReadWrite) || !WorldSpace::toDisk(named))
        qWarning() << "The name of the backup" << zipPath << "may not be on the disk yet";
    return true;
}

// `made` is the one that was just written. It stays, also when the clock says that it is older than the others.
void pruneBackups(const QString& worldBackupDir, int keep, const QString& made)
{
    QFileInfoList automatic = newestFirst(worldBackupDir);
    automatic.removeIf([&made](const QFileInfo& zip) { return !isAutomatic(zip) || zip.fileName() == made; });
    for (int i = static_cast<int>(automatic.size()) - 1; i >= keep - 1 && i >= 0; i--)
        QFile::remove(automatic[i].absoluteFilePath());
}

}  // namespace

QString backupsRoot(const QString& instanceRoot)
{
    return FS::PathCombine(instanceRoot, "backups", "worlds");
}

QDateTime madeAt(const QFileInfo& backup)
{
    const QDateTime dated = backup.lastModified();
    const QDateTime named = QDateTime::fromString(backup.fileName().left(17), QStringLiteral("yyyy-MM-dd-HHmmss"));
    if (!named.isValid())
        return dated;
    // The name has the time of day of the place it was made in. The date of the file is the better one, unless the file
    // was copied without it: then the two do not differ by the hours, halves or quarters between two time zones.
    const qint64 apart = qAbs(dated.secsTo(named));
    const qint64 beside = apart % (15 * 60);
    const bool sameMoment = apart <= 26 * 60 * 60 && (beside <= 5 || beside >= 15 * 60 - 5);
    return sameMoment ? dated : named;
}

QFileInfoList listBackups(const QString& instanceRoot, const QString& worldFolderName)
{
    return newestFirst(FS::PathCombine(backupsRoot(instanceRoot), worldFolderName));
}

bool zipTo(const QString& worldDir, const QString& zipPath, QString* error, const std::function<QString()>& last)
{
    return zipWorld(worldDir, zipPath, error, last);
}

bool backupOneWorld(const QString& instanceRoot, const QString& worldDir, int keep, QString* error, const QString& reason)
{
    if (WorldSpace::heldByPortal(worldDir)) {
        if (error)
            *error = QObject::tr("This world is busy. Try again in a moment.");
        return false;
    }
    // What the game is writing meanwhile would be half in it, half not. Windows does not even let it be read.
    if (WorldEdit::inUse(worldDir)) {
        if (error)
            *error = QObject::tr("A world cannot be backed up while Minecraft has it open.");
        return false;
    }
    const WorldEdit::Before before(worldDir);
    const auto touched = [&before] {
        return before.touched() ? QObject::tr("Minecraft opened the world while it was being backed up. Close the game and try again.") : QString();
    };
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
    if (!zipWorld(worldDir, zipPath, error, touched))
        return false;
    if (keep != KeepAll && reason.isEmpty())
        pruneBackups(backupDir, qMax(1, keep), QFileInfo(zipPath).fileName());
    return true;
}

Result backupChangedWorlds(const QString& instanceRoot, const QString& worldsDir, int keep)
{
    // Packing stops for a game that starts, once it is done with the file it is at.
    constexpr int waits = 50;
    constexpr int waitMs = 100;
    settle(worldsDir);
    Result result;
    QDir dir(worldsDir);
    for (const auto& info : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        // Only real worlds; anything without a level.dat is not restorable
        // and probably not a world at all.
        if (!QFile::exists(FS::PathCombine(info.absoluteFilePath(), "level.dat")))
            continue;
        for (int i = 0; i < waits && WorldSpace::heldByPortal(info.absoluteFilePath()); i++)
            QThread::msleep(waitMs);
        if (const auto backups = listBackups(instanceRoot, info.fileName()); !backups.isEmpty() && isHeld(backups, stateOf(info.absoluteFilePath()))) {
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

// The folders with worlds in them of which one is being replaced right now.
QMutex s_restoringLock;
QWaitCondition s_restored;
QStringList s_restoring;

QString restoringKey(const QString& worldsDir)
{
    // The folder can be a link, and asked for by either name.
    const QString real = QFileInfo(worldsDir).canonicalFilePath();
    return real.isEmpty() ? QDir::cleanPath(QDir(worldsDir).absolutePath()) : real;
}

class Restoring {
   public:
    explicit Restoring(const QString& worldsDir) : m_key(restoringKey(worldsDir))
    {
        const QMutexLocker locked(&s_restoringLock);
        s_restoring.append(m_key);
    }
    ~Restoring()
    {
        const QMutexLocker locked(&s_restoringLock);
        s_restoring.removeOne(m_key);
        s_restored.wakeAll();
    }
    Q_DISABLE_COPY_MOVE(Restoring)

   private:
    QString m_key;
};

}  // namespace

bool restoring(const QString& worldsDir)
{
    const QMutexLocker locked(&s_restoringLock);
    return s_restoring.contains(restoringKey(worldsDir));
}

bool waitForRestore(const QString& worldsDir, const std::function<bool()>& stopped)
{
    const QString key = restoringKey(worldsDir);
    const QMutexLocker locked(&s_restoringLock);
    while (s_restoring.contains(key)) {
        if (stopped && stopped())
            return false;
        s_restored.wait(&s_restoringLock, QDeadlineTimer(200));
    }
    return true;
}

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
    const Restoring underWay(worldsDir);
    settle(worldsDir);

    // A world that is a link to another place is restored there, and stays a link.
    const QString worldDir = FS::PathCombine(worldsDir, worldFolderName);
    if (WorldEdit::inUse(worldDir))
        return failed(QObject::tr("A world cannot be replaced while Minecraft has it open."));
    const WorldEdit::Before before(worldDir);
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

    // The whole of the backup is there. Now the current state is zipped, so restoring is never a one-way door. Only a
    // backup that has exactly this state and stays for good is as good as that.
    if (const State now = stateOf(worldDir); !now.isEmpty()) {
        QFileInfoList staying = listBackups(instanceRoot, worldFolderName);
        staying.removeIf(isAutomatic);
        if (!isHeld(staying, now) && !backupOneWorld(instanceRoot, worldDir, KeepAll, error, QStringLiteral("restore")))
            return false;
    }
    // What is only on its way to the disk can be empty after a power cut, and the world it replaces would be gone.
    for (const auto& [file, within] : filesOf(QDir(work.fresh()).filePath(from))) {
        QFile made(file.absoluteFilePath());
        if (!made.open(QIODevice::ReadWrite) || !WorldSpace::toDisk(made)) {
            qWarning() << "Could not write" << within << "of the backup" << zipPath << "to the disk:" << made.errorString();
            return failed(QObject::tr("The backup could not be restored."));
        }
    }
    // A big world took minutes until here. A game that has opened it since goes on writing into the folder that would be
    // taken away, and what was played would go with it.
    if (before.touched())
        return failed(QObject::tr("Minecraft opened the world while its backup was being unpacked. Close the game and try again."));
    if (const auto swapped = work.swapFolder(from, place.exists() ? QFileInfo(place.canonicalFilePath()).fileName() : worldFolderName); !swapped)
        return failed(swapped.error());
    return true;
}

QString newestWhole(const QString& instanceRoot, const QString& worldFolderName)
{
    const QFileInfoList backups = listBackups(instanceRoot, worldFolderName);
    const QDateTime now = latest();
    QString best;
    QDateTime bestSaved;
    for (const QFileInfo& backup : backups) {
        // The first one that is whole is the newest. Only a world that was deleted while the clock was ahead has a newer
        // one at the end of the list. Then the date inside tells: when the game last saved the world.
        const bool astray = backup.fileName().endsWith("-deleted.zip") && madeAt(backup) > now;
        if (!best.isEmpty() && !astray)
            continue;
        bool whole = false;
        QDateTime saved;
        MMCZip::ArchiveReader reader(backup.absoluteFilePath());
        const auto read = reader.parse([&whole, &saved](MMCZip::ArchiveReader::File* file) -> ::Result<bool> {
            if (file->filename().section(QLatin1Char('/'), 1) != QLatin1String("level.dat"))
                return false;
            saved = file->dateTime();
            const auto packed = file->readAll();
            QByteArray level;
            // An NBT compound with something in it, which is what is left of nothing when a PC goes off while the game saves.
            whole = packed && GZip::unzip(*packed, level) && level.size() > 16 && level.startsWith('\x0a');
            return true;
        });
        if (read && whole && (best.isEmpty() || saved >= bestSaved)) {
            best = backup.absoluteFilePath();
            bestSaved = saved;
        }
    }
    if (!best.isEmpty())
        return best;
    return backups.isEmpty() ? QString() : backups.first().absoluteFilePath();
}

}  // namespace WorldBackup
