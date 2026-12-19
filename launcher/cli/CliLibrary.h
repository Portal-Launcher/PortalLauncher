// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

// The instances as they are on disk, read without the launcher's own objects, so a question from
// a terminal is answered in a moment and may be answered on any thread.
namespace Cli {

struct Instance {
    QString id;
    QString name;
    QString group;
    QString root;
    QString gameRoot;
    QString minecraft;
    // "Fabric", "Quilt", "Forge", "NeoForge", "LiteLoader" or nothing.
    QString loader;
    QString loaderVersion;
    QString iconKey;
    qint64 playedSeconds = 0;
    qint64 lastSeconds = 0;
    // Milliseconds since 1970, 0 for never.
    qint64 lastLaunch = 0;
    bool running = false;

    // The folders in saves that hold a world.
    QStringList worlds() const;
    // With details the mods are counted and the worlds named, which reads two more folders.
    QJsonObject toJson(bool details) const;
};

// Where the launcher keeps things, as its settings file says.
struct Places {
    QString dataDir;
    QStringList instanceDirs;
    QString iconsDir;

    // configNames: the settings file and the names it had in older versions, first one there wins.
    static Places fromDisk(const QString& dataDir, const QStringList& configNames);
};

// By name, the way a person reads a list. `running` are the ids a running launcher has a game open for.
QList<Instance> instances(const Places& places, const QSet<QString>& running = {});

struct Found {
    int index = -1;
    QString problem;
};
// An id wins over a name; a name has to belong to one instance only.
Found find(const QList<Instance>& all, const QString& idOrName);

// The names accounts play under, from accounts.json.
QStringList profiles(const QString& dataDir);

}  // namespace Cli
