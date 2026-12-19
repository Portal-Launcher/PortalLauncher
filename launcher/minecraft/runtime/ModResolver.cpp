// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/ModResolver.h"

#include <QHash>
#include <QSet>

#include <algorithm>
#include <optional>

namespace Runtime {

namespace {

constexpr int MaxDependencyDepth = 4;
/** How many builds of one mod are looked into for one that accepts the loader. */
constexpr qsizetype MaxBuildsTried = 32;

QString norm(const QString& text)
{
    return ModTable::normalizeId(text);
}

QStringList normalized(const QStringList& list)
{
    QStringList out;
    out.reserve(list.size());
    for (const QString& item : list) {
        if (!item.trimmed().isEmpty())
            out.append(norm(item));
    }
    return out;
}

bool intersects(const QStringList& a, const QStringList& b)
{
    return std::any_of(a.cbegin(), a.cend(), [&](const QString& item) { return b.contains(item); });
}

/** What a mod, installed or not, answers to, and what it will not live next to. */
struct Ident {
    QStringList ids;
    QStringList conflicts;
    QString label;
};

QStringList conflictSetOf(const ModEntry& entry)
{
    return normalized(entry.conflicts.modIds + entry.conflicts.slugs);
}

Ident identOf(const ModEntry& entry)
{
    return { normalized(QStringList{ entry.slug } + entry.modIds), conflictSetOf(entry), entry.name };
}

int typeRank(const QString& type)
{
    if (type == QLatin1String("release"))
        return 2;
    return type == QLatin1String("beta") ? 1 : 0;
}

qint64 millis(const QDateTime& when)
{
    return when.isValid() ? when.toMSecsSinceEpoch() : 0;
}

}  // namespace

VersionPick pickModrinthVersion(const QList<ModrinthVersion>& list,
                                const QStringList& compatLoaders,
                                const QString& gameVersion,
                                bool allowBeta,
                                bool allowAlpha)
{
    VersionPick pick;
    QList<const ModrinthVersion*> usable;
    for (const ModrinthVersion& version : list) {
        if (!version.gameVersions.isEmpty() && !version.gameVersions.contains(gameVersion))
            continue;
        bool loaderMatches = false;
        for (const QString& id : version.loaders)
            loaderMatches = loaderMatches || compatLoaders.contains(id);
        if (!loaderMatches || version.primaryFile() == nullptr)
            continue;
        usable.append(&version);
    }
    if (usable.isEmpty()) {
        pick.kind = VersionPick::Kind::NoBuild;
        return pick;
    }

    QList<const ModrinthVersion*> allowed;
    for (const ModrinthVersion* version : usable) {
        const bool ok = version->isRelease() || (version->versionType == QLatin1String("beta") && allowBeta) ||
                        (version->versionType == QLatin1String("alpha") && allowAlpha);
        if (ok)
            allowed.append(version);
    }
    if (allowed.isEmpty()) {
        const bool anyBeta =
            std::any_of(usable.cbegin(), usable.cend(), [](const ModrinthVersion* v) { return v->versionType == QLatin1String("beta"); });
        pick.kind = VersionPick::Kind::OnlyUnstable;
        pick.unstableDetail =
            anyBeta ? QStringLiteral("only beta builds exist, and betas are switched off") : QStringLiteral("only alpha builds exist");
        return pick;
    }

    auto loaderRank = [&](const ModrinthVersion* version) {
        int rank = static_cast<int>(compatLoaders.size());
        for (int i = 0; i < compatLoaders.size(); ++i) {
            if (version->loaders.contains(compatLoaders.at(i))) {
                rank = i;
                break;
            }
        }
        return rank;
    };
    // releases first, then the loader that fits best (Quilt's own over a Fabric build), then the newest
    std::sort(allowed.begin(), allowed.end(), [&](const ModrinthVersion* a, const ModrinthVersion* b) {
        if (typeRank(a->versionType) != typeRank(b->versionType))
            return typeRank(a->versionType) > typeRank(b->versionType);
        if (loaderRank(a) != loaderRank(b))
            return loaderRank(a) < loaderRank(b);
        if (millis(a->published) != millis(b->published))
            return millis(a->published) > millis(b->published);
        return a->id < b->id;
    });
    pick.version = allowed.first();
    pick.ranked = allowed;
    pick.kind = VersionPick::Kind::Found;
    return pick;
}

namespace {
class Run {
   public:
    Run(const ModTable& table, ModrinthSource& source, const ResolveRequest& request, ResolveResult& result)
        : m_table(table), m_source(source), m_request(request), m_result(result)
    {
        m_loader = result.effectiveLoader;
        m_compat = compatibleLoaderIds(m_loader, request.minecraftVersion);

        for (const InstalledMod& mod : request.installed) {
            Ident ident;
            ident.ids = normalized(QStringList{ mod.modId, mod.slug });
            ident.label = mod.modId.isEmpty() ? mod.slug : mod.modId;
            if (!mod.fileName.isEmpty())
                ident.label += QStringLiteral(" (%1)").arg(mod.fileName);
            // an installed mod we know from the table brings that entry's conflicts along
            for (const ModEntry& entry : m_table.mods()) {
                if (intersects(identOf(entry).ids, ident.ids))
                    ident.conflicts += conflictSetOf(entry);
            }
            m_installed.append(ident);
        }
    }

    void run()
    {
        QList<const ModEntry*> order;
        for (const ModEntry& entry : m_table.mods())
            order.append(&entry);
        if (m_request.hasShaderPacks) {
            // the shader loader decides which renderer fits, so it picks first
            std::stable_partition(order.begin(), order.end(), [](const ModEntry* entry) { return entry->needsShaderPacks; });
        }
        lookAheadAtBestBuilds(order);

        for (const ModEntry* entry : order) {
            if (isChosen(entry->slug))
                continue;  // pulled in earlier as somebody's dependency
            SkipReason reason = SkipReason::NoBuildForVersion;
            QString detail;
            if (!gate(*entry, &reason, &detail)) {
                skip(*entry, reason, detail);
                continue;
            }
            if (!choose(entry->slug, entry, QString(), 0, &reason, &detail))
                skip(*entry, reason, detail);
        }
    }

   private:
    /**
     * Hands a source that LooksAhead the jar the walk below looks into first for each entry: the best build of
     * every entry that passes the gate as things are before anything is chosen. The lookups this takes are the
     * ones the walk makes anyway, kept in the same caches, and nothing here adds to the result: an entry the walk
     * later skips (for a clash with what it chose) only cost its lookups.
     */
    void lookAheadAtBestBuilds(const QList<const ModEntry*>& order)
    {
        auto* ahead = dynamic_cast<LooksAhead*>(&m_source);
        if (!ahead)
            return;
        QList<ModrinthFile> files;
        for (const ModEntry* entry : order) {
            SkipReason reason = SkipReason::NoBuildForVersion;
            if (!gate(*entry, &reason, nullptr))
                continue;
            const Lookup<ModrinthProject>& looked = project(entry->slug);
            if (!looked.ok() || looked.value.clientSide == QLatin1String("unsupported"))
                continue;
            const Lookup<QList<ModrinthVersion>>& builds = versionsOf(entry->slug);
            if (!builds.ok())
                continue;
            // the same pick as choose() makes, so the jar is the one it looks into first
            const VersionPick pick =
                pickModrinthVersion(builds.value, m_compat, m_request.minecraftVersion, m_request.allowBeta, entry->allowAlpha);
            if (pick.kind == VersionPick::Kind::Found)
                files.append(*pick.version->primaryFile());
        }
        if (!files.isEmpty())
            ahead->lookAhead(files);
    }

    void skip(const ModEntry& entry, SkipReason reason, const QString& detail)
    {
        m_result.skipped.append({ entry.slug, entry.name, reason, detail });
    }

    bool isChosen(const QString& slug) const
    {
        return std::any_of(m_result.chosen.cbegin(), m_result.chosen.cend(), [&](const ChosenMod& mod) { return mod.slug == slug; });
    }

    /** Everything that can be decided without asking Modrinth. */
    bool gate(const ModEntry& entry, SkipReason* reason, QString* detail) const
    {
        auto fail = [&](SkipReason why, const QString& text) {
            *reason = why;
            if (detail)
                *detail = text;
            return false;
        };
        if (!entry.supports(m_loader)) {
            return fail(SkipReason::LoaderNotSupported, QStringLiteral("%1 has no build for %2.").arg(entry.name, loaderName(m_loader)));
        }
        if (static_cast<int>(entry.tier) > static_cast<int>(m_request.tier)) {
            return fail(SkipReason::TierNotSelected, QStringLiteral("%1 is in the \"%2\" group, and \"%3\" was selected.")
                                                         .arg(entry.name, modTierId(entry.tier), modTierId(m_request.tier)));
        }
        if (entry.needsShaderPacks && !m_request.hasShaderPacks)
            return fail(SkipReason::NeedsShaderPacks,
                        QStringLiteral("%1 is only useful with shader packs, and this instance has none.").arg(entry.name));
        if (entry.skipWithShaderPacks && m_request.hasShaderPacks)
            return fail(SkipReason::SkippedWithShaderPacks,
                        QStringLiteral("%1 does not work with shader packs, and this instance has them.").arg(entry.name));
        if (entry.gpu && *entry.gpu != m_request.gpu) {
            return fail(
                SkipReason::NeedsGpu,
                QStringLiteral("%1 needs an %2 graphics card, and none was detected.").arg(entry.name, gpuVendorId(*entry.gpu).toUpper()));
        }
        const Ident me = identOf(entry);
        if (const Ident* have = installedMatching(me.ids))
            return fail(SkipReason::AlreadyInstalled, QStringLiteral("%1 is already installed: %2.").arg(entry.name, have->label));
        if (const Ident* clash = installedConflicting(me))
            return fail(SkipReason::ConflictsWithInstalled,
                        QStringLiteral("%1 does not work with %2, which is installed.").arg(entry.name, clash->label));
        QString with;
        if (chosenConflicting(me, &with))
            return fail(SkipReason::ConflictsWithChosen,
                        QStringLiteral("%1 does not work with %2, which Portal is already adding.").arg(entry.name, with));
        return true;
    }

    const Ident* installedMatching(const QStringList& ids) const
    {
        for (const Ident& ident : m_installed) {
            if (intersects(ident.ids, ids))
                return &ident;
        }
        return nullptr;
    }

    const Ident* installedConflicting(const Ident& me) const
    {
        for (const Ident& ident : m_installed) {
            if (intersects(me.conflicts, ident.ids) || intersects(ident.conflicts, me.ids))
                return &ident;
        }
        return nullptr;
    }

    bool chosenConflicting(const Ident& me, QString* with) const
    {
        for (const ChosenMod& chosen : m_result.chosen) {
            Ident other;
            if (const ModEntry* entry = m_table.find(chosen.slug))
                other = identOf(*entry);
            else
                other.ids = { norm(chosen.slug) };
            if (intersects(me.conflicts, other.ids) || intersects(other.conflicts, me.ids)) {
                *with = chosen.name.isEmpty() ? chosen.slug : chosen.name;
                return true;
            }
        }
        return false;
    }

    const Lookup<ModrinthProject>& project(const QString& idOrSlug)
    {
        auto found = m_projects.constFind(idOrSlug);
        if (found != m_projects.constEnd())
            return *found;
        const Lookup<ModrinthProject> fetched = m_source.project(idOrSlug);
        m_projects.insert(idOrSlug, fetched);
        if (fetched.ok()) {
            m_projects.insert(fetched.value.id, fetched);
            m_projects.insert(fetched.value.slug, fetched);
        }
        return m_projects[idOrSlug];
    }

    const Lookup<QList<ModrinthVersion>>& versionsOf(const QString& slug)
    {
        auto found = m_versions.constFind(slug);
        if (found != m_versions.constEnd())
            return *found;
        m_versions.insert(slug, m_source.versions(slug, m_compat, m_request.minecraftVersion));
        return m_versions[slug];
    }

    /** Whether the project is on the PC already, under any of the ids it answers to. */
    bool satisfiedByInstalled(const QString& slug) const { return installedMatching(m_table.satisfiers(slug)) != nullptr; }

    bool choose(const QString& slug, const ModEntry* entry, const QString& neededBy, int depth, SkipReason* reason, QString* detail)
    {
        const QList<ChosenMod> snapshot = m_result.chosen;
        const QStringList notesBefore = m_result.notes;
        const QString label = entry ? entry->name : slug;
        auto fail = [&](SkipReason why, const QString& text) {
            m_result.chosen = snapshot;
            m_result.notes = notesBefore;
            *reason = why;
            *detail = text;
            return false;
        };

        const Lookup<ModrinthProject>& looked = project(slug);
        if (looked.status == Lookup<ModrinthProject>::Status::NotFound)
            return fail(SkipReason::NotOnModrinth, QStringLiteral("Modrinth has no project called \"%1\".").arg(slug));
        if (!looked.ok()) {
            m_result.warnings.append(QStringLiteral("Could not look up %1 on Modrinth: %2").arg(label, looked.error));
            return fail(SkipReason::LookupFailed, QStringLiteral("Modrinth could not be reached for %1: %2").arg(label, looked.error));
        }
        const ModrinthProject proj = looked.value;
        if (proj.clientSide == QLatin1String("unsupported"))
            return fail(SkipReason::ClientUnsupported, QStringLiteral("Modrinth lists %1 as not for the game client.").arg(label));

        const Lookup<QList<ModrinthVersion>>& builds = versionsOf(slug);
        if (!builds.ok()) {
            m_result.warnings.append(QStringLiteral("Could not look up builds of %1 on Modrinth: %2").arg(label, builds.error));
            return fail(SkipReason::LookupFailed, QStringLiteral("Modrinth could not be reached for %1: %2").arg(label, builds.error));
        }
        const VersionPick pick =
            pickModrinthVersion(builds.value, m_compat, m_request.minecraftVersion, m_request.allowBeta, entry && entry->allowAlpha);
        if (pick.kind == VersionPick::Kind::NoBuild) {
            return fail(
                SkipReason::NoBuildForVersion,
                QStringLiteral("%1 has no build for %2 on Minecraft %3.").arg(label, loaderName(m_loader), m_request.minecraftVersion));
        }
        if (pick.kind == VersionPick::Kind::OnlyUnstable) {
            return fail(SkipReason::OnlyUnstableBuilds,
                        QStringLiteral("%1 for Minecraft %2: %3.").arg(label, m_request.minecraftVersion, pick.unstableDetail));
        }

        // the best build the instance's loader accepts, going by what each jar asks for
        const LoaderFacts facts{ m_loader, m_request.loaderVersion, m_request.standsInForFabric, m_request.minecraftVersion };
        const ModrinthVersion* found = nullptr;
        std::optional<UnmetNeed> unmet;  // what the best one was missing
        for (qsizetype i = 0; i < std::min(pick.ranked.size(), MaxBuildsTried) && !found; ++i) {
            const ModrinthVersion* build = pick.ranked.at(i);
            const Lookup<LoaderNeeds> needs = m_source.declaredNeeds(*build->primaryFile());
            if (!needs.ok()) {
                m_result.warnings.append(QStringLiteral("Could not look into %1 %2: %3").arg(label, build->versionNumber, needs.error));
                return fail(SkipReason::LookupFailed, QStringLiteral("Modrinth could not be reached for %1: %2").arg(label, needs.error));
            }
            const std::optional<UnmetNeed> missing = unmetNeed(needs.value, facts);
            if (!missing)
                found = build;
            else if (!unmet)
                unmet = missing;
        }
        if (!found) {
            return fail(SkipReason::NeedsOtherVersion,
                        QStringLiteral("%1 needs %2 %3, and this instance has %4.").arg(label, unmet->what, unmet->wanted, unmet->have));
        }
        QString note;
        if (unmet) {
            note = QStringLiteral("%1 %2 instead of %3, which needs %4 %5 (this instance has %6).")
                       .arg(label, found->versionNumber, pick.version->versionNumber, unmet->what, unmet->wanted, unmet->have);
        }
        // a copy: looking up the dependencies below grows the caches this points into
        const ModrinthVersion chosenVersion = *found;
        const ModrinthVersion* best = &chosenVersion;

        // Modrinth's own incompatibility list, checked against what is on the PC and what is already chosen
        for (const ModrinthDependency& dependency : best->dependencies) {
            if (dependency.type != ModrinthDependency::Type::Incompatible || dependency.projectId.isEmpty())
                continue;
            const Lookup<ModrinthProject>& other = project(dependency.projectId);
            if (!other.ok())
                continue;
            const QString otherSlug = other.value.slug;
            if (satisfiedByInstalled(otherSlug)) {
                return fail(SkipReason::IncompatibleWithInstalled,
                            QStringLiteral("%1 is marked incompatible with %2, which is installed.").arg(label, other.value.title));
            }
            if (isChosen(otherSlug)) {
                return fail(
                    SkipReason::ConflictsWithChosen,
                    QStringLiteral("%1 is marked incompatible with %2, which Portal is already adding.").arg(label, other.value.title));
            }
        }

        // what has to come along: the table's own list first, then what Modrinth says is required
        m_inProgress.insert(slug);
        QStringList needed;
        if (entry)
            needed = entry->needsFor(m_loader);
        for (const ModrinthDependency& dependency : best->dependencies) {
            if (dependency.type != ModrinthDependency::Type::Required || dependency.projectId.isEmpty())
                continue;
            const Lookup<ModrinthProject>& dep = project(dependency.projectId);
            if (!dep.ok()) {
                m_inProgress.remove(slug);
                return fail(SkipReason::DependencyUnavailable,
                            QStringLiteral("%1 needs another mod (%2) that Modrinth could not describe.").arg(label, dependency.projectId));
            }
            if (!needed.contains(dep.value.slug))
                needed.append(dep.value.slug);
        }

        for (const QString& depSlug : needed) {
            if (m_inProgress.contains(depSlug) || isChosen(depSlug) || satisfiedByInstalled(depSlug))
                continue;
            const ModEntry* depEntry = m_table.find(depSlug);
            const QString depLabel = depEntry ? depEntry->name : depSlug;
            if (depth >= MaxDependencyDepth) {
                m_inProgress.remove(slug);
                return fail(SkipReason::DependencyUnavailable,
                            QStringLiteral("%1 needs %2, but the chain of requirements is too long to follow.").arg(label, depLabel));
            }
            if (depEntry) {
                const Ident me = identOf(*depEntry);
                QString with;
                if (const Ident* clash = installedConflicting(me)) {
                    m_inProgress.remove(slug);
                    return fail(SkipReason::DependencyUnavailable,
                                QStringLiteral("%1 needs %2, which does not work with %3, installed.").arg(label, depLabel, clash->label));
                }
                if (chosenConflicting(me, &with)) {
                    m_inProgress.remove(slug);
                    return fail(SkipReason::DependencyUnavailable,
                                QStringLiteral("%1 needs %2, which does not work with %3, already chosen.").arg(label, depLabel, with));
                }
            }
            SkipReason depReason = SkipReason::NoBuildForVersion;
            QString depDetail;
            if (!choose(depSlug, depEntry, slug, depth + 1, &depReason, &depDetail)) {
                m_inProgress.remove(slug);
                return fail(SkipReason::DependencyUnavailable, QStringLiteral("%1 needs %2: %3").arg(label, depLabel, depDetail));
            }
        }
        m_inProgress.remove(slug);

        const ModrinthFile* file = best->primaryFile();
        ChosenMod chosen;
        chosen.slug = proj.slug;
        chosen.name = entry ? entry->name : (proj.title.isEmpty() ? proj.slug : proj.title);
        chosen.role = entry ? modRoleId(entry->role) : QStringLiteral("library");
        chosen.tier = entry ? entry->tier : m_request.tier;
        chosen.projectId = proj.id;
        chosen.versionId = best->id;
        chosen.versionNumber = best->versionNumber;
        chosen.versionType = best->versionType;
        for (const QString& id : m_compat) {
            if (best->loaders.contains(id)) {
                chosen.buildLoader = id;
                break;
            }
        }
        chosen.fileName = file->fileName;
        chosen.url = file->url;
        chosen.sha1 = file->sha1;
        chosen.sha512 = file->sha512;
        chosen.size = file->size;
        chosen.license = entry && !entry->license.isEmpty() ? entry->license : proj.license;
        chosen.licenseNote = entry ? entry->licenseNote : QString();
        chosen.neededBy = neededBy;
        chosen.why = entry ? entry->notes : QStringLiteral("Needed by %1.").arg(neededBy);
        m_result.chosen.append(chosen);
        if (!note.isEmpty())
            m_result.notes.append(note);

        if (best->versionType != QLatin1String("release")) {
            m_result.warnings.append(QStringLiteral("%1 %2 is %3 %4 build: no release exists for Minecraft %5.")
                                         .arg(chosen.name, chosen.versionNumber,
                                              best->versionType == QLatin1String("alpha") ? QStringLiteral("an") : QStringLiteral("a"),
                                              best->versionType, m_request.minecraftVersion));
        }
        return true;
    }

    const ModTable& m_table;
    ModrinthSource& m_source;
    const ResolveRequest& m_request;
    ResolveResult& m_result;
    Loader m_loader = Loader::Fabric;
    QStringList m_compat;
    QList<Ident> m_installed;
    QHash<QString, Lookup<ModrinthProject>> m_projects;
    QHash<QString, Lookup<QList<ModrinthVersion>>> m_versions;
    QSet<QString> m_inProgress;
};

}  // namespace

QString skipReasonId(SkipReason reason)
{
    switch (reason) {
        case SkipReason::AlreadyInstalled:
            return QStringLiteral("already-installed");
        case SkipReason::ConflictsWithInstalled:
            return QStringLiteral("conflicts-with-installed");
        case SkipReason::ConflictsWithChosen:
            return QStringLiteral("conflicts-with-chosen");
        case SkipReason::TierNotSelected:
            return QStringLiteral("tier-not-selected");
        case SkipReason::LoaderNotSupported:
            return QStringLiteral("loader-not-supported");
        case SkipReason::NeedsShaderPacks:
            return QStringLiteral("needs-shader-packs");
        case SkipReason::SkippedWithShaderPacks:
            return QStringLiteral("skipped-with-shader-packs");
        case SkipReason::NeedsGpu:
            return QStringLiteral("needs-gpu");
        case SkipReason::NotOnModrinth:
            return QStringLiteral("not-on-modrinth");
        case SkipReason::ClientUnsupported:
            return QStringLiteral("client-unsupported");
        case SkipReason::NoBuildForVersion:
            return QStringLiteral("no-build-for-version");
        case SkipReason::OnlyUnstableBuilds:
            return QStringLiteral("only-unstable-builds");
        case SkipReason::NeedsOtherVersion:
            return QStringLiteral("needs-other-version");
        case SkipReason::DependencyUnavailable:
            return QStringLiteral("dependency-unavailable");
        case SkipReason::IncompatibleWithInstalled:
            return QStringLiteral("incompatible-with-installed");
        case SkipReason::LookupFailed:
            return QStringLiteral("lookup-failed");
    }
    return QString();
}

const ChosenMod* ResolveResult::findChosen(const QString& slug) const
{
    for (const ChosenMod& mod : chosen) {
        if (mod.slug == slug)
            return &mod;
    }
    return nullptr;
}

const SkippedMod* ResolveResult::findSkipped(const QString& slug) const
{
    for (const SkippedMod& mod : skipped) {
        if (mod.slug == slug)
            return &mod;
    }
    return nullptr;
}

ResolveResult ModResolver::resolve(const ResolveRequest& request) const
{
    ResolveResult result;
    result.requestedLoader = request.loader;
    result.effectiveLoader = request.loader;

    if (request.loader == Loader::Vanilla) {
        // The mods need a loader. Say what would be added, and let the user decide about the loader.
        result.effectiveLoader = Loader::Fabric;
        result.needsLoaderAdded = true;
        result.consentRequired = !request.fabricConsentGiven;
        result.consentText = QStringLiteral(
            "Portal's performance mods need a mod loader, and this instance has none. Adding Fabric Loader underneath leaves the game "
            "itself "
            "untouched, vanilla servers still accept it, and it can be removed again. Portal will not add it until you agree.");
    }

    if (request.minecraftVersion.trimmed().isEmpty()) {
        // every question to Modrinth would be about nothing, so none is asked
        result.warnings.append(QStringLiteral("The Minecraft version of this instance is unknown, so no mods were chosen."));
        return result;
    }

    Run run(m_table, m_source, request, result);
    run.run();
    return result;
}

}  // namespace Runtime
