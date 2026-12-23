// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

// The folder a modpack from somebody else was unpacked into, before an instance is made of it. An instance has folders of
// its own beside the game's (patches, libraries, jarmods) that change what is started, and no pack format has a say in them.
namespace PackFolder {

// What the formats have at their top. For CurseForge the pack's manifest names the folder its files are in.
QStringList modrinthParts();
QStringList flameParts(const QString& overrides);
QStringList technicParts();

// Takes everything out of `folder` but `parts`, paths within it, and pictures: one of them can be the pack's icon. False when
// something could not be removed. `leftOut` says what there was.
bool keepOnly(const QString& folder, const QStringList& parts, QStringList* leftOut = nullptr);

// The files that would run with the game, as paths within its folder: mods, and the jar mods and core mods of old versions.
QStringList filesThatRun(const QString& gameFolder);

}  // namespace PackFolder
