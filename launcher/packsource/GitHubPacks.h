// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

#include "discover/DiscoverParse.h"
#include "modplatform/ModIndex.h"

// Modpacks that are published in the releases of a GitHub repository. This half only reads: what a link names, what
// GitHub answered, and what a pack from there would download. GitHubAsk.h does the asking.
//
// An instance made from one says so as the others do: pack type "github", "owner/name" for the project, and the number
// GitHub gave the file for the version.
namespace GitHubPacks {

// The word for it in an instance's settings and in Discover.
inline const QString kType = QStringLiteral("github");

// What somebody pasted: github.com/<owner>/<name>, one release of it, or the file itself.
struct Link {
    // In small letters, since GitHub takes either: the same repository is the same pack however it was typed.
    QString repo;
    // Empty for the repository, or its newest release.
    QString tag;
    QString file;

    bool valid() const { return !repo.isEmpty(); }
};
Link readLink(const QUrl& url);
bool isRepo(const QString& text);
// Whether a file of a release can be a pack, by its name: a .mrpack, or a zip that doesn't say it is something else.
bool canBePack(const QString& file);

// "fabulously-optimized" as a title: "Fabulously Optimized". A name with capitals of its own keeps them.
QString titleFrom(const QString& repoName);

// The repository as Discover shows a project. `body` is what askProject() hands over: { repo, readme }.
Discovery::ProjectAnswer readProject(const QByteArray& body);

struct Releases {
    // One for every pack, newest first. A release with a pack for each loader has several.
    QList<Discovery::ParsedVersion> packs;
    // How many releases there are at all, so "none" and "none with a pack" can be told apart.
    int count = 0;
};
Releases readReleases(const QByteArray& body, const QString& repo);

// Whether `next` is the same pack as `installed` in a later release. A release can hold one for Fabric beside one for
// NeoForge, and an update never goes from one to the other, nor from Modrinth's format to CurseForge's.
bool follows(const QVector<ModPlatform::IndexedVersion>& versions, int next, int installed);

// The one version somebody has by its name alone, for a file that was put up again and has another id since. -1 when
// there is none, or when its release holds several packs and the name could mean any of them.
int named(const QVector<ModPlatform::IndexedVersion>& versions, const QString& name);

// What a pack downloads, by its own modrinth.index.json. Files that are for a server alone are left out.
struct Places {
    // Websites the format doesn't allow, each with how many files come from it, most first.
    QList<std::pair<QString, int>> others;
    // Files from a website it does allow, but where nobody looks at them: GitHub and GitLab.
    QStringList unchecked;
    // Files with an address that isn't https.
    QStringList unsafe;
};
Places placesOf(const QByteArray& indexJson);

// What has to be agreed to before anything of the pack is downloaded.
struct Question {
    QStringList places;
    QStringList files;

    bool nothing() const { return places.isEmpty() && files.isEmpty(); }
};
// `jars` are the mods inside the pack itself. For an update, `before` and `hadJars` are those of the installed version:
// what was agreed to once isn't asked again, a website that wasn't there before is.
Question questionFor(const Places& now, const QStringList& jars, const Places& before = {}, bool hadJars = false);

}  // namespace GitHubPacks
