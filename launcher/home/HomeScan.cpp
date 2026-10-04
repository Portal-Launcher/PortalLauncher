// SPDX-License-Identifier: GPL-3.0-only
#include "HomeScan.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <memory>
#include <sstream>

#include <io/stream_reader.h>
#include <tag_compound.h>
#include <tag_list.h>
#include <tag_primitive.h>
#include <tag_string.h>

#include "GZip.h"
#include "minecraft/World.h"

namespace Portal::Home {

namespace {

// A world's own date is in level.dat; the file's time is only used to pick which
// worlds are worth opening at all. A few more than are kept are read, in case a
// backup tool touched a file without the world having been played.
constexpr int worldsRead = 6;
constexpr int serversRead = 64;

std::unique_ptr<nbt::tag_compound> parseFile(const QByteArray& bytes)
{
    try {
        std::istringstream in(std::string(bytes.constData(), static_cast<size_t>(bytes.size())));
        auto pair = nbt::io::read_compound(in);
        if (pair.first != "" || pair.second == nullptr)
            return nullptr;
        return std::move(pair.second);
    } catch (...) {
        return nullptr;
    }
}

// The launcher's World reads the name, date and game mode but not the hardcore
// flag, which is what makes a survival world show as Hardcore in the game.
bool isHardcore(const QString& levelDat)
{
    QFile file(levelDat);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QByteArray raw;
    if (!GZip::unzip(file.readAll(), raw))
        return false;
    const auto root = parseFile(raw);
    try {
        if (!root || !root->has_key("Data", nbt::tag_type::Compound))
            return false;
        auto& data = root->at("Data").as<nbt::tag_compound>();
        return data.has_key("hardcore", nbt::tag_type::Byte) && data.at("hardcore").as<nbt::tag_byte>().get() != 0;
    } catch (...) {
        return false;
    }
}

QString modeName(const World& world, bool hardcore)
{
    if (hardcore)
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
    QFile file(serversDatPath);
    if (!file.open(QIODevice::ReadOnly))
        return out;
    const auto root = parseFile(file.readAll());
    if (!root)
        return out;
    try {
        if (!root->has_key("servers", nbt::tag_type::List))
            return out;
        auto& list = root->at("servers").as<nbt::tag_list>();
        for (auto& value : list) {
            if (value.get_type() != nbt::tag_type::Compound)
                continue;
            auto& server = value.as<nbt::tag_compound>();
            ServerEntry entry;
            if (server.has_key("ip", nbt::tag_type::String))
                entry.address = QString::fromUtf8(server.at("ip").as<nbt::tag_string>().get().c_str()).trimmed();
            if (entry.address.isEmpty())
                continue;
            if (server.has_key("name", nbt::tag_type::String))
                entry.name = QString::fromUtf8(server.at("name").as<nbt::tag_string>().get().c_str()).trimmed();
            if (entry.name.isEmpty())
                entry.name = entry.address;
            if (server.has_key("icon", nbt::tag_type::String))
                entry.favicon = QByteArray::fromBase64(QByteArray::fromStdString(server.at("icon").as<nbt::tag_string>().get()));
            out.append(entry);
            if (out.size() >= serversRead)
                break;
        }
    } catch (...) {
        return {};
    }
    return out;
}

Scan scanInstance(const QString& gameRoot, const Scan* cached)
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

    if (cached && cached->stamp == stamp)
        return *cached;

    Scan out;
    out.stamp = stamp;
    out.serversChanged = serversChanged;
    if (serversFile.exists())
        out.servers = readServers(serversFile.filePath());

    std::stable_sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) { return a.changed > b.changed; });
    for (int i = 0; i < found.size() && i < worldsRead; i++) {
        World world(found[i].dir);
        world.loadMetadata();
        if (!world.isValid())
            continue;
        WorldEntry entry;
        entry.folder = world.folderName();
        entry.name = world.name();
        entry.icon = world.iconFile();
        entry.gameMode = modeName(world, isHardcore(found[i].dir.filePath() + QStringLiteral("/level.dat")));
        entry.lastPlayed = world.lastPlayed().isValid() ? world.lastPlayed().toMSecsSinceEpoch() : found[i].changed;
        out.worlds.append(entry);
    }
    std::stable_sort(out.worlds.begin(), out.worlds.end(), [](const WorldEntry& a, const WorldEntry& b) { return a.lastPlayed > b.lastPlayed; });
    if (out.worlds.size() > worldsPerInstance)
        out.worlds.resize(worldsPerInstance);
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

}  // namespace Portal::Home
