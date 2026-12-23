#include "OverrideUtils.h"

#include <QDir>
#include <QDirListing>

#include "FileSystem.h"
#include "modplatform/packwiz/Packwiz.h"

namespace Override {

void createOverrides(const QString& name, const QString& parentFolder, const QString& overridePath)
{
    QString filePath(FS::PathCombine(parentFolder, name + ".txt"));
    if (QFile::exists(filePath)) {
        FS::deletePath(filePath);
    }

    FS::ensureFilePathExists(filePath);

    QFile file(filePath);
    if (!file.open(QFile::WriteOnly)) {
        qWarning() << "Failed to open file" << file.fileName() << "for writing:" << file.errorString();
        return;
    }

    const QDir overrides(overridePath);
    for (const auto& entry : QDirListing(overridePath, QDirListing::IteratorFlag::FilesOnly | QDirListing::IteratorFlag::ResolveSymlinks |
                                                           QDirListing::IteratorFlag::IncludeHidden | QDirListing::IteratorFlag::Recursive)) {
        // Absolute path with temp directory -> relative path
        file.write(overrides.relativeFilePath(entry.absoluteFilePath()).toUtf8());
        file.write("\n");
    }

    file.close();
}

QStringList readOverrides(const QString& name, const QString& parentFolder)
{
    QString filePath(FS::PathCombine(parentFolder, name + ".txt"));

    QFile file(filePath);
    if (!file.exists()) {
        return {};
    }

    QStringList previousOverrides;

    if (!file.open(QFile::ReadOnly)) {
        qWarning() << "Failed to open file" << file.fileName() << "for reading:" << file.errorString();
        return previousOverrides;
    }

    QString entry;
    do {
        entry = file.readLine();
        previousOverrides.append(entry.trimmed());
    } while (!entry.isEmpty());

    file.close();

    return previousOverrides;
}

QHash<QString, NotedFile> notedFiles(const QDir& game, const QStringList& folders, ModPlatform::ResourceProvider provider)
{
    QHash<QString, NotedFile> noted;
    for (const QString& folder : folders) {
        const QDir index(game.filePath(FS::PathCombine(folder, ".index")));
        for (const QString& note : index.entryList({ "*.pw.toml" }, QDir::Files)) {
            const auto mod = Packwiz::V1::getIndexForMod(index, note);
            if (!mod.isValid() || mod.provider != provider || mod.filename.isEmpty())
                continue;
            const QString file = mod.filename.endsWith(".disabled") ? mod.filename.chopped(9) : mod.filename;
            noted.insert(mod.projectId.toString(), NotedFile{ FS::PathCombine(folder, file), mod.packOrigin });
        }
    }
    return noted;
}

OldFile findOldFile(const QDir& game, const QStringList& places, const NotedFile& noted)
{
    const auto isOn = [&game](const QString& path) -> std::optional<bool> {
        if (game.exists(path))
            return true;
        if (game.exists(path + ".disabled"))
            return false;
        return {};
    };
    OldFile found;
    for (const QString& path : places) {
        found.on = isOn(path);
        if (found.on) {
            found.paths.append(path);
            break;
        }
    }
    if (!noted.path.isEmpty() && !found.paths.contains(noted.path)) {
        if (const auto on = isOn(noted.path)) {
            found.paths.append(noted.path);
            if (!found.on)
                found.on = on;
        }
    }
    return found;
}

}  // namespace Override
