// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  ModResolver: from an instance's loader, game version and installed mods to
 *  the optimisation mods Portal would add, each with the exact file to
 *  download, and the ones it did not add with the reason.
 *
 *  The only outside input is the ModrinthSource it is given, so with a fake
 *  source the result is fully determined by the request. It never downloads,
 *  never writes, and never installs Fabric on its own: for a vanilla instance
 *  it computes what would be added and sets `consentRequired`.
 *
 *  How it decides, per table entry in table order (shader pack loaders first
 *  when the instance has shader packs, because whatever renderer they need then
 *  becomes the renderer):
 *    1. not for this loader, above the requested tier, shader pack rules, wrong GPU
 *    2. the project is already installed, or conflicts with an installed mod
 *       or an already chosen one
 *    3. on Modrinth, not marked unsupported for clients, with a build for this
 *       loader and game version; releases beat betas beat alphas, newer beats older
 *    4. the best of those builds whose jar accepts this instance's loader version: one
 *       for the right loader can still need a newer release of it than there is
 *    5. its required dependencies are installed, already chosen, or can be added
 *       the same way; Modrinth's incompatible list is honoured too
 *  If any step fails the entry is skipped with a reason and nothing it pulled in
 *  stays in the list.
 *
 *  Step 4 reads jars. With a source that LooksAhead, the best build of every entry
 *  that passes step 1 and 2 is handed over first, so those jars are read side by
 *  side on the first launch of a mod set instead of one after another.
 */
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "minecraft/runtime/ModTable.h"
#include "minecraft/runtime/ModrinthSource.h"
#include "minecraft/runtime/RuntimeTypes.h"

namespace Runtime {

struct InstalledMod {
    /** the id from the mod's own metadata, e.g. "sodium", may be empty when only the file is known */
    QString modId;
    /** the Modrinth slug when known, e.g. from a hash lookup */
    QString slug;
    QString fileName;
};

struct ResolveRequest {
    Loader loader = Loader::Vanilla;
    /** Builds whose jar asks for another loader version than this are passed over. Empty: not checked. */
    QString loaderVersion;
    /** On Quilt: the Fabric Loader version it stands in for. Empty: not checked. */
    QString standsInForFabric;
    QString minecraftVersion;
    QList<InstalledMod> installed;
    ModTier tier = ModTier::Safe;
    bool hasShaderPacks = false;
    GpuVendor gpu = GpuVendor::Unknown;
    /** For a vanilla instance: the user agreed to Fabric being added underneath. */
    bool fabricConsentGiven = false;
    /** Betas are used when no release exists, with a warning. Alphas only where the table allows them. */
    bool allowBeta = true;
};

enum class SkipReason {
    AlreadyInstalled,
    ConflictsWithInstalled,
    ConflictsWithChosen,
    TierNotSelected,
    LoaderNotSupported,
    NeedsShaderPacks,
    SkippedWithShaderPacks,
    NeedsGpu,
    NotOnModrinth,
    ClientUnsupported,
    NoBuildForVersion,
    OnlyUnstableBuilds,
    NeedsOtherVersion,
    DependencyUnavailable,
    IncompatibleWithInstalled,
    LookupFailed,
};

QString skipReasonId(SkipReason reason);

struct ChosenMod {
    QString slug;
    QString name;
    /** a role id from the table, or "library" for something only pulled in as a dependency */
    QString role;
    ModTier tier = ModTier::Safe;
    QString projectId;
    QString versionId;
    QString versionNumber;
    /** release, beta or alpha */
    QString versionType;
    /** which Modrinth loader the build is tagged for: "fabric" for a Fabric build running on Quilt */
    QString buildLoader;
    QString fileName;
    QString url;
    QString sha1;
    QString sha512;
    qint64 size = 0;
    QString license;
    QString licenseNote;
    /** The slug of the mod that pulled this one in, empty when the table picked it. */
    QString neededBy;
    /** A sentence for a person: what it does. */
    QString why;
};

struct SkippedMod {
    QString slug;
    QString name;
    SkipReason reason = SkipReason::NoBuildForVersion;
    /** A sentence for a person. */
    QString detail;
};

struct ResolveResult {
    Loader requestedLoader = Loader::Vanilla;
    /** Fabric for a vanilla instance, else the same as requested. */
    Loader effectiveLoader = Loader::Vanilla;
    /** The loader has to be installed underneath first (vanilla instances). */
    bool needsLoaderAdded = false;
    /** The user has not agreed to that yet. Nothing may be installed until they do. */
    bool consentRequired = false;
    QString consentText;

    QList<ChosenMod> chosen;
    QList<SkippedMod> skipped;
    QStringList warnings;
    /** Worth a line in the log, and not a problem: why an older build was taken. */
    QStringList notes;

    const ChosenMod* findChosen(const QString& slug) const;
    const SkippedMod* findSkipped(const QString& slug) const;
};

/** Which of a project's builds to use, split out so the fixture recorder makes the very same choice. */
struct VersionPick {
    enum class Kind {
        Found,
        NoBuild,       // nothing for this game version and loader
        OnlyUnstable,  // builds exist, but none of a kind that is allowed
    };

    Kind kind = Kind::NoBuild;
    /** Points into the list that was passed in. */
    const ModrinthVersion* version = nullptr;
    /** Every usable build, best first, so `version` is the first. Also pointers into that list. */
    QList<const ModrinthVersion*> ranked;
    QString unstableDetail;
};

/**
 * Among `versions`, those that run on one of `compatLoaders` for exactly `gameVersion` and have a
 * file. Releases beat betas beat alphas (each only if allowed), then the loader that comes first in
 * `compatLoaders` wins, then the newest, then the smaller id, so the choice is always the same.
 */
VersionPick pickModrinthVersion(const QList<ModrinthVersion>& versions,
                                const QStringList& compatLoaders,
                                const QString& gameVersion,
                                bool allowBeta,
                                bool allowAlpha);

/**
 * A source that can look into several jars at once. Before the resolver walks the table it hands such a source
 * the best build of every entry it may come to, in table order, and the source reads those jars side by side;
 * declaredNeeds answers from what it learnt. The walk itself, and with it every choice, every skip and the
 * order of the result, stays exactly as it is without this. A source without it is asked one jar at a time.
 */
class LooksAhead {
   public:
    virtual ~LooksAhead() = default;
    /** Best effort: a jar that could not be read is left to declaredNeeds, which asks again and reports the failure. */
    virtual void lookAhead(const QList<ModrinthFile>& files) = 0;
};

class ModResolver {
   public:
    ModResolver(const ModTable& table, ModrinthSource& source) : m_table(table), m_source(source) {}

    ResolveResult resolve(const ResolveRequest& request) const;

   private:
    const ModTable& m_table;
    ModrinthSource& m_source;
};

}  // namespace Runtime
