// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/ModTable.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

// the tables are Qt resources, and a static library does not run their initializer by itself
static void initRuntimeResources()
{
    Q_INIT_RESOURCE(portal_runtime);
}

namespace Runtime {

namespace {

QByteArray readResource(const QString& path)
{
    initRuntimeResources();
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QStringList stringsOf(const QJsonValue& value, bool* ok)
{
    QStringList out;
    if (value.isUndefined() || value.isNull())
        return out;
    if (!value.isArray()) {
        *ok = false;
        return out;
    }
    for (const QJsonValue& item : value.toArray()) {
        if (!item.isString()) {
            *ok = false;
            continue;
        }
        out.append(item.toString());
    }
    return out;
}

}  // namespace

QString modRoleId(ModRole role)
{
    switch (role) {
        case ModRole::Renderer:
            return QStringLiteral("renderer");
        case ModRole::Logic:
            return QStringLiteral("logic");
        case ModRole::Memory:
            return QStringLiteral("memory");
        case ModRole::Startup:
            return QStringLiteral("startup");
        case ModRole::Culling:
            return QStringLiteral("culling");
        case ModRole::Batching:
            return QStringLiteral("batching");
        case ModRole::Input:
            return QStringLiteral("input");
        case ModRole::Lighting:
            return QStringLiteral("lighting");
        case ModRole::Worldgen:
            return QStringLiteral("worldgen");
        case ModRole::Network:
            return QStringLiteral("network");
        case ModRole::FarView:
            return QStringLiteral("farview");
        case ModRole::Shaders:
            return QStringLiteral("shaders");
    }
    return QStringLiteral("renderer");
}

QList<ModRole> allModRoles()
{
    return { ModRole::Renderer, ModRole::Logic,    ModRole::Memory,   ModRole::Startup, ModRole::Culling, ModRole::Batching,
             ModRole::Input,    ModRole::Lighting, ModRole::Worldgen, ModRole::Network, ModRole::FarView, ModRole::Shaders };
}

std::optional<ModRole> modRoleFromId(const QString& id)
{
    const QString lower = id.trimmed().toLower();
    for (ModRole role : allModRoles()) {
        if (modRoleId(role) == lower)
            return role;
    }
    return std::nullopt;
}

QString modTierId(ModTier tier)
{
    switch (tier) {
        case ModTier::Safe:
            return QStringLiteral("safe");
        case ModTier::More:
            return QStringLiteral("more");
        case ModTier::Optional:
            return QStringLiteral("optional");
    }
    return QStringLiteral("safe");
}

std::optional<ModTier> modTierFromId(const QString& id)
{
    const QString lower = id.trimmed().toLower();
    for (ModTier tier : { ModTier::Safe, ModTier::More, ModTier::Optional }) {
        if (modTierId(tier) == lower)
            return tier;
    }
    return std::nullopt;
}

QStringList ModEntry::needsFor(Loader loader) const
{
    QStringList out = needs.value(QStringLiteral("*"));
    for (const QString& other : needs.value(loaderId(loader))) {
        if (!out.contains(other))
            out.append(other);
    }
    return out;
}

QString ModTable::normalizeId(const QString& text)
{
    QString out = text.trimmed().toLower();
    out.remove(QLatin1Char('-'));
    out.remove(QLatin1Char('_'));
    return out;
}

ModTable ModTable::builtIn()
{
    return fromJson(readResource(QStringLiteral(":/minecraft/runtime/mods.json")));
}

ModTable ModTable::fromFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        ModTable table;
        table.m_errors.append(QStringLiteral("cannot read %1: %2").arg(path, file.errorString()));
        return table;
    }
    return fromJson(file.readAll());
}

ModTable ModTable::fromJson(const QByteArray& json)
{
    ModTable table;
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject()) {
        table.m_errors.append(QStringLiteral("not valid JSON: %1 (at byte %2)").arg(parse.errorString()).arg(parse.offset));
        return table;
    }
    const QJsonObject root = doc.object();
    if (root.value(QLatin1String("schema")).toInt(-1) != 1) {
        table.m_errors.append(QStringLiteral("\"schema\" must be 1; this table was written for a different version of Portal"));
        return table;
    }

    const QJsonObject aliases = root.value(QLatin1String("aliases")).toObject();
    for (auto it = aliases.constBegin(); it != aliases.constEnd(); ++it) {
        bool ok = true;
        QStringList ids = stringsOf(it.value(), &ok);
        if (!ok) {
            table.m_errors.append(QStringLiteral("aliases.%1 must be a list of strings").arg(it.key()));
            continue;
        }
        table.m_aliases.insert(it.key(), ids);
    }

    const QJsonValue modsValue = root.value(QLatin1String("mods"));
    if (!modsValue.isArray()) {
        table.m_errors.append(QStringLiteral("\"mods\" must be a list"));
        return table;
    }

    QSet<QString> seen;
    const QJsonArray mods = modsValue.toArray();
    for (int index = 0; index < mods.size(); ++index) {
        const QJsonObject object = mods.at(index).toObject();
        const QString slug = object.value(QLatin1String("slug")).toString().trimmed();
        const QString where = slug.isEmpty() ? QStringLiteral("mods[%1]").arg(index) : QStringLiteral("mods[%1] (%2)").arg(index).arg(slug);
        QStringList problems;

        ModEntry entry;
        entry.slug = slug;
        if (slug.isEmpty())
            problems.append(QStringLiteral("slug is missing"));
        else if (seen.contains(slug))
            problems.append(QStringLiteral("slug %1 appears twice").arg(slug));
        entry.name = object.value(QLatin1String("name")).toString(slug);

        const std::optional<ModRole> role = modRoleFromId(object.value(QLatin1String("role")).toString());
        if (role)
            entry.role = *role;
        else
            problems.append(
                QStringLiteral("role \"%1\" is not one of the known roles").arg(object.value(QLatin1String("role")).toString()));

        const std::optional<ModTier> tier = modTierFromId(object.value(QLatin1String("tier")).toString());
        if (tier)
            entry.tier = *tier;
        else
            problems.append(
                QStringLiteral("tier \"%1\" must be safe, more or optional").arg(object.value(QLatin1String("tier")).toString()));

        bool ok = true;
        for (const QString& id : stringsOf(object.value(QLatin1String("loaders")), &ok)) {
            const std::optional<Loader> loader = loaderFromId(id);
            if (!loader || *loader == Loader::Vanilla)
                problems.append(QStringLiteral("loader \"%1\" must be fabric, quilt, forge or neoforge").arg(id));
            else if (!entry.loaders.contains(*loader))
                entry.loaders.append(*loader);
        }
        if (!ok)
            problems.append(QStringLiteral("loaders must be a list of strings"));
        else if (entry.loaders.isEmpty() && problems.isEmpty())
            problems.append(QStringLiteral("loaders is empty, so the entry could never be used"));

        ok = true;
        entry.modIds = stringsOf(object.value(QLatin1String("modIds")), &ok);
        if (!ok)
            problems.append(QStringLiteral("modIds must be a list of strings"));

        const QJsonObject conflicts = object.value(QLatin1String("conflicts")).toObject();
        ok = true;
        entry.conflicts.modIds = stringsOf(conflicts.value(QLatin1String("modIds")), &ok);
        entry.conflicts.slugs = stringsOf(conflicts.value(QLatin1String("slugs")), &ok);
        if (!ok)
            problems.append(QStringLiteral("conflicts.modIds and conflicts.slugs must be lists of strings"));
        if (!slug.isEmpty() && entry.conflicts.slugs.contains(slug))
            problems.append(QStringLiteral("conflicts lists the entry itself"));

        const QJsonObject requires_ = object.value(QLatin1String("requires")).toObject();
        for (auto it = requires_.constBegin(); it != requires_.constEnd(); ++it) {
            ok = true;
            const QStringList slugs = stringsOf(it.value(), &ok);
            if (!ok)
                problems.append(QStringLiteral("requires.%1 must be a list of strings").arg(it.key()));
            else if (it.key() != QLatin1String("*") && !loaderFromId(it.key()))
                problems.append(QStringLiteral("requires.%1 is not a loader id or *").arg(it.key()));
            else
                entry.needs.insert(it.key(), slugs);
        }

        entry.needsShaderPacks = object.value(QLatin1String("needsShaderPacks")).toBool();
        entry.skipWithShaderPacks = object.value(QLatin1String("skipWithShaderPacks")).toBool();
        entry.allowAlpha = object.value(QLatin1String("allowAlpha")).toBool();
        if (entry.needsShaderPacks && entry.skipWithShaderPacks)
            problems.append(QStringLiteral("needsShaderPacks and skipWithShaderPacks together can never be true"));

        const QString gpu = object.value(QLatin1String("gpu")).toString();
        if (!gpu.isEmpty()) {
            const std::optional<GpuVendor> vendor = gpuVendorFromId(gpu);
            if (!vendor || *vendor == GpuVendor::Unknown || *vendor == GpuVendor::Other)
                problems.append(QStringLiteral("gpu \"%1\" must be nvidia, amd or intel").arg(gpu));
            else
                entry.gpu = *vendor;
        }
        entry.license = object.value(QLatin1String("license")).toString();
        entry.licenseNote = object.value(QLatin1String("licenseNote")).toString();
        entry.notes = object.value(QLatin1String("notes")).toString();

        if (!problems.isEmpty()) {
            for (const QString& problem : problems)
                table.m_errors.append(where + QStringLiteral(": ") + problem);
            continue;
        }
        seen.insert(slug);
        table.m_mods.append(entry);
    }
    return table;
}

const ModEntry* ModTable::find(const QString& slug) const
{
    for (const ModEntry& entry : m_mods) {
        if (entry.slug == slug)
            return &entry;
    }
    return nullptr;
}

QStringList ModTable::satisfiers(const QString& slug) const
{
    QStringList out{ normalizeId(slug) };
    for (const QString& id : m_aliases.value(slug))
        out.append(normalizeId(id));
    if (const ModEntry* entry = find(slug)) {
        for (const QString& id : entry->modIds)
            out.append(normalizeId(id));
    }
    out.removeDuplicates();
    return out;
}

ModVerification ModVerification::builtIn()
{
    return fromJson(readResource(QStringLiteral(":/minecraft/runtime/verified.json")));
}

ModVerification ModVerification::fromJson(const QByteArray& json)
{
    ModVerification verification;
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject())
        return verification;
    const QJsonObject root = doc.object();
    verification.m_verifiedOn = root.value(QLatin1String("verifiedOn")).toString();

    const QJsonObject minecraft = root.value(QLatin1String("minecraft")).toObject();
    for (auto it = minecraft.constBegin(); it != minecraft.constEnd(); ++it) {
        QStringList versions;
        for (const QJsonValue& value : it.value().toArray())
            versions.append(value.toString());
        verification.m_checked.insert(it.key(), versions);
    }

    const QJsonObject mods = root.value(QLatin1String("mods")).toObject();
    for (auto mod = mods.constBegin(); mod != mods.constEnd(); ++mod) {
        const QJsonObject loaders = mod.value().toObject();
        for (auto loader = loaders.constBegin(); loader != loaders.constEnd(); ++loader) {
            const QJsonObject versions = loader.value().toObject();
            for (auto version = versions.constBegin(); version != versions.constEnd(); ++version)
                verification.m_builds[mod.key()][loader.key()].insert(version.key(), version.value().toString());
        }
        // a mod with no build anywhere is still a mod that was checked
        verification.m_builds[mod.key()];
    }
    verification.m_valid = !verification.m_verifiedOn.isEmpty() && !mods.isEmpty();
    return verification;
}

QString ModVerification::bestBuild(const QString& slug, const QString& loaderId, const QString& gameVersion) const
{
    return m_builds.value(slug).value(loaderId).value(gameVersion);
}

QStringList ModVerification::versionsWithBuild(const QString& slug, const QString& loaderId) const
{
    QStringList out;
    const QMap<QString, QString> found = m_builds.value(slug).value(loaderId);
    for (const QString& version : m_checked.value(loaderId)) {
        if (found.contains(version))
            out.append(version);
    }
    return out;
}

}  // namespace Runtime
