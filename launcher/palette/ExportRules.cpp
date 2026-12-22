// SPDX-License-Identifier: GPL-3.0-only
#include "ExportRules.h"

#include <QStringList>

#include "FileSystem.h"
#include "SafeNames.h"
#include "shots/ShotBook.h"

namespace Portal::Export {

namespace {

bool under(const QString& path, const QString& folder)
{
    return path.startsWith(folder, Qt::CaseInsensitive) && (path.size() == folder.size() || path.at(folder.size()) == QLatin1Char('/'));
}

}  // namespace

bool staysHere(const QString& path)
{
    // This install's link to a shared pack, and its notes on it: a copy that carried them would claim the same share. Then
    // which world or server each screenshot was taken in, which is nobody else's business. Then all that an import would
    // throw away: updates and searches that are not finished, and which friend an instance was made for.
    // One that was damaged is kept beside the new one, with the same things in it (name.bad, name.<date>.bad).
    static const QStringList notes = QStringList{ QStringLiteral("shared-instance.json"), QStringLiteral("portal-share.json"),
                                                  QString::fromLatin1(Shots::Book::kFile) } +
                                     SafeNames::ownWorkFiles();
    for (const QString& name : notes) {
        if (under(path, name) || path.startsWith(name + QLatin1Char('.'), Qt::CaseInsensitive))
            return true;
    }
    // What was set beside the settings, or left of them: a zip gets settings made for it, and never these, which can hold
    // the player's own.
    return path.startsWith(QLatin1String("instance.cfg."), Qt::CaseInsensitive) || under(path, QStringLiteral(".portal-swap"));
}

bool isSettings(const QString& path)
{
    const QString file = path.toLower();
    return !file.contains(QLatin1Char('/')) && (file.startsWith(QLatin1String("options.txt")) || file == QLatin1String("optionsof.txt") ||
                                                file.startsWith(QLatin1String("servers.dat")));
}

bool excluded(const QString& path, const QString& game, const Rules& rules)
{
    const QString name = path.section(QLatin1Char('/'), -1);
    if (name.compare(QLatin1String(".DS_Store"), Qt::CaseInsensitive) == 0 || name.compare(QLatin1String("thumbs.db"), Qt::CaseInsensitive) == 0)
        return true;

    // The player's own numbers from the servers and Realms they played on.
    if (under(path, game + QStringLiteral("/.portal/stats")))
        return true;

    // Left behind by a run and of no use to anyone else, and files that were only half exchanged.
    for (const char* folder : { "logs", "crash-reports", ".cache", ".fabric", ".quilt", ".portal-swap" }) {
        if (under(path, game + QLatin1Char('/') + QLatin1String(folder)))
            return true;
    }
    // Mods that back worlds up do it into the game folder.
    if (!rules.worlds && (under(path, game + QStringLiteral("/saves")) || under(path, game + QStringLiteral("/backups"))))
        return true;
    if (!rules.screenshots && under(path, game + QStringLiteral("/screenshots")))
        return true;
    if (!rules.settings && under(path, game) && isSettings(path.mid(game.size() + 1)))
        return true;

    if (rules.format == QLatin1String("zip")) {
        if (staysHere(path))
            return true;
        // The old mod files and options kept for undo are no use on another PC. Server lists as they were before one kept
        // private was taken out hold its address.
        for (const char* undo : { "backups/good-sets", "backups/mod-updates", "backups/options", "backups/servers" }) {
            if (under(path, QLatin1String(undo)))
                return true;
        }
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
