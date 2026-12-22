// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  What stops the game before it gets anywhere: a mod another one cannot do without that is not there,
 *  is switched off or is too old, and a mod that refuses this Minecraft or this loader. The loader finds
 *  the same out a minute later and shows it on a red screen; the jars say it before the start.
 *
 *  Only a clear "no" counts, as in LoaderNeeds. A jar that cannot be read, a version with letters in it, a
 *  mod that brings Fabric mods to NeoForge: any doubt, and nothing is said.
 *
 *  Nothing here needs the network or an instance.
 */
#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include <optional>

#include "minecraft/runtime/LoaderNeeds.h"

namespace Runtime {

/** One mod, as its own metadata has it. */
struct ModSays {
    QString id;
    QString name;
    QString version;
    /** Other ids it stands in for. */
    QStringList provides;
    /** The mods it cannot start without. The loader and the game are in JarSays::loader. */
    QList<LoaderNeeds::Need> needs;
};

/** One jar. Kept per metadata file, because one jar can serve several loaders. */
struct JarSays {
    QMap<QString, QList<ModSays>> mods;
    /** What the jars inside it are. They count as there; what they need is theirs to sort out. */
    QMap<QString, QList<ModSays>> inside;
    LoaderNeeds loader;
    /** False when part of it could not be read, so what it brings along is not known in full. */
    bool complete = true;
};

JarSays readJar(const RangeReader& read, qint64 size);
JarSays readJar(const QString& path);

struct ModFile {
    /** As it lies in the folder, without ".disabled". */
    QString fileName;
    bool on = true;
    JarSays says;
};

/** Every jar of a mods folder. Reads side by side and remembers what has not changed. Takes a while the first time: on a worker. */
QList<ModFile> readModFolder(const QString& folder);

/** Whether two jars are one mod to this loader ("fabric", "quilt", "forge", "neoforge"), whatever their files are called and
 *  wherever they came from. Two of them together stop the game. */
bool sameMod(const JarSays& one, const JarSays& other, const QString& loader);

struct ModStop {
    enum class Kind {
        Missing,       // `what` is not there
        SwitchedOff,   // it is, switched off, as `file`
        WrongVersion,  // it is, as `have`, and `wanted` is asked for
        Refuses,       // `by` does not run on this `what` (Minecraft or the loader), which is at `have`
    };
    Kind kind = Kind::Missing;
    QString id;
    QString what;
    QString wanted;
    QString have;
    QString file;
    /** Who asks, by name and by file. */
    QStringList by;
    QStringList byFiles;
};

/** Everything that keeps this set of mods from starting, the ones most mods wait for first. `extra`: ids that come from elsewhere. */
QList<ModStop> modStops(const QList<ModFile>& files, const LoaderFacts& facts, const QStringList& extra = {});

}  // namespace Runtime
