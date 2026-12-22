// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

/**
 * The Linux AppImage's place in the desktop: an entry in the applications menu, its icon, and Portal as the app
 * that opens modrinth://, curseforge:// and pack files, the way the Windows installer sets Portal up.
 *
 * An AppImage is one file with no installer, so it does this itself, on every start: the entry follows the file
 * when it is moved or replaced by an update. It only ever touches an entry it wrote (KeyMarker marks it). It leaves
 * alone a menu that already has this AppImage (AppImageLauncher, Gear Lever and the like make their own), and does
 * not bring back an entry somebody deleted.
 */
namespace DesktopIntegration {

inline constexpr auto KeyMarker = "X-Portal-AppImage";

/** Where it all goes. Tests point every part at a folder of their own. */
struct Places {
    QString appImage;   // the AppImage file ($APPIMAGE)
    QString appDir;     // its unpacked contents ($APPDIR)
    QString dataHome;   // $XDG_DATA_HOME, or ~/.local/share
    QString stateFile;  // remembers that an entry was made, in Portal's own data folder
};

/** The menu entry for `appImage`, made from the one the AppImage carries. */
QByteArray entryFor(const QByteArray& bundled, const QString& appImage);

/** The links and pack files Portal opens. The menu entry it ships has to name each of them too. */
QStringList opens();

/** Whether a .desktop file was written by keep(). */
bool isOurs(const QByteArray& entry);

enum class Outcome {
    NotAnAppImage,
    Written,       // made, or brought up to date
    AlreadyRight,  // nothing to change
    OthersEntry,   // another tool already put this AppImage in the menu, or a file of that name is not ours
    Removed,       // somebody deleted the entry Portal made: it stays deleted
    Failed,
};

/** Makes or refreshes the entry and the icon. `registerHandlers` also asks the desktop to use it (xdg-mime). */
Outcome keep(const Places& places, bool registerHandlers);

/** keep() for this run, from the environment, on a worker thread. Does nothing outside a Linux AppImage. */
void keepForThisRun(const QString& dataPath);

}  // namespace DesktopIntegration
