// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHostAddress>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include "People.h"

// One play session as the account's statistics keep it, and what the game's own log says about it. Plain data and
// the rules for reading it; no files, no network and no window, so all of it can be tested.
namespace PortalAccount {

// A place the session was played in: `single` (a world of the player's own), `server`, `realms` or `lan`. `host`
// is a server's public name, and empty for everything else.
struct Join {
    QString kind;
    QString host;
    bool operator==(const Join& other) const = default;
};

// A mod as the instance had it loaded: what a crash names it by, and where it came from when Portal knows.
struct ModRef {
    QString modId;
    QString name;
    QString file;
    QString site;     // modrinth or curseforge, empty for a jar nobody can name
    QString project;  // that site's ID for the project
    QString version;  // that site's ID for the file
    QString title;
};

// The most places and friends one session keeps.
constexpr qsizetype kJoinsAtMost = 20;
constexpr qsizetype kWithAtMost = 20;

struct Session {
    QString id;
    // When the game came up, by the clock on the wall, and the last moment it is known to have run.
    qint64 start = 0;
    qint64 end = 0;
    // The player's clock at the start, in minutes east of UTC: a session over a change of clock stays on its own day.
    int offset = 0;
    Game game;
    QString instance;
    // {site, project, version, title}, or empty for an instance made by hand.
    QJsonObject source;
    // How it ended: closed, crashed, killed or lost. Empty while it runs.
    QString ended;
    bool hasCode = false;
    qint64 code = 0;
    QString cause;
    bool fixed = false;
    // Below zero is "not known": the field is left out rather than said wrong.
    int mods = -1;
    qint64 launchMs = -1;
    int shots = -1;
    int memoryMb = -1;
    int java = -1;
    QList<Join> joins;
    QStringList with;

    bool crashed() const { return ended == QLatin1String("crashed"); }
    // As the service takes it. Every field is checked here the way the service checks it, so one that would be
    // refused is left out and never takes the session with it.
    QJsonObject record() const;
    // As the note of games that are up keeps it: the record, the game, and the last moment seen.
    QJsonObject mark() const;
    // Read back from a mark; `end` is the last moment seen.
    static Session fromMark(const QJsonObject& mark);
};

// A record without what is only for helping make Portal better: that it crashed and why, whether that was fixed, and
// the memory and the Java it ran with.
QJsonObject withoutHelp(QJsonObject record);

// The name a session's instance goes by in the statistics: the same on this PC every time, and nobody can read the
// account or the instance out of it.
QString instanceKey(const QString& accountId, const QString& instanceId);

// Where an instance's pack came from, as the statistics say it: {site, project, version, title}, or empty.
// `type` is the instance's own word for it (modrinth, flame, ftb, ...); a pack installed from a file has no ID.
QJsonObject sourceOf(const QString& type, const QString& id, const QString& versionId, const QString& title);

// The memory, in MB, the last -Xmx of a Java command line gives the game; -1 when there is none.
int heapMbOf(const QStringList& javaArguments);

// What one line of the game's log, as the console shows it, says about the session.
struct LogLine {
    enum class Says { Nothing, Window, OwnWorld, OpenedToLan, Connecting, Player, Realms };
    Says says = Says::Nothing;
    // Connecting: the address as the game wrote it, without the port. Player: the Minecraft ID, no dashes.
    QString what;
    // Connecting: the port, which the game writes apart.
    int port = 0;
};
LogLine readLogLine(const QString& line);

// A server's address as it may be kept: a public host name, lower case and without the port. Empty for an IP
// address, localhost, a name only a home or office network knows, or a name with an IP address in it.
QString publicName(const QString& address);
// Whether an address is one only this PC or its own network can reach.
bool privateAddress(const QHostAddress& address);
// Whether the address the game connected to is on this PC or its own network: a game opened to LAN, a friend's
// world through Portal, a server at home.
bool localAddress(const QString& address);

}  // namespace PortalAccount
