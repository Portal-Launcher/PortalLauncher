// SPDX-License-Identifier: GPL-3.0-only
#include "WorldIds.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include "BlockTextures.h"
#include "Region.h"
#include "archive/ArchiveReader.h"

namespace WorldSpace {

namespace {

constexpr int DEEP = 64;  // a chest in a bag in a chest; the game itself stops long before

bool fromMod(QByteArrayView id)
{
    const qsizetype at = id.indexOf(':');
    return at > 0 && id.first(at) != QByteArrayView("minecraft");
}

bool isList(Nbt::Type type, QByteArrayView name, QByteArrayView now, QByteArrayView before)
{
    return type == Nbt::List && (name == now || name == before);
}

// Everything in here that is a stack of something: it has a name and a number. Bags hold others, so it looks inside.
void findStacks(Nbt& nbt, Nbt::Type type, QHash<QByteArray, int>* out, bool ownToo, int depth)
{
    if (depth > DEEP) {
        nbt.skip(type);
        return;
    }
    if (type == Nbt::List) {
        Nbt::Type of = Nbt::End;
        const qint32 count = nbt.list(&of);
        for (qint32 i = 0; i < count && nbt.ok(); i++)
            findStacks(nbt, of, out, ownToo, depth + 1);
        return;
    }
    if (type != Nbt::Compound) {
        nbt.skip(type);
        return;
    }
    QByteArrayView id;
    bool counted = false;
    Nbt::Type of = Nbt::End;
    QByteArrayView name;
    while (nbt.next(&of, &name)) {
        if (of == Nbt::String && name == QByteArrayView("id")) {
            id = nbt.text();
        } else if (name == QByteArrayView("Count") || name == QByteArrayView("count") || name == QByteArrayView("Slot")) {
            counted = true;
            nbt.skip(of);
        } else {
            findStacks(nbt, of, out, ownToo, depth + 1);
        }
    }
    if (counted && !id.isEmpty() && (ownToo ? id.contains(':') : fromMod(id)))
        (*out)[id.toByteArray()]++;
}

// Chests and machines, or creatures: what each one is, and what it holds.
void takeThings(Nbt& nbt, WorldIds* out, bool alive)
{
    Nbt::Type of = Nbt::End;
    const qint32 count = nbt.list(&of);
    for (qint32 i = 0; i < count && nbt.ok(); i++) {
        if (of != Nbt::Compound) {
            nbt.skip(of);
            continue;
        }
        Nbt::Type type = Nbt::End;
        QByteArrayView name;
        while (nbt.next(&type, &name)) {
            if (type == Nbt::String && name == QByteArrayView("id")) {
                const QByteArrayView id = nbt.text();
                if (alive && fromMod(id))
                    out->creatures[id.toByteArray()]++;
            } else {
                findStacks(nbt, type, &out->things, false, 1);
            }
        }
    }
}

void takePalette(Nbt& nbt, QSet<QByteArray>* here)
{
    Nbt::Type of = Nbt::End;
    const qint32 count = nbt.list(&of);
    for (qint32 i = 0; i < count && nbt.ok(); i++) {
        if (of == Nbt::String) {
            if (const QByteArrayView id = nbt.text(); fromMod(id))
                here->insert(id.toByteArray());
            continue;
        }
        if (of != Nbt::Compound) {
            nbt.skip(of);
            continue;
        }
        Nbt::Type type = Nbt::End;
        QByteArrayView name;
        while (nbt.next(&type, &name)) {
            if (type == Nbt::String && name == QByteArrayView("Name")) {
                if (const QByteArrayView id = nbt.text(); fromMod(id))
                    here->insert(id.toByteArray());
            } else {
                nbt.skip(type);
            }
        }
    }
}

// Where mods put land of their own: the structures that start in this chunk.
void takeStructures(Nbt& nbt, WorldIds* out)
{
    Nbt::Type type = Nbt::End;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (type != Nbt::Compound || (name != QByteArrayView("starts") && name != QByteArrayView("Starts"))) {
            nbt.skip(type);
            continue;
        }
        Nbt::Type of = Nbt::End;
        QByteArrayView key;
        while (nbt.next(&of, &key)) {
            if (of != Nbt::Compound) {
                nbt.skip(of);
                continue;
            }
            Nbt::Type inner = Nbt::End;
            QByteArrayView part;
            while (nbt.next(&inner, &part)) {
                if (inner == Nbt::String && part == QByteArrayView("id")) {
                    // "INVALID" where there could have been one and is none.
                    if (const QByteArrayView id = nbt.text(); fromMod(id))
                        out->places[id.toByteArray()]++;
                } else {
                    nbt.skip(inner);
                }
            }
        }
    }
}

void takeSection(Nbt& nbt, QSet<QByteArray>* here, QSet<QByteArray>* biomes, const QHash<int, QByteArray>& numbers)
{
    QByteArrayView low;
    QByteArrayView high;
    Nbt::Type type = Nbt::End;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (type == Nbt::List && name == QByteArrayView("Palette")) {
            takePalette(nbt, here);
        } else if (type == Nbt::Compound && (name == QByteArrayView("block_states") || name == QByteArrayView("biomes"))) {
            QSet<QByteArray>* into = name == QByteArrayView("biomes") ? biomes : here;
            Nbt::Type inner = Nbt::End;
            QByteArrayView part;
            while (nbt.next(&inner, &part)) {
                if (inner == Nbt::List && part == QByteArrayView("palette"))
                    takePalette(nbt, into);
                else
                    nbt.skip(inner);
            }
        } else if (type == Nbt::ByteArray && name == QByteArrayView("Blocks")) {
            low = nbt.bytes();
        } else if (type == Nbt::ByteArray && name == QByteArrayView("Add")) {
            high = nbt.bytes();
        } else {
            nbt.skip(type);
        }
    }
    if (numbers.isEmpty() || low.size() != 4096)
        return;
    // Up to 1.12 a block is a number, and only the world itself knows which mod it is from.
    std::array<bool, 4096> seen{};
    for (qsizetype i = 0; i < 4096; i++) {
        int number = static_cast<uchar>(low.at(i));
        if (high.size() == 2048)
            number |= ((static_cast<uchar>(high.at(i / 2)) >> ((i & 1) * 4)) & 15) << 8;
        seen[static_cast<size_t>(number)] = true;
    }
    for (int number = 0; number < 4096; number++) {
        if (!seen[static_cast<size_t>(number)])
            continue;
        if (const auto id = numbers.constFind(number); id != numbers.constEnd() && fromMod(*id))
            here->insert(*id);
    }
}

void takeChunk(Nbt& nbt, WorldIds* out, QSet<QByteArray>* here, QSet<QByteArray>* biomes, const QHash<int, QByteArray>& numbers, bool inLevel)
{
    Nbt::Type type = Nbt::End;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (!inLevel && type == Nbt::Compound && name == QByteArrayView("Level")) {
            takeChunk(nbt, out, here, biomes, numbers, true);
        } else if (isList(type, name, "sections", "Sections")) {
            Nbt::Type of = Nbt::End;
            const qint32 count = nbt.list(&of);
            for (qint32 i = 0; i < count && nbt.ok(); i++) {
                if (of == Nbt::Compound)
                    takeSection(nbt, here, biomes, numbers);
                else
                    nbt.skip(of);
            }
        } else if (isList(type, name, "block_entities", "TileEntities")) {
            takeThings(nbt, out, false);
        } else if (isList(type, name, "Entities", "entities")) {
            takeThings(nbt, out, true);
        } else if (type == Nbt::Compound && (name == QByteArrayView("structures") || name == QByteArrayView("Structures"))) {
            takeStructures(nbt, out);
        } else if (name == QByteArrayView("Biomes")) {
            out->placesByNumber = true;
            nbt.skip(type);
        } else {
            nbt.skip(type);
        }
    }
}

void readRegion(const QString& path, bool land, WorldIds* out, const QHash<int, QByteArray>& numbers, const std::atomic_bool* stop)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        out->unread++;
        return;
    }
    if (file.size() == 0)
        return;
    const auto head = RegionHead::read(file);
    if (!head) {
        out->unread++;
        return;
    }
    const auto place = regionPlace(QFileInfo(path).fileName());
    for (int i = 0; i < CHUNKS; i++) {
        if (stop && stop->load(std::memory_order_relaxed))
            return;
        const RegionHead::Slot& slot = head->table[static_cast<size_t>(i)];
        if (!slot.there())
            continue;
        // One chunk in memory at a time: a region can be hundreds of megabytes.
        if (!file.seek(static_cast<qint64>(slot.first) * SECTOR)) {
            out->unread++;
            continue;
        }
        const QByteArray sectors = file.read(static_cast<qint64>(slot.sectors) * SECTOR);
        const qint64 length = sectors.size() > 4 ? 4 + static_cast<qint64>(qFromBigEndian<quint32>(sectors.constData())) : 0;
        if (length < 5 || length > sectors.size()) {
            out->unread++;
            continue;
        }
        Unpacked chunk = unpackChunk(QByteArrayView(sectors).first(length));
        if (chunk.state == Unpacked::State::Elsewhere && place) {
            QFile big(QFileInfo(path).dir().filePath(bigChunkName(place->x * 32 + (i & 31), place->z * 32 + (i >> 5))));
            // How it is packed is said by the byte in the region file, without the bit that says it is elsewhere.
            if (big.open(QIODevice::ReadOnly)) {
                QByteArray stored(4, '\0');
                const QByteArray data = big.readAll();
                qToBigEndian<quint32>(static_cast<quint32>(data.size() + 1), stored.data());
                stored.append(static_cast<char>(static_cast<uchar>(sectors.at(4)) & 127)).append(data);
                chunk = unpackChunk(stored);
            }
        }
        if (chunk.state != Unpacked::State::Fine || !addChunk(chunk.bytes, out, numbers)) {
            out->unread++;
            continue;
        }
        if (land)
            out->chunks++;
    }
}

QByteArray nameIn(const QStringList& parts, qsizetype from, qsizetype cut)
{
    return (parts.at(1) + QLatin1Char(':') + parts.mid(from).join(QLatin1Char('/')).chopped(cut)).toUtf8();
}

// How much each file has in each namespace.
using Shares = QHash<QByteArray, QHash<QString, int>>;

void readJar(const QString& jar, const QString& shown, KnownIds* out, Shares* shares, const QString& temp, int depth, const std::atomic_bool* stop)
{
    int inside = 0;
    QStringList nested;
    MMCZip::ArchiveReader reader(jar);
    const auto done = reader.parse([&](MMCZip::ArchiveReader::File* file) -> Result<bool> {
        const bool enough = stop && stop->load(std::memory_order_relaxed);
        const QString name = file->filename();
        if (!enough && depth < 3 && file->isFile() && name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive)) {
            if (auto bytes = file->readAll(256 * 1024 * 1024); bytes) {
                const QString copy = temp + QLatin1Char('/') + QString::number(depth) + QLatin1Char('-') + QString::number(inside++) + QLatin1String(".jar");
                QFile to(copy);
                if (to.open(QIODevice::WriteOnly) && to.write(*bytes) == bytes->size())
                    nested.append(copy);
            }
            return false;
        }
        const QStringList parts = name.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (parts.size() > 3 && parts.at(0) == QLatin1String("assets") && name.endsWith(QLatin1String(".json"))) {
            if (parts.at(2) == QLatin1String("blockstates"))
                out->blocks.insert(nameIn(parts, 3, 5));
            else if (parts.at(2) == QLatin1String("items"))
                out->things.insert(nameIn(parts, 3, 5));
            else if (parts.at(2) == QLatin1String("models") && parts.at(3) == QLatin1String("item") && parts.size() > 4)
                out->things.insert(nameIn(parts, 4, 5));
        }
        if (parts.size() > 3 && parts.at(0) == QLatin1String("data") && name.endsWith(QLatin1String(".json"))) {
            const QString& kind = parts.at(2);
            const QString& of = parts.at(3);
            if (kind == QLatin1String("dimension"))
                out->places.insert(nameIn(parts, 3, 5));
            else if (parts.size() > 4 && kind == QLatin1String("worldgen") && (of == QLatin1String("biome") || of.contains(QLatin1String("structure"))))
                out->places.insert(nameIn(parts, 4, 5));
        }
        // Pictures and words are a mod's own. Data is as often written for somebody else's.
        if (parts.size() > 2 && (parts.at(0) == QLatin1String("assets") || parts.at(0) == QLatin1String("data")))
            (*shares)[parts.at(1).toUtf8()][shown] += parts.at(0) == QLatin1String("assets") ? 20 : 1;
        if (auto skipped = file->skip(); !skipped)
            return std::unexpected{ skipped.error() };
        return enough;
    });
    if (!done && !(stop && stop->load(std::memory_order_relaxed)))
        out->unread.append(shown);
    for (const QString& copy : std::as_const(nested)) {
        readJar(copy, shown, out, shares, temp, depth + 1, stop);
        QFile::remove(copy);
    }
}

void add(QHash<QByteArray, int>* to, const QHash<QByteArray, int>& from)
{
    for (auto it = from.constBegin(); it != from.constEnd(); ++it)
        (*to)[it.key()] += it.value();
}

QStringList playerFiles(const QString& world)
{
    QStringList files;
    // 26.1 moved them.
    for (const char* folder : { "playerdata", "players/data" }) {
        for (const QFileInfo& info : QDir(world + QLatin1Char('/') + QLatin1String(folder)).entryInfoList({ QStringLiteral("*.dat") }, QDir::Files))
            files.append(info.filePath());
    }
    return files;
}

}  // namespace

void WorldIds::operator+=(const WorldIds& other)
{
    add(&blocks, other.blocks);
    add(&things, other.things);
    add(&creatures, other.creatures);
    add(&places, other.places);
    add(&carried, other.carried);
    chunks += other.chunks;
    unread += other.unread;
    placesByNumber |= other.placesByNumber;
}

bool addChunk(QByteArrayView bytes, WorldIds* out, const QHash<int, QByteArray>& numbers)
{
    Nbt nbt(bytes);
    QSet<QByteArray> here;
    QSet<QByteArray> biomes;
    if (!nbt.enterRoot())
        return false;
    takeChunk(nbt, out, &here, &biomes, numbers, false);
    for (const QByteArray& id : std::as_const(biomes))
        out->places[id]++;
    for (const QByteArray& id : std::as_const(here))
        out->blocks[id]++;
    return nbt.ok();
}

bool addPlayer(QByteArrayView bytes, WorldIds* out)
{
    Nbt nbt(bytes);
    if (!nbt.enterRoot())
        return false;
    // In level.dat the player is Data/Player; what else is in there has no stacks.
    Nbt::Type type = Nbt::End;
    QByteArrayView name;
    while (nbt.next(&type, &name))
        findStacks(nbt, type, &out->carried, true, 0);
    return nbt.ok();
}

WorldIds playersOf(const QString& world)
{
    WorldIds out;
    QStringList files = playerFiles(world);
    // The one who plays alone is in level.dat and in a file of their own: the file is the newer way to keep it.
    if (files.isEmpty())
        files.append(world + QLatin1String("/level.dat"));
    for (const QString& path : std::as_const(files)) {
        QFile file(path);
        const auto bytes = file.open(QIODevice::ReadOnly) ? unpackDat(file.readAll()) : std::nullopt;
        if (!bytes || !addPlayer(*bytes, &out))
            out.unread++;
    }
    out.whole = true;
    return out;
}

WorldIds idsOf(const QString& world, const Content& content, const std::atomic_bool* stop, const std::function<void(double)>& told)
{
    struct Work {
        QString path;
        bool land;
        qint64 size;
    };
    QList<Work> todo;
    qint64 all = 1;
    for (const Dimension& dimension : content.dimensions) {
        if (dimension.leftBehind)
            continue;
        for (const RegionFile& file : dimension.land) {
            todo.append({ file.path, true, file.size });
            all += file.size;
        }
        // Since 1.17 the creatures are in files of their own, beside the land.
        const QString folder = world + QLatin1Char('/') + (dimension.folder.isEmpty() ? QString() : dimension.folder + QLatin1Char('/')) + QLatin1String("entities");
        for (const QFileInfo& info : QDir(folder).entryInfoList({ QStringLiteral("r.*.mca") }, QDir::Files)) {
            todo.append({ info.filePath(), false, info.size() });
            all += info.size();
        }
    }
    // The big ones first, so one thread is not left with one at the end.
    std::sort(todo.begin(), todo.end(), [](const Work& a, const Work& b) { return a.size > b.size; });

    WorldIds out = playersOf(world);
    for (const Dimension& dimension : content.dimensions) {
        // One from before 1.16 has its folder's name instead, which says nothing about whose it is.
        if (!dimension.leftBehind && !dimension.id.startsWith(QLatin1String("dim:")) && fromMod(dimension.id.toUtf8()))
            out.places[dimension.id.toUtf8()]++;
    }
    const QHash<int, QByteArray> numbers = numbersOf(world);
    QMutex lock;
    std::atomic_int next{ 0 };
    qint64 read = 0;
    QThreadPool pool;
    const int threads = std::clamp(QThread::idealThreadCount() / 2 - 1, 1, 4);
    pool.setMaxThreadCount(threads);
    pool.setThreadPriority(QThread::LowPriority);
    for (int t = 0; t < threads; t++) {
        pool.start([&] {
            WorldIds own;
            while (!(stop && stop->load(std::memory_order_relaxed))) {
                const int i = next.fetch_add(1);
                if (i >= todo.size())
                    break;
                readRegion(todo.at(i).path, todo.at(i).land, &own, numbers, stop);
                const QMutexLocker locked(&lock);
                read += todo.at(i).size;
                if (told)
                    told(static_cast<double>(read) / static_cast<double>(all));
            }
            const QMutexLocker locked(&lock);
            out += own;
        });
    }
    pool.waitForDone();
    out.whole = !(stop && stop->load());
    return out;
}

KnownIds idsIn(const QStringList& jars, const std::atomic_bool* stop)
{
    KnownIds out;
    Shares shares;
    const QTemporaryDir temp;
    for (const QString& jar : jars) {
        if (stop && stop->load(std::memory_order_relaxed))
            break;
        readJar(jar, QFileInfo(jar).fileName(), &out, &shares, temp.path(), 0, stop);
    }
    for (auto space = shares.constBegin(); space != shares.constEnd(); ++space) {
        QString owner;
        for (auto file = space->constBegin(); file != space->constEnd(); ++file) {
            const int most = space->value(owner);
            if (*file > most || (*file == most && file.key() < owner))
                owner = file.key();
        }
        out.spaces.insert(space.key(), owner);
    }
    return out;
}

}  // namespace WorldSpace
