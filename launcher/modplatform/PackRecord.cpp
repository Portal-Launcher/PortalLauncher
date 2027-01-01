// SPDX-License-Identifier: GPL-3.0-only
#include "PackRecord.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>

#include "FileSystem.h"
#include "archive/ArchiveReader.h"
#include "minecraft/PlayersFiles.h"

namespace PackRecord {

namespace {

bool flame(const QString& type)
{
    return type == QLatin1String("flame");
}

// A pack from GitHub is in the format of one of the two sites, and the list it brought says which.
QString formatOf(const QString& root, const QString& type)
{
    if (type != QLatin1String("github"))
        return type;
    return QFileInfo::exists(FS::PathCombine(root, QStringLiteral("flame"), QStringLiteral("manifest.json"))) ? QStringLiteral("flame") : QStringLiteral("modrinth");
}

QString folderOf(const QString& root, const QString& type)
{
    return FS::PathCombine(root, flame(type) ? QStringLiteral("flame") : QStringLiteral("mrpack"));
}

QString indexName(const QString& type)
{
    return flame(type) ? QStringLiteral("manifest.json") : QStringLiteral("modrinth.index.json");
}

// Says that the list beside it has only the mods on it.
QString halfMark(const QString& folder)
{
    return FS::PathCombine(folder, "half");
}

QJsonObject readIndex(const QByteArray& bytes, const QString& type)
{
    const QJsonObject index = QJsonDocument::fromJson(bytes).object();
    const bool good = flame(type) ? index.value(QStringLiteral("manifestType")).toString() == QLatin1String("minecraftModpack")
                                  : index.value(QStringLiteral("files")).isArray();
    return good ? index : QJsonObject();
}

}  // namespace

bool keeps(const QString& type)
{
    return flame(type) || type == QLatin1String("modrinth") || type == QLatin1String("github");
}

QString folder(const QString& instanceRoot, const QString& type)
{
    return folderOf(instanceRoot, formatOf(instanceRoot, type));
}

bool whole(const QString& instanceRoot, const QString& kind)
{
    if (!keeps(kind))
        return true;
    const QString type = formatOf(instanceRoot, kind);
    const QString folder = folderOf(instanceRoot, type);
    return QFileInfo(FS::PathCombine(folder, indexName(type))).isFile() && !QFileInfo::exists(halfMark(folder));
}

bool takeManifest(const QString& manifestFile, const QString& instanceRoot)
{
    const QString type = QStringLiteral("flame");
    QFile file(manifestFile);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray bytes = file.readAll();
    if (readIndex(bytes, type).isEmpty())
        return false;
    const QString folder = folderOf(instanceRoot, type);
    // The mark first: half a list is never taken for a whole one.
    return FS::write(halfMark(folder), QByteArray()) && FS::write(FS::PathCombine(folder, indexName(type)), bytes);
}

bool takeArchive(const QString& archive, const QString& instanceRoot, const QString& kind)
{
    if (!keeps(kind))
        return false;
    MMCZip::ArchiveReader reader(archive);
    if (!reader.collectFiles())
        return false;
    // With no list in the instance, the file itself says what it is.
    const QString type = kind != QLatin1String("github")                          ? kind
                         : reader.getFiles().contains(indexName(QStringLiteral("modrinth"))) ? QStringLiteral("modrinth")
                                                                                             : QStringLiteral("flame");
    const auto bytes = reader.readFile(indexName(type));
    if (!bytes)
        return false;
    const QJsonObject index = readIndex(*bytes, type);
    if (index.isEmpty())
        return false;

    // Where the pack's other files are inside it, and the name of the list an update looks for them in.
    QList<std::pair<QString, QString>> places;
    if (flame(type))
        places = { { index.value(QStringLiteral("overrides")).toString(QStringLiteral("overrides")), QStringLiteral("overrides.txt") } };
    else
        places = { { QStringLiteral("overrides"), QStringLiteral("overrides.txt") }, { QStringLiteral("client-overrides"), QStringLiteral("client-overrides.txt") } };

    const QString folder = folderOf(instanceRoot, type);
    for (const auto& [place, list] : std::as_const(places)) {
        const QString inside = place + QLatin1Char('/');
        QByteArray lines;
        for (const QString& name : reader.getFiles()) {
            if (place.isEmpty() || !name.startsWith(inside) || name.endsWith(QLatin1Char('/')))
                continue;
            lines += name.mid(inside.size()).toUtf8() + '\n';
        }
        if (!lines.isEmpty() && !FS::write(FS::PathCombine(folder, list), lines))
            return false;
    }

    // The settings among them as the pack brought them, so that the ones the player changed are told from the rest. Those
    // for the game alone are put in after the common ones, over a file of the same name.
    QHash<QString, QByteArray> common;
    QHash<QString, QByteArray> own;
    const auto read = reader.parse([&](MMCZip::ArchiveReader::File* file) -> Result<> {
        const QString name = file->filename();
        for (int i = 0; i < places.size(); i++) {
            const QString inside = places.at(i).first + QLatin1Char('/');
            const QString path = name.mid(inside.size());
            if (places.at(i).first.isEmpty() || !name.startsWith(inside) || !file->isFile() || !PlayersFiles::counts(path, 0))
                continue;
            const auto contents = file->readAll();
            if (contents)
                (i == 0 ? common : own).insert(path, *contents);
            return {};
        }
        return file->skip();
    });
    if (read) {
        common.insert(own);
        PlayersFiles::recordLate(instanceRoot, common);
    }

    if (!FS::write(FS::PathCombine(folder, indexName(type)), *bytes))
        return false;
    QFile::remove(halfMark(folder));
    return true;
}

void settled(const QString& instanceRoot, const QString& type)
{
    if (keeps(type))
        QFile::remove(halfMark(folder(instanceRoot, type)));
}

}  // namespace PackRecord
