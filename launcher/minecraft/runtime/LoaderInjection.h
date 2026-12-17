// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  How the launcher hands launcher-owned mod jars to each loader generation
 *  without touching the instance's mods folder. The facts come from reading
 *  the loaders' source (notes/loader-injection-research.md); a plan
 *  says so where that is all there is. Launched for real: Fabric 1.21.1 and
 *  Forge 1.20.1 reached the title screen with the mods in; Quilt 1.20.1 and
 *  NeoForge 1.21.1 found the jars and stopped, because some needed a newer
 *  loader, which the resolver checks since (LoaderNeeds).
 *
 *  One folder, one layout, every loader. Jars live in a maven style layout
 *  inside the launcher-owned folder:
 *
 *      <layer>/maven/portal/<artifact>/<version>/<artifact>-<version>.jar
 *
 *  Fabric and Quilt get the jar paths through a list file, Forge and NeoForge
 *  (up to 1.21.8) read the same folder as a maven root. Where no clean hook
 *  exists the plan says NeedsLinkedSubfolder and lists the links to put into
 *  the instance's mods folder, each with a clear prefix, so they can be found
 *  and removed again.
 *
 *  plan() is pure: it returns what to download, what to write and what to
 *  pass. applyFiles() writes the list files, removeStaleJars() tidies up.
 */
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include "minecraft/runtime/ModResolver.h"
#include "minecraft/runtime/RuntimeTypes.h"

namespace Runtime {

enum class InjectionStatus {
    NothingToInject,       // no mods were chosen
    Ready,                 // pass the arguments, write the files, done
    NeedsLinkedSubfolder,  // no clean hook: link the jars into the mods folder instead
    Unsupported,           // vanilla (add Fabric first) or a game version no loader covers
};

struct JarSlot {
    QString slug;
    /** Where the launcher must put the downloaded file, native separators. */
    QString path;
    QString url;
    QString sha1;
    QString sha512;
    qint64 size = 0;
};

struct FileWrite {
    QString path;
    QByteArray contents;
};

/** A jar to show up in the instance's mods folder under a name with the Portal prefix. */
struct ModsFolderLink {
    /** The jar in the launcher-owned folder. */
    QString target;
    /** The file name to give the link inside mods, always starting with LoaderInjection::linkPrefix(). */
    QString name;
};

struct InjectionPlan {
    InjectionStatus status = InjectionStatus::NothingToInject;
    /** "fabric-addmods", "quilt-addmods", "fml-maven" or "linked-subfolder" */
    QString mechanism;
    /** True when the mechanism for exactly this loader generation was read in the loader's source. */
    bool verifiedBySource = false;

    /** Before the main class. */
    QStringList jvmArgs;
    /** After the main class. */
    QStringList programArgs;

    QList<JarSlot> jars;
    QList<FileWrite> files;
    /** What NeedsLinkedSubfolder asks for, and what an unverified Ready plan can fall back to. */
    QList<ModsFolderLink> fallbackLinks;
    /** An untried alternative, for NeoForge 1.21.11 and later. Never passed automatically. */
    QStringList experimentalJvmArgs;
    /** Plain sentences about what is unverified or what to watch for. */
    QStringList notes;
};

class LoaderInjection {
   public:
    /** Every link Portal puts in a mods folder starts with this, so they can be told from the user's own files. */
    static QString linkPrefix();

    /** Where one chosen mod's jar lives inside the launcher-owned folder, native separators. */
    static QString jarPath(const QString& layerDir, const QString& slug, const QString& versionId);

    /**
     * `loaderVersion` may be empty. Fabric and Quilt use it (older loaders have no
     * hook); Forge and NeoForge decide by game version, which is what maps to
     * their FML generation.
     */
    static InjectionPlan plan(Loader loader,
                              const QString& loaderVersion,
                              const QString& minecraftVersion,
                              const QList<ChosenMod>& chosen,
                              const QString& layerDir);

    /** Writes the plan's list files. */
    static bool applyFiles(const InjectionPlan& plan, QString* error = nullptr);

    /** Jars under <layer>/maven/portal that the plan does not use any more. Nothing outside that folder is ever listed. */
    static QStringList staleJars(const QString& layerDir, const QList<ChosenMod>& chosen);
    /** Deletes staleJars() and the folders they leave empty. Returns how many jars went. */
    static int removeStaleJars(const QString& layerDir, const QList<ChosenMod>& chosen);
};

}  // namespace Runtime
