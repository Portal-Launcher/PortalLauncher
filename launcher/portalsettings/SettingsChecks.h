// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

class SettingsObject;

// What can be wrong with a value the settings page holds, worked out without
// asking anyone: a folder or a program that is not where the setting says, a
// drive that is not plugged in. These go to the disk, so the page asks them on
// a worker thread.
namespace PortalSettings {

enum class PathState {
    Fine,
    // Nothing at that path, on a drive that is there.
    Missing,
    // The drive the path is on is not there: unplugged, or a share that does not answer.
    DriveGone,
    // Something is there, but a file where a folder belongs.
    NotAFolder,
    // Something is there, but nothing that can be started.
    NotAProgram,
    // Something is there, but a folder where a file belongs.
    NotAFile
};

// The drive or share a path is on: "E:/", "//server/share". Empty for a relative path.
// Outside Windows every path hangs from one root, so that is "/" (and "E:\x" is a name there).
QString pathDrive(const QString& path);

// A folder setting. A relative path is inside the data folder, where the launcher
// makes what it needs, so only a folder written out in full can be wrong.
PathState folderState(const QString& path);

// A program setting. A bare name ("code") counts when the system can find it the
// way a terminal would.
PathState programState(const QString& path);

// A setting that names one file, such as a library.
PathState fileState(const QString& path);

// The update check runs every so many hours; the updater keeps seconds.
int intervalHours(double seconds);
double intervalSeconds(int hours);

// The switches of automatic Java, on unless someone turned them off. A folder from another launcher can name
// a Java and say nothing about them: there they are off, and written down as that, so the default stays the same.
void registerAutomaticJava(SettingsObject& settings);

}  // namespace PortalSettings
