// SPDX-License-Identifier: GPL-3.0-only
#include "HostPlayer.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QUuid>
#include <QtEndian>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <utility>

#include "GZip.h"
#include "WorldSave.h"
#include "worldspace/Nbt.h"

namespace WorldKeep {

namespace {

using WorldSpace::Nbt;

// One value in a compound: where its type byte is, where the value itself begins, and where the next one does.
struct Tag {
    const char* start = nullptr;
    const char* value = nullptr;
    const char* end = nullptr;
    Nbt::Type type = Nbt::End;
    explicit operator bool() const { return start != nullptr; }
};

// Goes through a compound that is being read and finds these; the walk ends behind it. False when it is damaged.
bool look(Nbt& nbt, std::initializer_list<std::pair<const char*, Tag*>> wanted)
{
    while (true) {
        const char* start = nbt.place();
        Nbt::Type type = Nbt::End;
        QByteArrayView name;
        if (!nbt.next(&type, &name))
            return nbt.ok();
        const char* value = nbt.place();
        nbt.skip(type);
        if (!nbt.ok())
            return false;
        for (const auto& [which, tag] : wanted) {
            if (name == QByteArrayView(which))
                *tag = { start, value, nbt.place(), type };
        }
    }
}

struct Player {
    QUuid uuid;
    int dataVersion = 0;
};

std::optional<Player> readPlayer(QByteArrayView all, const char* value)
{
    Nbt nbt(QByteArrayView(value, all.data() + all.size()));
    Tag uuid;
    Tag most;
    Tag least;
    Tag version;
    if (!look(nbt, { { "UUID", &uuid }, { "UUIDMost", &most }, { "UUIDLeast", &least }, { "DataVersion", &version } }))
        return std::nullopt;
    Player out;
    std::array<char, 16> raw{};
    if (uuid && uuid.type == Nbt::IntArray && uuid.end - uuid.value == 20)
        std::copy_n(uuid.value + 4, 16, raw.begin());
    else if (most && least && most.type == Nbt::Long && least.type == Nbt::Long) {
        std::copy_n(most.value, 8, raw.begin());
        std::copy_n(least.value, 8, raw.begin() + 8);
    }
    out.uuid = QUuid::fromRfc4122(QByteArrayView(raw.data(), 16));
    if (version && version.type == Nbt::Int)
        out.dataVersion = qFromBigEndian<qint32>(version.value);
    return out;
}

struct Level {
    Tag data;
    Tag player;
    Tag single;  // singleplayer_uuid, since 26.1
    Tag version;
    Tag name;
    // Behind the last value of Data, where a new one can go.
    const char* dataEnd = nullptr;
    int dataVersion = 0;
};

std::optional<Level> readLevel(QByteArrayView level)
{
    Nbt nbt(level);
    Level out;
    if (!nbt.enterRoot() || !look(nbt, { { "Data", &out.data } }) || !out.data || out.data.type != Nbt::Compound)
        return std::nullopt;
    Nbt data = nbt.from(out.data.value);
    if (!look(data, { { "Player", &out.player }, { "singleplayer_uuid", &out.single }, { "DataVersion", &out.version }, { "LevelName", &out.name } }))
        return std::nullopt;
    out.dataEnd = data.place() - 1;
    if (out.version && out.version.type == Nbt::Int)
        out.dataVersion = qFromBigEndian<qint32>(out.version.value);
    if ((out.player && out.player.type != Nbt::Compound) || (out.single && (out.single.type != Nbt::IntArray || out.single.end - out.single.value != 20)))
        return std::nullopt;
    return out;
}

QByteArray header(Nbt::Type type, QByteArrayView name)
{
    QByteArray out(3, '\0');
    out[0] = static_cast<char>(type);
    qToBigEndian<quint16>(static_cast<quint16>(name.size()), out.data() + 1);
    out.append(name);
    return out;
}

QByteArray between(const char* from, const char* to)
{
    return QByteArray(from, to - from);
}

// An account's id is written with dashes by the game and without them by Mojang and Portal; QUuid only reads the first.
QUuid uuidOf(QString id)
{
    id.remove(QLatin1Char('-')).remove(QLatin1Char('{')).remove(QLatin1Char('}'));
    const QByteArray raw = QByteArray::fromHex(id.toLatin1());
    // Whatever isn't a digit of it is passed over in reading, so it is written again to see that nothing was.
    return raw.size() == 16 && QLatin1StringView(raw.toHex()) == id.toLower() ? QUuid::fromRfc4122(raw) : QUuid();
}

}  // namespace

QString hostOf(QByteArrayView level)
{
    const auto read = readLevel(level);
    if (!read)
        return {};
    QUuid uuid;
    if (read->single)
        uuid = QUuid::fromRfc4122(QByteArrayView(read->single.value + 4, 16));
    else if (read->player) {
        if (const auto player = readPlayer(level, read->player.value))
            uuid = player->uuid;
    }
    return uuid.isNull() ? QString() : uuid.toString(QUuid::WithoutBraces);
}

QByteArray withName(QByteArrayView level, const QString& name)
{
    const auto read = readLevel(level);
    // Java writes a letter outside the first 65,536 in a way of its own, so those stay out of the name.
    QString plain;
    for (const QChar c : name) {
        if (!c.isSurrogate() && !c.isNull())
            plain.append(c);
    }
    const QByteArray text = plain.left(200).toUtf8();
    if (!read || text.isEmpty())
        return {};
    QByteArray length(2, '\0');
    qToBigEndian<quint16>(static_cast<quint16>(text.size()), length.data());
    const char* from = read->name ? read->name.start : read->dataEnd;
    const char* to = read->name ? read->name.end : read->dataEnd;
    return between(level.data(), from) + header(Nbt::String, "LevelName") + length + text + between(to, level.data() + level.size());
}

std::expected<HostParts, HostTrouble> hostParts(QByteArrayView level, const QString& uuid, const std::optional<QByteArray>& player, bool namesFile)
{
    const QUuid host = uuidOf(uuid);
    const auto read = readLevel(level);
    if (!read || host.isNull())
        return std::unexpected(HostTrouble::Unreadable);
    const char* begin = level.data();
    const char* end = begin + level.size();
    HostParts out;

    if (read->single || (!read->player && namesFile)) {
        // The game finds the file by itself, and brings what is in it up to date.
        QByteArray tag = header(Nbt::IntArray, "singleplayer_uuid");
        QByteArray count(4, '\0');
        qToBigEndian<qint32>(4, count.data());
        tag += count + host.toRfc4122();
        const char* from = read->single ? read->single.start : read->dataEnd;
        const char* to = read->single ? read->single.end : read->dataEnd;
        out.level = between(begin, from) + tag + between(to, end);
        return out;
    }

    if (read->player) {
        const auto last = readPlayer(level, read->player.value);
        // Without knowing whose they are they would be lost to whoever it is.
        if (!last || last->uuid.isNull())
            return std::unexpected(HostTrouble::Unreadable);
        if (last->uuid == host) {
            out.level = level.toByteArray();
            return out;
        }
        out.last = header(Nbt::Compound, "") + between(read->player.value, read->player.end);
        out.lastUuid = last->uuid.toString(QUuid::WithoutBraces);
    }
    QByteArray tag;
    if (player) {
        Nbt nbt(*player);
        if (!nbt.enterRoot())
            return std::unexpected(HostTrouble::Unreadable);
        const char* value = nbt.place();
        const auto theirs = readPlayer(*player, value);
        Nbt over = nbt.from(value);
        over.skip(Nbt::Compound);
        if (!theirs || !over.ok())
            return std::unexpected(HostTrouble::Unreadable);
        if (theirs->dataVersion != 0 && read->dataVersion != 0 && theirs->dataVersion != read->dataVersion)
            return std::unexpected(HostTrouble::OtherVersion);
        tag = header(Nbt::Compound, "Player") + between(value, over.place());
    }
    const char* from = read->player ? read->player.start : read->dataEnd;
    const char* to = read->player ? read->player.end : read->dataEnd;
    out.level = between(begin, from) + tag + between(to, end);
    return out;
}

namespace {

std::optional<QByteArray> unpacked(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    return WorldSpace::unpackDat(file.readAll());
}

bool packed(const QString& path, const QByteArray& bytes)
{
    QByteArray out;
    if (!QDir().mkpath(QFileInfo(path).path()) || !GZip::zip(bytes, out))
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(out) == out.size() && file.commit() && flushFile(path);
}

}  // namespace

bool nameWorld(const QString& world, const QString& name)
{
    const auto level = unpacked(world + QStringLiteral("/level.dat"));
    const QByteArray named = level ? withName(*level, name) : QByteArray();
    return !named.isEmpty() && packed(world + QStringLiteral("/level.dat_old"), named) && packed(world + QStringLiteral("/level.dat"), named);
}

HostTrouble setHost(const QString& world, const QString& uuid)
{
    const QUuid host = uuidOf(uuid);
    const auto level = unpacked(world + QStringLiteral("/level.dat"));
    if (!level || host.isNull())
        return HostTrouble::Unreadable;
    const auto fileOf = [&](const QString& dashed) { return world + QStringLiteral("/playerdata/%1.dat").arg(dashed); };
    const QString own = fileOf(host.toString(QUuid::WithoutBraces));
    std::optional<QByteArray> player;
    if (QFileInfo::exists(own)) {
        player = unpacked(own);
        if (!player)
            return HostTrouble::Unreadable;
    }
    const auto parts = hostParts(*level, uuid, player, QFileInfo::exists(world + QStringLiteral("/players/data")));
    if (!parts)
        return parts.error();
    // The last host's things are safe before they leave level.dat.
    if (parts->last && !packed(fileOf(parts->lastUuid), *parts->last))
        return HostTrouble::CannotWrite;
    if (parts->level == *level)
        return HostTrouble::None;
    // The game falls back on the older one when it can't read the other, and would find the wrong player there.
    if (!packed(world + QStringLiteral("/level.dat_old"), parts->level) || !packed(world + QStringLiteral("/level.dat"), parts->level))
        return HostTrouble::CannotWrite;
    return HostTrouble::None;
}

}  // namespace WorldKeep
