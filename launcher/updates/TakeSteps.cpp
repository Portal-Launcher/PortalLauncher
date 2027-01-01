// SPDX-License-Identifier: GPL-3.0-only
#include "TakeSteps.h"

#include <QDir>
#include <QFile>

#include "discover/DiscoverParse.h"
#include "modplatform/helpers/HashUtils.h"
#include "net/ContentCache.h"
#include "store/StoreFiles.h"

namespace Updates {

Discovery::InstallStep stepOf(const Build& build, const Have* instead, const QString& title, const QString& slug, const QString& folder)
{
    Discovery::InstallStep step;
    const bool flame = build.site == QLatin1String("curseforge");
    step.pack.provider = flame ? ModPlatform::ResourceProvider::FLAME : ModPlatform::ResourceProvider::MODRINTH;
    step.pack.addonId = Discovery::rawIdOfKey(build.key);
    step.pack.name = title;
    step.pack.slug = slug.isEmpty() ? Discovery::rawIdOfKey(build.key) : slug;
    step.version = flame ? Discovery::curseforgeVersion(build.raw).indexed : Discovery::modrinthVersion(build.raw).indexed;
    if (build.browserOnly())
        step.version.downloadUrl.clear();
    step.folder = folder;
    step.indexDir = QDir(folder).filePath(QStringLiteral(".index"));
    step.title = title;
    step.dependency = instead == nullptr;
    step.previousFile = instead ? instead->fileName : QString();
    return step;
}

QFileInfoList downloadsIn(const QString& folder)
{
    return folder.isEmpty() ? QFileInfoList() : QDir(folder).entryInfoList({ QStringLiteral("*.jar"), QStringLiteral("*.zip") }, QDir::Files | QDir::Readable, QDir::Time);
}

bool takeOver(const Discovery::InstallStep& step, const QFileInfoList& downloads, const QString& keep)
{
    const QString kind = step.version.hashType;
    const QString hash = step.version.hash;
    if (kind.isEmpty() || hash.isEmpty())
        return false;
    if (!ContentCache::find(kind, hash).isEmpty())
        return true;
    const QString mine = QDir(keep).filePath(step.version.fileName);
    const auto right = [&](const QString& path) { return Hashing::hash(path, Hashing::algorithmFromString(kind)).compare(hash, Qt::CaseInsensitive) == 0; };
    if (!QFileInfo(mine).isFile() || !right(mine)) {
        QFile::remove(mine);
        QString found;
        // "create-6.0.6.jar" may be "create-6.0.6 (1).jar" there. The start of the name spares reading everything.
        const QString start = QFileInfo(step.version.fileName).completeBaseName().left(4);
        for (const QFileInfo& file : downloads) {
            if (file.fileName().startsWith(start, Qt::CaseInsensitive) && right(file.filePath())) {
                found = file.filePath();
                break;
            }
        }
        if (found.isEmpty() || !QDir().mkpath(keep) || !StoreFiles::copyInto(found, mine))
            return false;
    }
    ContentCache::store(kind, hash, mine);
    return !ContentCache::find(kind, hash).isEmpty();
}

}  // namespace Updates
