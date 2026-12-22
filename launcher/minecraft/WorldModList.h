// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>

#include "minecraft/runtime/RuntimeTypes.h"
#include "portalaccount/SameMods.h"

// The switched-on mods of an instance, as they are told to a friend and compared with a friend's: file name, the
// mod's own id, name and version, size, and the sums that say which file it is. Nothing else of the PC is in it.
// Reads every jar once and remembers what has not changed, so it belongs on a worker.
namespace WorldModList {

struct Of {
    QString modsFolder;
    QString minecraft;
    Runtime::Loader loader = Runtime::Loader::Vanilla;
    QString loaderVersion;
    // The id of the shared pack it is, when it is one.
    QString sharedPack;
};

// Everything, for telling a friend.
PortalAccount::WorldMods read(const Of& instance);
// Without the sums only a site needs: enough for comparing, and half the work.
QList<PortalAccount::WorldMod> readForComparing(const Of& instance);

}  // namespace WorldModList
