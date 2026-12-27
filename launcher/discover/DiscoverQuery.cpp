// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverQuery.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>

namespace Discovery {

namespace {

QString encode(const QString& text)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(text));
}

QStringList asList(const QVariant& value)
{
    QStringList out;
    for (const QVariant& item : value.toList()) {
        const QString text = item.toString();
        if (!text.isEmpty() && !out.contains(text))
            out.append(text);
    }
    return out;
}

// Where a Modrinth category has the same meaning on CurseForge. Categories that
// do not appear here have no counterpart, and searching with one skips CurseForge.
const QHash<QString, int>& flameCategories()
{
    static const QHash<QString, int> table = {
        { "mod/adventure", 422 },       { "mod/decoration", 424 },   { "mod/equipment", 434 },    { "mod/food", 436 },
        { "mod/library", 421 },         { "mod/magic", 419 },        { "mod/mobs", 411 },         { "mod/optimization", 6814 },
        { "mod/storage", 420 },         { "mod/technology", 412 },   { "mod/transportation", 414 }, { "mod/utility", 5191 },
        { "mod/worldgen", 406 },
        { "modpack/adventure", 4475 },  { "modpack/combat", 4483 },  { "modpack/lightweight", 4481 }, { "modpack/magic", 4473 },
        { "modpack/multiplayer", 4484 }, { "modpack/quests", 4478 }, { "modpack/technology", 4472 },
        { "resourcepack/16x", 393 },    { "resourcepack/32x", 394 }, { "resourcepack/64x", 395 }, { "resourcepack/128x", 396 },
        { "resourcepack/256x", 397 },   { "resourcepack/512x+", 398 }, { "resourcepack/realistic", 400 }, { "resourcepack/modded", 4465 },
        { "resourcepack/fonts", 5244 }, { "resourcepack/vanilla-like", 403 },
        { "shader/realistic", 6553 },   { "shader/fantasy", 6554 },  { "shader/vanilla-like", 6555 },
        { "datapack/adventure", 6948 }, { "datapack/library", 6950 }, { "datapack/magic", 6952 }, { "datapack/technology", 6951 },
        { "datapack/utility", 6953 },
    };
    return table;
}

}  // namespace

bool knownType(const QString& type)
{
    return type == QLatin1String("mod") || type == QLatin1String("modpack") || type == QLatin1String("resourcepack") ||
           type == QLatin1String("shader") || type == QLatin1String("datapack");
}

bool usesLoader(const QString& type)
{
    return type == QLatin1String("mod") || type == QLatin1String("modpack");
}

Filters Filters::fromVariant(const QVariantMap& map)
{
    Filters f;
    if (map.contains(QStringLiteral("type")) && knownType(map.value(QStringLiteral("type")).toString()))
        f.type = map.value(QStringLiteral("type")).toString();
    const QString source = map.value(QStringLiteral("source")).toString();
    if (source == QLatin1String("modrinth") || source == QLatin1String("curseforge"))
        f.source = source;
    const QString sort = map.value(QStringLiteral("sort")).toString();
    if (sort == QLatin1String("downloads") || sort == QLatin1String("follows") || sort == QLatin1String("newest") || sort == QLatin1String("updated"))
        f.sort = sort;
    f.gameVersions = asList(map.value(QStringLiteral("gameVersions")));
    f.loaders = asList(map.value(QStringLiteral("loaders")));
    f.categories = asList(map.value(QStringLiteral("categories")));
    const QString environment = map.value(QStringLiteral("environment")).toString();
    if (environment == QLatin1String("client") || environment == QLatin1String("server"))
        f.environment = environment;
    f.openSource = map.value(QStringLiteral("openSource")).toBool();
    f.fitVersion = map.value(QStringLiteral("fitVersion")).toString();
    f.fitLoader = map.value(QStringLiteral("fitLoader")).toString();
    return f;
}

QStringList Filters::versionsWanted() const
{
    if (!fitVersion.isEmpty())
        return { fitVersion };
    return gameVersions;
}

QStringList Filters::loadersWanted() const
{
    if (!fitLoader.isEmpty() && usesLoader(type)) {
        QStringList out{ fitLoader };
        if (fitLoader == QLatin1String("quilt"))
            out.append(QStringLiteral("fabric"));
        return out;
    }
    QStringList out = loaders;
    if (usesLoader(type) && out.contains(QLatin1String("quilt")) && !out.contains(QLatin1String("fabric")))
        out.append(QStringLiteral("fabric"));
    return out;
}

bool Filters::curseforgeCanAnswer() const
{
    if (!environment.isEmpty() || openSource || sort == QLatin1String("follows"))
        return false;
    // CurseForge reads several categories as "any of", and the page means "all of".
    if (categories.size() > 1)
        return false;
    for (const QString& category : categories) {
        if (curseforgeCategoryId(type, category) == 0)
            return false;
    }
    const QStringList wanted = loadersWanted();
    if (!wanted.isEmpty() && !usesLoader(type))
        return false;
    for (const QString& loader : wanted) {
        if (curseforgeLoaderId(loader) == 0)
            return false;
    }
    return versionsWanted().size() <= 3;
}

QStringList Filters::curseforgeVersions() const
{
    const QStringList versions = versionsWanted();
    return versions.isEmpty() ? QStringList{ QString() } : versions;
}

QString modrinthGameVersion(const QString& version)
{
    static const QString pre = QStringLiteral(" Pre-Release ");
    QString out = version;
    if (out.contains(pre))
        out.replace(pre, QStringLiteral("-pre"));
    out.replace(QLatin1Char(' '), QLatin1Char('-'));
    return out;
}

QString modrinthFacets(const Filters& filters)
{
    QJsonArray groups;
    groups.append(QJsonArray{ QStringLiteral("project_type:") + filters.type });

    const QStringList versions = filters.versionsWanted();
    if (!versions.isEmpty()) {
        QJsonArray any;
        for (const QString& version : versions)
            any.append(QStringLiteral("versions:") + modrinthGameVersion(version));
        groups.append(any);
    }
    const QStringList loaders = filters.loadersWanted();
    if (!loaders.isEmpty()) {
        QJsonArray any;
        for (const QString& loader : loaders)
            any.append(QStringLiteral("categories:") + loader);
        groups.append(any);
    }
    // Each ticked category is its own group, so a result has to have all of them.
    for (const QString& category : filters.categories)
        groups.append(QJsonArray{ QStringLiteral("categories:") + category });

    if (filters.environment == QLatin1String("client"))
        groups.append(QJsonArray{ QStringLiteral("client_side:required"), QStringLiteral("client_side:optional") });
    else if (filters.environment == QLatin1String("server"))
        groups.append(QJsonArray{ QStringLiteral("server_side:required"), QStringLiteral("server_side:optional") });
    if (filters.openSource)
        groups.append(QJsonArray{ QStringLiteral("open_source:true") });

    return QString::fromUtf8(QJsonDocument(groups).toJson(QJsonDocument::Compact));
}

QUrl modrinthSearchUrl(const QString& base, const QString& query, const Filters& filters, int offset, int limit)
{
    QStringList parts;
    if (!query.trimmed().isEmpty())
        parts.append(QStringLiteral("query=") + encode(query.trimmed()));
    parts.append(QStringLiteral("facets=") + encode(modrinthFacets(filters)));
    const QString index = filters.sort == QLatin1String("relevance") ? QStringLiteral("relevance") : filters.sort;
    parts.append(QStringLiteral("index=") + index);
    parts.append(QStringLiteral("offset=%1").arg(offset));
    parts.append(QStringLiteral("limit=%1").arg(limit));
    return QUrl::fromEncoded((base + QStringLiteral("/search?") + parts.join(QLatin1Char('&'))).toUtf8());
}

int curseforgeClassId(const QString& type)
{
    if (type == QLatin1String("resourcepack"))
        return 12;
    if (type == QLatin1String("shader"))
        return 6552;
    if (type == QLatin1String("modpack"))
        return 4471;
    if (type == QLatin1String("datapack"))
        return 6945;
    return 6;
}

int curseforgeLoaderId(const QString& loader)
{
    if (loader == QLatin1String("forge"))
        return 1;
    if (loader == QLatin1String("fabric"))
        return 4;
    if (loader == QLatin1String("quilt"))
        return 5;
    if (loader == QLatin1String("neoforge"))
        return 6;
    return 0;
}

int curseforgeCategoryId(const QString& type, const QString& key)
{
    return flameCategories().value(type + QLatin1Char('/') + key, 0);
}

int curseforgeSortField(const QString& sort, bool hasQuery)
{
    if (sort == QLatin1String("downloads"))
        return 6;
    if (sort == QLatin1String("newest"))
        return 11;
    if (sort == QLatin1String("updated"))
        return 3;
    // With words typed, Featured keeps CurseForge's own text ranking; without, popularity is the useful default.
    return hasQuery ? 1 : 2;
}

QUrl curseforgeSearchUrl(const QString& base, const QString& query, const Filters& filters, const QString& gameVersion, int offset, int pageSize)
{
    QStringList parts;
    parts.append(QStringLiteral("gameId=432"));
    parts.append(QStringLiteral("classId=%1").arg(curseforgeClassId(filters.type)));
    parts.append(QStringLiteral("index=%1").arg(offset));
    parts.append(QStringLiteral("pageSize=%1").arg(pageSize));
    const bool hasQuery = !query.trimmed().isEmpty();
    if (hasQuery)
        parts.append(QStringLiteral("searchFilter=") + encode(query.trimmed()));
    parts.append(QStringLiteral("sortField=%1").arg(curseforgeSortField(filters.sort, hasQuery)));
    parts.append(QStringLiteral("sortOrder=desc"));
    if (!gameVersion.isEmpty())
        parts.append(QStringLiteral("gameVersion=") + encode(gameVersion));
    const QStringList loaders = filters.loadersWanted();
    if (!loaders.isEmpty() && usesLoader(filters.type)) {
        QStringList ids;
        for (const QString& loader : loaders) {
            const int id = curseforgeLoaderId(loader);
            if (id != 0)
                ids.append(QString::number(id));
        }
        if (!ids.isEmpty())
            parts.append(QStringLiteral("modLoaderTypes=") + encode(QStringLiteral("[") + ids.join(QLatin1Char(',')) + QStringLiteral("]")));
    }
    if (filters.categories.size() == 1) {
        const int id = curseforgeCategoryId(filters.type, filters.categories.constFirst());
        if (id != 0)
            parts.append(QStringLiteral("categoryId=%1").arg(id));
    }
    return QUrl::fromEncoded((base + QStringLiteral("/mods/search?") + parts.join(QLatin1Char('&'))).toUtf8());
}

QString VersionScope::key() const
{
    return all() ? QString() : game + QLatin1Char('|') + loaders.join(QLatin1Char(','));
}

VersionScope versionScope(const QString& type, const QString& mcVersion, const QString& loader)
{
    VersionScope scope;
    if (type == QLatin1String("modpack"))
        return scope;
    scope.game = mcVersion;
    // Only mods are made for a loader; a shader's "loaders" are Iris and OptiFine.
    if (type == QLatin1String("mod") && !loader.isEmpty()) {
        scope.loaders.append(loader);
        if (loader == QLatin1String("quilt"))
            scope.loaders.append(QStringLiteral("fabric"));
    }
    // Most data packs are there as a mod as well, and Modrinth tells the two apart by this. CurseForge has no such loader.
    if (type == QLatin1String("datapack"))
        scope.loaders.append(QStringLiteral("datapack"));
    return scope;
}

QUrl modrinthVersionsUrl(const QString& base, const QString& projectId, const VersionScope& scope)
{
    QString url = base + QStringLiteral("/project/") + encode(projectId) + QStringLiteral("/version?include_changelog=false");
    if (!scope.game.isEmpty())
        url += QStringLiteral("&game_versions=") + encode(QString::fromUtf8(QJsonDocument(QJsonArray{ modrinthGameVersion(scope.game) }).toJson(QJsonDocument::Compact)));
    if (!scope.loaders.isEmpty())
        url += QStringLiteral("&loaders=") + encode(QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(scope.loaders)).toJson(QJsonDocument::Compact)));
    return QUrl::fromEncoded(url.toUtf8());
}

QUrl curseforgeFilesUrl(const QString& base, const QString& modId, const VersionScope& scope, int index, int pageSize)
{
    QString url = base + QStringLiteral("/mods/") + encode(modId) + QStringLiteral("/files?pageSize=%1&index=%2").arg(pageSize).arg(index);
    if (!scope.game.isEmpty())
        url += QStringLiteral("&gameVersion=") + encode(scope.game);
    // CurseForge takes one loader. Quilt runs Fabric's builds too, so an instance with two
    // usable loaders is asked by game version alone and the fit is told build by build.
    const int loader = scope.loaders.size() == 1 ? curseforgeLoaderId(scope.loaders.constFirst()) : 0;
    if (loader != 0)
        url += QStringLiteral("&modLoaderType=%1").arg(loader);
    return QUrl::fromEncoded(url.toUtf8());
}

QStringList categoryKeys(const QString& type)
{
    static const QStringList mods = { "adventure",  "cursed",         "decoration", "economy",    "equipment", "food",      "game-mechanics",
                                      "library",    "magic",          "management", "minigame",   "mobs",      "optimization", "social",
                                      "storage",    "technology",     "transportation", "utility", "worldgen" };
    static const QStringList packs = { "adventure", "challenging", "combat", "kitchen-sink", "lightweight", "magic", "multiplayer", "optimization", "quests", "technology" };
    static const QStringList resources = { "8x-",      "16x",       "32x",        "64x",        "128x",     "256x",   "512x+",       "audio",
                                           "blocks",   "combat",    "core-shaders", "cursed",   "decoration", "entities", "environment", "equipment",
                                           "fonts",    "gui",       "items",      "locale",     "modded",   "models", "realistic",   "simplistic",
                                           "themed",   "tweaks",    "utility",    "vanilla-like" };
    static const QStringList shaders = { "atmosphere",  "bloom",   "cartoon",  "colored-lighting", "cursed",  "fantasy", "foliage", "path-tracing", "pbr",
                                         "potato",      "low",     "medium",   "high",             "realistic", "reflections", "screenshot", "semi-realistic",
                                         "shadows",     "vanilla-like" };
    static const QStringList datapacks = { "adventure", "cursed",    "decoration", "equipment", "food",     "game-mechanics", "library", "magic",
                                           "mobs",      "optimization", "storage", "technology", "transportation", "utility",   "worldgen" };
    if (type == QLatin1String("modpack"))
        return packs;
    if (type == QLatin1String("resourcepack"))
        return resources;
    if (type == QLatin1String("shader"))
        return shaders;
    if (type == QLatin1String("datapack"))
        return datapacks;
    return mods;
}

}  // namespace Discovery
