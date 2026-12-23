// SPDX-License-Identifier: GPL-3.0-only
#include "PackFolder.h"

#include <QDir>
#include <QDirListing>
#include <QFileInfo>

#include "FileSystem.h"
#include "icons/IconUtils.h"

namespace PackFolder {

QStringList modrinthParts()
{
    return { QStringLiteral("modrinth.index.json"), QStringLiteral("overrides"), QStringLiteral("client-overrides") };
}

QStringList flameParts(const QString& overrides)
{
    QStringList parts{ QStringLiteral("manifest.json"), QStringLiteral("modlist.html") };
    const QString files = QDir::cleanPath(overrides).split(QLatin1Char('/'), Qt::SkipEmptyParts).join(QLatin1Char('/'));
    if (!files.isEmpty())
        parts.append(files);
    return parts;
}

QStringList technicParts()
{
    return { QStringLiteral("minecraft") };
}

bool keepOnly(const QString& folder, const QStringList& parts, QStringList* leftOut)
{
    const QDir dir(folder);
    const QStringList names = dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    // Another spelling is the same file only where the disk says so.
    const auto isCalled = [&](const QString& name, const QString& part) {
        return name == part || (name.compare(part, Qt::CaseInsensitive) == 0 && !names.contains(part) && dir.exists(part));
    };

    bool ok = true;
    for (const QString& name : names) {
        bool whole = false;
        QStringList within;
        for (const QString& part : parts) {
            if (!isCalled(name, part.section(QLatin1Char('/'), 0, 0)))
                continue;
            if (const QString rest = part.section(QLatin1Char('/'), 1); rest.isEmpty())
                whole = true;
            else
                within.append(rest);
        }
        const QFileInfo entry(dir.filePath(name));
        if (whole || (entry.isFile() && IconUtils::isIconSuffix(entry.suffix())))
            continue;
        if (!within.isEmpty() && entry.isDir()) {
            ok = keepOnly(entry.absoluteFilePath(), within, leftOut) && ok;
            continue;
        }
        if (leftOut)
            leftOut->append(name);
        ok = FS::deletePath(entry.absoluteFilePath()) && ok;
    }
    return ok;
}

QStringList filesThatRun(const QString& gameFolder)
{
    const QDir game(gameFolder);
    QStringList files;
    for (const char* folder : { "mods", "coremods", "jarmods" }) {
        const QString path = game.absoluteFilePath(QLatin1String(folder));
        if (!QDir(path).exists())
            continue;
        for (const auto& entry : QDirListing(path, QDirListing::IteratorFlag::FilesOnly | QDirListing::IteratorFlag::ResolveSymlinks |
                                                       QDirListing::IteratorFlag::FollowDirSymlinks | QDirListing::IteratorFlag::Recursive))
            files.append(game.relativeFilePath(entry.absoluteFilePath()));
    }
    return files;
}

}  // namespace PackFolder
