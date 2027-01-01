// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

#include "discover/DiscoverInstall.h"
#include "discover/DiscoverMatch.h"
#include "updates/UpdateFacts.h"

// Takes an instance to another Minecraft version, or another loader, with everything in it. First it is worked out what
// that does to every file, which is what the player gets to see; then it is done to a copy, or to the instance itself.
//
// This is the thinking part: what the sites said goes in, and what happens to each file comes out.
namespace MoveVersion {

enum class State {
    Ready,    // there is a build for it
    Fits,     // the file that is there is for it already
    None,     // the site knows it, and has nothing for it
    Unknown,  // no site knows the file. It stays as it is
};

struct Item {
    Updates::Have have;
    State state = State::Unknown;
    Updates::Build build;  // what takes its place, when Ready
    // It is on now, and off afterwards. Why: "none" for no build, "hand" for one only a person may download, "needs" for one that
    // waits for `because`, "clash" for one that does not start beside the others.
    bool goesOff = false;
    QString why;
    QString because;
    // Said about the build that was picked, or about the clash.
    QString note;
    QString page;

    bool mod() const { return have.type == QLatin1String("mod"); }
    bool replaced() const { return state == State::Ready && !goesOff; }
};

// A project that comes along because a new build needs it.
struct Extra {
    Updates::Build build;
    QString title;
    QString slug;
    QStringList by;
};

struct Plan {
    QList<Item> items;
    QList<Extra> extras;
    // Of the mods that are on: how many there are that a site knows, and how many of those run afterwards.
    int known = 0;
    int running = 0;
    int off = 0;
    int unknown = 0;
    qint64 bytes = 0;  // to fetch

    // Nothing in the instance is of a kind that could stop working.
    bool empty() const { return items.isEmpty(); }
};

struct Facts {
    Discovery::Target target;
    QList<Updates::Have> haves;
    QHash<QString, Updates::Build> current;
    QHash<QString, Updates::Build> newest;
    QHash<QString, Updates::Build> needed;
    struct Name {
        QString title;
        QString slug;
    };
    QHash<QString, Name> names;
    // Builds only a person may download that the player has, by their id.
    QSet<QString> byHandHere;
    // Mods whose build does not start beside the others, and what there is to say about it.
    QHash<QString, QString> clashes;
    QHash<QString, QString> notes;
};

Plan work(const Facts& facts);
// Whether something else in the plan cannot do without this project.
bool isNeeded(const Plan& plan, const QString& key, const QString& loader);

// The files that go in. Where each folder is comes from `folderOf`, by the kind of file.
QList<Discovery::InstallStep> stepsOf(const Plan& plan, const std::function<QString(const QString& type)>& folderOf);

// One version of the game as the launcher lists them, newest first.
struct Version {
    QString id;
    QString kind;  // release, snapshot, old
};
// The name a world gives its version, as the list has it: "1.21.5 Pre-Release 1" is 1.21.5-pre1 there.
QString listedName(const QString& savedBy);
// Whether `one` came out after `other`. What is in no list is told by its number; where that says nothing it counts as newer,
// because a world is only safe when nobody doubts it.
bool newerThan(const QString& one, const QString& other, const QList<Version>& versions);
// The releases worth asking about: the newer ones and a few older ones, newest first. Of many, the last one of each line.
QStringList worthAsking(const QList<Version>& versions, const QString& now, qsizetype newer = 30, qsizetype older = 4);

}  // namespace MoveVersion
