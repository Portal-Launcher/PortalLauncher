#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <optional>

#include "modplatform/ModIndex.h"

class QDir;

namespace Override {

/** This creates a file in `parent_folder` that holds information about which
 *  overrides are in `override_path`.
 *
 *  If there's already an existing such file, it will be ovewritten.
 */
void createOverrides(const QString& name, const QString& parentFolder, const QString& overridePath);

/** This reads an existing overrides archive, returning a list of overrides.
 *
 *  If there's no such file in `parent_folder`, it will return an empty list.
 */
QStringList readOverrides(const QString& name, const QString& parentFolder);

/** The file of a project as the notes in ".index" name it, by its path in the game. */
struct NotedFile {
    QString path;
    // Portal's own word for how it got there: "pack", "added" or nothing.
    QString origin;
};

/** What the notes beside the files in these folders of the game say, by project. */
QHash<QString, NotedFile> notedFiles(const QDir& game, const QStringList& folders, ModPlatform::ResourceProvider provider);

/** What stands in the game for one file of the old version of a pack, and has to go when the new version comes. */
struct OldFile {
    QStringList paths;
    // Whether the player has it switched on; nothing when it is not there any more.
    std::optional<bool> on;
};

/** `places` are the paths the pack can have put the file at, without ".disabled". `noted` is what the notes say about its
 *  project: another version of it that the player put in its place goes too, or the game would have the mod twice.
 */
OldFile findOldFile(const QDir& game, const QStringList& places, const NotedFile& noted);

}  // namespace Override
