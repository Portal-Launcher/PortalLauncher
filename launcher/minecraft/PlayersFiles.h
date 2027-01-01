// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

/*
 * What an update of a pack does with the files the player changed.
 *
 * A pack brings settings files, and the player changes some of them. An update used to put the pack's over them, key
 * bindings and all. Here each file is looked at:
 *
 *   the game's own options and server list   stay the player's; options the pack adds are added
 *   changed by the player, not by the pack   stays the player's
 *   the settings of a mod, changed by both   the pack's goes in with what the player changed put back into it, value by
 *                                            value; the one that was here is kept in old-settings/
 *   anything else changed by both, or no     the pack's goes in, and the one that was here is kept in old-settings/
 *   telling who
 *   a mod the player switched off            stays off
 *
 * Who changed what is known from a list of what the pack brought (`pack-files.json` in the instance folder), written
 * when the pack is installed and with every update. Instances from before that list have none, which is "no telling". The
 * settings of the mods are kept whole beside it (`pack-settings.dat`), since one value can only be told from another by
 * what it was.
 *
 * Reads and hashes files: for a worker thread.
 */
namespace PlayersFiles {

// Beside the game folder. Version numbers and dates in it are for the player to read.
extern const char* const OldFolder;

// Writes down what the pack in `root` brings, before anything else is put in or the game has run. `game` is the game
// folder's name in it.
void record(const QString& root, const QString& game);
// The same for a pack that is there already, from the files inside the version's own archive: path in the game folder and
// contents. `counts` says which are worth reading. A list that is there stays as it is.
bool counts(const QString& path, qint64 size);
void recordLate(const QString& root, const QHash<QString, QByteArray>& files);

struct Decision {
    // Paths relative to the instance folder: the new version's file does not go in, and the one that is here stays.
    QSet<QString> stays;
    // The new one goes in (or the pack has none any more), and the one that is here is kept in OldFolder.
    QStringList keepOld;
    // Settings of the player's that were put into files of the new version.
    int carried = 0;
};

// The settings file of a mod as the pack in `root` last brought it. Nothing when that is not known.
std::optional<QByteArray> asBrought(const QString& root, const QString& path);
// All of them, for whoever asks about many.
QHash<QString, QByteArray> allAsBrought(const QString& root);

// Decides for every file the new version in `staged` brings, and for those in `gone`, relative to `live`. Changes only
// the staged copy: merged options and settings, and `.disabled` on what the player has switched off.
Decision decide(const QString& live, const QString& staged, const QString& game, const QStringList& gone);

// Copies them to a new folder under OldFolder, with the same folders inside. The folder, or nothing when one of them could
// not be copied, and then nothing of it is left.
std::optional<QString> keep(const QString& live, const QStringList& paths);

// The player's options with what only the pack's have added at the end.
QByteArray mergedOptions(const QByteArray& players, const QByteArray& packs);

}  // namespace PlayersFiles
