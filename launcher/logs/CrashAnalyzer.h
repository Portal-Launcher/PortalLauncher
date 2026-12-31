// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - Crash Doctor
 *
 *  Turns a crashed game's log into plain-language findings: what broke, which
 *  mod likely did it, and what to do about it. Pure functions over log text so
 *  the rules are unit-testable without a game.
 */
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "minecraft/runtime/ModCheck.h"

namespace CrashAnalyzer {

// One mod asking for another that is missing or too old, as the loader said it.
struct Requirement {
    QString requesterId;
    QString requesterName;
    QString id;
    QString name;
    // The lowest version that would do ("0.6.13"), empty when any version would.
    QString minimum;
    // The version there now, empty when the mod is not there or the log does not say.
    QString present;
};

struct Finding {
    // What kind of trouble, so a caller can offer the fix that belongs to it:
    // memory, nativeMemory, java, mixin, dependency, duplicate, driver, mismatch, inside, exception.
    QString kind;
    QString title;        // one line: what happened
    QString explanation;  // 1-3 sentences: why, in user language
    QString suggestion;   // what to try first
    /** Mod ids or file-name fragments implicated by the log, best guess first.
     *  Callers can match these against the installed mod list to offer a
     *  "disable this mod" action. Empty when no specific mod is implicated. */
    QStringList culprits;
    // The jar a stack frame named, when the crash happened inside a mod ("inside").
    // With the mods folder at hand, always the file the first culprit is, or empty when that is not certain.
    QString culpritFile;
    // False when the log only shows where the crash happened, not that the mod caused it.
    bool namedCause = true;
    // kind java: the Java release the pack needs.
    int javaNeeded = 0;
    // kind dependency: who asked for what. Only mods: Minecraft, a loader or Java asked for this way gives a
    // mismatch or java finding, because no site has them to get.
    QList<Requirement> requirements;
    // kind driver: "AMD", "NVIDIA" or "Intel" when the log says whose driver, else empty.
    QString driverMaker;
    // The line it was read from, and where that starts in the text; empty and -1 for what no single line says.
    QString line;
    qsizetype at = -1;
};

/** Scan a full log (or its tail) for known crash families. What the loader says
 *  itself comes first, then a mod the report names, then where it happened, then
 *  what fits many crashes; an empty list means nothing recognizable was found.
 *  With the jars of the mods folder a line of the error leads to its mod by the
 *  code the jars hold, also where the loader prints no names. */
QList<Finding> analyze(const QString& logText, const QList<::Runtime::ModFile>& mods = {});

/** The loader, Java or the driver says itself why the game stopped, so a log without a crash report is a crash all the same. */
bool saysWhy(const Finding& finding);

/** What a JVM fatal error file (hs_err_pid*.log) says: the driver, native memory, or Java itself. */
QList<Finding> analyzeFatalError(const QString& hsErrText);

/** True when a log stops in an exception rather than with the game closing, so a run that left no
 *  crash report still counts as a crash. */
bool endsInError(const QString& logText);

}  // namespace CrashAnalyzer
