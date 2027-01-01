// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>

#include "minecraft/runtime/ModCheck.h"
#include "modplatform/ModIndex.h"

// Which mods of an instance a server has no use for.
namespace ModSides {

struct Mod {
    QString fileName;  // as it lies in the folder
    QString name;
    Runtime::Side side = Runtime::Side::Unknown;
};

// What the jar says counts. The site it came from is only asked when the jar says nothing.
Runtime::Side settle(Runtime::Side jar, ModPlatform::SideType site);

// Every mod that is on. Reads the jars: on a worker.
QList<Mod> of(const QString& modsFolder, const QString& loader);

}  // namespace ModSides
