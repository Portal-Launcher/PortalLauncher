// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

// The list of what a modpack put into an instance, kept beside it. An update takes away what is on it and leaves everything
// else alone, so without it a new version goes in beside the old one's mods.
//
// A pack installed by Portal has one from the start. One that came from another launcher, or was connected later, has none or
// half of one, and it is read from the version's own file before the first update.
namespace PackRecord {

// `type` as an instance says it: "modrinth", "flame", or "github" for a pack in either format. Other kinds of pack keep no
// such list.
bool keeps(const QString& type);
// Where the list is: the folder "mrpack" or "flame" of the instance, by the format the pack came in.
QString folder(const QString& instanceRoot, const QString& type);
// Whether an update can go by what is there.
bool whole(const QString& instanceRoot, const QString& type);
// CurseForge's app leaves the pack's manifest in the instance: every mod, but not the pack's other files. Better than nothing
// where the version's own file cannot be fetched any more.
bool takeManifest(const QString& manifestFile, const QString& instanceRoot);
// From the file of the version that is installed. What was there stays when the file cannot be read.
bool takeArchive(const QString& archive, const QString& instanceRoot, const QString& type);
// After an update: the new version brought a list of its own.
void settled(const QString& instanceRoot, const QString& type);

}  // namespace PackRecord
