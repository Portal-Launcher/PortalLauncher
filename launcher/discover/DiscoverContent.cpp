// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverContent.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>

#include "minecraft/World.h"
#include "modplatform/packwiz/Packwiz.h"

namespace Discovery {

namespace {

const QString kIndexSuffix = QStringLiteral(".pw.toml");

QString providerSource(ModPlatform::ResourceProvider provider)
{
    return provider == ModPlatform::ResourceProvider::FLAME ? QStringLiteral("curseforge") : QStringLiteral("modrinth");
}

bool wantedFile(const QString& type, const QFileInfo& info)
{
    const QString suffix = info.suffix().toLower();
    if (type == QLatin1String("mod"))
        return suffix == QLatin1String("jar") || suffix == QLatin1String("disabled") || suffix == QLatin1String("litemod");
    if (type == QLatin1String("shader"))
        return suffix == QLatin1String("zip") || info.isDir();
    return suffix == QLatin1String("zip") || suffix == QLatin1String("disabled");
}

}  // namespace

HashMemo::HashMemo(const QString& file) : m_file(file)
{
    QFile source(file);
    if (!source.open(QIODevice::ReadOnly))
        return;
    const QJsonObject object = QJsonDocument::fromJson(source.readAll()).object();
    for (auto it = object.begin(); it != object.end(); ++it)
        m_known.insert(it.key(), it.value().toString());
}

QString HashMemo::sha1(const QString& path)
{
    const QFileInfo info(path);
    if (!info.isFile())
        return {};
    const QString key = info.absoluteFilePath() + QLatin1Char('|') + QString::number(info.size()) + QLatin1Char('|') + QString::number(info.lastModified().toMSecsSinceEpoch());
    const auto known = m_known.constFind(key);
    if (known != m_known.constEnd())
        return known.value();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha1);
    if (!hash.addData(&file))
        return {};
    const QString hex = QString::fromLatin1(hash.result().toHex());
    m_known.insert(key, hex);
    m_dirty = true;
    return hex;
}

void HashMemo::save()
{
    if (!m_dirty)
        return;
    QJsonObject object;
    for (auto it = m_known.constBegin(); it != m_known.constEnd(); ++it)
        object.insert(it.key(), it.value());
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QFile target(m_file);
    if (target.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        target.write(QJsonDocument(object).toJson(QJsonDocument::Compact));
        m_dirty = false;
    }
}

Scan scanFolders(const QList<Folder>& folders)
{
    Scan scan;
    for (const Folder& folder : folders) {
        const QDir dir(folder.path);
        if (!dir.exists())
            continue;
        QSet<QString> covered;
        const QDir index(dir.filePath(QStringLiteral(".index")));
        if (index.exists()) {
            const QStringList entries = index.entryList({ QStringLiteral("*") + kIndexSuffix }, QDir::Files);
            for (const QString& entry : entries) {
                const Packwiz::V1::Mod mod = Packwiz::V1::getIndexForMod(index, entry.chopped(kIndexSuffix.size()));
                if (!mod.isValid() || mod.filename.isEmpty())
                    continue;
                // The index outlives the file when somebody deletes the jar by hand.
                const bool present = QFileInfo::exists(dir.filePath(mod.filename)) || QFileInfo::exists(dir.filePath(mod.filename + QStringLiteral(".disabled")));
                if (!present)
                    continue;
                covered.insert(mod.filename);
                Installed have;
                have.key = projectKey(providerSource(mod.provider), mod.projectId.toString());
                have.versionId = mod.fileId.toString();
                have.versionNumber = mod.versionNumber;
                have.fileName = mod.filename;
                have.hash = mod.hash;
                have.hashFormat = mod.hashFormat;
                have.type = folder.type;
                have.off = !QFileInfo::exists(dir.filePath(mod.filename));
                scan.set.add(have);
            }
        }
        const QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo& info : files) {
            if (info.fileName().startsWith(QLatin1Char('.')) || !wantedFile(folder.type, info))
                continue;
            QString name = info.fileName();
            if (name.endsWith(QLatin1String(".disabled")))
                name.chop(9);
            if (covered.contains(name) || !info.isFile())
                continue;
            scan.unknown.append({ folder.type, info.absoluteFilePath(), name, QString() });
        }
    }
    return scan;
}

void hashUnknown(Scan& scan, HashMemo& memo)
{
    for (UnknownFile& file : scan.unknown)
        file.sha1 = memo.sha1(file.path);
    memo.save();
}

QList<WorldPacks> readWorlds(const QString& saves)
{
    QList<QPair<QDateTime, WorldPacks>> found;
    for (const QFileInfo& entry : QDir(saves).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        World world(entry);
        if (entry.fileName().startsWith(QLatin1Char('.')) || !world.isValid())
            continue;
        world.loadMetadata();
        WorldPacks one;
        one.folder = entry.fileName();
        one.name = world.name().isEmpty() ? one.folder : world.name();
        one.set = scanFolders({ { QStringLiteral("datapack"), QDir(entry.absoluteFilePath()).filePath(QStringLiteral("datapacks")) } }).set;
        found.append({ world.lastPlayed().isValid() ? world.lastPlayed() : entry.lastModified(), one });
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    QList<WorldPacks> out;
    for (const auto& one : std::as_const(found))
        out.append(one.second);
    return out;
}

QString worldPacksDir(const QString& saves, const QString& world)
{
    if (saves.isEmpty() || world.isEmpty() || world.startsWith(QLatin1Char('.')) || QFileInfo(world).fileName() != world)
        return {};
    const QDir folder(QDir(saves).filePath(world));
    return folder.exists(QStringLiteral("level.dat")) ? folder.filePath(QStringLiteral("datapacks")) : QString();
}

}  // namespace Discovery
