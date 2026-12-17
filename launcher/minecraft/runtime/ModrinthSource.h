// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  What the resolver needs from Modrinth, as plain values, and the interface it
 *  asks through. The real client is ModrinthClient; tests use a fake that reads
 *  answers recorded from the live API.
 */
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>
#include <utility>

#include "minecraft/runtime/LoaderNeeds.h"

namespace Runtime {

struct ModrinthFile {
    QString url;
    QString fileName;
    QString sha1;
    QString sha512;
    qint64 size = 0;
    bool primary = false;
};

struct ModrinthDependency {
    enum class Type { Required, Optional, Incompatible, Embedded, Unknown };

    QString projectId;
    QString versionId;
    QString fileName;
    Type type = Type::Unknown;
};

struct ModrinthVersion {
    QString id;
    QString projectId;
    QString name;
    QString versionNumber;
    /** "release", "beta" or "alpha" */
    QString versionType;
    QDateTime published;
    QStringList loaders;
    QStringList gameVersions;
    QList<ModrinthFile> files;
    QList<ModrinthDependency> dependencies;

    /** The file flagged primary, else the first one. Null when the version has no files. */
    const ModrinthFile* primaryFile() const;
    bool isRelease() const { return versionType == QLatin1String("release"); }
};

struct ModrinthProject {
    QString id;
    QString slug;
    QString title;
    /** "mod", "modpack", "resourcepack", "shader" ... */
    QString projectType;
    QStringList loaders;
    QStringList gameVersions;
    /** SPDX id when Modrinth has one, else the license name. */
    QString license;
    QString clientSide;
    QString serverSide;
    QString status;
};

/** Parsers for the API's JSON. Return nullopt for anything that is not what it should be. */
std::optional<ModrinthProject> parseModrinthProject(const QByteArray& json);
std::optional<QList<ModrinthVersion>> parseModrinthVersions(const QByteArray& json);

template <class T>
struct Lookup {
    enum class Status {
        Ok,
        NotFound,  // the API answered, and there is no such thing
        Failed,    // no answer, or one we cannot read: try again later
    };

    Status status = Status::Failed;
    T value{};
    QString error;

    bool ok() const { return status == Status::Ok; }
    static Lookup success(T v)
    {
        Lookup l;
        l.status = Status::Ok;
        l.value = std::move(v);
        return l;
    }
    static Lookup notFound(const QString& why)
    {
        Lookup l;
        l.status = Status::NotFound;
        l.error = why;
        return l;
    }
    static Lookup failed(const QString& why)
    {
        Lookup l;
        l.status = Status::Failed;
        l.error = why;
        return l;
    }
};

/**
 * The questions the resolver asks. Calls may block on the network, so the
 * launcher runs the resolver on a worker thread. An implementation may be used
 * from one thread at a time.
 */
class ModrinthSource {
   public:
    virtual ~ModrinthSource() = default;

    /** GET /project/<id or slug> */
    virtual Lookup<ModrinthProject> project(const QString& idOrSlug) = 0;
    /**
     * GET /project/<id or slug>/version?loaders=[...]&game_versions=[...]
     * Files of any of the listed loaders for exactly that game version. The list
     * is as the API gives it, newest first is likely but not promised.
     */
    virtual Lookup<QList<ModrinthVersion>> versions(const QString& idOrSlug, const QStringList& loaders, const QString& gameVersion) = 0;
    /**
     * Which loader and game versions the jar itself asks for; Modrinth does not say. The answer is
     * empty for a jar that asks for nothing, or that cannot be read. A source without jars keeps this.
     */
    virtual Lookup<LoaderNeeds> declaredNeeds(const ModrinthFile& file)
    {
        Q_UNUSED(file)
        return Lookup<LoaderNeeds>::success({});
    }
};

}  // namespace Runtime
