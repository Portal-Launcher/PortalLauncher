// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <functional>

#include "minecraft/runtime/ModCheck.h"

// How a pack runs on one PC, in fixed fields, for a friend who helps. What is in here is all that can ever be sent:
// no file name, no path, no address, no log and nothing somebody typed. The service takes the same fields and refuses
// anything else. No network and no windows, so it can be tested.
namespace PortalSocial {

struct HelpReport {
    QString minecraft;
    QString loader;  // "vanilla" for none
    QString loaderVersion;
    int java = 0;
    // The pack's version here, and the newest there is; -1 when it is not a shared pack.
    int version = -1;
    int newest = -1;
    // Projects, as "m:<id>": in addition to the pack, missing from it, switched off, on another version than the pack.
    QStringList more;
    QStringList less;
    QStringList off;
    QStringList apart;
    // Whether these lists were worked out at all. Without it their being empty says nothing.
    bool compared = false;
    // Files here that no site knows. Counted, never named.
    int others = 0;
    int mods = 0;
    int given = 0;  // MB the game may take
    int memory = 0;
    QString processor;
    int threads = 0;
    QStringList chips;
    // The graphics chip the game itself said it ran on.
    QString used;
    int render = 0;
    int simulation = 0;
    int frames = 0;
    bool vsync = false;
    bool settings = false;  // whether the game's settings were there to read
    bool shader = false;
    int start = 0;  // seconds
    // How the last games ran, from a minute after the title screen on: minutes that were measured, frames a second, how
    // few it was in the slow moments, and how often the picture stood still (RunNotes).
    int played = 0;
    int fps = 0;
    int low = 0;
    int pauses = 0;
    int collecting = 0;  // of those, the ones in which Java tidied its memory
    int longest = 0;     // ms
    QString ended;  // fine, crash, memory (its own ran out), system (the PC's did), graphics, mods, java
    QStringList suspects;
    int otherSuspects = 0;
    // Fields its sender took out.
    QStringList leftOut;

    QJsonObject json() const;
    static HelpReport read(const QJsonObject& from);
    // Without a field; it is named in leftOut, so that nobody reads something into its not being there.
    HelpReport without(const QStringList& groups) const;
    // Only that it crashed: how, on which version of the pack, and the mods the report points at. For the one who made
    // the pack, who is told and not asked. Every launcher reads it as any other report with lines taken out.
    HelpReport crashOnly() const;
    bool isCrashOnly() const;
    bool operator==(const HelpReport&) const = default;
};

// What the friend will read: every value that goes is in one of these, in full. One line for each group: { group, text }. The same sentences are shown to the one who
// sends them, so what is agreed to is what arrives.
struct HelpLine {
    QString group;
    QString text;
};
using NameOf = std::function<QString(const QString& project)>;
QList<HelpLine> helpLines(const HelpReport& report, const NameOf& nameOf);

struct HelpFix {
    // pack, chip, java, memory, render, simulation, off, shader: what Portal can do by itself on the other PC.
    QString what;
    QVariant to;

    QJsonObject json() const;
    static QList<HelpFix> read(const QJsonArray& from);
    bool operator==(const HelpFix&) const = default;
};
struct HelpCause {
    enum class Sure { Likely, Maybe };
    QString key;
    Sure sure = Sure::Maybe;
    QString title;
    QString why;
    QList<HelpFix> fixes;
};
// The likely reasons, the likeliest first, or none: then it says so. `mine` is how the pack runs for the one who helps;
// a default one when it isn't on this PC. `others` is how it runs for more friends with the same pack, who showed it for
// this; those for whom it runs badly too say nothing about what is different here.
QList<HelpCause> helpCauses(const HelpReport& theirs, const HelpReport& mine, const NameOf& nameOf, const QList<HelpReport>& others = {});
// Whether it says anything about how it runs, and whether that is well.
bool saysHow(const HelpReport& report);
bool runsWell(const HelpReport& report);

// From the game's own settings file, and the chip it named in its log or crash report.
void readGameOptions(const QString& options, HelpReport* into);
QString chipNamedIn(const QString& log);
// Words the service takes: letters, digits and a few signs, nothing that could be a path.
QString plainWords(const QString& text);

enum class Chip { Unknown, Integrated, Discrete };
Chip chipKind(const QString& name);

// The files of the mods a crash report named, by the name of a file, the id of a mod or its title. One that could be
// any of several files is none: a wrong name is worse than no name.
QStringList suspectFiles(const QStringList& named, const QList<Runtime::ModFile>& mods);

}  // namespace PortalSocial
