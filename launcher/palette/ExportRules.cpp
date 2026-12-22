// SPDX-License-Identifier: GPL-3.0-only
#include "ExportRules.h"

#include <QStringList>

#include "FileSystem.h"

namespace Portal::Export {

namespace {

bool under(const QString& path, const QString& folder)
{
    return path == folder || path.startsWith(folder + QLatin1Char('/'));
}

}  // namespace

bool staysHere(const QString& path)
{
    // This install's link to a shared pack: a copy that carried it would claim the same share. Then a search for a
    // broken mod and an update that are not finished: both are about the files here. Then what was set beside the settings,
    // or left of them: a zip gets settings made for it, and never these, which can hold the player's own.
    return path.startsWith(QLatin1String("instance.cfg.")) || path == QLatin1String("shared-instance.json") ||
           path == QLatin1String(".portal-hunt.json") || under(path, QStringLiteral(".portal-swap"))
           // Worlds kept going with friends: who may have a copy is up to their owner, not to whoever makes a zip.
           || under(path, QStringLiteral("shared-worlds"))
           // Which test version of a friend's pack this is.
           || path == QLatin1String("portal-test.json")
           // What a friend's help changed here.
           || path == QLatin1String("portal-help-undo.json")
           // How the game ran on this PC.
           || path == QLatin1String("portal-runs.json") || path == QLatin1String("portal-frames.txt");
}

bool excluded(const QString& path, const QString& game, const Rules& rules)
{
    const QString name = path.section(QLatin1Char('/'), -1);
    if (name == QLatin1String(".DS_Store") || name.compare(QLatin1String("thumbs.db"), Qt::CaseInsensitive) == 0)
        return true;

    // Left behind by a run and of no use to anyone else.
    for (const char* folder : { "logs", "crash-reports", ".cache", ".fabric", ".quilt" }) {
        if (under(path, game + QLatin1Char('/') + QLatin1String(folder)))
            return true;
    }
    if (!rules.worlds && under(path, game + QStringLiteral("/saves")))
        return true;
    if (!rules.screenshots && under(path, game + QStringLiteral("/screenshots")))
        return true;

    if (rules.format == QLatin1String("zip")) {
        if (staysHere(path))
            return true;
        // Server lists as they were before one kept private was taken out: they hold its address.
        if (under(path, QStringLiteral("backups/servers")))
            return true;
        if (!rules.backups && under(path, QStringLiteral("backups")))
            return true;
        return false;
    }

    // A pack names its mods by where they come from; the launcher's own notes about them stay here.
    if (name.endsWith(QLatin1String(".pw.toml")) || path.contains(QLatin1String("/.index/")) || path.endsWith(QLatin1String("/.index")))
        return true;
    return false;
}

QString fileName(const QString& name, const QString& format)
{
    QString clean = FS::RemoveInvalidFilenameChars(name.trimmed());
    if (clean.isEmpty())
        clean = QStringLiteral("instance");
    return clean + (format == QLatin1String("mrpack") ? QStringLiteral(".mrpack") : QStringLiteral(".zip"));
}

QString withExtension(const QString& path, const QString& format)
{
    if (path.isEmpty())
        return path;
    if (format == QLatin1String("mrpack"))
        return path.endsWith(QLatin1String(".mrpack"), Qt::CaseInsensitive) || path.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive)
                   ? path
                   : path + QStringLiteral(".mrpack");
    return path.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive) ? path : path + QStringLiteral(".zip");
}

}  // namespace Portal::Export
