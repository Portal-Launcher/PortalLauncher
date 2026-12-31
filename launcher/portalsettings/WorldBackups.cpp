// SPDX-License-Identifier: GPL-3.0-only
#include "WorldBackups.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QtEndian>

#include <algorithm>

#include "FileSystem.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace PortalSettings {

namespace {

const QStringList kGameFolders = { QStringLiteral("minecraft"), QStringLiteral(".minecraft") };
const QString kFtbList = QStringLiteral("backups.json");
const QString kPart = QStringLiteral(".part");

// Younger than this, it may still be being written.
constexpr qint64 kSettledMs = 60LL * 60 * 1000;

bool isYoung(const QFileInfo& file, qint64 nowMs)
{
    return file.lastModified().toMSecsSinceEpoch() > nowMs - kSettledMs;
}

// Only in the cloud: reading the end of it would fetch all of it.
bool isElsewhere(const QFileInfo& file)
{
#ifdef Q_OS_WIN
    const DWORD attributes = GetFileAttributesW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(file.absoluteFilePath()).utf16()));
    // FILE_ATTRIBUTE_RECALL_ON_OPEN and FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS, which older headers do not have
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & (FILE_ATTRIBUTE_OFFLINE | 0x00040000 | 0x00400000));
#else
    Q_UNUSED(file)
    return false;
#endif
}

BackupFile describe(const QFileInfo& file, const QString& world, BackupFile::Maker maker, qint64 nowMs)
{
    BackupFile out;
    out.path = file.absoluteFilePath();
    out.world = world;
    out.maker = maker;
    out.bytes = file.size();
    out.madeMs = file.lastModified().toMSecsSinceEpoch();
    if (isElsewhere(file)) {
        out.pinned = true;
        return out;
    }
    out.whole = isWholeZip(out.path);
    // One from later would take the place of a newer one, and one being written is not broken yet.
    out.pinned = out.madeMs > nowMs + 2000 || (!out.whole && isYoung(file, nowMs));
    return out;
}

// What the mod says about its zips, by file name. Nothing when the list cannot be read.
QHash<QString, QJsonObject> ftbList(const QString& folder)
{
    QHash<QString, QJsonObject> out;
    QFile file(QDir(folder).filePath(kFtbList));
    if (!file.open(QIODevice::ReadOnly))
        return out;
    for (const QJsonValue& value : QJsonDocument::fromJson(file.readAll()).array()) {
        const QJsonObject line = value.toObject();
        out.insert(line.value(QLatin1String("file")).toString(), line);
    }
    return out;
}

bool writeFtbList(const QString& folder, const QJsonArray& lines)
{
    QSaveFile file(QDir(folder).filePath(kFtbList));
    const QByteArray text = QJsonDocument(lines).toJson(QJsonDocument::Indented);
    return file.open(QIODevice::WriteOnly) && file.write(text) == text.size() && file.commit();
}

// False when the list is there and is not one this can write back without losing something.
bool readFtbArray(const QString& folder, QJsonArray* lines)
{
    QFile file(QDir(folder).filePath(kFtbList));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isArray())
        return false;
    *lines = document.array();
    return true;
}

}  // namespace

bool isWholeZip(const QString& path)
{
    constexpr qint64 kEnd = 22;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() < kEnd)
        return false;
    // The end may carry a comment of up to 64 KB.
    const qint64 length = std::min<qint64>(file.size(), kEnd + 0xffff);
    if (!file.seek(file.size() - length))
        return false;
    const QByteArray tail = file.read(length);
    if (tail.size() != length)
        return false;
    for (qsizetype at = tail.lastIndexOf("PK\x05\x06"); at >= 0; at = at > 0 ? tail.lastIndexOf("PK\x05\x06", at - 1) : -1) {
        if (tail.size() - at < kEnd)
            continue;
        const auto comment = qFromLittleEndian<quint16>(tail.constData() + at + 20);
        const auto listSize = qFromLittleEndian<quint32>(tail.constData() + at + 12);
        // Four bytes of these can also turn up by chance in packed data; the comment then does not end with the file.
        const qint64 before = file.size() - length + at;
        if (at + kEnd + comment == tail.size() && (listSize == 0xffffffffU || listSize <= before))
            return true;
    }
    return false;
}

QStringList ftbBackupFolders(const QString& instanceRoot)
{
    QStringList out;
    for (const QString& game : kGameFolders) {
        const QString folder = QDir(instanceRoot).filePath(game + QStringLiteral("/ftbbackups3"));
        if (QFileInfo(folder).isDir())
            out.append(folder);
    }
    return out;
}

QList<BackupFile> worldBackupsOf(const QString& instanceRoot, qint64 nowMs)
{
    QList<BackupFile> out;
    const QDir ours(QDir(instanceRoot).filePath(QStringLiteral("backups/worlds")));
    for (const QFileInfo& world : ours.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        for (const QFileInfo& zip : QDir(world.absoluteFilePath()).entryInfoList({ QStringLiteral("*.zip") }, QDir::Files | QDir::NoSymLinks)) {
            BackupFile one = describe(zip, world.fileName(), BackupFile::Maker::Portal, nowMs);
            one.pinned = one.pinned || zip.completeBaseName().endsWith(QLatin1String("-manual"));
            out.append(one);
        }
    }
    for (const QString& folder : ftbBackupFolders(instanceRoot)) {
        const auto list = ftbList(folder);
        for (const QFileInfo& zip : QDir(folder).entryInfoList({ QStringLiteral("*.zip") }, QDir::Files | QDir::NoSymLinks)) {
            const QString world = list.value(zip.fileName()).value(QLatin1String("world_name")).toString();
            BackupFile one = describe(zip, world, BackupFile::Maker::Ftb, nowMs);
            one.pinned = one.pinned || (one.whole && world.isEmpty());
            out.append(one);
        }
    }
    return out;
}

QList<BackupFile> trimmable(const QList<BackupFile>& files, int keep)
{
    QList<BackupFile> sorted = files;
    std::stable_sort(sorted.begin(), sorted.end(), [](const BackupFile& a, const BackupFile& b) { return a.madeMs > b.madeMs; });
    QSet<QString> foldersWithWhole;
    for (const BackupFile& file : std::as_const(sorted)) {
        if (file.whole)
            foldersWithWhole.insert(QFileInfo(file.path).path());
    }
    QList<BackupFile> out;
    QHash<QString, int> kept;
    for (const BackupFile& file : std::as_const(sorted)) {
        if (file.pinned)
            continue;
        if (!file.whole) {
            if (foldersWithWhole.contains(QFileInfo(file.path).path()))
                out.append(file);
            continue;
        }
        // Portal names a world by its folder and the mod by what it is called, so the two are counted apart.
        int& count = kept[(file.maker == BackupFile::Maker::Ftb ? QStringLiteral("ftb/") : QStringLiteral("portal/")) + file.world];
        if (++count > std::max(1, keep))
            out.append(file);
    }
    return out;
}

QJsonArray ftbLinesOf(const QString& folder, const QStringList& names)
{
    QJsonArray out;
    const auto list = ftbList(folder);
    for (const QString& name : names) {
        if (const auto line = list.constFind(name); line != list.cend())
            out.append(*line);
    }
    return out;
}

QJsonArray leaveFtbList(const QString& folder, const QStringList& names)
{
    QJsonArray lines;
    if (names.isEmpty() || !readFtbArray(folder, &lines))
        return {};
    QJsonArray stay;
    QJsonArray gone;
    for (const QJsonValue& line : std::as_const(lines)) {
        if (names.contains(line.toObject().value(QLatin1String("file")).toString()))
            gone.append(line);
        else
            stay.append(line);
    }
    if (gone.isEmpty() || !writeFtbList(folder, stay))
        return {};
    return gone;
}

bool returnToFtbList(const QString& folder, const QJsonArray& lines)
{
    QJsonArray now;
    if (lines.isEmpty())
        return true;
    if (!readFtbArray(folder, &now))
        return false;
    QList<QJsonObject> all;
    QSet<QString> names;
    for (const QJsonArray& part : { now, lines }) {
        for (const QJsonValue& value : part) {
            const QJsonObject line = value.toObject();
            const QString name = line.value(QLatin1String("file")).toString();
            if (names.contains(name))
                continue;
            names.insert(name);
            all.append(line);
        }
    }
    // The mod lets the first ones go first.
    std::stable_sort(all.begin(), all.end(), [](const QJsonObject& a, const QJsonObject& b) {
        return a.value(QLatin1String("time")).toDouble() < b.value(QLatin1String("time")).toDouble();
    });
    QJsonArray out;
    for (const QJsonObject& line : std::as_const(all))
        out.append(line);
    return writeFtbList(folder, out);
}

Settled settleBackups(const QString& instanceRoot, qint64 nowMs)
{
    Settled out;
    const QDir root(instanceRoot);
    const QDir ours(root.filePath(QStringLiteral("backups/worlds")));
    for (const QFileInfo& world : ours.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        const QDir folder(world.absoluteFilePath());
        for (const QFileInfo& part : folder.entryInfoList({ QStringLiteral("*.zip") + kPart }, QDir::Files | QDir::NoSymLinks)) {
            if (isYoung(part, nowMs) || isElsewhere(part))
                continue;
            const QString path = part.absoluteFilePath();
            if (isWholeZip(path)) {
                // Refused when there is one of that name, and then both stay.
                if (QFile::rename(path, path.chopped(kPart.size())))
                    out.named++;
                continue;
            }
            const bool worldThere = std::any_of(kGameFolders.begin(), kGameFolders.end(), [&root, &world](const QString& game) {
                return QFileInfo::exists(root.filePath(game + QStringLiteral("/saves/") + world.fileName() + QStringLiteral("/level.dat")));
            });
            const QFileInfoList zips = folder.entryInfoList({ QStringLiteral("*.zip") }, QDir::Files);
            const bool otherThere = std::any_of(zips.begin(), zips.end(), [](const QFileInfo& zip) { return !isElsewhere(zip) && isWholeZip(zip.absoluteFilePath()); });
            const qint64 bytes = part.size();
            if ((worldThere || otherThere) && QFile::remove(path)) {
                out.removed++;
                out.bytes += bytes;
            }
        }
    }
    return out;
}

bool isHalfInstance(const QString& path, qint64 nowMs)
{
    const QFileInfo info(path);
    const QDir folder(path);
    if (!info.isDir() || info.isSymLink() || info.isJunction() || info.fileName().startsWith(QLatin1Char('.')) || FS::isUnfinished(info.fileName()))
        return false;
    // A damaged or set aside instance.cfg means it was an instance, and may be again.
    if (!folder.entryList({ QStringLiteral("instance.cfg*") }, QDir::Files | QDir::Hidden | QDir::System).isEmpty())
        return false;
    // Without the list of its parts it is somebody's own folder, not something a launcher put there.
    const QFileInfo parts(folder.filePath(QStringLiteral("mmc-pack.json")));
    const bool game = std::any_of(kGameFolders.begin(), kGameFolders.end(), [&folder](const QString& name) { return QFileInfo(folder.filePath(name)).isDir(); });
    return parts.isFile() && game && !isYoung(parts, nowMs) && !isYoung(info, nowMs);
}

QList<HalfInstance> halfInstances(const QStringList& instanceDirs, qint64 nowMs)
{
    QList<HalfInstance> out;
    for (const QString& dir : instanceDirs) {
        for (const QFileInfo& info : QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
            if (!isHalfInstance(info.absoluteFilePath(), nowMs))
                continue;
            HalfInstance half{ info.absoluteFilePath(), 0 };
            for (const QString& game : kGameFolders) {
                const QDir saves(QDir(half.path).filePath(game + QStringLiteral("/saves")));
                for (const QString& world : saves.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                    if (QFileInfo::exists(saves.filePath(world + QStringLiteral("/level.dat"))))
                        half.worlds++;
                }
            }
            out.append(half);
        }
    }
    return out;
}

}  // namespace PortalSettings
