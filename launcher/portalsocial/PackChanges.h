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
    // Live: everybody gets it already, and no version of the owner's holds it yet.
    enum class Is { Open, In, No, Back, Live };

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
    // Live: the version of the pack it was made for.
    int madeFor = 0;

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

// The change that takes this one back. None when nobody wrote down which version was there before.
std::optional<PackChange> inverse(const PackChange& change);
// What it takes to be where the pack was before `later`, the oldest first.
struct GoingBack {
    QList<PackChange> changes;
    // Somebody changed these again, outside of what Portal wrote down. They stay as they are.
    QList<PackChange> differs;
    // Things whose version from back then is not known.
    QStringList unknown;
    bool operator==(const GoingBack&) const = default;
};
GoingBack goingBack(const QList<PackChange>& later, const PackNow& now);

// One change somebody would like, and where it stands on the service.
struct Wish {
    int set = 0;
    int index = 0;
    QString who;
    PackChange change;
};
// Those that are about the same thing and can't both be had, together. One that builds on another is no clash.
QList<QList<Wish>> clashes(const QList<Wish>& wishes);
bool clash(const PackChange& one, const PackChange& other);
// `mine` as it has to be said once `theirs` is there. None when they come to the same.
std::optional<PackChange> onTopOf(const PackChange& mine, const PackChange& theirs);
// The same wish said of the pack as it is now. None when it is like that already, or can't be had there.
std::optional<PackChange> saidOf(const PackChange& change, const PackNow& now);

}  // namespace PortalSocial
