// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

// What an instance has to jump into: its newest worlds and its server list.
// Everything here only reads files, so it is safe to call from a worker thread.
namespace Portal::Home {

struct WorldEntry {
    QString folder;  // the folder name, which is what the game is asked to open
    QString name;
    QString icon;  // path of the world's icon.png, empty when it has none
    QString gameMode;  // survival, creative, adventure, spectator or hardcore; empty when the file does not say
    qint64 lastPlayed = 0;  // ms since epoch
};

struct ServerEntry {
    QString name;
    QString address;
    QByteArray favicon;  // the png the game saved when it last reached the server, empty when it has none
};

struct Scan {
    // What the scan was made from (each world's level.dat time, the servers file). The
    // same stamp means nothing changed, so the old result still holds.
    QString stamp;
    QList<WorldEntry> worlds;  // most recently played first, at most worldsPerInstance
    QList<ServerEntry> servers;  // in the order of the game's own list
    qint64 serversChanged = 0;  // when servers.dat was last written, 0 without one
};

constexpr int worldsPerInstance = 4;

// Reads <gameRoot>/saves and <gameRoot>/servers.dat. `cached` is a result from an
// earlier call for the same instance; when nothing changed since it is returned as is.
// The folders in `keep` are in the result however long ago they were played.
Scan scanInstance(const QString& gameRoot, const Scan* cached = nullptr, const QStringList& keep = {});

// The server list of a servers.dat file, entries without an address left out. Empty
// for a missing or unreadable file.
QList<ServerEntry> readServers(const QString& serversDatPath);

// One world or server somewhere in the library that the game can be started into.
struct Jump {
    QString instanceId;
    bool server = false;
    int index = 0;  // into that scan's worlds or servers
    qint64 when = 0;
};

// At most this many servers of one instance, so a long server list does not push
// every world out of the list.
constexpr int serversPerInstance = 3;

// Everything to jump into, most recent first. A world's time is when it was last
// played. The game does not say when a server was last joined, so a server list
// counts as used when its file was last written, and within one list the game's own
// order decides: the first server is the one at the top of the list. When times
// tie, the instance that comes first in `instanceOrder` wins, then worlds before
// servers.
QList<Jump> rankJumps(const QStringList& instanceOrder, const QHash<QString, Scan>& scans);

// The world that was played between `from` and `to`: the game writes down when it last saved each one. Nothing when none
// was, when there were several, or when the game went on long after it: nobody can say then how long each had.
const WorldEntry* worldBetween(const QList<WorldEntry>& worlds, qint64 from, qint64 to);

}  // namespace Portal::Home
