// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

// What the Discover page asks of Modrinth and CurseForge, as plain functions that
// turn the page's filters into request addresses. Nothing here touches the network.
namespace Discovery {

// The five kinds of content, by the key the page uses.
bool knownType(const QString& type);
// Mods and modpacks run on a loader; resource packs and data packs do not.
bool usesLoader(const QString& type);

struct Filters {
    QString type = QStringLiteral("mod");
    QString source = QStringLiteral("all");
    QString sort = QStringLiteral("relevance");
    QStringList gameVersions;
    QStringList loaders;
    QStringList categories;
    QString environment;
    bool openSource = false;
    // Set when the page was opened for an instance: what that instance runs, as the
    // site names them ("1.21.1", "fabric"; the loader is empty for vanilla).
    QString fitVersion;
    QString fitLoader;

    static Filters fromVariant(const QVariantMap& map);

    // The game versions and loaders a search should hold results to, with the
    // instance's needs taken in, and every loader whose mods run there.
    QStringList versionsWanted() const;
    QStringList loadersWanted() const;
    // CurseForge cannot express every filter. When it cannot, it is left out of the
    // search rather than shown results that do not match.
    bool curseforgeCanAnswer() const;
    bool modrinthCanAnswer() const { return true; }
    // One CurseForge search per game version, since it takes only one. Empty means any.
    QStringList curseforgeVersions() const;
};

// How a Prism-style game version name is written on Modrinth ("1.21 Pre-Release 1" is "1.21-pre1").
QString modrinthGameVersion(const QString& version);

QString modrinthFacets(const Filters& filters);
QUrl modrinthSearchUrl(const QString& base, const QString& query, const Filters& filters, int offset, int limit);

int curseforgeClassId(const QString& type);
int curseforgeLoaderId(const QString& loader);
// The CurseForge category that means the same as a Modrinth one, or 0 when there is none.
int curseforgeCategoryId(const QString& type, const QString& key);
int curseforgeSortField(const QString& sort, bool hasQuery);
QUrl curseforgeSearchUrl(const QString& base, const QString& query, const Filters& filters, const QString& gameVersion, int offset, int pageSize);

// The part of a project's version list one instance can use: the builds for its game
// version and, for mods, its loader. Asking only for these keeps a list of a
// thousand builds down to a few dozen. `all()` is true when nothing narrows it.
struct VersionScope {
    // As the instance names its game version ("1.21.1"); empty for any.
    QString game;
    // The loaders whose builds the instance can run ("quilt" and "fabric" for Quilt); empty for any.
    QStringList loaders;

    bool all() const { return game.isEmpty() && loaders.isEmpty(); }
    // Tells one scope from another: "" for every version, else "1.21.1|fabric".
    QString key() const;
};

// What a page of `type` opened for an instance on `mcVersion` and `loader` asks for.
// A modpack is its own instance, so its list is never narrowed.
VersionScope versionScope(const QString& type, const QString& mcVersion, const QString& loader);

// A project's version list on Modrinth, without the changelogs (each is read when
// its row is opened) and held to the scope.
QUrl modrinthVersionsUrl(const QString& base, const QString& projectId, const VersionScope& scope);
// The same from CurseForge, which gives its files a page at a time, newest first.
QUrl curseforgeFilesUrl(const QString& base, const QString& modId, const VersionScope& scope, int index = 0, int pageSize = 50);

// The category keys offered for each kind of content, in the order they are shown.
QStringList categoryKeys(const QString& type);

}  // namespace Discovery
