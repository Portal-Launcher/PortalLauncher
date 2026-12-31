// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <array>
#include <atomic>
#include <functional>

// Everything Portal stores, kept small: which files there are, and how each kind has to be treated. How one file is
// packed is in Press.h.
namespace DiskPress {

enum class Kind {
    Worlds,     // the land. Its unused space goes too, see worldspace/PackTighter.h
    Instances,  // configs, screenshots, what mods keep
    Mods,       // mods, resource packs and shaders, shared or not
    Game,       // Minecraft, its libraries and sounds, and Java
};
constexpr int KINDS = 4;

struct Home {
    QString root;
    QString saves;
};

struct Places {
    QList<Home> homes;
    QStringList stores;  // the shared mods
    QStringList game;
    QString notes;  // the file with what was tried
};

struct Tally {
    qint64 were = 0;  // what they would take
    qint64 are = 0;   // what they do take
    int files = 0;
    int pressed = 0;
};
Tally tallyOf(const Places& places, Kind kind, const std::atomic_bool& stop);

struct Watch {
    const std::atomic_bool& stop;
    std::function<void(double)> told;  // 0 to 1
    // Somebody waits for it. Otherwise it is one file after the other.
    bool awaited = false;
};

struct Run {
    int count = 0;
    qint64 saved = 0;
    int busy = 0;  // files, or whole worlds, that were in use
    bool stopped = false;
    bool noRoom = false;
};
// No game may run meanwhile. Set `stop` when one starts: the file it is at is finished, which takes a moment.
Run press(const Places& places, Kind kind, const Watch& watch);
Run unpress(const Places& places, Kind kind, const Watch& watch);

}  // namespace DiskPress
