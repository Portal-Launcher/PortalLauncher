// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include "modplatform/ModIndex.h"

// Turns what Modrinth and CurseForge answer into the rows the Discover page
// shows. Parsing only: no requests are made and nothing is written.
namespace Discovery {

// Pictures are fetched through the "discover" image provider, which keeps them on disk.
QString imageUrl(const QString& remote);
// The address behind such a url, or the text itself when it is not one.
QString remoteImageUrl(const QString& id);

qint64 isoMillis(const QString& text);
// Dotted game versions sorted newest first; names that are not numbers (snapshots) go last.
QStringList sortedNewestFirst(const QStringList& versions);
// "LicenseRef-All-Rights-Reserved" and friends in words.
QString licenseText(const QString& id, const QString& name);

struct Page {
    bool valid = false;
    QList<QVariantMap> hits;
    qint64 total = 0;
};

// One search result as the page reads it. `type` is what the search was for.
QVariantMap modrinthHit(const QJsonObject& object, const QString& type);
QVariantMap curseforgeHit(const QJsonObject& object, const QString& type);
Page parseModrinthSearch(const QByteArray& body, const QString& type);
Page parseCurseforgeSearch(const QByteArray& body, const QString& type);

// A full project from Modrinth's /project or CurseForge's /mods: the same fields as a hit.
QVariantMap modrinthProject(const QJsonObject& object, const QString& type);
QVariantMap curseforgeProject(const QJsonObject& object, const QString& type);

// Gallery and links, ready for the project page.
QVariantList modrinthGallery(const QJsonObject& project);
QVariantList curseforgeGallery(const QJsonObject& mod);
QVariantList modrinthLinks(const QJsonObject& project, const QString& typeKey, const QString& siteUrl);
QVariantList curseforgeLinks(const QJsonObject& mod);

// The author's text as the page's renderer wants it: HTML with pictures that come
// through the image provider and nothing that could run.
QString descriptionHtml(const QString& text, bool isMarkdown);
// Browser descriptions retain author sizing, inline images and trusted video embeds.
QString projectDescriptionHtml(const QString& text, bool isMarkdown);

struct ParsedVersion {
    QVariantMap row;
    ModPlatform::IndexedVersion indexed;
    bool valid = false;
};

// One build of a project. Dependencies come back as { projectId (a key), kind } and
// the caller names them. `compatible` is left for the caller, who knows the instance.
ParsedVersion modrinthVersion(const QJsonObject& object);
ParsedVersion curseforgeVersion(const QJsonObject& object);

// The names of CurseForge's categories mapped back to Modrinth's keys where they mean the same.
QString categoryKeyForFlame(const QString& type, int id, const QString& name);

}  // namespace Discovery
