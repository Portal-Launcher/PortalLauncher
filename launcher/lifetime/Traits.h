// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include "Ledger.h"
#include "stats/GameStats.h"

// What Minecraft counts, brought down to the few things a profile speaks of, each by one word that the service, the
// website and the page know: "mined", "walked", "fished", ... Distances are in centimetres, as the game counts them.
namespace Portal::Lifetime {

// With them, in seconds, the time they are from: "counted", and "built" for the building, which counts in creative too.
QHash<QString, double> traitsOf(const GameStats::Place& place);

// A first by the advancement that marks it: "nether", "diamonds", "elytra", ... Empty for one that marks none.
QString firstOf(const QString& advancement);

// The world by what makes it that world wherever its folder lies: its seed and the first thing dated in it. Two worlds
// of one seed are two worlds, unless nothing in them is dated. Empty for a world that nothing tells apart from its neighbour.
QString lineageOf(qint64 seed, qint64 first);

// The time a world counts by itself, in seconds, for one player.
WorldSeen seenIn(const GameStats::Place& place, const QString& player, const QString& lineage);

// What somebody stands out in: the counts that are far above what an hour of play usually brings, best first, at most
// `count`. By the hour, so a new player has as many as an old one, and "times died" is never one.
QStringList standOut(const QHash<QString, double>& counts, double hours, int count);

// The card a profile is drawn from.
QJsonObject cardOf(const Life& life);

}  // namespace Portal::Lifetime
