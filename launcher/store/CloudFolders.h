// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// Which folders a cloud client keeps in step with the internet. A game writes to its worlds many times a
// second; a client that uploads, locks or replaces those files while it does so slows the game down and can
// leave a world half old and half new.
namespace CloudFolders {

struct Root {
    QString path;
    // As its maker writes it: "OneDrive".
    QString service;
};

// Where the clients on a PC write down which folders they look after. Given, not looked up, so a test can
// point at folders of its own.
struct Places {
    QString home;
    // %APPDATA% and %LOCALAPPDATA%.
    QString roaming;
    QString local;
    // OneDrive's own list of accounts, from the registry.
    QStringList oneDrive;
};
Places placesHere();

// The folders those notes name.
QList<Root> rootsFrom(const Places& places);

// The service by the shape of the path alone: "C:/Users/me/OneDrive - School/x". "" when nothing in it says so.
QString byName(const QString& path, const QString& home);

// The service that keeps this folder, "" when none does. Compares paths only, so it is quick to ask often.
QString serviceOf(const QString& path);

// The same, and also looks at the disk: links that lead into a synced folder, a drive that is a cloud's own,
// and the marks clients leave in their folders. Not for the interface thread.
QString look(const QString& path);

}  // namespace CloudFolders
