// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

// What a game is played with besides its mods: versions, Java, memory, what is switched on in the game, its settings
// files and the graphics driver. Kept with every set of mods that worked, so a crash can be held against the last game
// that went well.
namespace PlaySetup {

struct ConfigFile {
    qint64 size = 0;
    qint64 time = 0;
    QString hash;
    bool operator==(const ConfigFile&) const = default;
};

struct Setup {
    // False for a set from before Portal noted this.
    bool known = false;
    QString minecraft;
    // The loader's component, what it is called and its version.
    QString loader;
    QString loaderName;
    QString loaderVersion;
    bool javaManaged = true;
    QString javaPath;
    QString javaVersion;
    int memory = 0;
    QString args;
    bool boost = false;
    // The Portal it was started with.
    QString portal;
    // The graphics cards and their drivers, "NVIDIA GeForce RTX 3080|560.94". Windows only.
    QStringList drivers;
    // Lines of the game's own option files that say which resource packs and shaders are on, by "file|key".
    QMap<QString, QString> switches;
    // Everything under config, by its path in the game folder.
    QMap<QString, ConfigFile> files;
    // Files the game writes anew by itself while it runs. A change in one says nothing.
    QSet<QString> restless;
    bool operator==(const Setup&) const = default;
};

QJsonObject toJson(const Setup& setup);
Setup fromJson(const QJsonObject& json);

// Fills in what stands in files. A file that has the size and time it has in `known` is not read again. On a worker.
void readFiles(const QString& gameRoot, Setup& setup, const Setup& known = {});
QStringList drivers();

// Takes over which files are restless, and adds the ones the game that began at `launched` wrote itself.
void learnRestless(Setup& now, const Setup& before, double launched);

// One thing that is not as it was. key: "minecraft", "loader", "java", "memory", "args", "boost", "packs", "shaders",
// "files", "driver".
struct Line {
    QString key;
    QString name;
    // Then and now, in words. Both empty when there is nothing short to say but that it changed.
    QString from;
    QString to;
    // For "files": which.
    QStringList files;
    // Whether Portal can put it back.
    bool back = true;
    bool operator==(const Line&) const = default;
};
// `kept` are the files of config the set still holds.
QList<Line> since(const Setup& then, const Setup& now, const QSet<QString>& kept);

// The config files small enough to keep, up to 20 MB of them. Copies those that are not there as they are now and takes
// away what is over.
void keepFiles(const QString& gameRoot, const QString& folder, const Setup& setup, const Setup& before);
QSet<QString> keptFiles(const QString& folder);

// An option file with one of its lines set to another value; the rest is left byte for byte. Handles "key:value" and
// "key=value".
QByteArray withValue(const QByteArray& file, const QString& key, const QString& value);

struct Words {
    Q_DECLARE_TR_FUNCTIONS(PlaySetup)
};

}  // namespace PlaySetup
