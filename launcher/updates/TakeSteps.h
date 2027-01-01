// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFileInfoList>
#include <QString>

#include "UpdateFacts.h"
#include "discover/DiscoverInstall.h"

// From a build a site has to the step that puts its file into a folder.
namespace Updates {

// `instead` is the file it takes the place of, or nothing for one that comes besides.
Discovery::InstallStep stepOf(const Build& build, const Have* instead, const QString& title, const QString& slug, const QString& folder);

// Some files only a person may download. Looks among what the player has downloaded for the one with the right bytes, whatever
// the browser called it, and hands it to the store of files, where an install finds it. It is taken over by a copy in
// `keep`: the store would otherwise make the player's own file its own. True when the file is there.
bool takeOver(const Discovery::InstallStep& step, const QFileInfoList& downloads, const QString& keep);
// What is worth looking through for that.
QFileInfoList downloadsIn(const QString& folder);

}  // namespace Updates
