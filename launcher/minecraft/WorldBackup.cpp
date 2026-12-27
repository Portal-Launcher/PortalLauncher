// SPDX-License-Identifier: GPL-3.0-only
#include "WorldBackup.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

#include "FileSystem.h"
#include "GZip.h"
#include "KeptFile.h"
#include "SafeNames.h"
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

/** What a world is recognised by, without reading a file: another world, or the same one after a change, differs in one of
 *  these. The game rewrites level.dat when it saves, but a data pack dropped into the world or an edited region file does not
 *  touch it, so every file counts. */
struct Contents {
    qint64 newest = 0;  // the last change of any file, in milliseconds
    qint64 files = 0;
    qint64 bytes = 0;

    bool operator==(const Contents&) const = default;
};

Contents contentsOf(const QList<WorldFile>& files)
{
    Contents out;
    for (const auto& [file, within] : files) {
        out.newest = std::max(out.newest, file.lastModified().toMSecsSinceEpoch());
        out.files++;
        out.bytes += file.size();
    }
    return out;
}

// What each backup of a world holds, by the name of its zip. The date of a zip cannot say: a world that was restored, or
// brought in from elsewhere, has older dates than the backups of the one that was there before.
QString contentsFile(const QString& worldBackupDir)
{
    return FS::PathCombine(worldBackupDir, "contents.json");
}

QJsonObject readContents(const QString& worldBackupDir)
{
    // What cannot be read is as good as nothing written down: one backup too many does no harm.
    KeptFile::State state = KeptFile::State::NotRead;
    const auto data = KeptFile::bytesOf(contentsFile(worldBackupDir), &state);
    return data ? QJsonDocument::fromJson(*data).object() : QJsonObject();
}

void noteContents(const QFileInfo& zip, const Contents& contents)
{
    const QString folder = zip.absolutePath();
    QJsonObject all;
    const QJsonObject before = readContents(folder);
    for (auto it = before.begin(); it != before.end(); ++it) {
        if (QFile::exists(FS::PathCombine(folder, it.key())))
            all.insert(it.key(), it.value());
    }
    all.insert(zip.fileName(), QJsonObject{ { "newest", contents.newest }, { "files", contents.files }, { "bytes", contents.bytes }, { "zip", zip.size() } });
    if (const QString why = KeptFile::save(contentsFile(folder), QJsonDocument(all).toJson(QJsonDocument::Compact)); !why.isEmpty())
        qWarning() << "What" << zip.fileName() << "holds was not written down:" << why;
}

// Whether one of these backups of a world has it as it is now. One without a note does not count.
bool isIn(const QFileInfoList& backups, const QString& worldDir)
{
    if (backups.isEmpty())
        return false;
    const QJsonObject notes = readContents(backups.first().absolutePath());
    if (notes.isEmpty())
        return false;
    const Contents now = contentsOf(filesOf(worldDir));
    return now.files > 0 && std::any_of(backups.begin(), backups.end(), [&notes, &now](const QFileInfo& one) {
        const QJsonObject note = notes.value(one.fileName()).toObject();
        const Contents held{ .newest = note.value("newest").toInteger(-1), .files = note.value("files").toInteger(-1), .bytes = note.value("bytes").toInteger(-1) };
        return held == now && note.value("zip").toInteger(-1) == one.size();
    });
}

// Whether the newest one has it: that is the one somebody takes who wants the world back.
bool isKept(const QFileInfoList& backups, const QString& worldDir)
{
    return isIn(backups.mid(0, 1), worldDir);
}

/** `contents` is what the world was when this began, so what changes while it is being written counts as changed since. */
bool zipWorld(const QString& worldDir, const QString& zipPath, QString* error, const std::function<QString()>& last = {}, Contents* contents = nullptr)
{
    const QList<WorldFile> files = filesOf(worldDir);
    if (contents)
        *contents = contentsOf(files);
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
        for (const auto& [file, within] : files) {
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

void pruneBackups(const QString& worldBackupDir, int keep)
{
    QDir dir(worldBackupDir);
    auto zips = dir.entryInfoList({ "*.zip" }, QDir::Files, QDir::Time);  // newest first
    // The shell names the backups somebody asked for, and the ones made when a world
    // was deleted, replaced or taken to another version, after why they exist. Those are never pruned.
    QFileInfoList automatic;
    for (const auto& zip : zips) {
        const QString name = zip.fileName();
        if (!name.endsWith("-manual.zip") && !name.endsWith("-deleted.zip") && !name.endsWith("-restore.zip") && !name.endsWith("-update.zip"))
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
    Contents contents;
    if (!zipWorld(worldDir, zipPath, error, {}, &contents))
        return false;
    noteContents(QFileInfo(zipPath), contents);
    if (keep != KeepAll && reason.isEmpty())
        pruneBackups(backupDir, qMax(1, keep));
    return true;
}

bool backupOnce(const QString& instanceRoot, const QString& worldDir, const QString& reason, QString* error)
{
    QFileInfoList before = listBackups(instanceRoot, QFileInfo(worldDir).fileName());
    before.removeIf([&reason](const QFileInfo& one) { return !one.fileName().endsWith('-' + reason + ".zip"); });
    return isKept(before, worldDir) || backupOneWorld(instanceRoot, worldDir, KeepAll, error, reason);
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

    // The whole of the backup is there. Now the current state is zipped, so restoring is never a one-way door. Any backup that
    // has it will do.
    if (!filesOf(worldDir).isEmpty() && !isIn(listBackups(instanceRoot, worldFolderName), worldDir) &&
        !backupOneWorld(instanceRoot, worldDir, KeepAll, error, QStringLiteral("restore")))
        return false;
    const Contents contents = contentsOf(filesOf(FS::PathCombine(work.fresh(), from)));
    if (const auto swapped = work.swapFolder(from, place.exists() ? QFileInfo(place.canonicalFilePath()).fileName() : worldFolderName); !swapped)
        return failed(swapped.error());
    // The world is what came out of this backup now, which is not to the millisecond what went in.
    const QFileInfo own(FS::PathCombine(backupsRoot(instanceRoot), worldFolderName, QFileInfo(zipPath).fileName()));
    if (own.exists() && own == QFileInfo(zipPath))
        noteContents(own, contents);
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
