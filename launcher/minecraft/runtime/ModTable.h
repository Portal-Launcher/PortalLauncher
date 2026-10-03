// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  The table of candidate optimisation mods (src/resources/mods.json, shipped
 *  as a Qt resource) and the record of what was checked against Modrinth
 *  (src/resources/verified.json, written by tools/fetch_fixtures.cpp).
 *
 *  mods.json, schema 1
 *  -------------------
 *  {
 *    "schema": 1,
 *    "aliases": { "<slug>": ["mod id", ...] },   // extra mod ids that count as having that project
 *    "mods": [ { ...entry... }, ... ]            // the order is the priority
 *  }
 *
 *  An entry:
 *    slug                 Modrinth slug. Required, unique.
 *    name                 Display name.
 *    role                 renderer, logic, memory, startup, culling, batching, input,
 *                         lighting, worldgen, network, farview or shaders.
 *    tier                 safe, more or optional. A request for a tier includes the ones
 *                         before it. safe is behaviour preserving and widely used, more
 *                         is moderate risk or niche, optional is opt in only.
 *    loaders              fabric, quilt, forge, neoforge: where this entry is a candidate.
 *    modIds               the ids the mod declares in its own metadata, for spotting it
 *                         among the installed mods.
 *    conflicts            { "modIds": [...], "slugs": [...] }: when one of these is
 *                         installed or already chosen, this entry is skipped.
 *    requires             { "fabric": ["slug"], "*": ["slug"] }: projects to add along with
 *                         it, on top of what Modrinth lists as required dependencies.
 *    needsShaderPacks     only when the instance has shader packs (and then first).
 *    skipWithShaderPacks  never when the instance has shader packs.
 *    gpu                  "nvidia", "amd" or "intel": only on a PC with that GPU.
 *    allowAlpha           the author labels every build alpha, allow them anyway.
 *    license, licenseNote the SPDX id as Modrinth shows it, and what a person must know.
 *    notes                why it is in the table.
 *
 *  Entries with an unreadable field are dropped and reported in errors(); the
 *  others stay usable, so a typo in one line never turns the whole layer off.
 */
#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include <optional>

#include "minecraft/runtime/RuntimeTypes.h"

namespace Runtime {

enum class ModRole {
    Renderer,
    Logic,
    Memory,
    Startup,
    Culling,
    Batching,
    Input,
    Lighting,
    Worldgen,
    Network,
    FarView,
    Shaders,
};

QString modRoleId(ModRole role);
std::optional<ModRole> modRoleFromId(const QString& id);
QList<ModRole> allModRoles();

/** Ordered: asking for More includes Safe, asking for Optional includes both. */
enum class ModTier {
    Safe = 0,
    More = 1,
    Optional = 2,
};

QString modTierId(ModTier tier);
std::optional<ModTier> modTierFromId(const QString& id);

struct ModConflicts {
    QStringList modIds;
    QStringList slugs;
};

struct ModEntry {
    QString slug;
    QString name;
    ModRole role = ModRole::Renderer;
    ModTier tier = ModTier::Safe;
    QList<Loader> loaders;
    QStringList modIds;
    ModConflicts conflicts;
    /** loader id or "*" -> slugs */
    QMap<QString, QStringList> needs;
    bool needsShaderPacks = false;
    bool skipWithShaderPacks = false;
    bool allowAlpha = false;
    std::optional<GpuVendor> gpu;
    QString license;
    QString licenseNote;
    QString notes;

    bool supports(Loader loader) const { return loaders.contains(loader); }
    QStringList needsFor(Loader loader) const;
};

class ModTable {
   public:
    /** The table shipped inside the library. */
    static ModTable builtIn();
    static ModTable fromJson(const QByteArray& json);
    static ModTable fromFile(const QString& path);

    bool isValid() const { return m_errors.isEmpty(); }
    /** Readable problems, each naming the entry and the field. */
    QStringList errors() const { return m_errors; }

    const QList<ModEntry>& mods() const { return m_mods; }
    const ModEntry* find(const QString& slug) const;
    /** Mod ids (and the slug itself) that mean the project is present, in comparison form. */
    QStringList satisfiers(const QString& slug) const;

    /** Lower case without dashes and underscores: "cloth-config" and "cloth_config" are the same id. */
    static QString normalizeId(const QString& text);

   private:
    QList<ModEntry> m_mods;
    QMap<QString, QStringList> m_aliases;
    QStringList m_errors;
};

/** What the Modrinth check found, per mod, loader and game version. */
class ModVerification {
   public:
    static ModVerification builtIn();
    static ModVerification fromJson(const QByteArray& json);

    bool isValid() const { return m_valid; }
    QString verifiedOn() const { return m_verifiedOn; }
    /** The game versions that were checked for a loader id. */
    QStringList checkedVersions(const QString& loaderId) const { return m_checked.value(loaderId); }
    /** "release", "beta" or "alpha": the best build found. Empty when there is none. */
    QString bestBuild(const QString& slug, const QString& loaderId, const QString& gameVersion) const;
    /** Game versions with a build for this mod and loader, in the order they were checked. */
    QStringList versionsWithBuild(const QString& slug, const QString& loaderId) const;
    QStringList slugs() const { return m_builds.keys(); }

   private:
    bool m_valid = false;
    QString m_verifiedOn;
    QMap<QString, QStringList> m_checked;
    // slug -> loader id -> game version -> type
    QMap<QString, QMap<QString, QMap<QString, QString>>> m_builds;
};

}  // namespace Runtime
