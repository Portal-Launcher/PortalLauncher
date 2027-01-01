// SPDX-License-Identifier: GPL-3.0-only
#include "MapBook.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "ChunkLook.h"

namespace WorldSpace {

namespace {

constexpr quint32 MAGIC = 0x504d4150;  // "PMAP"
// Counts up when the way a map is drawn changes, and every region is read again.
constexpr quint32 DRAWN = 2;
constexpr quint32 OVERVIEW = 0x504f5632;  // "POV2"
constexpr int HEAVIEST = 32;
// Land that is there and not drawn yet.
constexpr QRgb UNSEEN = 0xff2c2742;
// A region file is 10 MB or so; one far beyond that is read in no hurry but not into all of the memory either.
constexpr qint64 BIGGEST = 1024LL * 1024 * 1024;

QByteArray jpeg(const QImage& image, int quality)
{
    QByteArray out;
    QBuffer buffer(&out);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPG", quality);
    return out;
}

// A JPEG has no clear parts and smears what is next to them, so the holes get the colour of the land around first.
QImage filled(const QImage& land)
{
    qint64 r = 0;
    qint64 g = 0;
    qint64 b = 0;
    qint64 n = 0;
    for (int y = 0; y < land.height(); y += 4) {
        const auto* line = reinterpret_cast<const QRgb*>(land.constScanLine(y));
        for (int x = 0; x < land.width(); x += 4) {
            if (qAlpha(line[x]) == 0)
                continue;
            r += qRed(line[x]);
            g += qGreen(line[x]);
            b += qBlue(line[x]);
            n++;
        }
    }
    QImage out(land.size(), QImage::Format_RGB32);
    out.fill(n > 0 ? qRgb(static_cast<int>(r / n), static_cast<int>(g / n), static_cast<int>(b / n)) : qRgb(0, 0, 0));
    QPainter paint(&out);
    paint.drawImage(0, 0, land);
    return out;
}

// Clears the chunks that are not there again.
QImage masked(const QImage& picture, const std::array<quint8, CHUNKS>& there)
{
    QImage out = picture.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int each = out.width() / 32;
    for (int y = 0; y < out.height(); y++) {
        auto* line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int c = 0; c < 32; c++) {
            if (there[static_cast<size_t>((y / each) * 32 + c)] == 0)
                std::fill_n(line + static_cast<ptrdiff_t>(c) * each, each, 0U);
        }
    }
    return out;
}

// The chunks there is something to see of. One that was only begun is land nobody has been near.
template <typename Facts>
std::array<quint8, CHUNKS> seenOf(const Facts& facts)
{
    std::array<quint8, CHUNKS> out{};
    for (size_t i = 0; i < CHUNKS; i++)
        out[i] = (facts[i].flags & ChunkFact::Finished) != 0 ? 1 : 0;
    return out;
}

quint8 step(double share)
{
    return static_cast<quint8>(1 + std::lround(std::clamp(share, 0.0, 1.0) * 253));
}

QRgb rampAt(const QList<QRgb>& ramp, double share)
{
    const double at = std::clamp(share, 0.0, 1.0) * static_cast<double>(ramp.size() - 1);
    const auto low = static_cast<qsizetype>(at);
    const qsizetype high = std::min(low + 1, ramp.size() - 1);
    const double part = at - static_cast<double>(low);
    const auto one = [part](int a, int b) { return static_cast<int>(a + (b - a) * part + 0.5); };
    return qRgb(one(qRed(ramp.at(low)), qRed(ramp.at(high))), one(qGreen(ramp.at(low)), qGreen(ramp.at(high))), one(qBlue(ramp.at(low)), qBlue(ramp.at(high))));
}

// The slopes that face the light are brighter, the way Minecraft's own maps show hills.
void shade(QImage& land, const std::vector<qint16>& height)
{
    constexpr int W = MapBook::TILE;
    for (int z = 0; z < W; z++) {
        auto* line = reinterpret_cast<QRgb*>(land.scanLine(z));
        for (int x = 0; x < W; x++) {
            if (qAlpha(line[x]) == 0)
                continue;
            const int here = height[static_cast<size_t>(z * W + x)];
            const auto rise = [&](int nx, int nz) {
                if (nx < 0 || nz < 0)
                    return 0;
                const int there = height[static_cast<size_t>(nz * W + nx)];
                return there == INT16_MIN ? 0 : std::clamp(here - there, -4, 4);
            };
            const double slope = rise(x, z - 1) + 0.6 * rise(x - 1, z);
            const double light = std::clamp(1.0 + slope * 0.055 + (here - 72) * 0.0009, 0.62, 1.28);
            const auto lit = [light](int c) { return std::min(255, static_cast<int>(c * light + 0.5)); };
            line[x] = qRgb(lit(qRed(line[x])), lit(qGreen(line[x])), lit(qBlue(line[x])));
        }
    }
}

}  // namespace

RegionLook lookAt(const RegionFile& region, Blocks& blocks, const std::atomic_bool* stop)
{
    RegionLook out;
    if (onlyInTheCloud(region.path)) {
        out.away = true;
        return out;
    }
    QFile file(region.path);
    if (!file.open(QIODevice::ReadOnly))
        return out;
    const qint64 size = file.size();
    if (size == 0) {
        // The game makes an empty file before it has anything to put in it.
        out.good = true;
        return out;
    }
    if (size > BIGGEST)
        return out;
    const QByteArray bytes = file.readAll();
    if (bytes.size() != size)
        return out;
    const auto head = RegionHead::from(bytes, size);
    if (!head)
        return out;

    out.used = head->used;
    out.spare = std::max<qint64>(0, size - head->used);
    out.land = QImage(MapBook::TILE, MapBook::TILE, QImage::Format_ARGB32_Premultiplied);
    out.land.fill(Qt::transparent);
    std::vector<qint16> height(static_cast<size_t>(MapBook::TILE) * MapBook::TILE, INT16_MIN);
    ChunkReader reader(blocks);
    const QString folder = QFileInfo(region.path).absolutePath();

    for (int i = 0; i < CHUNKS; i++) {
        if (stop && stop->load(std::memory_order_relaxed))
            return out;
        const RegionHead::Slot& slot = head->table[static_cast<size_t>(i)];
        if (!slot.there())
            continue;
        ChunkFact& fact = out.facts[static_cast<size_t>(i)];
        fact.flags = ChunkFact::There;
        fact.bytes = slot.sectors * static_cast<quint32>(SECTOR);
        out.chunks++;
        const int chunkX = region.place.x * 32 + (i & 31);
        const int chunkZ = region.place.z * 32 + (i >> 5);

        Unpacked chunk = unpackChunk(storedChunk(bytes, slot));
        if (chunk.state == Unpacked::State::Elsewhere) {
            // Too big for the region file: it is in one of its own, without the length in front.
            QFile own(folder + QLatin1Char('/') + bigChunkName(chunkX, chunkZ));
            chunk.state = Unpacked::State::Damaged;
            if (own.open(QIODevice::ReadOnly) && own.size() < BIGGEST) {
                const QByteArray data = own.readAll();
                fact.bytes += static_cast<quint32>(data.size());
                QByteArray stored(5, '\0');
                qToBigEndian<quint32>(static_cast<quint32>(data.size() + 1), stored.data());
                stored[4] = static_cast<char>(bytes.at(slot.first * SECTOR + 4) & 0x7f);
                chunk = unpackChunk(stored + data);
            }
        }
        if (chunk.state == Unpacked::State::Unknown) {
            fact.flags |= ChunkFact::Strange;
            continue;
        }
        const ChunkLook* look = chunk.state == Unpacked::State::Fine ? &reader.read(chunk.bytes) : nullptr;
        if (!look || !look->good) {
            fact.flags |= ChunkFact::Damaged;
            out.damaged++;
            continue;
        }
        if (look->lived >= 0)
            fact.lived = static_cast<qint32>(std::min<qint64>(look->lived / 20, INT32_MAX));
        out.newest = std::max(out.newest, look->dataVersion);
        out.oldest = out.oldest == 0 ? look->dataVersion : std::min(out.oldest, look->dataVersion);
        out.heavy.append({ chunkX, chunkZ, fact.bytes, look->blockEntities, look->most, look->mostCount });
        if (!look->finished)
            continue;
        fact.flags |= ChunkFact::Finished;
        for (int z = 0; z < 16; z++) {
            const int atZ = (i >> 5) * 16 + z;
            auto* line = reinterpret_cast<QRgb*>(out.land.scanLine(atZ)) + static_cast<ptrdiff_t>(i & 31) * 16;
            for (int x = 0; x < 16; x++) {
                const QRgb colour = look->colour[static_cast<size_t>(z * 16 + x)];
                if (colour == 0)
                    continue;
                line[x] = colour | 0xff000000;
                height[static_cast<size_t>(atZ * MapBook::TILE + (i & 31) * 16 + x)] = look->height[static_cast<size_t>(z * 16 + x)];
            }
        }
        if (out.heavy.size() > 4 * HEAVIEST) {
            std::sort(out.heavy.begin(), out.heavy.end(), [](const Heavy& a, const Heavy& b) { return a.bytes > b.bytes; });
            out.heavy.resize(HEAVIEST);
        }
    }
    std::sort(out.heavy.begin(), out.heavy.end(), [](const Heavy& a, const Heavy& b) { return a.bytes > b.bytes; });
    if (out.heavy.size() > HEAVIEST)
        out.heavy.resize(HEAVIEST);
    shade(out.land, height);
    out.good = true;
    return out;
}

QList<QRgb> rampOf(Layer layer)
{
    if (layer == Layer::Lived)
        return { 0x14393d, 0x177a70, 0x2fc2a0, 0xd5fff0 };
    return { 0x2b2147, 0x6f3fc4, 0xc35bf0, 0xffd7f4 };
}

double shareOfSize(quint32 bytes)
{
    // From a chunk of one sector, which is empty sea, to one of a quarter of a megabyte, which is a storage hall.
    return bytes == 0 ? 0 : std::clamp(std::log2(static_cast<double>(bytes) / 4096.0) / 6.0, 0.0, 1.0);
}

double shareOfLived(qint32 seconds)
{
    // From a minute to a hundred hours, each step several times the one before: a base would hide everything else.
    return seconds <= 0 ? 0 : std::clamp(std::log1p(seconds / 60.0) / std::log1p(6000.0), 0.02, 1.0);
}

namespace {

// The other way round, from what the overview keeps of it.
qint64 livedOf(quint8 kept)
{
    return static_cast<qint64>(60.0 * std::expm1((kept - 1) / 253.0 * std::log1p(6000.0)));
}

}  // namespace

MapBook::MapBook(QString folder) : m_folder(std::move(folder))
{
    // In MB; a region decoded is one.
    m_loaded.setMaxCost(96);
}

MapBook::Key MapBook::keyOf(int dimension, int x, int z)
{
    return { dimension, (static_cast<quint64>(static_cast<quint32>(x)) << 32) | static_cast<quint32>(z) };
}

void MapBook::setNames(const QStringList& names)
{
    m_names.clear();
    for (const QString& name : names)
        m_names.append(QLatin1Char('d') + QString::fromLatin1(QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha1).toHex().first(12)));
}

void MapBook::belongsTo(qint64 seed)
{
    const QString path = m_folder + QStringLiteral("/seed");
    const QByteArray now = QByteArray::number(seed);
    QByteArray was;
    if (QFile kept(path); kept.open(QIODevice::ReadOnly))
        was = kept.readAll();
    if (was == now)
        return;
    if (!was.isEmpty()) {
        // Pictures Portal drew itself, in a folder only it writes to.
        QFile::remove(overview());
        const QStringList dimensions = QDir(m_folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString& dimension : dimensions)
            QDir(m_folder + QLatin1Char('/') + dimension).removeRecursively();
        const QMutexLocker locked(&m_lock);
        m_small.clear();
        m_brief.clear();
        m_files.clear();
        m_loaded.clear();
    }
    if (QSaveFile kept(path); QDir().mkpath(m_folder) && kept.open(QIODevice::WriteOnly)) {
        kept.write(now);
        kept.commit();
    }
}

void MapBook::only(int dimension, const QList<RegionPlace>& there)
{
    open();
    QSet<Key> keep;
    for (const RegionPlace& place : there)
        keep.insert(keyOf(dimension, place.x, place.z));
    const auto over = [dimension, &keep](const Key& key) { return key.first == dimension && !keep.contains(key); };
    QSet<Key> gone;
    {
        const QMutexLocker locked(&m_lock);
        for (const Key& key : std::as_const(m_files)) {
            if (over(key))
                gone.insert(key);
        }
        for (auto it = m_small.cbegin(); it != m_small.cend(); ++it) {
            if (over(it.key()))
                gone.insert(it.key());
        }
        for (const Key& key : std::as_const(gone)) {
            m_files.remove(key);
            m_small.remove(key);
            m_loaded.remove(key);
            if (m_brief.remove(key))
                m_changed = true;
        }
    }
    for (const Key& key : std::as_const(gone)) {
        const RegionPlace place{ static_cast<int>(static_cast<qint32>(key.second >> 32)), static_cast<int>(static_cast<qint32>(key.second & 0xffffffffU)) };
        QFile::remove(fileOf(dimension, place));
    }
}

QString MapBook::nameOf(int dimension) const
{
    return m_names.value(dimension, QString::number(dimension));
}

int MapBook::numberOf(const QString& name) const
{
    if (!m_names.isEmpty())
        return static_cast<int>(m_names.indexOf(name));
    bool number = false;
    const int out = name.toInt(&number);
    return number ? out : -1;
}

QString MapBook::fileOf(int dimension, RegionPlace place) const
{
    return QStringLiteral("%1/%2/%3.%4.map").arg(m_folder, nameOf(dimension)).arg(place.x).arg(place.z);
}

std::optional<MapBook::Longest> MapBook::longest(int dimension)
{
    open();
    quint8 most = 0;
    Longest out;
    const QMutexLocker locked(&m_lock);
    for (auto it = m_small.constBegin(); it != m_small.constEnd(); ++it) {
        if (it.key().first != dimension)
            continue;
        for (size_t i = 0; i < CHUNKS; i++) {
            const quint8 here = it->lived[i];
            if (here == 255 || here <= most)
                continue;
            most = here;
            out.chunkX = static_cast<int>(static_cast<qint32>(it.key().second >> 32)) * 32 + static_cast<int>(i & 31);
            out.chunkZ = static_cast<int>(static_cast<qint32>(it.key().second & 0xffffffffU)) * 32 + static_cast<int>(i >> 5);
        }
    }
    if (most == 0)
        return std::nullopt;
    out.seconds = livedOf(most);
    return out;
}

void MapBook::remember(int dimension, RegionPlace place, const RegionLook& look, const QImage& middle)
{
    Small one;
    for (size_t i = 0; i < CHUNKS; i++) {
        const ChunkFact& fact = look.facts[i];
        if ((fact.flags & ChunkFact::There) == 0)
            continue;
        one.size[i] = step(shareOfSize(fact.bytes));
        one.lived[i] = fact.lived < 0 ? 255 : fact.lived == 0 ? 0 : step(shareOfLived(fact.lived));
    }
    if (!middle.isNull())
        one.land = masked(middle.scaled(32, 32, Qt::IgnoreAspectRatio, Qt::SmoothTransformation), seenOf(look.facts));
    const QMutexLocker locked(&m_lock);
    m_small.insert(keyOf(dimension, place.x, place.z), one);
    m_loaded.remove(keyOf(dimension, place.x, place.z));
}

namespace {

struct Kept {
    qint64 size = 0;
    qint64 modified = 0;
    RegionLook look;
    QByteArray middle;
    QByteArray land;
};

bool readHead(QDataStream& in, Kept* out)
{
    quint32 magic = 0;
    quint32 drawn = 0;
    in >> magic >> drawn >> out->size >> out->modified;
    return in.status() == QDataStream::Ok && magic == MAGIC && drawn == DRAWN;
}

bool readRest(QDataStream& in, Kept* out, bool pictures)
{
    RegionLook& look = out->look;
    in >> look.used >> look.spare >> look.chunks >> look.damaged >> look.newest >> look.oldest;
    for (ChunkFact& fact : look.facts)
        in >> fact.bytes >> fact.lived >> fact.flags;
    qint32 heavy = 0;
    in >> heavy;
    for (qint32 i = 0; i < heavy && i < 64 && in.status() == QDataStream::Ok; i++) {
        Heavy one;
        in >> one.chunkX >> one.chunkZ >> one.bytes >> one.things >> one.most >> one.mostCount;
        look.heavy.append(one);
    }
    in >> out->middle;
    if (pictures)
        in >> out->land;
    look.good = in.status() == QDataStream::Ok;
    return look.good;
}

}  // namespace

QString MapBook::overview() const
{
    return m_folder + QStringLiteral("/overview");
}

void MapBook::brief(int dimension, RegionPlace place, qint64 size, qint64 modified, const RegionLook& look)
{
    const QMutexLocker locked(&m_lock);
    m_brief.insert(keyOf(dimension, place.x, place.z),
                   Brief{ size, modified, look.used, look.spare, look.chunks, look.damaged, look.newest, look.oldest, look.heavy });
    m_changed = true;
}

void MapBook::open()
{
    std::call_once(m_opened, [this] {
        QSet<Key> files;
        const QStringList dimensions = QDir(m_folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString& dimension : dimensions) {
            const int which = numberOf(dimension);
            if (which < 0)
                continue;
            const QStringList names = QDir(m_folder + QLatin1Char('/') + dimension).entryList({ QStringLiteral("*.map") }, QDir::Files);
            for (const QString& name : names) {
                const QStringList parts = name.split(QLatin1Char('.'));
                if (parts.size() == 3)
                    files.insert(keyOf(which, parts.at(0).toInt(), parts.at(1).toInt()));
            }
        }
        QHash<Key, Small> smalls;
        QHash<Key, Brief> briefs;
        if (QFile kept(overview()); kept.open(QIODevice::ReadOnly)) {
            const QByteArray all = qUncompress(kept.readAll());
            QDataStream in(all);
            quint32 magic = 0;
            quint32 drawn = 0;
            qint32 count = 0;
            in >> magic >> drawn >> count;
            const bool ours = in.status() == QDataStream::Ok && magic == OVERVIEW && drawn == DRAWN;
            for (qint32 i = 0; ours && i < count; i++) {
                Key key;
                QString name;
                Brief said;
                Small one;
                QByteArray land;
                qint32 heavy = 0;
                in >> name >> key.second >> said.size >> said.modified >> said.used >> said.spare >> said.chunks >> said.damaged >> said.newest
                    >> said.oldest >> heavy;
                for (qint32 h = 0; h < heavy && h < HEAVIEST && in.status() == QDataStream::Ok; h++) {
                    Heavy place;
                    in >> place.chunkX >> place.chunkZ >> place.bytes >> place.things >> place.most >> place.mostCount;
                    said.heavy.append(place);
                }
                in.readRawData(reinterpret_cast<char*>(one.size.data()), CHUNKS);
                in.readRawData(reinterpret_cast<char*>(one.lived.data()), CHUNKS);
                in >> land;
                // Cut off or damaged: what came before is good, the rest is asked of the regions' own files.
                if (in.status() != QDataStream::Ok || in.atEnd() != (i == count - 1))
                    break;
                if (land.size() == 32 * 32 * 4)
                    one.land = QImage(reinterpret_cast<const uchar*>(land.constData()), 32, 32, 128, QImage::Format_ARGB32_Premultiplied).copy();
                key.first = numberOf(name);
                if (key.first < 0)
                    continue;
                smalls.insert(key, one);
                briefs.insert(key, said);
            }
        }
        const QMutexLocker locked(&m_lock);
        m_files = std::move(files);
        for (auto it = smalls.cbegin(); it != smalls.cend(); ++it) {
            // Without its own file there is nothing to show of it up close, so it is read again.
            if (m_small.contains(it.key()) || !m_files.contains(it.key()))
                continue;
            m_small.insert(it.key(), it.value());
            m_brief.insert(it.key(), briefs.value(it.key()));
        }
    });
}

void MapBook::save()
{
    QByteArray all;
    {
        const QMutexLocker locked(&m_lock);
        if (!m_changed)
            return;
        m_changed = false;
        QDataStream to(&all, QIODevice::WriteOnly);
        to << OVERVIEW << DRAWN << static_cast<qint32>(m_brief.size());
        for (auto it = m_brief.cbegin(); it != m_brief.cend(); ++it) {
            const Brief& said = it.value();
            const Small one = m_small.value(it.key());
            const auto heavy = std::min<qsizetype>(said.heavy.size(), HEAVIEST);
            to << nameOf(it.key().first) << it.key().second << said.size << said.modified << said.used << said.spare << said.chunks << said.damaged
               << said.newest << said.oldest << static_cast<qint32>(heavy);
            for (qsizetype h = 0; h < heavy; h++) {
                const Heavy& place = said.heavy.at(h);
                to << place.chunkX << place.chunkZ << place.bytes << place.things << place.most << place.mostCount;
            }
            to.writeRawData(reinterpret_cast<const char*>(one.size.data()), CHUNKS);
            to.writeRawData(reinterpret_cast<const char*>(one.lived.data()), CHUNKS);
            const bool whole = one.land.sizeInBytes() == 32 * 32 * 4 && one.land.format() == QImage::Format_ARGB32_Premultiplied;
            to << (whole ? QByteArray(reinterpret_cast<const char*>(one.land.constBits()), one.land.sizeInBytes()) : QByteArray());
        }
    }
    if (QSaveFile kept(overview()); kept.open(QIODevice::WriteOnly)) {
        kept.write(qCompress(all, 1));
        kept.commit();
    }
}

bool MapBook::known(int dimension, RegionPlace place)
{
    open();
    const QMutexLocker locked(&m_lock);
    return m_brief.contains(keyOf(dimension, place.x, place.z));
}

bool MapBook::recall(int dimension, const RegionFile& file, RegionLook* look)
{
    open();
    {
        const Key key = keyOf(dimension, file.place.x, file.place.z);
        const QMutexLocker locked(&m_lock);
        if (const auto said = m_brief.constFind(key); said != m_brief.constEnd()) {
            if (said->size != file.size || said->modified != file.modified)
                return false;
            if (look) {
                look->good = true;
                look->used = said->used;
                look->spare = said->spare;
                look->chunks = said->chunks;
                look->damaged = said->damaged;
                look->newest = said->newest;
                look->oldest = said->oldest;
                look->heavy = said->heavy;
            }
            return true;
        }
        if (!m_files.contains(key))
            return false;
    }
    QFile kept(fileOf(dimension, file.place));
    if (!kept.open(QIODevice::ReadOnly))
        return false;
    QDataStream in(&kept);
    Kept out;
    if (!readHead(in, &out) || !readRest(in, &out, false))
        return false;
    QImage middle;
    if (!out.middle.isEmpty())
        middle.loadFromData(out.middle, "JPG");
    remember(dimension, file.place, out.look, middle);
    brief(dimension, file.place, out.size, out.modified, out.look);
    if (out.size != file.size || out.modified != file.modified)
        return false;
    if (look)
        *look = std::move(out.look);
    return true;
}

bool MapBook::sketch(int dimension, const RegionFile& file)
{
    // A file that is only a head has no land in it.
    const qint64 land = file.size - 2 * SECTOR;
    if (land <= 0)
        return false;
    open();
    Small one;
    one.sketched = true;
    one.land = QImage(32, 32, QImage::Format_ARGB32_Premultiplied);
    one.land.fill(UNSEEN);
    one.size.fill(step(shareOfSize(static_cast<quint32>(std::min<qint64>(land / CHUNKS, 0xffffffffLL)))));
    one.lived.fill(255);
    const Key key = keyOf(dimension, file.place.x, file.place.z);
    const QMutexLocker locked(&m_lock);
    if (m_small.contains(key))
        return false;
    m_small.insert(key, one);
    return true;
}

bool MapBook::outline(int dimension, const RegionFile& file)
{
    const Key key = keyOf(dimension, file.place.x, file.place.z);
    const auto better = [this, key] {
        const auto known = m_small.constFind(key);
        return known != m_small.constEnd() && !known->sketched;
    };
    {
        const QMutexLocker locked(&m_lock);
        if (better())
            return false;
    }
    QFile region(file.path);
    if (onlyInTheCloud(file.path) || !region.open(QIODevice::ReadOnly | QIODevice::Unbuffered))
        return false;
    const auto head = RegionHead::read(region);
    if (!head || head->chunks == 0)
        return false;
    Small one;
    one.land = QImage(32, 32, QImage::Format_ARGB32_Premultiplied);
    one.land.fill(Qt::transparent);
    for (int i = 0; i < CHUNKS; i++) {
        const RegionHead::Slot& slot = head->table[static_cast<size_t>(i)];
        if (!slot.there())
            continue;
        one.size[static_cast<size_t>(i)] = step(shareOfSize(slot.sectors * static_cast<quint32>(SECTOR)));
        one.lived[static_cast<size_t>(i)] = 255;
        reinterpret_cast<QRgb*>(one.land.scanLine(i >> 5))[i & 31] = UNSEEN;
    }
    const QMutexLocker locked(&m_lock);
    // It may have been read meanwhile.
    if (better())
        return false;
    m_small.insert(key, one);
    return true;
}

void MapBook::put(int dimension, const RegionFile& file, const RegionLook& look)
{
    QImage middle;
    QByteArray land;
    if (look.chunks > 0 && !look.land.isNull()) {
        const QImage whole = filled(look.land);
        middle = whole.scaled(128, 128, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        land = jpeg(whole, 86);
    }
    const QString path = fileOf(dimension, file.place);
    QDir().mkpath(QFileInfo(path).absolutePath());
    bool onDisk = false;
    // Without it on disk the map still shows from afar, and is read again the next time. So it is no reason to stop.
    if (QSaveFile kept(path); kept.open(QIODevice::WriteOnly)) {
        QDataStream to(&kept);
        to << MAGIC << DRAWN << file.size << file.modified << look.used << look.spare << look.chunks << look.damaged << look.newest << look.oldest;
        for (const ChunkFact& fact : look.facts)
            to << fact.bytes << fact.lived << fact.flags;
        to << static_cast<qint32>(look.heavy.size());
        for (const Heavy& one : look.heavy)
            to << one.chunkX << one.chunkZ << one.bytes << one.things << one.most << one.mostCount;
        to << (middle.isNull() ? QByteArray() : jpeg(middle, 90)) << land;
        onDisk = kept.commit();
    }
    remember(dimension, file.place, look, middle);
    if (onDisk)
        brief(dimension, file.place, file.size, file.modified, look);
}

std::shared_ptr<MapBook::Loaded> MapBook::loaded(int dimension, RegionPlace place, bool whole)
{
    const Key key = keyOf(dimension, place.x, place.z);
    {
        const QMutexLocker locked(&m_lock);
        const auto reduced = m_small.constFind(key);
        if (reduced == m_small.constEnd())
            return {};
        if (auto* known = m_loaded.object(key); known && (!whole || !(*known)->land.isNull()))
            return *known;
    }
    QFile kept(fileOf(dimension, place));
    if (!kept.open(QIODevice::ReadOnly))
        return {};
    QDataStream in(&kept);
    Kept from;
    if (!readHead(in, &from) || !readRest(in, &from, whole)) {
        // The overview would go on saying that it is there. Without the file the region is read again the next time.
        kept.remove();
        return {};
    }
    auto out = std::make_shared<Loaded>();
    out->facts = from.look.facts;
    const auto seen = seenOf(out->facts);
    if (QImage middle; middle.loadFromData(from.middle, "JPG"))
        out->middle = masked(middle, seen);
    if (whole) {
        if (QImage land; land.loadFromData(from.land, "JPG"))
            out->land = masked(land, seen);
    }
    const QMutexLocker locked(&m_lock);
    m_loaded.insert(key, new std::shared_ptr<Loaded>(out), whole ? 2 : 1);
    return out;
}

QImage MapBook::tile(int dimension, Layer layer, int level, int x, int z)
{
    if (level < 0 || level > 12)
        return {};
    // How many regions there are along a side, and how many dots each gets.
    const int along = 1 << level;
    const double each = static_cast<double>(TILE) / along;
    QImage out;
    QPainter paint;
    const auto begin = [&] {
        if (!out.isNull())
            return;
        out = QImage(TILE, TILE, QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
        paint.begin(&out);
        paint.setRenderHint(QPainter::SmoothPixmapTransform, each < 128);
    };
    const QList<QRgb> ramp = layer == Layer::Land ? QList<QRgb>() : rampOf(layer);

    const auto one = [&](int rx, int rz) {
        Small reduced;
        {
            const QMutexLocker locked(&m_lock);
            const auto known = m_small.constFind(keyOf(dimension, rx, rz));
            if (known == m_small.constEnd())
                return;
            reduced = *known;
        }
        const QRectF at((rx - x * along) * each, (rz - z * along) * each, each, each);
        QImage land = reduced.land;
        if (each > 32) {
            if (const auto big = loaded(dimension, { rx, rz }, each > 128)) {
                if (each > 128 && !big->land.isNull())
                    land = big->land;
                else if (!big->middle.isNull())
                    land = big->middle;
            }
        }
        begin();
        if (!land.isNull())
            paint.drawImage(at, land);
        if (layer == Layer::Land)
            return;
        // The land stays to be recognised under the colours, but quietly.
        QImage over(32, 32, QImage::Format_ARGB32_Premultiplied);
        for (int c = 0; c < CHUNKS; c++) {
            const auto i = static_cast<size_t>(c);
            QRgb colour = 0;
            if (reduced.size[i] != 0) {
                const quint8 value = layer == Layer::Size ? reduced.size[i] : reduced.lived[i];
                const bool nothing = layer == Layer::Lived && (value == 0 || value == 255);
                const double share = (value - 1) / 253.0;
                const QRgb full = nothing ? qRgb(12, 10, 19) : rampAt(ramp, share);
                // Where everything is as big as it usually is one looks at the land. What is heavy stands out from it.
                const double solid = nothing ? 0.72 : layer == Layer::Size ? 0.24 + 0.68 * share : 0.66 + 0.22 * share;
                colour = qPremultiply(qRgba(qRed(full), qGreen(full), qBlue(full), static_cast<int>(solid * 255)));
            }
            reinterpret_cast<QRgb*>(over.scanLine(c >> 5))[c & 31] = colour;
        }
        paint.setRenderHint(QPainter::SmoothPixmapTransform, false);
        paint.drawImage(at, over);
        paint.setRenderHint(QPainter::SmoothPixmapTransform, each < 128);
    };

    if (along <= 32) {
        for (int dz = 0; dz < along; dz++) {
            for (int dx = 0; dx < along; dx++)
                one(x * along + dx, z * along + dz);
        }
    } else {
        // So far away that it is quicker to ask which regions there are.
        QList<RegionPlace> places;
        {
            const QMutexLocker locked(&m_lock);
            for (auto it = m_small.cbegin(); it != m_small.cend(); ++it) {
                const RegionPlace place{ static_cast<int>(it.key().second >> 32), static_cast<int>(it.key().second & 0xffffffffU) };
                if (it.key().first == dimension && place.x >= x * along && place.x < (x + 1) * along && place.z >= z * along && place.z < (z + 1) * along)
                    places.append(place);
            }
        }
        for (const RegionPlace& place : std::as_const(places))
            one(place.x, place.z);
    }
    if (paint.isActive())
        paint.end();
    return out;
}

std::optional<ChunkFact> MapBook::factAt(int dimension, int chunkX, int chunkZ)
{
    // Rounds down below zero too: chunk -1 is in region -1.
    const RegionPlace place{ chunkX >> 5, chunkZ >> 5 };
    const auto region = loaded(dimension, place, false);
    if (!region)
        return std::nullopt;
    const ChunkFact fact = region->facts[static_cast<size_t>((chunkZ & 31) * 32 + (chunkX & 31))];
    return (fact.flags & ChunkFact::There) != 0 ? std::optional(fact) : std::nullopt;
}

void MapBook::trim(const QString& root, qint64 most, const QString& keep)
{
    struct World {
        QString path;
        qint64 bytes = 0;
        QDateTime used;
    };
    QList<World> worlds;
    qint64 all = 0;
    const QFileInfoList folders = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const QFileInfo& folder : folders) {
        const QFileInfo used(QDir(folder.filePath()).filePath(QStringLiteral("used")));
        World world{ folder.filePath(), 0, used.exists() ? used.lastModified() : folder.lastModified() };
        QDirIterator it(world.path, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            world.bytes += it.fileInfo().size();
        }
        all += world.bytes;
        worlds.append(world);
    }
    std::sort(worlds.begin(), worlds.end(), [](const World& a, const World& b) { return a.used < b.used; });
    for (const World& world : std::as_const(worlds)) {
        if (all <= most)
            return;
        if (QFileInfo(world.path) == QFileInfo(keep))
            continue;
        // Pictures Portal drew itself, in a folder only it writes to.
        if (QDir(world.path).removeRecursively())
            all -= world.bytes;
    }
}

}  // namespace WorldSpace
