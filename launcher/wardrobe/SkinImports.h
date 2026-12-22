// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

// Skins other launchers keep on this PC. Everything here only reads: nothing in
// another launcher's folder is ever written, moved or locked.
namespace Wardrobe {

struct FoundSkin {
    QString name;      // as that launcher shows it, or made from the file name
    QString launcher;  // "Minecraft Launcher", "Prism Launcher" and so on
    QByteArray png;    // the whole file
    bool slim = false;
    QString digest;    // tells two copies of the same picture apart from two skins
};

// The folder most launchers keep their data in on this system.
QString launcherDataFolder();

// Looks through the folders the known launchers use under `roaming`
// (%APPDATA%) and returns every usable skin, each picture once.
// `skip` is a folder to leave out: the launcher's own skins.
QList<FoundSkin> findLauncherSkins(const QString& roaming, const QString& skip = QString());

// The same picture as bytes of any PNG encoding: a digest of its pixels.
QString pictureDigest(const QByteArray& png);

}  // namespace Wardrobe