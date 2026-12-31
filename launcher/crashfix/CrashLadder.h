// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

// The ways out of a crash, in the order a player should try them, worked out from plain
// facts about the crash and the instance. Only ways the launcher can carry out itself (or
// open the one place that can) are ever in the list; reading the log is the page's own.
namespace CrashLadder {

struct Facts {
    // The analyzer's kind for the crash: memory, nativeMemory, java, mixin, dependency, duplicate,
    // driver, mismatch, inside, exception, or empty when it only had Minecraft's description.
    QString kind;

    // The suspect is a mod file here, and whether it is on.
    bool suspectIsFile = false;
    bool suspectEnabled = false;
    // A newer version of the suspect is known; it came from a site the updates backend asks, and
    // nobody asked lately (so asking could find one).
    bool suspectUpdateKnown = false;
    bool suspectCanLook = false;

    // The update the crash began after can be taken back; a set saved at a clean exit would change something.
    bool canUndoUpdate = false;
    bool canGoBack = false;

    // Dependency trouble: a needed mod is not there at all; it is there but older, and a known update
    // would satisfy the request.
    bool dependencyMissing = false;
    bool dependencyUpdateFits = false;
    // Portal knows what is missing and can put all of it right in one go.
    bool canMendAll = false;

    // Memory the row could set: raised for a heap that ran out, lowered when Java had none of its own left.
    bool memoryCanChange = false;
    // Java: one of the needed version is on this PC already.
    bool javaHere = false;

    // Mods switched on, for the search; a search left half way on this instance.
    int modsOn = 0;
    bool searchPaused = false;
    // Portal starts this game with its own boost, the crash came before the title screen and nothing names a cause; and
    // it is the first since the boost was switched on or Portal was updated.
    bool boostOn = false;
    bool boostIsNew = false;
    // A shared pack this player joined: the files are the owner's.
    bool member = false;
};

// Keys, best first: resume, memory, java, getJava, getAll, getDependency, updateDependency, noBoost, undo, update,
// look, goBack, fix, hunt, note.
QStringList order(const Facts& facts);

// The same list after what is known from earlier crashes: a way that ended this very crash before comes first, and one
// that was tried in vain goes to the end. It stays on offer.
QStringList arrange(const QStringList& order, const QStringList& inVain, const QString& cure);

// The heap a crash that ran out of it should get: the larger of two more gigabytes and the
// recommendation, snapped to 512 MB and never past the ceiling. 0 when it cannot go higher.
int raisedMemory(int currentMb, int recommendedMb, int ceilingMb);
// After Java ran out of memory of its own: the recommendation when the heap is above it, else 0.
int loweredMemory(int currentMb, int recommendedMb);

// The Java release a JDK's `release` file names (JAVA_VERSION="21.0.7" is 21, "1.8.0_402" is 8), or 0.
int javaMajorOf(const QString& releaseText);

// A suspect the loader names that is no file of its own is often a part bundled inside a mod whose id it
// starts with ("c2me_client_uncapvd" inside "c2me"). The longest installed id that fits, or empty when none does.
QString bundledIn(const QString& suspect, const QStringList& installedIds);

}  // namespace CrashLadder
