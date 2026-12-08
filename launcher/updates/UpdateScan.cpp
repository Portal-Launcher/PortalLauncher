// SPDX-License-Identifier: GPL-3.0-only
#include "UpdateScan.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>

#include "modplatform/packwiz/Packwiz.h"

namespace Updates {

namespace {

const QString kIndexSuffix = QStringLiteral(".pw.toml");

bool contentFile(const QString& type, const QFileInfo& info)
{
    const QString suffix = info.suffix().toLower();
    if (type == QLatin1String("mod"))
        return suffix == QLatin1String("jar") || suffix == QLatin1String("disabled") || suffix == QLatin1String("litemod");
    return suffix == QLatin1String("zip") || suffix == QLatin1String("disabled");
}

}  // namespace

Scanned scanPlaces(const QList<Place>& places)
{
    Scanned out;
    for (const Place& place : places) {
        const QDir dir(place.path);
        if (!dir.exists())
            continue;
        QSet<QString> covered;
        const QDir index(dir.filePath(QStringLiteral(".index")));
        for (const QString& entry : index.entryList({ QStringLiteral("*") + kIndexSuffix }, QDir::Files)) {
            const Packwiz::V1::Mod mod = Packwiz::V1::getIndexForMod(index, entry.chopped(kIndexSuffix.size()));
            if (!mod.isValid() || mod.filename.isEmpty())
                continue;
            const bool on = QFileInfo::exists(dir.filePath(mod.filename));
            const bool off = QFileInfo::exists(dir.filePath(mod.filename + QStringLiteral(".disabled")));
            // The entry outlives the file when somebody deletes the jar by hand.
            if (!on && !off)
                continue;
            covered.insert(mod.filename);
            Have have;
            const QString site = mod.provider == ModPlatform::ResourceProvider::FLAME ? QStringLiteral("curseforge") : QStringLiteral("modrinth");
            have.key = Discovery::projectKey(site, mod.project_id.toString());
            have.versionId = mod.file_id.toString();
            have.versionNumber = mod.version_number;
            have.fileName = mod.filename;
            have.hash = mod.hash;
            have.hashFormat = mod.hash_format;
            have.type = place.type;
            have.title = mod.name;
            have.slug = mod.slug;
            have.origin = mod.packOrigin;
            have.disabled = !on;
            if (!have.key.isEmpty() && !Discovery::rawIdOfKey(have.key).isEmpty())
                out.haves.append(have);
        }
        for (const QFileInfo& info : dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
            if (info.fileName().startsWith(QLatin1Char('.')) || !contentFile(place.type, info))
                continue;
            QString name = info.fileName();
            if (name.endsWith(QLatin1String(".disabled")))
                name.chop(9);
            if (!covered.contains(name))
                out.untracked++;
        }
    }
    return out;
}

}  // namespace Updates
