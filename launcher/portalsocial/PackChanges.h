// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

#include "PackState.h"

// Changes to a shared pack that friends suggest to its owner, or try in a test version. Only what changed: which
// project, which version, its hash, and what was there before, so that whoever takes it in sees when that is not so
// any more. No network and no windows, so it can be tested.
namespace PortalSocial {

struct PackChange {
    enum class Do { Add, Remove, Set, Loader };
    enum class Is { Open, In, No, Back };

    Do what = Do::Add;
    // "mod", "resourcepack" or "shader"
    QString type;
    QString project;
    QString version;
    QString sha1;
    // Before: its version on the site where that is known, and its hash. For a loader the version.
    QString wasVersion;
    QString wasSha1;
    QString loader;
    Is is = Is::Open;
    // The version of the pack it went in with.
    int inVersion = 0;

    // One thing of the pack: two changes with the same one are about the same thing.
    QString subject() const { return what == Do::Loader ? QStringLiteral("loader") : project; }
    QJsonObject json() const;
    // Null for anything that is not exactly one of these.
    static std::optional<PackChange> read(const QJsonObject& from);
    bool operator==(const PackChange&) const = default;
};

// What a pack is made of at one time.
struct PackNow {
    QList<SnapshotFile> files;
    QString loader;
    QString loaderVersion;
};

struct PackDifference {
    QList<PackChange> changes;
    // Files that Modrinth does not know, which came or went. Only the owner can put those into the pack.
    QStringList unlisted;
};
PackDifference packDifference(const PackNow& before, const PackNow& after);

enum class Stands {
    Fits,     // what it wants to change is there as it was
    Done,     // it is like that already
    Differs,  // something else is there now: somebody changed the same thing
};
Stands howItStands(const PackChange& change, const PackNow& now);

// Several changes one after the other as the one difference they make together.
QList<PackChange> folded(const QList<PackChange>& changes);
// The pack as it is with this change in it. For telling what the next one would find.
void apply(const PackChange& change, PackNow* now);

QString typeOfFolder(const QString& rel);

}  // namespace PortalSocial
