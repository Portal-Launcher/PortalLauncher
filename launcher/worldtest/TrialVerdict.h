// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include "TrialLog.h"
#include "worldspace/WorldIds.h"

// Puts together what a trial found out, in words for the player: what works, what would be lost, and what nobody can tell.
namespace WorldTest {

// A mod with a version for this that only a person may download.
struct ByHand {
    QString title;
    QString file;  // the one the player has now; empty when another mod asks for this one
    QString page;  // where it is to be had
};

struct Facts {
    QString version;  // "Minecraft 1.21.5" or "All the Mods 10, 3.1"

    // The world as it is, and what the player's mods and the ones in the copy know.
    WorldSpace::WorldIds world;
    WorldSpace::KnownIds had;
    WorldSpace::KnownIds has;
    QHash<QString, QString> titles;  // file name -> the mod's name
    QStringList without;             // mods with no version for it
    QStringList unsure;              // files no site knows, tried as they are
    QList<ByHand> byHand;            // these were not in the copy

    enum class End {
        Entered,   // the player stood in the world
        Asked,     // the game was up and waited for an answer nobody gave
        Crashed,
        NeverUp,   // time ran out before anything was on screen
        Closed,    // the player closed it before it was in the world
        NotAble,   // this version cannot be told which world to open
    };
    End end = End::NeverUp;
    QString crash;      // what happened, one line
    QString crashWhy;   // and why, as far as the log says
    bool saved = false; // the game closed by itself and wrote the copy down
    TrialLog log;
    WorldSpace::WorldIds after;  // the players in the copy afterwards
    int visited = 0;             // chunks the game itself opened and wrote
    int vanished = 0;            // chunks that were in the copy before and not after
};

struct Line {
    QString tone;  // fetch (by the player), loss, good, unknown, note
    QString title;
    QString detail;
    QString page = {};  // a web page that goes with it
};

struct Verdict {
    // works, loses, fails, unsure, or "part": it was tried without a mod the world has something of
    QString outcome;
    QString title;
    QString detail;
    QList<Line> lines;

    QJsonObject toJson() const;
    static Verdict fromJson(const QJsonObject& json);
};

Verdict judge(const Facts& facts);

// What a world has in it of mods that will not be there: a line for each, the one with the most first. `away` is the
// namespaces that are theirs and the names of the mods.
QList<Line> lossesOf(const WorldSpace::WorldIds& world, const QHash<QByteArray, QString>& away);

// "twilightforest" -> "Twilightforest", for a mod whose name nobody knows.
QString spaceName(const QByteArray& space);

}  // namespace WorldTest
