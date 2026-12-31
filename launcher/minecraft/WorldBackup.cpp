// SPDX-License-Identifier: GPL-3.0-only
#include "WorldBackup.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QMutex>
#include <QThread>
#include <QWaitCondition>
#include <QStorageInfo>

#include <algorithm>
#include <optional>
#include <utility>

#include "FileSystem.h"
#include "GZip.h"
#include "KeptFile.h"
#include "SafeNames.h"
#include "StringUtils.h"
#include "WorldEdit.h"
#include "archive/ArchiveReader.h"
#include "archive/ArchiveRules.h"
#include "archive/ArchiveWriter.h"
#include "archive/Staging.h"
#include "archive/Unpack.h"
#include "worldspace/PackTighter.h"
#include "worldspace/WorldFiles.h"

#ifdef Q_OS_WIN32
#include <windows.h>
#endif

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
    QString sum;  // over the path, the size and the second of every file

    bool operator==(const Contents&) const = default;
};

struct Item {
    QString within;
    qint64 size = 0;
    qint64 changed = 0;  // in milliseconds
};

Contents contentsOf(QList<Item> items)
{
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.within < b.within; });
    Contents out;
    QCryptographicHash sum(QCryptographicHash::Sha1);
    for (const Item& one : items) {
        out.newest = std::max(out.newest, one.changed);
        out.files++;
        out.bytes += one.size;
        // To the second, which is what a zip keeps. No path has a line break or a tab in it on Windows; elsewhere the numbers
        // around it still tell two worlds apart.
        sum.addData(QStringLiteral("%1\t%2\t%3\n").arg(QString::number(one.size), QString::number(one.changed / 1000), one.within).toUtf8());
    }
    out.sum = QString::fromLatin1(sum.result().toHex());
    return out;
}

Contents contentsOf(const QList<WorldFile>& files)
{
    QList<Item> items;
    items.reserve(files.size());
    for (const auto& [file, within] : files)
        items.append({ within, file.size(), file.lastModified().toMSecsSinceEpoch() });
    return contentsOf(std::move(items));
}

/** What is dated later than this comes from a clock that was wrong. The clock of a network drive is not quite the one of
 *  the PC. */
QDateTime latest()
{
    return QDateTime::currentDateTime().addSecs(60);
}

// A clock that was wrong once leaves backups from a time that has not come. They would be the newest for years.
bool isFromLater(const QFileInfo& zip)
{
    return madeAt(zip) > latest();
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

/** A file that is only in the cloud, such as one OneDrive took off the drive: opening it would fetch all of it. */
bool isElsewhere(const QFileInfo& file)
{
#ifdef Q_OS_WIN32
    const DWORD attributes = GetFileAttributesW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(file.absoluteFilePath()).utf16()));
    // FILE_ATTRIBUTE_RECALL_ON_OPEN and FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS, which older headers do not have
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & (FILE_ATTRIBUTE_OFFLINE | 0x00040000 | 0x00400000));
#else
    Q_UNUSED(file)
    return false;
#endif
}

/** The same from the list of files in a backup that has no note. Nothing is unpacked. Portal writes the time of each file in
 *  UTC beside the local one that zips have had from the start, and the reader takes that, so a time zone or daylight saving
 *  changes nothing. Nothing: the zip cannot be read, or holds something Portal does not put in. */
std::optional<Contents> contentsOf(const QFileInfo& zip)
{
    if (isElsewhere(zip))
        return std::nullopt;
    QList<Item> items;
    bool ours = true;
    MMCZip::ArchiveReader reader(zip.absoluteFilePath());
    const auto read = reader.parse([&items, &ours](MMCZip::ArchiveReader::File* file) -> ::Result<bool> {
        const ArchiveRules::Entry entry = file->entry();
        if (entry.kind == ArchiveRules::Kind::Folder)
            return false;
        // "<world folder>/<path in the world>". The reader names no size for an empty file.
        const QString within = entry.name.section(QLatin1Char('/'), 1);
        ours = entry.kind == ArchiveRules::Kind::File && !within.isEmpty() && file->hasDateTime();
        if (ours && within.section(QLatin1Char('/'), -1) != QLatin1String("session.lock"))
            items.append({ within, std::max<qint64>(0, entry.size), file->dateTime().toMSecsSinceEpoch() });
        return !ours;
    });
    if (!read || !ours || items.isEmpty())
        return std::nullopt;
    return contentsOf(std::move(items));
}

// What each backup of a world holds, by the name of its zip. The date of a zip cannot say: a world that was restored, or
// brought in from elsewhere, has older dates than the backups of the one that was there before.
QString contentsFile(const QString& worldBackupDir)
{
    return FS::PathCombine(worldBackupDir, "contents.json");
}

struct Note {
    Contents contents;
    bool fromZip = false;  // read from the list in the zip, where times are whole seconds
};

QJsonObject readNotes(const QString& worldBackupDir)
{
    // What cannot be read is as good as nothing written down: the zips say it themselves.
    KeptFile::State state = KeptFile::State::NotRead;
    const auto data = KeptFile::bytesOf(contentsFile(worldBackupDir), &state);
    return data ? QJsonDocument::fromJson(*data).object() : QJsonObject();
}

std::optional<Note> noteOf(const QJsonObject& notes, const QFileInfo& zip)
{
    const QJsonObject said = notes.value(zip.fileName()).toObject();
    Note note{ .contents = { .newest = said.value("newest").toInteger(-1), .files = said.value("files").toInteger(-1), .bytes = said.value("bytes").toInteger(-1), .sum = said.value("sum").toString() },
               .fromZip = said.value("fromZip").toBool() };
    // Another file under this name is another backup.
    if (note.contents.newest < 0 || note.contents.files <= 0 || note.contents.bytes < 0 || note.contents.sum.isEmpty() || said.value("zip").toInteger(-1) != zip.size())
        return std::nullopt;
    return note;
}

void writeNotes(const QString& worldBackupDir, const QMap<QString, Note>& added)
{
    if (added.isEmpty())
        return;
    QJsonObject all;
    const QJsonObject before = readNotes(worldBackupDir);
    for (auto it = before.begin(); it != before.end(); ++it) {
        if (QFile::exists(FS::PathCombine(worldBackupDir, it.key())))
            all.insert(it.key(), it.value());
    }
    for (auto it = added.begin(); it != added.end(); ++it) {
        const Contents& held = it->contents;
        all.insert(it.key(), QJsonObject{ { "newest", held.newest },
                                          { "files", held.files },
                                          { "bytes", held.bytes },
                                          { "sum", held.sum },
                                          { "fromZip", it->fromZip },
                                          { "zip", QFileInfo(FS::PathCombine(worldBackupDir, it.key())).size() } });
    }
    if (const QString why = KeptFile::save(contentsFile(worldBackupDir), QJsonDocument(all).toJson(QJsonDocument::Compact)); !why.isEmpty())
        qWarning() << "What the backups in" << worldBackupDir << "hold was not written down:" << why;
}

enum class Held {
    Same,     // the world is in it as it is now
    Changed,  // it holds something else, for sure
    Unsure,   // nobody can say, so one more is made, and none is cleared away for it
};

// What each of these backups of a world has to do with it as it is now, up to the first that has it.
QList<Held> compare(const QFileInfoList& backups, const QString& worldDir)
{
    QList<Held> out;
    if (backups.isEmpty())
        return out;
    const QString folder = backups.first().absolutePath();
    const QJsonObject notes = readNotes(folder);
    const Contents now = contentsOf(filesOf(worldDir));
    QMap<QString, Note> found;
    for (const QFileInfo& one : backups) {
        // A backup carries the time at which it was begun: what changed later is not in it, or only by chance.
        const bool later = now.newest >= one.lastModified().toMSecsSinceEpoch();
        std::optional<Note> note = noteOf(notes, one);
        if (!note && later) {
            // Not opened for nothing: there can be many, and big ones.
            out.append(Held::Changed);
            continue;
        }
        if (!note) {
            if (const auto held = contentsOf(one)) {
                note = Note{ .contents = *held, .fromZip = true };
                found.insert(one.fileName(), *note);
            }
        }
        if (!note) {
            out.append(Held::Unsure);
            continue;
        }
        if (note->fromZip ? note->contents.sum == now.sum && !later : note->contents == now) {
            out.append(Held::Same);
            break;
        }
        // The same files with other dates, and none of them new: that can be a drive that counts its hours differently in
        // summer, or a zip made by another program.
        const bool other = note->contents.files != now.files || note->contents.bytes != now.bytes;
        out.append(other || (later && note->contents.sum != now.sum) ? Held::Changed : Held::Unsure);
    }
    writeNotes(folder, found);
    return out;
}

// What the newest one has: that is the one somebody takes who wants the world back.
Held newestHolds(QFileInfoList backups, const QString& worldDir)
{
    backups.removeIf(isFromLater);
    return backups.isEmpty() ? Held::Changed : compare(backups.mid(0, 1), worldDir).constFirst();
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

// The shell names the backups somebody asked for, and the ones made when a world was deleted, replaced, given a data pack,
// taken to another version or tried for a broken mod, after why they exist. Those are never pruned.
bool hasReason(const QFileInfo& zip)
{
    const QString name = zip.completeBaseName();
    for (const char* reason : { "-manual", "-deleted", "-restore", "-update", "-datapack", "-hunt" }) {
        if (name.endsWith(QLatin1String(reason)))
            return true;
    }
    return false;
}

// `made` is the one that was just written. It stays, also when the clock says that it is older than the others.
void pruneBackups(const QString& worldBackupDir, int keep, const QString& made)
{
    QFileInfoList zips = newestFirst(worldBackupDir);
    std::stable_partition(zips.begin(), zips.end(), [&made](const QFileInfo& zip) { return zip.fileName() == made; });
    QFileInfoList automatic;
    for (const QFileInfo& zip : std::as_const(zips)) {
        // One from later would take the place of a newer one.
        if (!hasReason(zip) && !isFromLater(zip))
            automatic.append(zip);
    }
    // Two of the same world as it was: the older one goes before any that is different.
    const QJsonObject notes = readNotes(worldBackupDir);
    QFileInfoList different;
    QFileInfoList again;
    QStringList sums;
    for (const QFileInfo& zip : automatic) {
        const std::optional<Note> note = noteOf(notes, zip);
        if (note && sums.contains(note->contents.sum)) {
            again.append(zip);
            continue;
        }
        if (note)
            sums.append(note->contents.sum);
        different.append(zip);
    }
    const QFileInfoList kept = different + again;
    for (qsizetype i = kept.size() - 1; i >= keep && i >= 0; i--)
        QFile::remove(kept[i].absoluteFilePath());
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
    Contents contents;
    if (!zipWorld(worldDir, zipPath, error, touched, &contents))
        return false;
    writeNotes(backupDir, { { QFileInfo(zipPath).fileName(), Note{ .contents = contents } } });
    if (keep != KeepAll && reason.isEmpty())
        pruneBackups(backupDir, qMax(1, keep), QFileInfo(zipPath).fileName());
    return true;
}

bool backupOnce(const QString& instanceRoot, const QString& worldDir, const QString& reason, QString* error)
{
    QFileInfoList before = listBackups(instanceRoot, QFileInfo(worldDir).fileName());
    before.removeIf([&reason](const QFileInfo& one) { return !one.fileName().endsWith('-' + reason + ".zip"); });
    return newestHolds(before, worldDir) == Held::Same || backupOneWorld(instanceRoot, worldDir, KeepAll, error, reason);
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
        const auto backups = listBackups(instanceRoot, info.fileName());
        const Held newest = newestHolds(backups, info.absoluteFilePath());
        if (newest == Held::Same) {
            result.skipped++;
            continue;
        }
        QString error;
        // A copy of what is there already may not push out one that is different.
        if (backupOneWorld(instanceRoot, info.absoluteFilePath(), newest == Held::Unsure ? KeepAll : keep, &error))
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
        QFileInfoList backups = listBackups(instanceRoot, info.fileName());
        backups.removeIf(isFromLater);
        if (newestHolds(backups, world) != Held::Same) {
            wanted.append(world);
            for (const WorldFile& one : filesOf(world))
                bytes += one.file.size();
            continue;
        }
        // It is there already. One made before a launch would go when the tests make newer ones, so it gets a name that stays.
        const QFileInfo& newest = backups.first();
        if (hasReason(newest))
            continue;
        const std::optional<Note> note = noteOf(readNotes(newest.absolutePath()), newest);
        const QString stays = newest.completeBaseName() + "-hunt.zip";
        if (!QFile::rename(newest.absoluteFilePath(), FS::PathCombine(newest.absolutePath(), stays)))
            wanted.append(world);
        else if (note)
            writeNotes(newest.absolutePath(), { { stays, *note } });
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
    if (!filesOf(worldDir).isEmpty()) {
        QFileInfoList staying = listBackups(instanceRoot, worldFolderName);
        staying.removeIf([](const QFileInfo& zip) { return !hasReason(zip); });
        if (!compare(staying, worldDir).contains(Held::Same) && !backupOneWorld(instanceRoot, worldDir, KeepAll, error, QStringLiteral("restore")))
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
    const Contents contents = contentsOf(filesOf(FS::PathCombine(work.fresh(), from)));
    if (const auto swapped = work.swapFolder(from, place.exists() ? QFileInfo(place.canonicalFilePath()).fileName() : worldFolderName); !swapped)
        return failed(swapped.error());
    // The world is what came out of this backup now, which is not to the millisecond what went in.
    const QFileInfo own(FS::PathCombine(backupsRoot(instanceRoot), worldFolderName, QFileInfo(zipPath).fileName()));
    if (own.exists() && own == QFileInfo(zipPath))
        writeNotes(own.absolutePath(), { { own.fileName(), Note{ .contents = contents } } });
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
