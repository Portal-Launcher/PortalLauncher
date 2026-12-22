// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

// The rules behind Discover's front page: what may be on it, in which order, and what is left
// out. Plain values in, plain values out, so every rule can be tested without a network.
//
// An entry is { hit, why, line?, gain? }: a project as Discover knows it, the reason it is on
// the page, and for something that is rising its seven days.
namespace Discovery::Front {

// A search answer from either site as Discover's own hit, plus what only this page reads: who
// made it by ID, and the colour the site found in its icon.
QVariantMap modrinthEntry(const QJsonObject& object, const QString& type);
QVariantMap curseforgeEntry(const QJsonObject& object, const QString& type);

// Whether a mod says something about what a pack is like to play. A library or a performance
// mod is in nearly every pack and says nothing.
bool telling(const QVariantMap& hit);

// What a kind of project needs before a small number of followers means anything.
struct Floors {
    int newFollows = 0;     // followers something new must have
    int newDownloads = 0;   // the same for a site that has no followers
    int quietMost = 0;      // the most downloads that still count as "few have found it"
};
Floors floorsFor(const QString& type);

// New and already loved: out for a week at least, three months at most, and followed enough for
// its kind. The score lets something three weeks old stand beside something ten weeks old.
constexpr int kNewestDays = 7;
constexpr int kNewDays = 90;
double ageDays(const QVariantMap& hit, qint64 now);
bool isLovedNew(const QVariantMap& hit, qint64 now);
double lovedNewScore(const QVariantMap& hit, qint64 now);

// What its maker has put away: "[Archived]", "(Discontinued)". Found only where a name says so about itself, since
// "Abandoned Ruins" is a fine name for a mod.
bool putAway(const QVariantMap& hit);
void leaveOutPutAway(QVariantList* entries);

// Few have found it and more of them follow it than is usual: followers for each download, for something that
// is still being worked on.
bool isQuiet(const QVariantMap& hit, qint64 now);
double quietScore(const QVariantMap& hit);

// Of the mods of a pack, the few that make it what it is: known well enough for the name to mean
// something, in few enough packs to tell them apart. `packsWith` is in how many packs each is.
QStringList distinctive(const QList<QVariantMap>& mods, const QHash<QString, qint64>& packsWith, int most);

// Mods that packs like one of yours also carry. `carried` is each pack's list of mods.
struct Company {
    QString key;
    int packs = 0;
};
QList<Company> company(const QList<QStringList>& carried, const QSet<QString>& have, int least);

// A section before the page is settled: more candidates than it will show, best first.
struct Shelf {
    QString key;
    QString form;
    QString title;
    QString reason;
    QVariantList entries;
    int least = 1;
    int most = 12;
    // How many of one creator's projects may stand in it.
    int each = 2;
    // Whether something the person already has may be in it.
    bool owned = false;
    // Whether "See all" has more than is shown.
    bool more = false;
    QVariantMap extra;
};

// The page: every project once, whichever section wanted it first; sections with too little
// left are gone; the order stays the order given. A reason that all of a section share is its own reason
// (an entry's `together`, where it reads differently for several). A project that is on both sites counts as one.
QVariantList settle(const QList<Shelf>& shelves, const std::function<bool(const QVariantMap& hit)>& have);

// A section of an earlier page as a shelf again, for the day what it is made from cannot be had. How many it needs and
// may show stays as the shelf says.
Shelf again(const QVariantMap& section, Shelf shelf);

// Whether two pages say the same: the same sections about the same things, in the same order. The counts beside them
// move all day and make no new page.
bool samePage(const QVariantList& one, const QVariantList& other);

// The page without what is there because of these people. An entry with others in it goes too, since its words name
// them; it is back without them when the page is next put up.
QVariantList without(const QVariantList& sections, const QSet<QString>& people);

// The one large picture and the four beside it: what somebody picked by hand first, then the best
// of the other shelves in turn. Only things with a picture, and nothing the person already has. One that is here
// because of an instance carries its `instanceId`: away from its shelf the reason would not say what it is about.
QVariantList lead(const QVariantList& picked, const QList<Shelf>& from, const std::function<bool(const QVariantMap& hit)>& have, int most = 5);

// One name for one project, whichever site it is from.
QString sameName(const QVariantMap& hit);

}  // namespace Discovery::Front
