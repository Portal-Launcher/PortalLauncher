// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceArchive.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "FileSystem.h"
#include "KeptFile.h"
#include "Result.h"
#include "SafeNames.h"
#include "archive/ArchiveWriter.h"
#include "archive/Staging.h"
#include "archive/Unpack.h"

namespace PortalSettings {

QString archiveFolder(const QString& dataRoot)
{
    return FS::PathCombine(dataRoot, QStringLiteral("archives"));
}

QString archiveIdFor(const QString& instanceId)
{
    return QStringLiteral("ar-") + instanceId;
}

QString zipPathFor(const QString& folder, const QString& archiveId)
{
    const QString base = archiveId.startsWith(QLatin1String("ar-")) ? archiveId.mid(3) : archiveId;
    return FS::PathCombine(folder, base + QStringLiteral(".zip"));
}

QString newArchiveId(const QString& folder, const QString& instanceId, const QDateTime& when)
{
    const QString stamped = archiveIdFor(instanceId) + QLatin1Char('-') + when.toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString id = stamped;
    const QDir dir(folder);
    for (int n = 2; dir.exists(id + QStringLiteral(".json")) || QFileInfo::exists(zipPathFor(folder, id)); n++)
        id = stamped + QLatin1Char('-') + QString::number(n);
    return id;
}

bool isArchiveOf(const QString& archiveId, const QString& instanceArchiveId)
{
    const QRegularExpression dated(QStringLiteral("^") + QRegularExpression::escape(instanceArchiveId) +
                                   QStringLiteral("-\\d{8}-\\d{6}(-\\d+)?$"));
    return dated.match(archiveId).hasMatch();
}

QStringList linksIn(const QString& instanceRoot)
{
    QStringList links;
    const QDir root(instanceRoot);
    QStringList pending{ instanceRoot };
    while (!pending.isEmpty()) {
        const QDir dir(pending.takeLast());
        for (const QFileInfo& entry : dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
            // A .lnk shortcut is an ordinary file that zips fine; these are not.
            if (entry.isSymbolicLink() || entry.isJunction()) {
                links.append(root.relativeFilePath(entry.absoluteFilePath()));
            } else if (entry.isDir()) {
                pending.append(entry.absoluteFilePath());
            }
        }
    }
    links.sort();
    return links;
}

namespace {

// Everything there is: shortcuts and system files are the person's as well, and the folder goes once it is archived.
QList<QFileInfo> filesIn(const QString& root)
{
    QList<QFileInfo> files;
    QStringList pending{ root };
    while (!pending.isEmpty()) {
        for (const QFileInfo& entry :
             QDir(pending.takeLast()).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
            // Asked first: Qt answers for what a shortcut (.lnk) opens, and one that opens a folder is a file all the same.
            if (entry.isShortcut()) {
                files.append(entry);
            } else if (entry.isDir()) {
                if (!entry.isSymbolicLink() && !entry.isJunction())
                    pending.append(entry.absoluteFilePath());
            } else if (entry.isFile()) {
                files.append(entry);
            }
        }
    }
    return files;
}

// As it is now, and of the file itself, never of what a shortcut opens.
qint64 sizeOf(const QFileInfo& file)
{
    const QString path = file.absoluteFilePath();
    if (!file.isShortcut())
        return QFileInfo(path).size();
    std::error_code error;
    const auto size = std::filesystem::file_size(std::filesystem::path(FS::pathForSystem(path).toStdU16String()), error);
    return error ? 0 : static_cast<qint64>(size);
}

}  // namespace

bool writeArchive(const QString& instanceRoot, const QString& zipPath, const std::function<void(qint64, qint64)>& progress,
                  const std::atomic_bool* cancel, QString* error)
{
    const QDir root(instanceRoot);
    const QString folderName = QFileInfo(instanceRoot).fileName();

    // The instance goes to the recycle bin once it is archived, and a link left out would be lost with it.
    if (const QStringList links = linksIn(instanceRoot); !links.isEmpty()) {
        if (error)
            *error = QObject::tr("It has links to other folders in it (%1), which an archive cannot keep. Nothing was changed.")
                         .arg(links.mid(0, 3).join(QStringLiteral(", ")));
        return false;
    }

    qint64 total = 0;
    QList<QFileInfo> files;
    for (const QFileInfo& file : filesIn(instanceRoot)) {
        // The lock file of an open world cannot be read, and the instance is not running anyway.
        if (file.fileName() == QLatin1String("session.lock"))
            continue;
        files.append(file);
        total += sizeOf(file);
    }
    // Every instance has this one. Without it the folder could not be read, as when its drive is gone.
    if (std::ranges::none_of(files, [&root](const QFileInfo& file) {
            return root.relativeFilePath(file.absoluteFilePath()) == QLatin1String("instance.cfg");
        })) {
        if (error)
            *error = QObject::tr("The folder of the instance could not be read. Is its drive connected?");
        return false;
    }

    if (!FS::ensureFolderPathExists(QFileInfo(zipPath).absolutePath())) {
        if (error)
            *error = QObject::tr("Could not create the archive folder");
        return false;
    }
    const QString partPath = zipPath + QStringLiteral(".part");
    QFile::remove(partPath);
    FS::dropLeftParts(QFileInfo(zipPath).absolutePath());

    bool ok = true;
    {
        MMCZip::ArchiveWriter writer(partPath);
        if (!writer.open()) {
            if (error)
                *error = QObject::tr("Could not create %1").arg(partPath);
            return false;
        }
        qint64 done = 0;
        for (const QFileInfo& info : files) {
            if (cancel && cancel->load()) {
                ok = false;
                if (error)
                    *error = QObject::tr("Stopped");
                break;
            }
            const QString relative = root.relativeFilePath(info.absoluteFilePath());
            // Settings are saved whenever they are changed, through a file beside theirs that is gone again a moment later.
            // Nothing else may be missing: it could be a drive that was pulled out, and half an instance is no archive.
            if (relative.startsWith(QLatin1String("instance.cfg.")) && !relative.contains(QLatin1Char('/')) &&
                !QFileInfo::exists(info.absoluteFilePath()))
                continue;
            const QString inside = folderName + QLatin1Char('/') + relative;
            if (!writer.addFile(info.absoluteFilePath(), inside)) {
                ok = false;
                if (error)
                    *error = QObject::tr("Could not add %1").arg(relative);
                break;
            }
            done += sizeOf(info);
            if (progress)
                progress(done, total);
        }
        if (!writer.close() && ok) {
            ok = false;
            if (error)
                *error = QObject::tr("Could not finish writing the archive");
        }
    }
    if (!ok) {
        QFile::remove(partPath);
        return false;
    }
    QFile::remove(zipPath);
    if (!QFile::rename(partPath, zipPath)) {
        QFile::remove(partPath);
        if (error)
            *error = QObject::tr("Could not move the finished archive into place");
        return false;
    }
    return true;
}

namespace {

QString infoPath(const ArchiveInfo& info)
{
    return QFileInfo(info.zipPath).absolutePath() + QLatin1Char('/') + info.archiveId + QStringLiteral(".json");
}

}  // namespace

bool saveInfo(const ArchiveInfo& info, QString* error)
{
    const QJsonObject json{ { "archiveId", info.archiveId },
                            { "name", info.name },
                            { "iconKey", info.iconKey },
                            { "loader", info.loader },
                            { "mcVersion", info.mcVersion },
                            { "group", info.group },
                            { "folderName", info.folderName },
                            { "instancesDir", info.instancesDir },
                            { "zip", QFileInfo(info.zipPath).fileName() },
                            { "originalBytes", static_cast<double>(info.originalBytes) },
                            { "archivedAt", static_cast<double>(info.archivedAtMs) } };
    const QString why = KeptFile::save(infoPath(info), QJsonDocument(json).toJson(QJsonDocument::Indented));
    if (why.isEmpty())
        return true;
    if (error)
        *error = QObject::tr("Could not write %1: %2").arg(QDir::toNativeSeparators(infoPath(info)), why);
    return false;
}

QList<ArchiveInfo> listArchives(const QString& folder, const QString& instancesDir)
{
    QList<ArchiveInfo> found;
    QSet<QString> described;
    const QDir dir(folder);
    for (const QFileInfo& entry : dir.entryInfoList({ QStringLiteral("*.json") }, QDir::Files)) {
        QFile file(entry.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
        ArchiveInfo info;
        info.archiveId = json.value("archiveId").toString();
        info.zipPath = dir.absoluteFilePath(json.value("zip").toString());
        const QFileInfo zip(info.zipPath);
        // A description without its zip is a leftover, not an archive.
        if (info.archiveId.isEmpty() || !zip.isFile())
            continue;
        info.name = json.value("name").toString();
        info.iconKey = json.value("iconKey").toString();
        info.loader = json.value("loader").toString();
        info.mcVersion = json.value("mcVersion").toString();
        info.group = json.value("group").toString();
        info.folderName = json.value("folderName").toString();
        info.instancesDir = json.value("instancesDir").toString();
        info.originalBytes = static_cast<qint64>(json.value("originalBytes").toDouble());
        info.archivedAtMs = static_cast<qint64>(json.value("archivedAt").toDouble());
        info.bytes = zip.size();
        found.append(info);
        described.insert(zip.fileName());
    }
    static const QRegularExpression dated(QStringLiteral("^(.+)-(\\d{8}-\\d{6})(-\\d+)?$"));
    for (const QFileInfo& zip : dir.entryInfoList({ QStringLiteral("*.zip") }, QDir::Files)) {
        if (described.contains(zip.fileName()))
            continue;
        const auto match = dated.match(zip.completeBaseName());
        if (!match.hasMatch())
            continue;
        ArchiveInfo info;
        info.archiveId = archiveIdFor(zip.completeBaseName());
        info.name = match.captured(1);
        info.folderName = info.name;
        info.instancesDir = instancesDir;
        info.zipPath = zip.absoluteFilePath();
        info.bytes = zip.size();
        const QDateTime when = QDateTime::fromString(match.captured(2), QStringLiteral("yyyyMMdd-HHmmss"));
        info.archivedAtMs = (when.isValid() ? when : zip.lastModified()).toMSecsSinceEpoch();
        found.append(info);
    }
    std::sort(found.begin(), found.end(), [](const ArchiveInfo& a, const ArchiveInfo& b) { return a.archivedAtMs > b.archivedAtMs; });
    return found;
}

QStringList filesOfArchive(const ArchiveInfo& info)
{
    return { info.zipPath, infoPath(info) };
}

bool restoreArchive(const ArchiveInfo& info, QString* error)
{
    const QString target = FS::PathCombine(info.instancesDir, info.folderName);
    if (!SafeNames::isPlain(info.folderName)) {
        if (error)
            *error = QObject::tr("The archive does not say where the instance belongs");
        return false;
    }
    // An earlier restore that was cut off goes first; it may be what is there.
    MMCZip::Staging::settle(info.instancesDir);
    if (QFileInfo::exists(target)) {
        if (error)
            *error = QObject::tr("A folder named %1 is already there").arg(info.folderName);
        return false;
    }
    if (!QDir(info.instancesDir).exists()) {
        if (error)
            *error = QObject::tr("The folder %1 is not there any more").arg(QDir::toNativeSeparators(info.instancesDir));
        return false;
    }
    // Unpacked beside its place, so half an instance is never seen, and the archive stays until the whole of it is in.
    auto unpackArchive = [&]() -> Result<> {
        MMCZip::Staging work(info.instancesDir);
        if (!work.isValid())
            return std::unexpected{ MMCZip::Staging::noFolder() };
        MMCZip::UnpackJob job;
        job.archive = info.zipPath;
        job.source = ArchiveRules::Source::OwnBackup;
        TRY(MMCZip::unpackInto(job, work.fresh()))
        if (work.folderFor(info.folderName) != info.folderName)
            return std::unexpected{ QObject::tr("The instance is not in this archive. The archive was left as it is.") };
        // The archive is the only copy there is, and unpackInto() held every file of it against what the zip says it is.
        // info.originalBytes is what was counted before the packing: for the page to show, and no reason to keep an
        // instance from coming back.
        return work.swapFolder(info.folderName, info.folderName);
    };
    if (const auto done = unpackArchive(); !done) {
        if (error)
            *error = done.error();
        return false;
    }
    return true;
}

}  // namespace PortalSettings
