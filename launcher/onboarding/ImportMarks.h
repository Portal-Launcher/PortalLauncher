// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

namespace Onboarding {

// The folders a path is told relative to. Empty ones are skipped.
struct Places {
    QString home;          // %USERPROFILE%
    QString appData;       // %APPDATA%
    QString localAppData;  // %LOCALAPPDATA%

    static Places ofThisPc();
};

// A launcher's folder the way a person reads it on one line: from the nearest of
// %APPDATA%, %LOCALAPPDATA% and %USERPROFILE%, and with only the first and the last
// two folders when it is still long. "%APPDATA%\ModrinthApp", "D:\Games\...\MultiMC\instances".
QString shortPlace(const QString& folder, const Places& places);

// Where the program of a launcher may be, most likely first, so its own icon can stand for
// it. A portable launcher keeps it beside its data; the others install under the user's
// programs. A scripted run only looks beside the data, never at what is installed on the PC.
QStringList programCandidates(const QString& launcherId, const QString& folder, const Places& places, bool scripted);

}  // namespace Onboarding
