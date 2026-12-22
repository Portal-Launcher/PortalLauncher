// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

// Where a shared pack's new version meets what the player did to their copy. Everything here only reads:
// it looks at the files that are there and the ones that came, and says what should happen to each. No
// network and no window, so it can be tested; slow with many mods, so it runs off the GUI thread.
namespace ModrinthShared {

// Whose version of a config file is played.
enum class ConfigChoice {
    Same,         // both say the same already
    Pack,         // the owner's goes in: the player never touched this file, or there is none
    Player,       // the player changed it and the owner did not: theirs stays
    PackOverOwn,  // both changed it: the owner's goes in, and the player's is kept beside the backups
};
// By content hash: what the pack last wrote (empty when that is not known: then a file that is there may well
// be the player's), what is there now (empty for no file), and what the new version brings.
ConfigChoice chooseConfig(const QString& packWrote, const QString& here, const QString& coming);

// From the file Portal sends along with a pack: "type/name" of what the owner uploaded -> its hash.
QHash<QString, QString> uploadHashes(const QByteArray& meta);

// Where in the game's folder a file of this type goes.
QString folderForType(const QString& type);

// A pack's settings are read by mods and never run. Anything else in the bundle is left out, whoever sent it.
bool isSettingsFile(const QString& name);

struct PackMod {
    QString rel;   // without ".disabled"
    QString path;  // where its bytes are now
    QString modId;  // when known from an earlier update
    bool external = false;
    bool arriving = false;
    bool switchedOff = false;
};

struct SettleQuestion {
    QString gameRoot;
    QList<PackMod> mods;
    // Files of the last version that this one does not have, with the hash they were written with.
    QHash<QString, QString> leaving;
    // Every file of the last version: the id its mod gave itself, and the hash it was written with. Either may be
    // empty, when that was not known.
    QHash<QString, QString> idsBefore;
    QHash<QString, QString> sha1Before;
    // The unpacked config bundle, and the hashes of what the last one wrote. Empty: no bundle.
    QString configFolder;
    QHash<QString, QString> configBefore;
};

struct SettleAnswer {
    struct Config {
        QString rel;  // under config/
        QString sha1;
        ConfigChoice choice = ConfigChoice::Pack;
    };
    struct Double {
        QString rel;
        QString name;
    };
    QHash<QString, QString> modIds;  // rel -> id, for every pack mod that has one
    QHash<QString, QString> sha1s;   // rel -> hash, for arriving files Modrinth gives none for
    // Arriving files Modrinth cannot vouch for whose content is not on this PC yet.
    QStringList unverified;
    // The player's own mods that the pack has as well. Two copies of one mod stop the game from starting.
    QList<Double> doubles;
    // Leaving files the player has changed or put there themselves: not the pack's to delete.
    QStringList keep;
    // Arriving mods the player had switched off, by the mod and not by the file's name: they stay off.
    QStringList keepOff;
    // Arriving files whose place has something of the player's own.
    QStringList own;
    // Mods that were on and that the new version does not have in any version. A world can lose what was made of them.
    QStringList gone;
    QList<Config> configs;
    // In the bundle, and not settings.
    QStringList refused;
    // How every file of the instance this answer is about was when it was looked at, by its place in the game's folder.
    QHash<QString, QString> stamps;
};

SettleAnswer settle(const SettleQuestion& question);
// Whether none of them has changed since. The player can edit their settings while they are being asked, or while the
// worlds are copied, and an answer from before would throw that away. Reads no contents.
bool stillSo(const QString& gameRoot, const SettleAnswer& answer);

// The id a mod gives itself, empty when it has none. `name` is what it calls itself.
QString modIdOf(const QString& jar, QString* name = nullptr);

}  // namespace ModrinthShared
