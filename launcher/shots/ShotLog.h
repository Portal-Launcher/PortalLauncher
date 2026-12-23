// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

#include <functional>

// Where a screenshot was taken, as the game's own log says it. The game writes the name of the file into its chat when
// it saves one, and the log also says when it opens a world or connects to a server. Only what the log makes certain is
// answered: a picture taken on the title screen, or by a mod that says nothing, has no place.
namespace Shots {

struct Place {
    enum class Kind { None, World, Server, Friend, Realms };
    Kind kind = Kind::None;
    // A world's name as the player called it then (never its folder, the log does not say that), or a server's
    // address, with its port when that is not the usual one.
    QString name;
    // In a world of the player's own: how long after the picture the game saved that world for the last time before it
    // was left, in ms. Below zero when the log does not say. Not part of what place it is.
    qint64 stayed = -1;
    bool operator==(const Place& other) const { return kind == other.kind && name == other.name; }
};

class LogReader {
   public:
    void line(const QString& line);
    // Every picture the log ties to a place, by file name. Ends the log: what was still open is settled.
    QHash<QString, Place> finish();

   private:
    void leave();

    Place m_here;
    // The game says a world's name when it saves it, which can be after the picture.
    QStringList m_unnamed;
    // The pictures of this visit to an own world, and the time of day each was taken, in ms.
    QHash<QString, qint64> m_visit;
    bool m_ownWorld = false;
    // The menu of Realms was heard this many lines ago. The address it connects to after that is a realm's, not a server's.
    int m_sinceRealms = 1000;
    // Still in there. After "Stopping server" the world is still being named, but nothing new is taken in it.
    bool m_inside = false;
    // The log says "Connecting to" before it knows whether that works. Somebody saying something is when it did.
    bool m_arrived = false;
    QHash<QString, Place> m_found;
};

// The time of day a line begins with, in ms: "[14:31:52]", or "[22Dec2026 14:31:52.123]" with some loaders. -1 without one.
qint64 timeOf(QStringView line);
// Gives every line of latest.log or a packed .log.gz, a piece of the file at a time. False when it cannot be read. Any thread.
bool eachLine(const QString& path, const std::function<void(const QString& line)>& take);
// Reads latest.log or a packed .log.gz, a piece at a time. Nothing when it cannot be read. Any thread.
QHash<QString, Place> readLog(const QString& path, bool* ok = nullptr);

}  // namespace Shots
