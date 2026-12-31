// SPDX-License-Identifier: GPL-3.0-only
#include "HomeScan.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

#include "minecraft/ServersDat.h"
#include "minecraft/VisitServers.h"
#include "minecraft/World.h"

namespace Portal::Home {

namespace {

// A world's own date is in level.dat; the file's time is only used to pick which
// worlds are worth opening at all. A few more than are kept are read, in case a
// backup tool touched a file without the world having been played.
constexpr int worldsRead = 6;
constexpr int serversRead = 64;

QString modeName(const World& world)
{
    if (world.hardcore())
        return QStringLiteral("hardcore");
    switch (world.gameType().type) {
        case GameType::Survival:
            return QStringLiteral("survival");
        case GameType::Creative:
            return QStringLiteral("creative");
        case GameType::Adventure:
            return QStringLiteral("adventure");
        case GameType::Spectator:
            return QStringLiteral("spectator");
        default:
            return {};
    }
}

}  // namespace

QList<ServerEntry> readServers(const QString& serversDatPath)
{
    QList<ServerEntry> out;
    for (const ServersDat::Entry& server : ServersDat::read(serversDatPath)) {
        // the way into a friend's world, there for the visit only
        if (VisitServers::get().is(server.address))
            continue;
        ServerEntry entry;
        entry.address = server.address.trimmed();
        entry.name = server.name.trimmed().isEmpty() ? entry.address : server.name.trimmed();
        entry.favicon = QByteArray::fromBase64(QByteArray::fromStdString(server.icon));
        out.append(entry);
        if (out.size() >= serversRead)
            break;
    }
    return out;
}

Scan scanInstance(const QString& gameRoot, const Scan* cached, const QStringList& keep)
{
    struct Candidate {
        QFileInfo dir;
        qint64 changed;
    };
    QList<Candidate> found;
    QString stamp;

    const QDir saves(gameRoot + QStringLiteral("/saves"));
    const QFileInfoList folders = saves.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name);
    for (const QFileInfo& dir : folders) {
        const QFileInfo level(dir.filePath() + QStringLiteral("/level.dat"));
        if (!level.exists())
            continue;
        const qint64 changed = level.lastModified().toMSecsSinceEpoch();
        found.append({ dir, changed });
        stamp += dir.fileName() + QLatin1Char('|') + QString::number(changed) + QLatin1Char(';');
    }

    const QFileInfo serversFile(gameRoot + QStringLiteral("/servers.dat"));
    const qint64 serversChanged = serversFile.exists() ? serversFile.lastModified().toMSecsSinceEpoch() : 0;
    stamp += QStringLiteral("servers|%1|%2").arg(serversChanged).arg(serversFile.exists() ? serversFile.size() : 0);

    if (!keep.isEmpty())
        stamp += QStringLiteral(";keep|") + keep.join(QLatin1Char('|'));

    if (cached && cached->stamp == stamp)
        return *cached;

    Scan out;
    out.stamp = stamp;
    out.serversChanged = serversChanged;
    if (serversFile.exists())
        out.servers = readServers(serversFile.filePath());

    std::stable_sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) { return a.changed > b.changed; });
    for (int i = 0; i < found.size(); i++) {
        if (i >= worldsRead && !keep.contains(found[i].dir.fileName()))
            continue;
        World world(found[i].dir);
        world.loadMetadata();
        if (!world.isValid())
            continue;
        WorldEntry entry;
        entry.folder = world.folderName();
        entry.name = world.name();
        entry.icon = world.iconFile();
        entry.gameMode = modeName(world);
        entry.lastPlayed = world.lastPlayed().isValid() ? world.lastPlayed().toMSecsSinceEpoch() : found[i].changed;
        out.worlds.append(entry);
    }
    std::stable_sort(out.worlds.begin(), out.worlds.end(), [](const WorldEntry& a, const WorldEntry& b) { return a.lastPlayed > b.lastPlayed; });
    for (qsizetype i = out.worlds.size() - 1; i >= worldsPerInstance; i--) {
        if (!keep.contains(out.worlds[i].folder))
            out.worlds.removeAt(i);
    }
    return out;
}

QList<Jump> rankJumps(const QStringList& instanceOrder, const QHash<QString, Scan>& scans)
{
    QHash<QString, int> position;
    for (int i = 0; i < instanceOrder.size(); i++)
        position.insert(instanceOrder[i], i);

    QList<Jump> out;
    for (auto it = scans.cbegin(); it != scans.cend(); ++it) {
        if (!position.contains(it.key()))
            continue;
        const Scan& scan = it.value();
        for (int i = 0; i < scan.worlds.size(); i++)
            out.append({ it.key(), false, i, scan.worlds[i].lastPlayed });
        for (int i = 0; i < scan.servers.size() && i < serversPerInstance; i++)
            out.append({ it.key(), true, i, scan.serversChanged });
    }
    std::sort(out.begin(), out.end(), [&position](const Jump& a, const Jump& b) {
        if (a.when != b.when)
            return a.when > b.when;
        if (a.instanceId != b.instanceId)
            return position.value(a.instanceId) < position.value(b.instanceId);
        if (a.server != b.server)
            return !a.server;
        return a.index < b.index;
    });
    return out;
}

const WorldEntry* worldBetween(const QList<WorldEntry>& worlds, qint64 from, qint64 to)
{
    // The last save comes a moment before the game is gone, and a big world takes its time.
    constexpr qint64 slackMs = 2 * 60 * 1000;
    const WorldEntry* found = nullptr;
    for (const WorldEntry& world : worlds) {
        if (world.lastPlayed < from || world.lastPlayed > to + slackMs)
            continue;
        if (found)
            return nullptr;
        found = &world;
    }
    // Left long before the game was closed: the rest of the time went somewhere else, a server most likely.
    return found && found->lastPlayed >= to - slackMs ? found : nullptr;
}

}  // namespace Portal::Home
