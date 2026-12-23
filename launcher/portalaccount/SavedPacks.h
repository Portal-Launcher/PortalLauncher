// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace PortalAccount::SavedPacks {

// Which instances the launcher saves to the account by itself, and when. Only the list of what to download is saved, never
// a file and never a world. Everything here is reckoning; the work is done by the launcher (PackShelf).

inline constexpr int kMost = 20;
inline constexpr qint64 kDay = 24LL * 60 * 60 * 1000;
inline constexpr qint64 kPlayedWithin = 60 * kDay;
inline constexpr qint64 kPlayedAtLeast = 60LL * 60;  // seconds
// So many a day at most, so that the first evening with a big library is spread over a week.
inline constexpr int kADay = 4;
// All lists the launcher saved by itself, together. The account has 8 MB for small files, which the skins and what was
// saved by hand need too.
inline constexpr qint64 kRoom = 4LL * 1024 * 1024;
// How long the list of an instance stays after it was deleted here.
inline constexpr qint64 kStaysFor = 30 * kDay;

struct Instance {
    QString id;
    qint64 lastPlayed = 0;  // ms since 1970
    qint64 seconds = 0;     // played in all
};

// Those worth saving, most played first.
QList<Instance> worthSaving(QList<Instance> all, qint64 now);

// When this account's first round may be, given when it was first seen here: within so many days, at an hour that follows
// from the account, so that all the launchers of one release do not come on the same evening.
qint64 firstRound(const QString& account, qint64 seen, int days = 7);

// What an instance is made of, in one word that changes when that does. `files` are "path size", in any order.
QString mark(QStringList files, const QString& minecraft, const QString& loader, const QString& loaderVersion);

bool isAuto(const QJsonObject& entry);
bool isThere(const QJsonObject& entry);
// How much room the lists saved by themselves take.
qint64 roomTaken(const QJsonObject& all);

// The entries this PC saved by itself and that can go: the instance has been gone from here for a month (`goneSince`, by
// key), or there are more than kMost and it is the one played longest ago. `mine` is key to instance id.
QStringList toDrop(const QJsonObject& all, const QJsonObject& mine, const QJsonObject& goneSince, qint64 now);

}  // namespace PortalAccount::SavedPacks
