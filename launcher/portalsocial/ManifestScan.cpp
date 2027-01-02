// SPDX-License-Identifier: GPL-3.0-only
#include "ManifestScan.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include "PrivateServers.h"
#include "minecraft/ServersDat.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"

namespace PortalSocial {

namespace {

struct FolderType {
    const char* folder;
    const char* type;
    const char* extension;
};
// The same four the push reads, in the same order.
const FolderType kFolders[] = {
    { "mods", "mod", ".jar" },
    { "resourcepacks", "resourcepack", ".zip" },
    { "shaderpacks", "shader", ".zip" },
    { "datapacks", "datapack", ".zip" },
};

// What a push counts as a config file.
const QStringList kConfigExtensions = { "json", "json5", "jsonc", "yml", "yaml", "css", "toml", "txt", "ini", "cfg", "conf", "properties", "xml", "nbt" };

QString sha1Of(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha1);
    if (!hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex());
}

QString stem(const QString& fileName)
{
    return QFileInfo(fileName).completeBaseName();
}

}  // namespace

ScanResult scanGameRoot(const QString& gameRoot, const std::atomic_bool* abort)
{
    ScanResult result;
    const auto stop = [&] { return abort && abort->load(); };

    for (const FolderType& folder : kFolders) {
        const QDir dir(QDir(gameRoot).filePath(QString::fromLatin1(folder.folder)));
        if (!dir.exists())
            continue;
        for (const QFileInfo& info : dir.entryInfoList(QDir::Files, QDir::Name)) {
            if (stop()) {
                result.aborted = true;
                return result;
            }
            const QString name = info.fileName();
            if (name == QLatin1String(ModrinthShared::SHARE_META_FILE_NAME))
                continue;
            ScannedFile file;
            file.fileName = name;
            file.rel = QString::fromLatin1(folder.folder) + QLatin1Char('/') + name;
            file.type = QString::fromLatin1(folder.type);
            file.size = info.size();
            if (name.endsWith(QLatin1String(".disabled"), Qt::CaseInsensitive)) {
                file.disabled = true;
            } else {
                if (!name.endsWith(QString::fromLatin1(folder.extension), Qt::CaseInsensitive))
                    continue;
                file.sha1 = sha1Of(info.absoluteFilePath());
                if (file.sha1.isEmpty())
                    continue;
            }
            result.files.append(file);
        }
    }

    const QString configRoot = QDir(gameRoot).filePath(QStringLiteral("config"));
    if (QDir(configRoot).exists()) {
        QDirIterator it(configRoot, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext() && result.configFiles < 4096) {
            if (stop()) {
                result.aborted = true;
                return result;
            }
            it.next();
            const QFileInfo info = it.fileInfo();
            if (!kConfigExtensions.contains(info.suffix().toLower()) || info.size() > 16 * 1024 * 1024)
                continue;
            result.configFiles++;
            result.configBytes += info.size();
        }
    }

    result.servers = static_cast<int>(PrivateServers::without(ServersDat::read(QDir(gameRoot).filePath(QStringLiteral("servers.dat")))).size());
    return result;
}

QStringList hashesOf(const ScanResult& scan)
{
    QStringList out;
    QSet<QString> seen;
    for (const ScannedFile& file : scan.files) {
        if (!file.disabled && !file.sha1.isEmpty() && !seen.contains(file.sha1)) {
            seen.insert(file.sha1);
            out.append(file.sha1);
        }
    }
    return out;
}

QStringList versionIdsIn(const QHash<QString, QString>& versionBySha1)
{
    QStringList out;
    QSet<QString> seen;
    for (const QString& id : versionBySha1) {
        if (!seen.contains(id)) {
            seen.insert(id);
            out.append(id);
        }
    }
    return out;
}

QStringList projectIdsIn(const QHash<QString, VersionFacts>& facts)
{
    QStringList out;
    QSet<QString> seen;
    for (const VersionFacts& version : facts) {
        if (!version.projectId.isEmpty() && !seen.contains(version.projectId)) {
            seen.insert(version.projectId);
            out.append(version.projectId);
        }
    }
    return out;
}

QList<ManifestRow> buildManifestRows(const ScanResult& scan, const Classification& known)
{
    QList<ManifestRow> rows;
    int next = 0;
    for (const ScannedFile& file : scan.files) {
        ManifestRow row;
        row.itemId = QStringLiteral("f%1").arg(next++);
        row.fileName = file.fileName;
        row.rel = file.rel;
        row.sha1 = file.sha1;
        row.size = static_cast<double>(file.size);
        row.fileSize = row.size;
        row.kind = file.type == QLatin1String("mod") ? QStringLiteral("mod") : file.type == QLatin1String("resourcepack") ? QStringLiteral("resourcepack") : QStringLiteral("files");
        if (file.disabled) {
            row.source = QStringLiteral("disabled");
            // "foo.jar.disabled" is the mod called foo.
            row.name = stem(file.fileName.left(file.fileName.size() - 9));
            row.reason = QCoreApplication::translate("PortalSocial", "Disabled in this instance, so it is left out.");
            rows.append(row);
            continue;
        }
        const QString versionId = known.versionBySha1.value(file.sha1);
        if (!versionId.isEmpty()) {
            const VersionFacts facts = known.facts.value(versionId);
            row.source = QStringLiteral("modrinth");
            row.versionId = versionId;
            row.projectId = facts.projectId;
            row.name = known.titles.value(facts.projectId);
            if (row.name.isEmpty())
                row.name = facts.title.isEmpty() ? stem(file.fileName) : facts.title;
            row.version = facts.number;
            // Friends fetch it themselves, so it adds nothing to the upload.
            row.size = 0;
        } else {
            row.source = QStringLiteral("upload");
            row.name = stem(file.fileName);
            if (file.type == QLatin1String("shader"))
                row.version = QCoreApplication::translate("PortalSocial", "Shader pack");
            else if (file.type == QLatin1String("datapack"))
                row.version = QCoreApplication::translate("PortalSocial", "Data pack");
        }
        rows.append(row);
    }
    return rows;
}

QString optionalKeyOf(const ManifestRow& row)
{
    if (row.source == QLatin1String("modrinth") && !row.projectId.isEmpty())
        return row.projectId;
    return row.fileName;
}

void markLeftOut(QList<ManifestRow>& rows, const QStringList& keys)
{
    for (ManifestRow& row : rows) {
        row.leftOut = row.kind == QLatin1String("mod") && row.source != QLatin1String("disabled") &&
                      (keys.contains(row.fileName) || (!row.projectId.isEmpty() && keys.contains(row.projectId)));
    }
}

}  // namespace PortalSocial
