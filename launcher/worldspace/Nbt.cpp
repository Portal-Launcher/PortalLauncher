// SPDX-License-Identifier: GPL-3.0-only
#include "Nbt.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include <QFile>

namespace WorldSpace {

namespace {

// Nothing Minecraft keeps in one piece is bigger, and a damaged one must not take all of the memory.
constexpr qsizetype Most = 256 * 1024 * 1024;

}  // namespace

std::optional<QByteArray> inflated(QByteArrayView from, qsizetype most)
{
    z_stream stream{};
    // Tells gzip and zlib apart by itself.
    if (inflateInit2(&stream, 15 + 32) != Z_OK)
        return std::nullopt;
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(from.data()));
    stream.avail_in = static_cast<uInt>(from.size());
    QByteArray out(std::min(std::max<qsizetype>(from.size() * 6, 16 * 1024), most), Qt::Uninitialized);
    qsizetype have = 0;
    int result = Z_OK;
    while (result == Z_OK) {
        if (have == out.size()) {
            if (out.size() >= most)
                break;
            out.resizeForOverwrite(std::min(out.size() * 2, most));
        }
        stream.next_out = reinterpret_cast<Bytef*>(out.data() + have);
        stream.avail_out = static_cast<uInt>(out.size() - have);
        result = inflate(&stream, Z_NO_FLUSH);
        have = out.size() - stream.avail_out;
    }
    inflateEnd(&stream);
    if (result != Z_STREAM_END)
        return std::nullopt;
    out.truncate(have);
    return out;
}

namespace {

// One block of LZ4, as its format page describes it: runs of new bytes, and runs that were there before.
bool lz4Block(const uchar* in, const uchar* inEnd, char* out, qsizetype size)
{
    qsizetype have = 0;
    const auto longer = [&](qsizetype& length) {
        uchar more = 255;
        while (more == 255) {
            if (in >= inEnd)
                return false;
            more = *in++;
            length += more;
        }
        return true;
    };
    while (in < inEnd) {
        const uchar token = *in++;
        qsizetype fresh = token >> 4;
        if (fresh == 15 && !longer(fresh))
            return false;
        if (fresh > inEnd - in || fresh > size - have)
            return false;
        std::memcpy(out + have, in, static_cast<size_t>(fresh));
        in += fresh;
        have += fresh;
        if (in >= inEnd)
            break;
        if (inEnd - in < 2)
            return false;
        const qsizetype back = in[0] | (in[1] << 8);
        in += 2;
        qsizetype again = token & 15;
        if (again == 15 && !longer(again))
            return false;
        again += 4;
        if (back == 0 || back > have || again > size - have)
            return false;
        // Byte by byte: it may repeat what it is just writing.
        for (qsizetype i = 0; i < again; i++, have++)
            out[have] = out[have - back];
    }
    return have == size;
}

// The game writes LZ4 through a Java library with its own frame around each block.
std::optional<QByteArray> lz4(QByteArrayView from)
{
    constexpr char Mark[] = "LZ4Block";
    constexpr qsizetype Head = 8 + 1 + 4 + 4 + 4;
    QByteArray out;
    qsizetype at = 0;
    while (at + Head <= from.size()) {
        const char* head = from.data() + at;
        if (std::memcmp(head, Mark, 8) != 0)
            return std::nullopt;
        const int method = static_cast<uchar>(head[8]) & 0xf0;
        const qsizetype packed = qFromLittleEndian<qint32>(head + 9);
        const qsizetype size = qFromLittleEndian<qint32>(head + 13);
        at += Head;
        if (packed < 0 || size < 0 || packed > from.size() - at || size > Most - out.size())
            return std::nullopt;
        if (size == 0)
            return out;
        const qsizetype had = out.size();
        if (method == 0x10) {
            if (packed != size)
                return std::nullopt;
            out.append(from.sliced(at, packed));
        } else if (method == 0x20) {
            out.resize(had + size);
            const auto* in = reinterpret_cast<const uchar*>(from.data() + at);
            if (!lz4Block(in, in + packed, out.data() + had, size))
                return std::nullopt;
        } else {
            return std::nullopt;
        }
        at += packed;
    }
    return out.isEmpty() ? std::nullopt : std::optional(out);
}

}  // namespace

Unpacked unpackChunk(QByteArrayView stored)
{
    if (stored.size() < 5)
        return {};
    const qint64 length = qFromBigEndian<quint32>(stored.data());
    if (length < 1 || length + 4 > stored.size())
        return {};
    const uchar how = static_cast<uchar>(stored.at(4));
    if (how & 0x80)
        return { Unpacked::State::Elsewhere, {} };
    const QByteArrayView data = stored.sliced(5, length - 1);
    std::optional<QByteArray> out;
    switch (how) {
        case 1:
        case 2:
            out = inflated(data, Most);
            break;
        case 3:
            out = data.toByteArray();
            break;
        case 4:
            out = lz4(data);
            break;
        default:
            return { Unpacked::State::Unknown, {} };
    }
    if (!out)
        return {};
    return { Unpacked::State::Fine, std::move(*out) };
}

std::optional<QByteArray> unpackDat(QByteArrayView stored)
{
    if (stored.size() < 3)
        return std::nullopt;
    const auto first = static_cast<uchar>(stored.at(0));
    if (first == 0x1f || first == 0x78)
        return inflated(stored, Most);
    return first == Nbt::Compound ? std::optional(stored.toByteArray()) : std::nullopt;
}

namespace {

qint64 seedIn(Nbt& nbt)
{
    qint64 seed = 0;
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (name == "seed")
            seed = nbt.whole(type);
        else
            nbt.skip(type);
    }
    return seed;
}

// The compound of a player: where they stood, and in which dimension.
void playerIn(Nbt& nbt, LevelFacts* out)
{
    QString dimension;
    bool placed = false;
    double x = 0;
    double z = 0;
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (name == "Pos" && type == Nbt::List) {
            Nbt::Type of = Nbt::End;
            const qint32 count = nbt.list(&of);
            for (qint32 i = 0; i < count && nbt.ok(); i++) {
                const double value = nbt.real(of);
                if (i == 0)
                    x = value;
                else if (i == 2)
                    z = value;
            }
            placed = count == 3 && std::isfinite(x) && std::isfinite(z);
        } else if (name == "Dimension" && type == Nbt::String) {
            dimension = QString::fromUtf8(nbt.text());
        } else if (name == "Dimension" && type != Nbt::Compound && type != Nbt::List) {
            // A number before 1.16; the ones of mods are not known here.
            const qint64 number = nbt.whole(type);
            dimension = number == 0 ? QStringLiteral("minecraft:overworld") : number == -1 ? QStringLiteral("minecraft:the_nether") : number == 1 ? QStringLiteral("minecraft:the_end") : QString();
        } else {
            nbt.skip(type);
        }
    }
    if (!nbt.ok() || !placed || dimension.isEmpty())
        return;
    out->playerDimension = dimension;
    out->playerX = x;
    out->playerZ = z;
}

}  // namespace

void playerFrom(QByteArrayView file, LevelFacts* out)
{
    const auto bytes = unpackDat(file);
    if (!bytes)
        return;
    Nbt nbt(*bytes);
    if (nbt.enterRoot())
        playerIn(nbt, out);
}

LevelFacts levelFrom(QByteArrayView level, QByteArrayView gen)
{
    LevelFacts out;
    const auto bytes = unpackDat(level);
    if (!bytes)
        return out;
    Nbt nbt(*bytes);
    if (!nbt.enterRoot())
        return out;
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (name != "Data" || type != Nbt::Compound) {
            nbt.skip(type);
            continue;
        }
        out.valid = true;
        while (nbt.next(&type, &name)) {
            if (name == "LevelName" && type == Nbt::String) {
                out.name = QString::fromUtf8(nbt.text());
            } else if (name == "RandomSeed") {
                out.seed = nbt.whole(type);
            } else if (name == "WorldGenSettings" && type == Nbt::Compound) {
                out.seed = seedIn(nbt);
            } else if (name == "Time") {
                out.time = nbt.whole(type);
            } else if (name == "LastPlayed") {
                out.lastPlayed = nbt.whole(type);
            } else if (name == "DataVersion") {
                out.dataVersion = static_cast<int>(nbt.whole(type));
            } else if (name == "GameType") {
                out.gameType = static_cast<int>(nbt.whole(type));
            } else if (name == "hardcore") {
                out.hardcore = nbt.whole(type) != 0;
            } else if (name == "SpawnX") {
                out.spawnX = static_cast<int>(nbt.whole(type));
            } else if (name == "SpawnZ") {
                out.spawnZ = static_cast<int>(nbt.whole(type));
            } else if (name == "spawn" && type == Nbt::Compound) {
                while (nbt.next(&type, &name)) {
                    if (name == "pos" && type == Nbt::IntArray) {
                        const Nbt::Ints pos = nbt.ints();
                        if (pos.count == 3) {
                            out.spawnX = pos.at(0);
                            out.spawnZ = pos.at(2);
                        }
                    } else {
                        nbt.skip(type);
                    }
                }
            } else if (name == "Player" && type == Nbt::Compound) {
                playerIn(nbt, &out);
            } else if (name == "singleplayer_uuid" && type == Nbt::IntArray) {
                const Nbt::Ints id = nbt.ints();
                if (id.count == 4)
                    out.player = QUuid::fromRfc4122(QByteArrayView(id.data, 16));
            } else if (name == "Version" && type == Nbt::Compound) {
                while (nbt.next(&type, &name)) {
                    if (name == "Name" && type == Nbt::String)
                        out.minecraft = QString::fromUtf8(nbt.text());
                    else
                        nbt.skip(type);
                }
            } else {
                nbt.skip(type);
            }
        }
    }
    out.valid = out.valid && nbt.ok();
    if (out.valid && out.seed == 0 && !gen.isEmpty()) {
        if (const auto more = unpackDat(gen)) {
            Nbt settings(*more);
            if (settings.enterRoot()) {
                while (settings.next(&type, &name)) {
                    if (name == "data" && type == Nbt::Compound)
                        out.seed = seedIn(settings);
                    else
                        settings.skip(type);
                }
            }
        }
    }
    return out;
}

namespace {

std::optional<QByteArray> fileBytes(const QString& path)
{
    QFile file(path);
    // A level.dat is a few hundred KB with everything a player carries. Something far bigger is not one.
    if (!file.open(QIODevice::ReadOnly) || file.size() > 256LL * 1024 * 1024)
        return std::nullopt;
    const qint64 size = file.size();
    QByteArray bytes = file.readAll();
    return bytes.size() == size ? std::optional(std::move(bytes)) : std::nullopt;
}

}  // namespace

LevelFacts readLevel(const QString& worldFolder)
{
    const auto gen = fileBytes(worldFolder + QStringLiteral("/data/minecraft/world_gen_settings.dat"));
    for (const char* name : { "/level.dat", "/level.dat_old" }) {
        const auto level = fileBytes(worldFolder + QLatin1String(name));
        if (!level)
            continue;
        LevelFacts facts = levelFrom(*level, gen.value_or(QByteArray()));
        if (!facts.valid)
            continue;
        if (facts.playerDimension.isEmpty() && !facts.player.isNull()) {
            for (const char* folder : { "/players/data/", "/playerdata/" }) {
                if (const auto file = fileBytes(worldFolder + QLatin1String(folder) + facts.player.toString(QUuid::WithoutBraces) + QStringLiteral(".dat"))) {
                    playerFrom(*file, &facts);
                    break;
                }
            }
        }
        return facts;
    }
    return {};
}

}  // namespace WorldSpace
