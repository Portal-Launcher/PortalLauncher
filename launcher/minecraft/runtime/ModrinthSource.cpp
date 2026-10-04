// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/ModrinthSource.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Runtime {

namespace {

QStringList stringList(const QJsonValue& value)
{
    QStringList out;
    const QJsonArray array = value.toArray();
    out.reserve(array.size());
    for (const QJsonValue& item : array)
        out.append(item.toString());
    return out;
}

ModrinthDependency::Type dependencyType(const QString& text)
{
    if (text == QLatin1String("required"))
        return ModrinthDependency::Type::Required;
    if (text == QLatin1String("optional"))
        return ModrinthDependency::Type::Optional;
    if (text == QLatin1String("incompatible"))
        return ModrinthDependency::Type::Incompatible;
    if (text == QLatin1String("embedded"))
        return ModrinthDependency::Type::Embedded;
    return ModrinthDependency::Type::Unknown;
}

std::optional<ModrinthVersion> versionFrom(const QJsonObject& object)
{
    ModrinthVersion version;
    version.id = object.value(QLatin1String("id")).toString();
    if (version.id.isEmpty())
        return std::nullopt;
    version.projectId = object.value(QLatin1String("project_id")).toString();
    version.name = object.value(QLatin1String("name")).toString();
    version.versionNumber = object.value(QLatin1String("version_number")).toString();
    version.versionType = object.value(QLatin1String("version_type")).toString();
    version.published = QDateTime::fromString(object.value(QLatin1String("date_published")).toString(), Qt::ISODateWithMs);
    if (!version.published.isValid())
        version.published = QDateTime::fromString(object.value(QLatin1String("date_published")).toString(), Qt::ISODate);
    version.loaders = stringList(object.value(QLatin1String("loaders")));
    version.gameVersions = stringList(object.value(QLatin1String("game_versions")));

    const QJsonArray files = object.value(QLatin1String("files")).toArray();
    for (const QJsonValue& value : files) {
        const QJsonObject file = value.toObject();
        ModrinthFile parsed;
        parsed.url = file.value(QLatin1String("url")).toString();
        parsed.fileName = file.value(QLatin1String("filename")).toString();
        const QJsonObject hashes = file.value(QLatin1String("hashes")).toObject();
        parsed.sha1 = hashes.value(QLatin1String("sha1")).toString();
        parsed.sha512 = hashes.value(QLatin1String("sha512")).toString();
        parsed.size = static_cast<qint64>(file.value(QLatin1String("size")).toDouble());
        parsed.primary = file.value(QLatin1String("primary")).toBool();
        version.files.append(parsed);
    }

    const QJsonArray dependencies = object.value(QLatin1String("dependencies")).toArray();
    for (const QJsonValue& value : dependencies) {
        const QJsonObject dependency = value.toObject();
        ModrinthDependency parsed;
        parsed.projectId = dependency.value(QLatin1String("project_id")).toString();
        parsed.versionId = dependency.value(QLatin1String("version_id")).toString();
        parsed.fileName = dependency.value(QLatin1String("file_name")).toString();
        parsed.type = dependencyType(dependency.value(QLatin1String("dependency_type")).toString());
        version.dependencies.append(parsed);
    }
    return version;
}

}  // namespace

const ModrinthFile* ModrinthVersion::primaryFile() const
{
    for (const ModrinthFile& file : files) {
        if (file.primary)
            return &file;
    }
    return files.isEmpty() ? nullptr : &files.first();
}

std::optional<ModrinthProject> parseModrinthProject(const QByteArray& json)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return std::nullopt;
    const QJsonObject object = doc.object();

    ModrinthProject project;
    project.id = object.value(QLatin1String("id")).toString();
    project.slug = object.value(QLatin1String("slug")).toString();
    if (project.id.isEmpty() || project.slug.isEmpty())
        return std::nullopt;
    project.title = object.value(QLatin1String("title")).toString();
    project.projectType = object.value(QLatin1String("project_type")).toString();
    project.loaders = stringList(object.value(QLatin1String("loaders")));
    project.gameVersions = stringList(object.value(QLatin1String("game_versions")));
    const QJsonObject license = object.value(QLatin1String("license")).toObject();
    project.license = license.value(QLatin1String("id")).toString();
    if (project.license.isEmpty())
        project.license = license.value(QLatin1String("name")).toString();
    project.clientSide = object.value(QLatin1String("client_side")).toString();
    project.serverSide = object.value(QLatin1String("server_side")).toString();
    project.status = object.value(QLatin1String("status")).toString();
    return project;
}

std::optional<QList<ModrinthVersion>> parseModrinthVersions(const QByteArray& json)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !doc.isArray())
        return std::nullopt;
    QList<ModrinthVersion> versions;
    const QJsonArray array = doc.array();
    versions.reserve(array.size());
    for (const QJsonValue& value : array) {
        const std::optional<ModrinthVersion> version = versionFrom(value.toObject());
        if (!version)
            return std::nullopt;
        versions.append(*version);
    }
    return versions;
}

}  // namespace Runtime
