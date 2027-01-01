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
// What plays in a project's description, for its gallery: the players the sites allow, links to a video on YouTube, and
// video files. { url, title, description, kind: "video", play, page, file }: `url` is the picture that stands for it and
// can be empty, `play` what a player is handed, `page` where a browser shows it. Each once, in the order they come.
QVariantList videosIn(const QString& html);
// Whether a picture moves, by the first bytes of its file (32 are enough): a gif, or a webp made of several.
bool movingPicture(const QByteArray& head);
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
    // The data pack's own file, when the version's main file is the mod it is as well.
    ModPlatform::IndexedVersion packed;
    bool valid = false;
};

// One build of a project. Dependencies come back as { projectId (a key), kind } and
// the caller names them. `compatible` is left for the caller, who knows the instance.
// `kinds` says what a Modrinth build can be used as ("mod", "datapack"): one project can offer both, each as builds
// of its own. CurseForge doesn't mix them, and its rows go without.
ParsedVersion modrinthVersion(const QJsonObject& object);
ParsedVersion curseforgeVersion(const QJsonObject& object);

// Modrinth files data packs under "mod" with "datapack" as the only loader.
QString modrinthProjectType(const QJsonObject& project);

// What a site says a project is, read from the body of its answer (Modrinth's /project,
// CurseForge's /mods): the result row, and what the page shows beside it. These read whole
// answers, so the page runs them off the window's thread.
struct ProjectAnswer {
    // False when the body did not hold a project.
    bool ok = false;
    QVariantMap hit;
    // gallery, links and published; from Modrinth the description too, from CurseForge the members.
    QVariantMap detail;
    // Modrinth's own id for the project, which a slug may have stood in for.
    QString addonId;
    // CurseForge's page for it.
    QString websiteUrl;
};
// `asType` is what a search already called it; empty lets the answer say. `authorRole`
// is the word shown under a CurseForge author.
ProjectAnswer parseProject(const QByteArray& body, bool curseforge, const QString& asType, const QString& authorRole);

// A whole version list (Modrinth's /version, CurseForge's /files), newest first.
QList<ParsedVersion> parseVersionList(const QByteArray& body, bool curseforge);

// Modrinth's /members: the rows the page shows, and who owns the project.
struct MembersAnswer {
    QVariantList members;
    QString owner;
};
MembersAnswer parseMembers(const QByteArray& body);

// The names of CurseForge's categories mapped back to Modrinth's keys where they mean the same.
QString categoryKeyForFlame(const QString& type, int id, const QString& name);

}  // namespace Discovery
