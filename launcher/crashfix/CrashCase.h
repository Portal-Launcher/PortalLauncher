// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>

#include "crashfix/RunStage.h"
#include "logs/CrashAnalyzer.h"
#include "minecraft/runtime/ModCheck.h"

// How the last game of an instance ended, from the files it left behind: the crash report, Java's own error file and
// the log. The instance's page, Home, the notice after a game and the statistics all ask here, so they say the same.
// Everything reads files and belongs on a worker.
namespace CrashCase {

// What a run left behind.
struct Run {
    // There is a crash report or an error file of Java's.
    bool found = false;
    // The file that says it, and when it was written.
    QString file;
    double when = 0;
    double launched = 0;
    QString log;  // its last part
    QString report;
    QString fatal;
    // Over the whole log, also when `log` is only the end of it.
    RunStage::Facts how;
};

// `quietFrom` to `quietTo` is when a search for a broken mod ran: its tests crash on purpose, and what they leave
// behind is not the crash the player had. 0 and 0 for none.
Run lastRun(const QString& gameRoot, double launchedAt, double quietFrom, double quietTo);

// The game said goodbye: whatever the log mentions on the way, this run did not crash.
bool closedCleanly(const QString& log);

struct Read {
    bool crashed = false;
    // Which crash this is, the same however often it is read: the file and its time.
    QString identity;
    QString file;
    double when = 0;
    int stage = 0;
    // How long the game ran before it, in seconds; -1 when the clock does not say.
    int seconds = -1;
    int worldSeconds = 0;
    // What is known about it, the best first.
    QList<CrashAnalyzer::Finding> findings;
    // Minecraft's own word for it ("Ticking entity"), when it left a report.
    QString description;
    // The mod the first finding leads to: its file here, what it is called, its id and its version. The id alone when no
    // file here is it.
    QString modFile;
    QString mod;
    QString modId;
    QString modVersion;
    // The report or the log says it was this mod, not only that it happened there.
    bool sure = false;
    // The same for the same crash on another day.
    QString signature;
    // The findings' places count from the start of the log; from here on they are in the report.
    qsizetype reportAt = 0;
};
Read read(const Run& run, const QList<::Runtime::ModFile>& mods);

// The last line of a crash that no finding explains: "Description: Ticking entity" as "Ticking entity".
QString descriptionIn(const QString& report);

}  // namespace CrashCase
