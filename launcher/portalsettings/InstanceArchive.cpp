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
#include "archive/ArchiveReader.h"
#include "archive/ArchiveWriter.h"
#include "archive/Staging.h"
#include "archive/Unpack.h"
#include "modplatform/helpers/HashUtils.h"
#include "net/ContentCache.h"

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

// Where an archive of format 2 has the instance, and what it says about itself. The first cannot be an instance's folder:
// an older Portal that finds the zip without its description compares the two and leaves it alone.
const QString kInside = QStringLiteral("portal-instance.2");
const QString kInsideInfo = QStringLiteral("portal-archive.json");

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

struct Packing {
    QString root;
    QString zip;
    // The folder in the zip that everything goes into.
    QString top;
    // Left out, as paths within the instance.
    QSet<QString> without;
    // The first file in the zip, when there is one to put there.
    QByteArray info;
};

// Written under a temporary name and renamed when complete. `packed` gets the paths in the zip with the size of each.
bool pack(const Packing& job, const std::function<void(qint64, qint64)>& progress, const std::atomic_bool* cancel, QString* error,
          QHash<QString, qint64>* packed = nullptr)
{
    const QDir root(job.root);
    // The instance goes to the recycle bin once it is archived, and a link left out would be lost with it.
    if (const QStringList links = linksIn(job.root); !links.isEmpty()) {
        if (error)
            *error = QObject::tr("It has links to other folders in it (%1), which an archive cannot keep. Nothing was changed.")
                         .arg(links.mid(0, 3).join(QStringLiteral(", ")));
        return false;
    }

    qint64 total = 0;
    QList<QFileInfo> files;
    for (const QFileInfo& file : filesIn(job.root)) {
        // The lock file of an open world cannot be read, and the instance is not running anyway.
        if (file.fileName() == QLatin1String("session.lock") || job.without.contains(root.relativeFilePath(file.absoluteFilePath())))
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

    if (!FS::ensureFolderPathExists(QFileInfo(job.zip).absolutePath())) {
        if (error)
            *error = QObject::tr("Could not create the archive folder");
        return false;
    }
    const QString partPath = job.zip + QStringLiteral(".part");
    QFile::remove(partPath);
    FS::dropLeftParts(QFileInfo(job.zip).absolutePath());

    bool ok = true;
    {
        MMCZip::ArchiveWriter writer(partPath);
        if (!writer.open()) {
            if (error)
                *error = QObject::tr("Could not create %1").arg(partPath);
            return false;
        }
        if (!job.info.isEmpty()) {
            ok = writer.addFile(kInsideInfo, job.info).has_value();
            if (!ok && error)
                *error = QObject::tr("Could not add %1").arg(kInsideInfo);
            if (packed)
                packed->insert(kInsideInfo, job.info.size());
        }
        qint64 done = 0;
        for (const QFileInfo& info : files) {
            if (!ok)
                break;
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
            const QString inside = job.top + QLatin1Char('/') + relative;
            const qint64 size = sizeOf(info);
            if (!writer.addFile(info.absoluteFilePath(), inside)) {
                ok = false;
                if (error)
                    *error = QObject::tr("Could not add %1").arg(relative);
                break;
            }
            if (packed)
                packed->insert(inside, size);
            done += size;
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
    // Otherwise a power cut leaves the name of an archive with nothing behind it, and the instance is gone by then.
    if (!FS::flushToDisk(partPath)) {
        QFile::remove(partPath);
        if (error)
            *error = QObject::tr("Could not finish writing the archive");
        return false;
    }
    QFile::remove(job.zip);
    if (!QFile::rename(partPath, job.zip)) {
        QFile::remove(partPath);
        if (error)
            *error = QObject::tr("Could not move the finished archive into place");
        return false;
    }
    return true;
}

// Every byte of the zip once more, from its first file to its last: all that went in is in there, and each matches its sum.
Result<> readBack(const QString& zip, const QString& top, const QHash<QString, qint64>& packed, const std::function<void(qint64)>& read,
                  const std::atomic_bool* cancel)
{
    QHash<QString, qint64> left = packed;
    qint64 done = 0;
    MMCZip::ArchiveReader reader(zip);
    TRY(reader.readThrough([&](MMCZip::ArchiveReader::File* file) -> Result<> {
        const QString name = file->filename();
        qint64 size = 0;
        const auto whole = file->read([&](const char*, qint64 bytes, qint64) -> Result<> {
            if (cancel && cancel->load())
                return std::unexpected{ QObject::tr("Stopped") };
            size += bytes;
            done += bytes;
            if (read)
                read(done);
            return {};
        });
        if (!whole)
            return std::unexpected{ whole.error() };
        const auto at = left.constFind(name);
        // Portal's own notes in the instance's folder are written now and then, and may have grown in between.
        const bool own = name.startsWith(top + QLatin1Char('/')) && name.indexOf(QLatin1Char('/'), top.size() + 1) < 0;
        if (at == left.constEnd() || (*at != size && !own))
            return std::unexpected{ QObject::tr("The archive did not hold %1 as it was, so the instance was left as it is.").arg(name) };
        left.erase(at);
        return {};
    }))
    if (!left.isEmpty())
        return std::unexpected{ QObject::tr("The archive did not hold %1 as it was, so the instance was left as it is.").arg(left.constBegin().key()) };
    return {};
}

QString infoPath(const ArchiveInfo& info)
{
    if (!info.infoFile.isEmpty())
        return info.infoFile;
    return QFileInfo(info.zipPath).absolutePath() + QLatin1Char('/') + info.archiveId + QStringLiteral(".json");
}

QJsonObject describe(const ArchiveInfo& info)
{
    const QFileInfo zip(info.zipPath);
    const bool beside = SafeNames::sameFolder(zip.absolutePath(), QFileInfo(infoPath(info)).absolutePath());
    QJsonObject json{ { "archiveId", info.archiveId },
                      { "name", info.name },
                      { "iconKey", info.iconKey },
                      { "loader", info.loader },
                      { "mcVersion", info.mcVersion },
                      { "group", info.group },
                      { "folderName", info.folderName },
                      { "instancesDir", info.instancesDir },
                      { "zip", beside ? zip.fileName() : zip.absoluteFilePath() },
                      { "originalBytes", static_cast<double>(info.originalBytes) },
                      { "archivedAt", static_cast<double>(info.archivedAtMs) } };
    if (info.format < 2)
        return json;
    json.insert("format", info.format);
    json.insert("madeBy", info.madeBy);
    json.insert("instance", QJsonObject{ { "name", info.name }, { "folderName", info.folderName } });
    json.insert("elsewhere", toJson(info.elsewhere));
    // What an older Portal reads, see ArchiveInfo.
    json.insert("name", QObject::tr("%1 (only Portal %2 or newer can restore it)").arg(info.name, info.madeBy));
    json.insert("folderName", QString());
    return json;
}

ArchiveInfo fromDescription(const QJsonObject& json)
{
    ArchiveInfo info;
    info.archiveId = json.value("archiveId").toString();
    info.name = json.value("name").toString();
    info.iconKey = json.value("iconKey").toString();
    info.loader = json.value("loader").toString();
    info.mcVersion = json.value("mcVersion").toString();
    info.group = json.value("group").toString();
    info.folderName = json.value("folderName").toString();
    info.instancesDir = json.value("instancesDir").toString();
    info.originalBytes = static_cast<qint64>(json.value("originalBytes").toDouble());
    info.archivedAtMs = static_cast<qint64>(json.value("archivedAt").toDouble());
    info.format = std::max(1, json.value("format").toInt(1));
    info.madeBy = json.value("madeBy").toString();
    if (info.format == 2) {
        const QJsonObject instance = json.value("instance").toObject();
        info.name = instance.value("name").toString();
        info.folderName = instance.value("folderName").toString();
        info.elsewhere = filesFromJson(json.value("elsewhere").toArray());
    }
    return info;
}

// What a zip says about itself. It is the first file in it, so the rest is not read for it.
QJsonObject descriptionIn(const QString& zip)
{
    QJsonObject json;
    MMCZip::ArchiveReader reader(zip);
    (void)reader.parse([&json](MMCZip::ArchiveReader::File* file) -> Result<bool> {
        if (file->filename() == kInsideInfo) {
            if (const auto data = file->readAll())
                json = QJsonDocument::fromJson(*data).object();
        }
        return true;
    });
    return json;
}

}  // namespace

bool writeArchive(const QString& instanceRoot, const QString& zipPath, const std::function<void(qint64, qint64)>& progress,
                  const std::atomic_bool* cancel, QString* error)
{
    return pack({ instanceRoot, zipPath, QFileInfo(instanceRoot).fileName(), {}, {} }, progress, cancel, error);
}

bool packInstance(const QString& instanceRoot, ArchiveInfo& info, const std::function<void(double)>& progress,
                  const std::atomic_bool* cancel, QString* error)
{
    // It is some time since the sites were asked, and only what they were asked about can be had from them.
    info.elsewhere.removeIf([&instanceRoot](const ElsewhereFile& file) { return file.urls.isEmpty() || !unchanged(instanceRoot, file); });
    info.format = info.elsewhere.isEmpty() ? 1 : 2;

    Packing job;
    job.root = instanceRoot;
    job.zip = info.zipPath;
    job.top = info.format == 1 ? QFileInfo(instanceRoot).fileName() : kInside;
    qint64 left = 0;
    for (const ElsewhereFile& file : std::as_const(info.elsewhere)) {
        job.without.insert(file.path);
        left += file.size;
    }
    if (info.format > 1) {
        // The size of it all is not known yet; the description beside the zip has it.
        job.info = QJsonDocument(describe(info)).toJson(QJsonDocument::Indented);
    }

    // Reading back is quicker than packing.
    constexpr double Packed = 0.8;
    qint64 total = 0;
    QHash<QString, qint64> packed;
    if (!pack(
            job,
            [&](qint64 done, qint64 all) {
                total = all;
                if (progress && all > 0)
                    progress(Packed * static_cast<double>(done) / static_cast<double>(all));
            },
            cancel, error, &packed))
        return false;
    const auto whole = readBack(
        info.zipPath, job.top, packed,
        [&](qint64 done) {
            if (progress && total > 0)
                progress(Packed + (1 - Packed) * std::min(1.0, static_cast<double>(done) / static_cast<double>(total)));
        },
        cancel);
    if (!whole) {
        QFile::remove(info.zipPath);
        if (error)
            *error = whole.error();
        return false;
    }
    info.originalBytes = total + left;
    info.bytes = QFileInfo(info.zipPath).size();
    return true;
}

bool saveInfo(const ArchiveInfo& info, QString* error)
{
    QString why = KeptFile::save(infoPath(info), QJsonDocument(describe(info)).toJson(QJsonDocument::Indented));
    if (why.isEmpty() && !FS::flushToDisk(infoPath(info)))
        why = QObject::tr("The disk did not take it.");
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
        ArchiveInfo info = fromDescription(json);
        info.zipPath = dir.absoluteFilePath(json.value("zip").toString());
        info.infoFile = entry.absoluteFilePath();
        const QFileInfo zip(info.zipPath);
        if (info.archiveId.isEmpty())
            continue;
        if (!zip.isFile()) {
            // Where the folder of it is gone as well, that is a drive that is not connected. Else a description without its zip
            // is a leftover, not an archive.
            if (SafeNames::sameFolder(zip.absolutePath(), dir.absolutePath()) || QFileInfo(zip.absolutePath()).isDir())
                continue;
            info.away = true;
        }
        info.bytes = info.away ? 0 : zip.size();
        found.append(info);
        if (!info.away)
            described.insert(zip.fileName());
    }
    static const QRegularExpression dated(QStringLiteral("^(.+)-(\\d{8}-\\d{6})(-\\d+)?$"));
    for (const QFileInfo& zip : dir.entryInfoList({ QStringLiteral("*.zip") }, QDir::Files)) {
        if (described.contains(zip.fileName()))
            continue;
        const auto match = dated.match(zip.completeBaseName());
        if (!match.hasMatch())
            continue;
        if (const QJsonObject json = descriptionIn(zip.absoluteFilePath()); !json.isEmpty()) {
            ArchiveInfo info = fromDescription(json);
            info.archiveId = archiveIdFor(zip.completeBaseName());
            info.zipPath = zip.absoluteFilePath();
            info.bytes = zip.size();
            found.append(info);
            continue;
        }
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
    if (info.away)
        return { infoPath(info) };
    return { info.zipPath, infoPath(info) };
}

// ---- Restoring

ArchiveRestore::ArchiveRestore(ArchiveInfo info) : m_info(std::move(info)) {}

ArchiveRestore::~ArchiveRestore() = default;

void ArchiveRestore::drop()
{
    m_work.reset();
}

QString ArchiveRestore::placeOf(const ElsewhereFile& file) const
{
    return QDir(m_folder).filePath(file.path);
}

bool ArchiveRestore::unpack(QString* error, const std::function<bool(double)>& step)
{
    const auto refuse = [&](const QString& why) {
        m_work.reset();
        if (error)
            *error = why;
        return false;
    };
    if (m_info.format > NewestArchiveFormat)
        return refuse(QObject::tr("It was made by a newer Portal. Update Portal to restore it."));
    if (m_info.away)
        return refuse(QObject::tr("The drive the archive is on is not connected."));
    const QString target = FS::PathCombine(m_info.instancesDir, m_info.folderName);
    if (!SafeNames::isPlain(m_info.folderName))
        return refuse(QObject::tr("The archive does not say where the instance belongs"));
    // An earlier restore that was cut off goes first; it may be what is there.
    MMCZip::Staging::settle(m_info.instancesDir);
    if (QFileInfo::exists(target))
        return refuse(QObject::tr("A folder named %1 is already there").arg(m_info.folderName));
    if (!QDir(m_info.instancesDir).exists())
        return refuse(QObject::tr("The folder %1 is not there any more").arg(QDir::toNativeSeparators(m_info.instancesDir)));

    // Unpacked beside its place, so half an instance is never seen, and the archive stays until the whole of it is in.
    m_work = std::make_unique<MMCZip::Staging>(m_info.instancesDir);
    if (!m_work->isValid())
        return refuse(MMCZip::Staging::noFolder());
    MMCZip::UnpackJob job;
    job.archive = m_info.zipPath;
    job.source = ArchiveRules::Source::OwnBackup;
    if (step)
        job.step = [&step](qint64 done, qint64 total, const QString&) { return step(total > 0 ? static_cast<double>(done) / static_cast<double>(total) : 0); };
    if (const auto done = MMCZip::unpackInto(job, m_work->fresh()); !done)
        return refuse(done.error());
    // The archive is the only copy there is, and unpackInto() held every file of it against what the zip says it is.
    // m_info.originalBytes is what was counted before the packing: for the page to show, and no reason to keep an
    // instance from coming back.
    const QString top = m_info.format == 1 ? m_info.folderName : kInside;
    if (m_work->folderFor(top) != top)
        return refuse(QObject::tr("The instance is not in this archive. The archive was left as it is."));
    m_folder = QDir(m_work->fresh()).filePath(top);

    m_missing.clear();
    for (const ElsewhereFile& file : std::as_const(m_info.elsewhere)) {
        const QString place = placeOf(file);
        if (QFileInfo::exists(place))
            continue;
        const QString stored = ContentCache::find(QStringLiteral("sha1"), file.sha1);
        if (stored.isEmpty() || !ContentCache::deploy(stored, place, QStringLiteral("sha1"), file.sha1))
            m_missing.append(file);
    }
    return true;
}

bool ArchiveRestore::finish(QString* error)
{
    if (!m_work || m_folder.isEmpty())
        return false;
    QList<ElsewhereFile> missing;
    QSet<QString> named;
    for (ElsewhereFile file : std::as_const(m_missing)) {
        const QString place = placeOf(file);
        if (QFileInfo(place).isFile()) {
            if (Hashing::hash(place, Hashing::Algorithm::Sha1).compare(file.sha1, Qt::CaseInsensitive) == 0)
                continue;
            QFile::remove(place);
        }
        if (QFile index(QDir(m_folder).filePath(file.index)); !file.index.isEmpty() && index.open(QIODevice::ReadOnly))
            file.indexText = QString::fromUtf8(index.readAll());
        named.insert(file.path);
        missing.append(file);
    }
    // It may have been without some when it was archived.
    for (const ElsewhereFile& file : MissingFiles::read(m_folder)) {
        if (!named.contains(file.path))
            missing.append(file);
    }
    // An instance that nobody knows is short of something would be worse than one that stays packed a little longer.
    if (const QString why = MissingFiles::write(m_folder, missing); !why.isEmpty()) {
        if (error)
            *error = QObject::tr("Portal could not write down which files are missing: %1").arg(why);
        return false;
    }
    if (const auto done = m_work->swapFolder(QFileInfo(m_folder).fileName(), m_info.folderName); !done) {
        if (error)
            *error = done.error();
        return false;
    }
    m_missing = missing;
    m_work.reset();
    return true;
}

bool restoreArchive(const ArchiveInfo& info, QString* error)
{
    ArchiveRestore restore(info);
    return restore.unpack(error) && restore.finish(error);
}

}  // namespace PortalSettings
