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
    // instance's needs taken in. Quilt runs Fabric mods too.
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

// The category keys offered for each kind of content, in the order they are shown.
QStringList categoryKeys(const QString& type);

}  // namespace Discovery
