// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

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

// What a list of mods says beside each of them.
struct Tag {
    QString side;            // "client", "server", or empty for both and for not known
    QStringList neededBy;    // the files that do not start without it
};

// By file name, for every mod that is on. Reads the jars: on a worker.
QHash<QString, Tag> tags(const QString& modsFolder, const QString& loader);

// Every mod that is on. Reads the jars: on a worker.
QList<Mod> of(const QString& modsFolder, const QString& loader);

}  // namespace ModSides
