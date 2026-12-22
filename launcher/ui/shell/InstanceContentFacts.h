// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

namespace Portal {

// What the content list works out from the files of one instance, on plain
// values: which mods need which, which file is the same mod twice, what a pack
// brought, and the order the game applies resource packs in. Nothing here
// touches the launcher, so all of it can be tested alone.
namespace ContentFacts {

// One mod as the dependency lookup needs it.
struct Mod {
    QString key;        // the row it belongs to
    QString modId;      // what the mod calls itself; other mods ask for it by this
    QStringList needs;  // the ids it says it depends on
    bool enabled = true;
};

struct Links {
    // row -> the rows it needs
    QHash<QString, QStringList> needs;
    // row -> the rows that need it
    QHash<QString, QStringList> neededBy;
    // row -> ids it asks for that no file here calls itself. Often harmless: loaders
    // let a mod carry its libraries inside its own file, and those are not listed.
    QHash<QString, QStringList> elsewhere;
    // row -> a row it needs that is switched off, while it is on itself
    QHash<QString, QStringList> needsOff;
    // row -> another file that is the same mod, both switched on
    QHash<QString, QString> sameAs;
};
Links link(const QList<Mod>& mods);
// Minecraft, Java and the loaders: every mod names them and none of them is a file in the folder.
bool isPlatform(const QString& modId);

// What a modpack put into an instance, read from the list the launcher keeps of it.
struct PackFiles {
    // False when the instance was not made from a pack, or its list cannot be read.
    bool known = false;
    // Paths under the game folder, lower case, forward slashes: "mods/sodium-0.6.jar".
    QSet<QString> paths;
    // Projects on the pack's own site, so a file that was updated since still counts.
    QSet<QString> projects;
};
// `overrides` is the text of the launcher's overrides.txt beside it, or empty.
PackFiles modrinthPack(const QByteArray& indexJson, const QByteArray& overrides);
PackFiles flamePack(const QByteArray& manifestJson, const QByteArray& overrides);
// `path` is relative to the game folder; a switched off file counts under its own name.
bool fromPack(const PackFiles& pack, const QString& path, const QString& project);

// The resource packs the game has selected, in the order it applies them (the
// last one wins), as file names. Built-in packs ("vanilla", "fabric") are left out.
QStringList resourcePackOrder(const QString& options);

// A text file of the game. Games before 1.13 wrote in whatever the PC used, and a byte that is not UTF-8 must come out of a
// change as it went in.
struct GameText {
    explicit GameText(const QByteArray& bytes);
    QString text;
    bool utf8 = true;
    // `changed` in the same writing, or nothing when it cannot be said in it.
    std::optional<QByteArray> bytesOf(const QString& changed) const;
};
// The same options with the selected file packs put in this order. Built-in packs
// keep their places at the front; nothing else in the text changes.
QString withResourcePackOrder(const QString& options, const QStringList& files);

// The shader pack Iris or OptiFine is set to use, from their settings text; empty when shaders are off.
QString irisShader(const QString& properties);
QString optifineShader(const QString& optionsShaders);

}  // namespace ContentFacts

}  // namespace Portal
