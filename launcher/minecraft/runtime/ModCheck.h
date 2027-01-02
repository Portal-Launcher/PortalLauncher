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

/** Where a mod has something to do, in its own words. Unknown is one that does not say. */
enum class Side { Unknown, Players, Server, Both };

/** One mod, as its own metadata has it. */
struct ModSays {
    QString id;
    QString name;
    QString version;
    /** Other ids it stands in for. */
    QStringList provides;
    /** The mods it cannot start without. The loader and the game are in JarSays::loader. */
    QList<LoaderNeeds::Need> needs;
    /** Forge and NeoForge: mods it can do without, but not in another version than this. */
    QList<LoaderNeeds::Need> orWithout;
    /** It says itself that it only does something for whoever has it: a world does not ask for it. */
    bool clientOnly = false;
    /** Mods it does not start beside, in these versions. No range at all is any version. */
    QList<LoaderNeeds::Need> breaks;
};

/** One jar. Kept per metadata file, because one jar can serve several loaders. */
struct JarSays {
    QMap<QString, QList<ModSays>> mods;
    /** What the jars inside it are. They count as there; what they need is theirs to sort out. */
    QMap<QString, QList<ModSays>> inside;
    LoaderNeeds loader;
    /** What each metadata file says about where the jar is for, Quilt's included. */
    QMap<QString, Side> sides;
    /** The folders its code is in, those of the jars inside it included: whose a line of a crash report is. */
    QSet<QString> packages;
    /** False when part of it could not be read, so what it brings along is not known in full. */
    bool complete = true;
};

/** The mods this loader finds in a jar; those of another loader when it has none for this one, as through a bridge. */
QList<ModSays> modsFor(const JarSays& jar, const QString& loader);
/** Whether a jar brings this mod along inside itself. */
bool carries(const JarSays& jar, const QString& loader, const QString& id);

JarSays readJar(const RangeReader& read, qint64 size);
JarSays readJar(const QString& path);

/** Where a jar is for when this loader ("fabric", "quilt", "forge", "neoforge") reads it. */
Side sideOf(const JarSays& jar, const QString& loader);

struct ModFile {
    /** As it lies in the folder, without ".disabled". */
    QString fileName;
    bool on = true;
    JarSays says;
};

/** Every jar of a mods folder. Reads side by side and remembers what has not changed. Takes a while the first time: on a worker. */
QList<ModFile> readModFolder(const QString& folder);

/** Whether a mod's version is in one of the ranges, Maven's or Fabric's. False only when it is clearly outside of all of them. */
bool allows(bool maven, const QStringList& ranges, const QString& version);

/** Whether two jars are one mod to this loader ("fabric", "quilt", "forge", "neoforge"), whatever their files are called and
 *  wherever they came from. Two of them together stop the game. */
bool sameMod(const JarSays& one, const JarSays& other, const QString& loader);

struct ModStop {
    enum class Kind {
        Missing,       // `what` is not there
        SwitchedOff,   // it is, switched off, as `file`
        WrongVersion,  // it is, as `have`, and `wanted` is asked for
        Refuses,       // `by` does not run on this `what` (Minecraft or the loader), which is at `have`
        Clash,         // `by` does not start beside `what`, which is there as `have`
    };
    Kind kind = Kind::Missing;
    QString id;
    /** A name to show. See modTitle for one that is not there to say its own. */
    QString what;
    /** What everybody who asks can live with, when that is simply "this or newer"; the lower end alone in `least`. */
    QString wanted;
    QString least;
    QString have;
    QString file;
    /** Every range that was asked for, for picking a version that suits them all. */
    QList<QStringList> ranges;
    /** Who asks, by name and by file. */
    QStringList by;
    QStringList byFiles;
};

/** What people call a mod that others ask for by id. The id itself where nobody wrote a name down. */
QString modTitle(const QString& id);

/** The mods whose needs a pack or a player has rewritten in this game folder's config: what their jars say no longer
 *  counts. Nothing when there is such a file and it cannot be read, so nothing can be said about any mod. */
std::optional<QStringList> rewrittenMods(const QString& gameFolder, Loader loader);

/** Everything that keeps this set of mods from starting, the ones most mods wait for first. `extra`: ids that come from
 *  elsewhere. `rewritten`: mods whose own word does not count, from rewrittenMods. */
QList<ModStop> modStops(const QList<ModFile>& files, const LoaderFacts& facts, const QStringList& extra = {}, const QStringList& rewritten = {});

}  // namespace Runtime
