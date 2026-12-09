// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

// Finding the mod (or the two or three mods together) that make a game crash, by switching some off
// and asking whether it still crashes. Plain values only: the files are switched and the game is run
// by whoever holds the state, and the state can be written down after every step and picked up again.
//
// The mods that were on when it started are the suspects. A mod is never on without the mods it
// needs: mods that need each other become one unit, and units are kept in an order where whatever
// a unit needs comes before it, so every test is a front part of that order and is whole.
//
// The search halves for the shortest front part that still crashes. The unit at its end takes part
// in the crash. That unit alone (with what it needs) is then tried: if it crashes, it is the answer;
// if not, the crash needs something more as well, and the search goes on over the units before it
// with that one kept on.
namespace CrashHunt {

struct Mod {
    // The file name as it is when switched on ("sodium-fabric-0.6.0+mc1.21.1.jar").
    QString file;
    QString name;
    QString version;
    // Files among the suspects it needs.
    QStringList needs;
    bool operator==(const Mod&) const = default;
};

enum class Phase {
    Search,    // halving
    AllOn,     // the crash was never seen in this search: everything is tried on once
    Confirm,   // what was found, alone
    Found,     // done: culprits() names them
    WentAway,  // everything on did not crash: nothing to find
    Mixed,     // the answers contradict each other: a crash that comes and goes
};

struct State {
    QList<Mod> mods;
    // Files of each unit, in the order the tests take them.
    QList<QStringList> units;
    // Units found to take part, kept on from then on.
    QList<int> fixed;
    // The units still searched, in order, and the bounds of the search: the first `lo` of them (with
    // `fixed`) did not crash, the first `hi` did (or are assumed to, until `hiSeen`).
    QList<int> order;
    int lo = 0;
    int hi = 0;
    bool hiSeen = false;
    Phase phase = Phase::Search;
    // Tests answered so far.
    int tests = 0;
    // The state before each answer, newest last, so an answer can be taken back.
    QList<QByteArray> before;
};

// Units in the order the tests take them: what is needed first.
QList<QStringList> unitsOf(const QList<Mod>& mods);

State begin(const QList<Mod>& mods);
// The files on and off for the test now (sorted). Empty when the search is over.
QStringList onNow(const State& state);
QStringList offNow(const State& state);
// The files found to take part, when the phase is Found.
QStringList culprits(const State& state);
// About how many more tests until it ends, at worst.
int testsLeft(const State& state);
bool over(const State& state);

void answer(State& state, bool crashed);
// Takes the last answer back. False when there is none.
bool takeBack(State& state);
// A test crashed because a suspect needs another that the hunt switched off: from now on `file`
// is never on without `needs`. The current search starts over with that known; nothing found is lost.
void learn(State& state, const QString& file, const QString& needs);

QJsonObject toJson(const State& state, bool withHistory = true);
State fromJson(const QJsonObject& json);

QString phaseName(Phase phase);

}  // namespace CrashHunt
