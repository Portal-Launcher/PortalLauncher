// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

// Portal starting itself again, for a setting that only counts from the start. The new one is started at once, with its
// arguments handed over as a list and no shell in between, and waits by itself until the old one is gone.
namespace Restart {

inline constexpr const char* kOption = "restarted-from";

// What the next start gets: how this one was asked to run (its data folder, safe mode, the classic window), and which
// process to wait for. What it was asked to do once, a link, an import, a launch, is not done a second time.
QStringList arguments(const QStringList& given, const QString& dataFolder, qint64 thisProcess);

// Called first thing in main(), before anything looks for another Portal.
void waitForTheOneBefore(int argc, char** argv);
// Until that process has ended, or this long.
void waitFor(qint64 process, int ms);

}  // namespace Restart
