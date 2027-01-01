// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

#include "ChunkKeep.h"

// What a whole world would lose because mods are not there, kept in a folder inside that world, so it goes along when the
// world is copied, moved or backed up.
namespace ModKeep {

struct Outcome {
    Count count;
    QStringList names;   // of the mods it was of
    int unread = 0;      // chunks and files nobody could look into, or write
    bool busy = false;   // a game has the world open
    bool failed = false; // it could not be written down
    bool stopped = false;
};

// Whether anything is kept in this world.
bool hasKept(const QString& world);

using Told = std::function<void(double)>;
// Copies out what is of `away` (space -> the mod's name). The world itself is only read.
Outcome keep(const QString& world, const QHash<QByteArray, QString>& away, const std::atomic_bool* stop = nullptr, const Told& told = {});
// Puts back everything that is of the mods in `here`.
Outcome give(const QString& world, const Spaces& here, const std::atomic_bool* stop = nullptr);

// Which mods' blocks and things are in a folder of mods: how many files for them each space has, and the file they are in.
struct Space {
    int files = 0;
    QString jar;
};
QHash<QByteArray, Space> spacesIn(const QString& modsFolder);

// An instance before its game starts: compares its mods with those of the last start, and looks after its worlds when some
// have gone or come back. `say` hears a sentence for the log for each world something was done in.
struct Report {
    QString text;
    bool warning = false;
};
struct Looked {
    QList<Report> reports;
    // Short, for somebody who does not read logs. Empty when there is nothing to tell.
    QString headline;
    QString detail;
};
Looked lookAfter(const QString& instanceRoot, const QString& gameRoot, const QString& modsFolder, const QString& modsMark, const std::atomic_bool* stop = nullptr,
                 const std::function<void(const QString& world, double done)>& told = {});

}  // namespace ModKeep
