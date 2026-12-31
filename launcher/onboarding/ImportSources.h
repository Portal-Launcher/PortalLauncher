// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "modplatform/import_launchers/LauncherScanner.h"

namespace Onboarding {

// One instance another launcher has, as the interface lists it.
struct ImportCandidate {
    LauncherImport::FoundInstance found;
    QString loader;          // "Fabric", "Forge", ... or "Vanilla"
    qint64 bytes = 0;        // what a copy would take
    qint64 sharedBytes = 0;  // the part of it linking would not store again
    bool sameDrive = false;  // linking is possible: it sits on the same drive as our instances
    bool selected = true;    // ticked to come along
    bool done = false;       // it came in already, while Portal has been open
    QString madeId;          // the instance it became, when that is known
};

// The instances of one launcher.
struct ImportGroup {
    QString id;      // "prism", "modrinth", ...
    QString name;    // "Prism Launcher"
    QString folder;  // where they live
    QList<ImportCandidate> instances;
};

// A stable key for the launcher an instance came from. The two GDLauncher
// generations are one launcher to a person.
QString groupIdFor(LauncherImport::Source source);
QString groupNameFor(LauncherImport::Source source);

// "Fabric" for the loader component uid a scanner read, "Vanilla" for none.
QString loaderLabel(const QString& loaderUid);

// Splits what the scanner found by launcher, in a fixed order, each launcher's
// instances by name. The folder is the deepest one they all share.
QList<ImportGroup> groupFound(const QList<LauncherImport::FoundInstance>& found);

// Drops instances that live inside any of `folders`: our own library is not
// something to bring in again.
QList<LauncherImport::FoundInstance> withoutInside(const QList<LauncherImport::FoundInstance>& found, const QStringList& folders);

// After another look: what was found before keeps its tick and whether it came in already.
// Only what is new starts ticked.
void keepChoices(QList<ImportGroup>& groups, const QList<ImportCandidate>& before);

// A filesystem-safe key for the icon an instance had in the other launcher: the
// readable part of its name and a short hash of the picture, so two instances
// whose names read the same, or are not in Latin letters, keep their own icons.
QString iconKeyFor(const LauncherImport::FoundInstance& inst);

// Every launcher the scanner knows how to read, and which of those were not found.
QStringList launchersLookedFor();
QStringList launchersNotFound(const QList<ImportGroup>& groups);

}  // namespace Onboarding
