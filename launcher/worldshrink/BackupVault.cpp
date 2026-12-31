// SPDX-License-Identifier: GPL-3.0-only
#include "BackupVault.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFuture>
#include <QHash>
#include <QJsonDocument>
#include <QLockFile>
#include <QMutex>
#include <QScopeGuard>
#include <QSet>
#include <QStorageInfo>
#include <QThread>
#include <QThreadPool>
#include <QtConcurrentRun>
#include <QtEndian>

#include <algorithm>
#include <atomic>
#include <deque>
#include <memory>
#include <optional>
#include <vector>

#include <zlib.h>
#include <zstd.h>

#include "exact_deflate.h"
#include "worldkeep/WorldSave.h"
#include "worldspace/Region.h"

namespace WorldShrink {

using PortalSettings::BackupFile;

namespace {

const QByteArray kMagic = QByteArrayLiteral("PortalShrunk1\n");
const QString kPack = QStringLiteral(".pack");
const QString kList = QStringLiteral(".list");
const QString kNew = QStringLiteral(".new");

constexpr qsizetype kKeyBytes = 16;
constexpr int kLevel = 12;
// zstd looks back this far (128 MB), and every version of it unpacks that without being asked to.
constexpr int kWindow = 27;
constexpr qsizetype kFrameMost = 64 * 1024 * 1024;
constexpr qsizetype kBlock = 16 * 1024 * 1024;
constexpr qint64 kEntryMost = 1024LL * 1024 * 1024;
constexpr qint64 kBatchBytes = 8LL * 1024 * 1024;
constexpr qsizetype kBatchFiles = 512;
constexpr qint64 kCacheBytes = 384LL * 1024 * 1024;
constexpr qint64 kSpare = 256LL * 1024 * 1024;

// A stretch of an unpacked frame.
struct Blob {
    qint32 frame = -1;
    quint32 at = 0;
    quint32 size = 0;
};

struct Named {
    QByteArray key;
    Blob blob;
};

// Packed in one go. One with something `before` it is the difference to that, and those are always frames without.
struct Frame {
    qint32 pack = 0;
    qint64 at = 0;
    qint32 stored = 0;
    qint32 raw = 0;
    QList<Blob> before;
};

struct Chunk {
    quint16 index = 0;  // in the region's list
    quint32 at = 0;     // in the region file, after the length and the kind of packing
    quint32 bytes = 0;  // that it takes there
    quint8 level = 0;   // 0: the blob is what is there
    Named what;
};

// One file in the zip.
struct Entry {
    qint64 gap = 0;     // bytes of the zip before it, which are in the skeleton
    qint64 packed = 0;  // that it takes in the zip
    quint8 level = 0;   // 0: the blocks are what is there
    QList<Named> blocks;
    // For a region file: written over the block, where that has zeros.
    QList<Chunk> chunks;
};

struct Body {
    QStringList packs;
    QList<Frame> frames;
    QByteArray skeleton;
    QStringList places;  // the names of the entries, to find the same one in another backup
    QList<Entry> entries;
};

int workers()
{
    // What it unpacks is big, so the memory is the limit before the cores are.
    return std::clamp(QThread::idealThreadCount() / 2, 1, 6);
}

QByteArray keyOf(QByteArrayView bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).first(kKeyBytes);
}

QByteArray deflated(QByteArrayView bytes, int level, bool raw)
{
    QByteArray out(static_cast<qsizetype>(exact_deflate_room(static_cast<size_t>(bytes.size()))), Qt::Uninitialized);
    out.resize(static_cast<qsizetype>(
        exact_deflate(bytes.data(), static_cast<size_t>(bytes.size()), out.data(), static_cast<size_t>(out.size()), level, raw ? 1 : 0)));
    return out;
}

// Nothing unless all of it is one stream and there is nothing after it. `size` is a guess, or what it must be with `exact`.
std::optional<QByteArray> inflated(QByteArrayView bytes, qsizetype size, bool raw, bool exact)
{
    if (bytes.size() > kEntryMost || size > kEntryMost)
        return std::nullopt;
    z_stream stream{};
    if (inflateInit2(&stream, raw ? -15 : 15) != Z_OK)
        return std::nullopt;
    const auto end = qScopeGuard([&stream] { inflateEnd(&stream); });
    // A little more than it needs, or the end of the stream is not seen.
    QByteArray out(size + 64, Qt::Uninitialized);
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(bytes.data()));
    stream.avail_in = static_cast<uInt>(bytes.size());
    qsizetype done = 0;
    for (;;) {
        stream.next_out = reinterpret_cast<Bytef*>(out.data() + done);
        const auto room = static_cast<uInt>(out.size() - done);
        stream.avail_out = room;
        const int result = inflate(&stream, Z_NO_FLUSH);
        done += room - stream.avail_out;
        if (result == Z_STREAM_END)
            break;
        if (result != Z_OK || stream.avail_out > 0 || exact || out.size() >= kEntryMost)
            return std::nullopt;
        out.resize(std::min<qsizetype>(out.size() * 2, kEntryMost));
    }
    if (stream.avail_in != 0 || (exact && done != size))
        return std::nullopt;
    out.resize(done);
    return out;
}

// Which level packs `raw` into exactly these bytes. `likely` is where to begin and learns; after many misses in a row it
// was made by something else, and then only the likely one is tried.
struct LevelGuess {
    std::atomic_int likely{ 6 };
    std::atomic_int misses{ 0 };

    int of(QByteArrayView raw, QByteArrayView packed, bool bare)
    {
        const int first = likely.load(std::memory_order_relaxed);
        if (deflated(raw, first, bare) == packed) {
            misses.store(0, std::memory_order_relaxed);
            return first;
        }
        if (misses.load(std::memory_order_relaxed) > 24)
            return 0;
        for (const int level : { 6, 1, 9, 5, 4, 3, 2, 7, 8 }) {
            if (level == first || deflated(raw, level, bare) != packed)
                continue;
            // Small ones come out the same at several levels and say little.
            if (raw.size() > 4096)
                likely.store(level, std::memory_order_relaxed);
            misses.store(0, std::memory_order_relaxed);
            return level;
        }
        misses.fetch_add(1, std::memory_order_relaxed);
        return 0;
    }
};

// ---- the list of a zip

struct ZipFile {
    QString name;
    qint64 at = 0;  // of its data
    qint64 packed = 0;
    qint64 size = 0;
    int method = 0;
};

template <typename T>
T little(const char* at)
{
    return qFromLittleEndian<T>(at);
}

QByteArray readAt(QFile& file, qint64 at, qint64 size)
{
    if (at < 0 || size < 0 || at > file.size() - size || !file.seek(at))
        return {};
    return file.read(size);
}

// Its files in the order they lie in it. Nothing when any of it makes no sense.
std::optional<QList<ZipFile>> filesIn(QFile& zip)
{
    constexpr qint64 End = 22;
    const qint64 tailSize = std::min<qint64>(zip.size(), End + 0xffff + 20);
    const QByteArray tail = readAt(zip, zip.size() - tailSize, tailSize);
    qsizetype end = tail.lastIndexOf("PK\x05\x06");
    while (end >= 0 && (tail.size() - end < End || end + End + little<quint16>(tail.constData() + end + 20) != tail.size()))
        end = end > 0 ? tail.lastIndexOf("PK\x05\x06", end - 1) : -1;
    if (end < 0)
        return std::nullopt;
    qint64 size = little<quint32>(tail.constData() + end + 12);
    qint64 at = little<quint32>(tail.constData() + end + 16);
    if (end >= 20 && QByteArrayView(tail).sliced(end - 20, 4) == QByteArrayView("PK\x06\x07", 4)) {
        const QByteArray big = readAt(zip, little<qint64>(tail.constData() + end - 12), 56);
        if (big.size() != 56 || !big.startsWith("PK\x06\x06"))
            return std::nullopt;
        size = little<qint64>(big.constData() + 40);
        at = little<qint64>(big.constData() + 48);
    }
    if (size > 256LL * 1024 * 1024)
        return std::nullopt;
    const QByteArray list = readAt(zip, at, size);
    if (list.size() != size)
        return std::nullopt;

    QList<ZipFile> out;
    for (qsizetype i = 0; i < list.size();) {
        const char* line = list.constData() + i;
        if (list.size() - i < 46 || QByteArrayView(line, 4) != QByteArrayView("PK\x01\x02", 4))
            break;
        const int nameSize = little<quint16>(line + 28);
        const int extraSize = little<quint16>(line + 30);
        const qsizetype whole = 46 + nameSize + extraSize + little<quint16>(line + 32);
        if (list.size() - i < whole)
            return std::nullopt;
        ZipFile file;
        // Encrypted ones have no business here.
        if (little<quint16>(line + 8) & 1)
            return std::nullopt;
        file.method = little<quint16>(line + 10);
        file.packed = little<quint32>(line + 20);
        file.size = little<quint32>(line + 24);
        file.at = little<quint32>(line + 42);
        file.name = QString::fromUtf8(line + 46, nameSize);
        const char* extra = line + 46 + nameSize;
        for (int e = 0; e + 4 <= extraSize;) {
            const int kind = little<quint16>(extra + e);
            const int length = little<quint16>(extra + e + 2);
            if (e + 4 + length > extraSize)
                break;
            if (kind == 1) {
                int from = e + 4;
                for (qint64* value : { &file.size, &file.packed, &file.at }) {
                    if (*value != 0xffffffffLL)
                        continue;
                    if (from + 8 > e + 4 + length)
                        return std::nullopt;
                    *value = little<qint64>(extra + from);
                    from += 8;
                }
            }
            e += 4 + length;
        }
        out.append(file);
        i += whole;
    }
    for (ZipFile& file : out) {
        const QByteArray head = readAt(zip, file.at, 30);
        if (head.size() != 30 || !head.startsWith("PK\x03\x04"))
            return std::nullopt;
        file.at += 30 + little<quint16>(head.constData() + 26) + little<quint16>(head.constData() + 28);
    }
    std::sort(out.begin(), out.end(), [](const ZipFile& a, const ZipFile& b) { return a.at < b.at; });
    qint64 last = 0;
    for (const ZipFile& file : std::as_const(out)) {
        if (file.packed < 0 || file.size < 0 || file.packed > kEntryMost || file.at < last || file.at > zip.size() - file.packed)
            return std::nullopt;
        last = file.at + file.packed;
    }
    return out;
}

// ---- packs

// Unpacks frames, and keeps the ones used last: the pieces of a file mostly come from the same few.
class FrameSource {
   public:
    FrameSource(QString folder, const QStringList& packs, const QList<Frame>& frames) : m_folder(std::move(folder)), m_packs(packs), m_frames(frames) {}

    std::shared_ptr<const QByteArray> frame(qint32 index)
    {
        if (index < 0 || index >= m_frames.size())
            return {};
        std::shared_ptr<Slot> slot;
        {
            const QMutexLocker locker(&m_lock);
            slot = m_slots.value(index);
            if (!slot) {
                slot = std::make_shared<Slot>();
                m_slots.insert(index, slot);
                m_order.push_back(index);
                m_held += m_frames.at(index).raw;
                // Whoever still reads one that goes has it for as long as that takes.
                while (m_held > kCacheBytes && m_order.size() > 1) {
                    m_held -= m_frames.at(m_order.front()).raw;
                    m_slots.remove(m_order.front());
                    m_order.pop_front();
                }
            }
        }
        const QMutexLocker locker(&slot->lock);
        if (!slot->tried) {
            slot->tried = true;
            slot->bytes = unpack(m_frames.at(index));
        }
        return slot->bytes;
    }

    // Frames one piece of work reads from. It takes many small stretches out of a few of them, and others at work must not
    // push one out in between: it would be unpacked again for every stretch.
    using Held = QHash<qint32, std::shared_ptr<const QByteArray>>;

    bool append(const Blob& blob, QByteArray* to, Held& held)
    {
        if (blob.size == 0)
            return true;
        auto it = held.constFind(blob.frame);
        if (it == held.cend())
            it = held.insert(blob.frame, frame(blob.frame));
        const std::shared_ptr<const QByteArray>& from = *it;
        if (!from || qint64(blob.at) + blob.size > from->size())
            return false;
        to->append(QByteArrayView(*from).sliced(blob.at, blob.size));
        return true;
    }

   private:
    struct Slot {
        QMutex lock;
        bool tried = false;
        std::shared_ptr<const QByteArray> bytes;
    };

    std::shared_ptr<const QByteArray> unpack(const Frame& frame)
    {
        if (frame.pack < 0 || frame.pack >= m_packs.size() || frame.raw < 0 || frame.stored <= 0)
            return {};
        QByteArray before;
        Held held;
        for (const Blob& blob : frame.before) {
            // Only ever one step back, whatever a list says.
            if (blob.frame < 0 || blob.frame >= m_frames.size() || !m_frames.at(blob.frame).before.isEmpty() || !append(blob, &before, held))
                return {};
        }
        QFile pack(m_folder + QLatin1Char('/') + m_packs.at(frame.pack));
        if (!pack.open(QIODevice::ReadOnly))
            return {};
        const QByteArray stored = readAt(pack, frame.at, frame.stored);
        if (stored.size() != frame.stored)
            return {};
        const std::unique_ptr<ZSTD_DCtx, size_t (*)(ZSTD_DCtx*)> context(ZSTD_createDCtx(), ZSTD_freeDCtx);
        if (!context || (!before.isEmpty() && ZSTD_isError(ZSTD_DCtx_refPrefix(context.get(), before.constData(), static_cast<size_t>(before.size())))))
            return {};
        auto out = std::make_shared<QByteArray>(frame.raw, Qt::Uninitialized);
        const size_t size =
            ZSTD_decompressDCtx(context.get(), out->data(), static_cast<size_t>(out->size()), stored.constData(), static_cast<size_t>(stored.size()));
        if (ZSTD_isError(size) || size != static_cast<size_t>(frame.raw))
            return {};
        return out;
    }

    const QString m_folder;
    const QStringList m_packs;
    const QList<Frame> m_frames;
    QMutex m_lock;
    QHash<qint32, std::shared_ptr<Slot>> m_slots;
    std::deque<qint32> m_order;
    qint64 m_held = 0;
};

class PackWriter {
   public:
    explicit PackWriter(const QString& path) : m_file(path) {}
    bool open() { return m_file.open(QIODevice::WriteOnly | QIODevice::Truncate); }
    std::optional<qint64> add(const QByteArray& bytes)
    {
        const QMutexLocker locker(&m_lock);
        const qint64 at = m_file.pos();
        if (m_file.write(bytes) != bytes.size())
            return std::nullopt;
        return at;
    }
    bool close()
    {
        const bool fine = m_file.flush() && m_file.error() == QFileDevice::NoError;
        m_file.close();
        return fine;
    }
    bool full() const { return m_file.error() == QFileDevice::ResourceError; }

   private:
    QMutex m_lock;
    QFile m_file;
};

// ---- what the other backups have

struct Known {
    QStringList packs;
    QList<Frame> frames;
    QHash<QByteArray, Blob> blobs;
    // How something in this place was first, by "path#part".
    QHash<QByteArray, Blob> firsts;
};

QByteArray placeOf(const QString& name, qsizetype part)
{
    // Without the world's folder, so a world that has another name now is still the same one.
    return name.sliced(name.indexOf(QLatin1Char('/')) + 1).toUtf8() + '#' + QByteArray::number(part);
}

// ---- lists

QDataStream& operator<<(QDataStream& out, const Blob& blob)
{
    return out << blob.frame << blob.at << blob.size;
}
QDataStream& operator>>(QDataStream& in, Blob& blob)
{
    return in >> blob.frame >> blob.at >> blob.size;
}
QDataStream& operator<<(QDataStream& out, const Named& named)
{
    out.writeRawData(named.key.constData(), kKeyBytes);
    return out << named.blob;
}
QDataStream& operator>>(QDataStream& in, Named& named)
{
    named.key.resize(kKeyBytes);
    if (in.readRawData(named.key.data(), kKeyBytes) != kKeyBytes)
        in.setStatus(QDataStream::ReadPastEnd);
    return in >> named.blob;
}
QDataStream& operator<<(QDataStream& out, const Frame& frame)
{
    return out << frame.pack << frame.at << frame.stored << frame.raw << frame.before;
}
QDataStream& operator>>(QDataStream& in, Frame& frame)
{
    return in >> frame.pack >> frame.at >> frame.stored >> frame.raw >> frame.before;
}
QDataStream& operator<<(QDataStream& out, const Chunk& chunk)
{
    return out << chunk.index << chunk.at << chunk.bytes << chunk.level << chunk.what;
}
QDataStream& operator>>(QDataStream& in, Chunk& chunk)
{
    return in >> chunk.index >> chunk.at >> chunk.bytes >> chunk.level >> chunk.what;
}
QDataStream& operator<<(QDataStream& out, const Entry& entry)
{
    return out << entry.gap << entry.packed << entry.level << entry.blocks << entry.chunks;
}
QDataStream& operator>>(QDataStream& in, Entry& entry)
{
    return in >> entry.gap >> entry.packed >> entry.level >> entry.blocks >> entry.chunks;
}

QByteArray packedBytes(const QByteArray& bytes)
{
    QByteArray out(static_cast<qsizetype>(ZSTD_compressBound(static_cast<size_t>(bytes.size()))), Qt::Uninitialized);
    const size_t size = ZSTD_compress(out.data(), static_cast<size_t>(out.size()), bytes.constData(), static_cast<size_t>(bytes.size()), kLevel);
    out.resize(ZSTD_isError(size) ? 0 : static_cast<qsizetype>(size));
    return out;
}

QByteArray sha256(QByteArrayView bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

// The part that says what it is comes first and can be read without the rest, which is a few MB.
bool writeList(const QString& path, const QString& instanceRoot, const Shrunk& about, const Body& body)
{
    QByteArray head;
    {
        QDataStream out(&head, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_6_0);
        out << QDir(instanceRoot).relativeFilePath(about.origin) << about.world << qint32(about.maker) << about.zipBytes << about.madeMs << about.sum
            << QJsonDocument(about.ftbLine).toJson(QJsonDocument::Compact) << about.packs;
    }
    QByteArray rest;
    {
        QDataStream out(&rest, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_6_0);
        out << body.packs << body.frames << body.skeleton << body.places << body.entries;
    }
    const QByteArray packed = packedBytes(rest);
    if (packed.isEmpty())
        return false;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    QDataStream out(&file);
    out.setVersion(QDataStream::Qt_6_0);
    out.writeRawData(kMagic.constData(), static_cast<int>(kMagic.size()));
    out << head << sha256(head) << qint64(rest.size()) << sha256(packed) << packed;
    return out.status() == QDataStream::Ok && file.flush();
}

bool safePath(const QString& path)
{
    return !path.isEmpty() && !QDir::isAbsolutePath(path) && !path.contains(QLatin1Char(':')) && !path.split(QLatin1Char('/')).contains(QLatin1String(".."));
}

std::optional<Shrunk> readList(const QString& path, const QString& instanceRoot, Body* body)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.read(kMagic.size()) != kMagic)
        return std::nullopt;
    QDataStream in(&file);
    in.setVersion(QDataStream::Qt_6_0);
    QByteArray head;
    QByteArray sum;
    in >> head >> sum;
    if (in.status() != QDataStream::Ok || sha256(head) != sum)
        return std::nullopt;
    Shrunk out;
    out.list = path;
    {
        QDataStream from(head);
        from.setVersion(QDataStream::Qt_6_0);
        QString origin;
        qint32 maker = 0;
        QByteArray line;
        from >> origin >> out.world >> maker >> out.zipBytes >> out.madeMs >> out.sum >> line >> out.packs;
        if (from.status() != QDataStream::Ok || !safePath(origin) || out.zipBytes < 0)
            return std::nullopt;
        for (const QString& pack : std::as_const(out.packs)) {
            if (pack.contains(QLatin1Char('/')) || pack.contains(QLatin1Char('\\')) || !pack.endsWith(kPack))
                return std::nullopt;
        }
        out.origin = QDir::cleanPath(QDir(instanceRoot).absoluteFilePath(origin));
        out.maker = maker == qint32(BackupFile::Maker::Ftb) ? BackupFile::Maker::Ftb : BackupFile::Maker::Portal;
        out.ftbLine = QJsonDocument::fromJson(line).array();
        out.both = QFileInfo(out.origin).size() == out.zipBytes && QFileInfo::exists(out.origin);
    }
    if (!body)
        return out;
    qint64 size = 0;
    QByteArray packed;
    in >> size >> sum >> packed;
    if (in.status() != QDataStream::Ok || size < 0 || size > 2 * kEntryMost || sha256(packed) != sum)
        return std::nullopt;
    QByteArray rest(size, Qt::Uninitialized);
    const size_t got = ZSTD_decompress(rest.data(), static_cast<size_t>(size), packed.constData(), static_cast<size_t>(packed.size()));
    if (ZSTD_isError(got) || got != static_cast<size_t>(size))
        return std::nullopt;
    QDataStream from(rest);
    from.setVersion(QDataStream::Qt_6_0);
    from >> body->packs >> body->frames >> body->skeleton >> body->places >> body->entries;
    if (from.status() != QDataStream::Ok || body->packs != out.packs || body->places.size() != body->entries.size())
        return std::nullopt;
    return out;
}

// ---- making the zip again

std::optional<QByteArray> make(const Entry& entry, FrameSource& source)
{
    QByteArray bytes;
    FrameSource::Held held;
    qsizetype size = 0;
    for (const Named& block : entry.blocks)
        size += block.blob.size;
    bytes.reserve(size);
    for (const Named& block : entry.blocks) {
        if (!source.append(block.blob, &bytes, held))
            return std::nullopt;
    }
    for (const Chunk& chunk : entry.chunks) {
        QByteArray piece;
        if (!source.append(chunk.what.blob, &piece, held))
            return std::nullopt;
        if (chunk.level > 0)
            piece = deflated(piece, chunk.level, false);
        if (piece.size() != qsizetype(chunk.bytes) || qint64(chunk.at) + piece.size() > bytes.size())
            return std::nullopt;
        std::copy(piece.cbegin(), piece.cend(), bytes.begin() + chunk.at);
    }
    if (entry.level > 0)
        bytes = deflated(bytes, entry.level, true);
    if (bytes.size() != entry.packed)
        return std::nullopt;
    return bytes;
}

// Hands the zip to `sink` from front to back. Whether it is the right one, whoever takes it has to look at.
End rebuild(const QString& folder, const Body& body, const std::function<bool(QByteArrayView)>& sink, const Watch& watch)
{
    FrameSource source(folder, body.packs, body.frames);
    QThreadPool pool;
    pool.setMaxThreadCount(workers());
    pool.setThreadPriority(watch.awaited ? QThread::NormalPriority : QThread::LowPriority);
    std::deque<QFuture<std::optional<QByteArray>>> ahead;
    const auto settle = qScopeGuard([&pool, &ahead] {
        ahead.clear();
        pool.waitForDone();
    });
    qint64 skeleton = 0;
    qsizetype next = 0;
    for (qsizetype i = 0; i < body.entries.size(); i++) {
        if (watch.stopped())
            return End::Stopped;
        for (; next < body.entries.size() && ahead.size() < static_cast<size_t>(2 * workers()); next++) {
            const Entry* entry = &body.entries.at(next);
            ahead.push_back(QtConcurrent::run(&pool, [entry, &source] { return make(*entry, source); }));
        }
        const std::optional<QByteArray> bytes = ahead.front().result();
        ahead.pop_front();
        const qint64 gap = body.entries.at(i).gap;
        if (!bytes || gap < 0 || gap > body.skeleton.size() - skeleton)
            return End::NotTheSame;
        if (!sink(QByteArrayView(body.skeleton).sliced(skeleton, gap)) || !sink(*bytes))
            return End::Failed;
        skeleton += gap;
        watch.say(static_cast<double>(i + 1) / static_cast<double>(body.entries.size()));
    }
    return sink(QByteArrayView(body.skeleton).sliced(skeleton)) ? End::Done : End::Failed;
}

End verify(const QString& folder, const Shrunk& shrunk, const Watch& watch)
{
    // From the drive, as whoever needs it one day will read it.
    Body body;
    if (!readList(shrunk.list, folder, &body))
        return End::Unreadable;
    QCryptographicHash sum(QCryptographicHash::Sha256);
    const End end = rebuild(
        folder, body,
        [&sum](QByteArrayView bytes) {
            sum.addData(bytes);
            return true;
        },
        watch);
    if (end != End::Done)
        return end;
    return sum.result() == shrunk.sum ? End::Done : End::NotTheSame;
}

// ---- taking a zip apart

// Puts what one worker finds into frames of its own.
class Collector {
   public:
    Collector(const Known& known, FrameSource& source, PackWriter& pack) : m_known(known), m_source(source), m_pack(pack) {}

    // Frames made here count from the end of the known ones.
    std::optional<Named> add(const QByteArray& place, QByteArrayView bytes)
    {
        Named out{ keyOf(bytes), {} };
        if (bytes.isEmpty())
            return out;
        if (const auto there = m_known.blobs.constFind(out.key); there != m_known.blobs.cend() && there->size == bytes.size()) {
            out.blob = *there;
            return out;
        }
        if (const auto there = m_mine.constFind(out.key); there != m_mine.cend() && there->size == bytes.size()) {
            out.blob = *there;
            return out;
        }
        const auto first = m_known.firsts.constFind(place);
        const bool differs = first != m_known.firsts.cend() && m_source.append(*first, &m_changed.before, m_held);
        Pending& to = differs ? m_changed : m_fresh;
        if (to.index < 0) {
            to.index = static_cast<qint32>(m_frames.size());
            m_frames.append(Frame());
        }
        out.blob = { static_cast<qint32>(m_known.frames.size()) + to.index, static_cast<quint32>(to.bytes.size()), static_cast<quint32>(bytes.size()) };
        to.bytes.append(bytes);
        if (differs)
            to.refs.append(*first);
        m_mine.insert(out.key, out.blob);
        if (to.bytes.size() + to.before.size() > kFrameMost && !flush(to))
            return std::nullopt;
        return out;
    }

    bool finish() { return flush(m_fresh) && flush(m_changed); }
    const QList<Frame>& frames() const { return m_frames; }

   private:
    struct Pending {
        qint32 index = -1;
        QByteArray bytes;
        QByteArray before;
        QList<Blob> refs;
    };

    bool flush(Pending& pending)
    {
        if (pending.index < 0)
            return true;
        const std::unique_ptr<ZSTD_CCtx, size_t (*)(ZSTD_CCtx*)> context(ZSTD_createCCtx(), ZSTD_freeCCtx);
        if (!context)
            return false;
        ZSTD_CCtx_setParameter(context.get(), ZSTD_c_compressionLevel, kLevel);
        ZSTD_CCtx_setParameter(context.get(), ZSTD_c_windowLog, kWindow);
        ZSTD_CCtx_setParameter(context.get(), ZSTD_c_enableLongDistanceMatching, 1);
        ZSTD_CCtx_setParameter(context.get(), ZSTD_c_checksumFlag, 1);
        if (!pending.before.isEmpty())
            ZSTD_CCtx_refPrefix(context.get(), pending.before.constData(), static_cast<size_t>(pending.before.size()));
        QByteArray stored(static_cast<qsizetype>(ZSTD_compressBound(static_cast<size_t>(pending.bytes.size()))), Qt::Uninitialized);
        const size_t size = ZSTD_compress2(context.get(), stored.data(), static_cast<size_t>(stored.size()), pending.bytes.constData(),
                                           static_cast<size_t>(pending.bytes.size()));
        if (ZSTD_isError(size))
            return false;
        stored.resize(static_cast<qsizetype>(size));
        const auto at = m_pack.add(stored);
        if (!at)
            return false;
        Frame& frame = m_frames[pending.index];
        // The pack that is being written comes after the known ones.
        frame.pack = static_cast<qint32>(m_known.packs.size());
        frame.at = *at;
        frame.stored = static_cast<qint32>(stored.size());
        frame.raw = static_cast<qint32>(pending.bytes.size());
        frame.before = pending.refs;
        pending = Pending();
        return true;
    }

    const Known& m_known;
    FrameSource& m_source;
    FrameSource::Held m_held;
    PackWriter& m_pack;
    QHash<QByteArray, Blob> m_mine;
    QList<Frame> m_frames;
    Pending m_fresh;
    Pending m_changed;
};

struct Guesses {
    LevelGuess zip;
    LevelGuess land;
};

bool takeRegion(const QString& name, QByteArray& region, Entry* entry, Collector& to, Guesses& guesses)
{
    const auto head = WorldSpace::RegionHead::from(region, region.size());
    if (!head)
        return true;
    // Two chunks that claim the same bytes: only the first can have them.
    QList<std::pair<qsizetype, int>> order;
    for (int i = 0; i < WorldSpace::CHUNKS; i++) {
        if (head->table[static_cast<size_t>(i)].there())
            order.append({ head->table[static_cast<size_t>(i)].first, i });
    }
    std::sort(order.begin(), order.end());
    qsizetype free = 2 * WorldSpace::SECTOR;
    for (const auto& [sector, index] : std::as_const(order)) {
        const QByteArrayView stored = WorldSpace::storedChunk(region, head->table[static_cast<size_t>(index)]);
        const qsizetype at = sector * WorldSpace::SECTOR + 5;
        if (stored.size() <= 5 || at < free)
            continue;
        const QByteArrayView packed = stored.sliced(5);
        Chunk chunk;
        chunk.index = static_cast<quint16>(index);
        chunk.at = static_cast<quint32>(at);
        chunk.bytes = static_cast<quint32>(packed.size());
        std::optional<QByteArray> raw;
        if (stored.at(4) == 2)
            raw = inflated(packed, packed.size() * 8, false, false);
        if (raw)
            chunk.level = static_cast<quint8>(guesses.land.of(*raw, packed, false));
        const auto what = to.add(placeOf(name, index), chunk.level > 0 ? QByteArrayView(*raw) : packed);
        if (!what)
            return false;
        chunk.what = *what;
        entry->chunks.append(chunk);
        free = at + packed.size();
    }
    // Only now: the places above were read from it.
    for (const Chunk& chunk : std::as_const(entry->chunks))
        std::fill_n(region.begin() + chunk.at, chunk.bytes, '\0');
    return true;
}

bool takeFile(QFile& zip, const ZipFile& file, Entry* entry, Collector& to, Guesses& guesses, End* why)
{
    entry->packed = file.packed;
    QByteArray bytes = readAt(zip, file.at, file.packed);
    if (bytes.size() != file.packed) {
        *why = End::Unreadable;
        return false;
    }
    bool open = file.method == 0;
    if (file.method == 8) {
        if (const auto raw = inflated(bytes, file.size, true, true)) {
            entry->level = static_cast<quint8>(guesses.zip.of(*raw, bytes, true));
            if (entry->level > 0) {
                bytes = *raw;
                open = true;
            }
        }
    }
    *why = End::Failed;
    if (open && file.name.endsWith(QLatin1String(".mca")) && bytes.size() <= kFrameMost && !takeRegion(file.name, bytes, entry, to, guesses))
        return false;
    // A region goes in one piece, so its chunks can be put in their places. Its number is one no chunk has.
    const qsizetype step = entry->chunks.isEmpty() ? kBlock : kFrameMost;
    for (qsizetype at = 0, n = WorldSpace::CHUNKS; at < bytes.size(); at += step, n++) {
        const auto block = to.add(placeOf(file.name, n), QByteArrayView(bytes).sliced(at, std::min(step, bytes.size() - at)));
        if (!block)
            return false;
        entry->blocks.append(*block);
    }
    return true;
}

void remember(Known* known, const Body& body)
{
    // Its frames under the numbers they have here.
    QList<qint32> packs;
    for (const QString& pack : body.packs) {
        qsizetype index = known->packs.indexOf(pack);
        if (index < 0) {
            index = known->packs.size();
            known->packs.append(pack);
        }
        packs.append(static_cast<qint32>(index));
    }
    QHash<std::pair<qint32, qint64>, qint32> there;
    for (qsizetype i = 0; i < known->frames.size(); i++)
        there.insert({ known->frames.at(i).pack, known->frames.at(i).at }, static_cast<qint32>(i));
    QList<qint32> frames;
    const qsizetype before = known->frames.size();
    for (const Frame& frame : body.frames) {
        const qint32 pack = packs.value(frame.pack, -1);
        auto it = there.constFind({ pack, frame.at });
        if (it == there.cend()) {
            it = there.insert({ pack, frame.at }, static_cast<qint32>(known->frames.size()));
            Frame copy = frame;
            copy.pack = pack;
            known->frames.append(copy);
        }
        frames.append(*it);
    }
    for (qsizetype i = before; i < known->frames.size(); i++) {
        for (Blob& blob : known->frames[i].before)
            blob.frame = frames.value(blob.frame, -1);
    }
    const auto learn = [known, &frames](const Named& named, const QByteArray& place) {
        if (named.blob.size == 0)
            return;
        Blob blob = named.blob;
        blob.frame = frames.value(blob.frame, -1);
        if (blob.frame < 0)
            return;
        known->blobs.insert(named.key, blob);
        if (known->frames.at(blob.frame).before.isEmpty() && !known->firsts.contains(place))
            known->firsts.insert(place, blob);
    };
    for (qsizetype i = 0; i < body.entries.size(); i++) {
        const Entry& entry = body.entries.at(i);
        for (const Chunk& chunk : entry.chunks)
            learn(chunk.what, placeOf(body.places.at(i), chunk.index));
        for (qsizetype n = 0; n < entry.blocks.size(); n++)
            learn(entry.blocks.at(n), placeOf(body.places.at(i), WorldSpace::CHUNKS + n));
    }
}

QByteArray sumOf(const QString& path, const Watch& watch)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash sum(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const QByteArray bytes = file.read(4 * 1024 * 1024);
        if (bytes.isEmpty() || watch.stopped())
            return {};
        sum.addData(bytes);
    }
    return sum.result();
}

// Packs no list needs any more. Not while one cannot be read: it may be the one that does.
void dropUnusedPacks(const QString& instanceRoot)
{
    int unread = 0;
    QSet<QString> used;
    for (const Shrunk& one : shrunkOf(instanceRoot, &unread))
        used.unite(QSet<QString>(one.packs.begin(), one.packs.end()));
    if (unread > 0)
        return;
    const QDir folder(folderOf(instanceRoot));
    for (const QString& pack : folder.entryList({ QLatin1Char('*') + kPack }, QDir::Files)) {
        if (!used.contains(pack))
            QFile::remove(folder.filePath(pack));
    }
    // Only when there is nothing in it.
    if (used.isEmpty())
        QDir().rmdir(folder.path());
}

// Another Portal may be at work in the same instance.
std::unique_ptr<QLockFile> lockOf(const QString& instanceRoot)
{
    const QString backups = QDir(instanceRoot).filePath(QStringLiteral("backups"));
    auto lock = std::make_unique<QLockFile>(backups + QStringLiteral("/shrunk.lock"));
    lock->setStaleLockTime(0);
    if (!QDir().mkpath(backups) || !lock->tryLock(0))
        lock.reset();
    return lock;
}

// Zips that stay zips, by what tells them from another: one line each.
const QString kTried = QStringLiteral("tried.txt");

QByteArray triedLine(const QString& instanceRoot, const QString& path)
{
    const QFileInfo file(path);
    return QStringLiteral("%1 %2 %3").arg(file.size()).arg(file.lastModified().toMSecsSinceEpoch()).arg(QDir(instanceRoot).relativeFilePath(path)).toUtf8();
}

struct Stage {
    double from = 0;
    double to = 1;
};
Watch part(const Watch& watch, Stage stage)
{
    return { watch.stop, [watch, stage](double done) { watch.say(stage.from + (stage.to - stage.from) * done); }, watch.awaited };
}

// The last step, for one that is on the drive in both ways.
End letGo(const Shrunk& shrunk, const QFileInfo& before)
{
    QFileInfo now(shrunk.origin);
    now.refresh();
    if (now.size() != before.size() || now.lastModified() != before.lastModified())
        return End::Busy;
    const QString folder = now.absolutePath();
    QJsonArray lines;
    if (shrunk.maker == BackupFile::Maker::Ftb)
        lines = PortalSettings::leaveFtbList(folder, { now.fileName() });
    if (!QFile::remove(shrunk.origin)) {
        PortalSettings::returnToFtbList(folder, lines);
        return End::Busy;
    }
    return End::Done;
}

}  // namespace

QString folderOf(const QString& instanceRoot)
{
    return QDir(instanceRoot).filePath(QStringLiteral("backups/shrunk"));
}

QList<Shrunk> shrunkOf(const QString& instanceRoot, int* unread)
{
    QList<Shrunk> out;
    const QDir folder(folderOf(instanceRoot));
    for (const QString& name : folder.entryList({ QLatin1Char('*') + kList }, QDir::Files)) {
        if (const auto one = readList(folder.filePath(name), instanceRoot, nullptr))
            out.append(*one);
        else if (unread)
            ++*unread;
    }
    std::stable_sort(out.begin(), out.end(), [](const Shrunk& a, const Shrunk& b) { return a.madeMs > b.madeMs; });
    return out;
}

qint64 bytesOf(const QString& instanceRoot)
{
    qint64 out = 0;
    for (const QFileInfo& file : QDir(folderOf(instanceRoot)).entryInfoList(QDir::Files))
        out += file.size();
    return out;
}

QList<BackupFile> shrinkable(const QList<BackupFile>& files)
{
    QList<BackupFile> sorted = files;
    std::stable_sort(sorted.begin(), sorted.end(), [](const BackupFile& a, const BackupFile& b) { return a.madeMs > b.madeMs; });
    QSet<QString> have;
    QList<BackupFile> out;
    for (const BackupFile& file : std::as_const(sorted)) {
        // Asked for by hand is fine, nothing is lost. The other pinned ones are in the cloud, from later or of no known world.
        const bool byHand = file.maker == BackupFile::Maker::Portal && QFileInfo(file.path).completeBaseName().endsWith(QLatin1String("-manual"));
        if (!file.whole || (file.pinned && !byHand))
            continue;
        const QString world = (file.maker == BackupFile::Maker::Ftb ? QStringLiteral("ftb/") : QStringLiteral("portal/")) + file.world;
        if (!have.contains(world)) {
            have.insert(world);
            continue;
        }
        out.prepend(file);
    }
    return out;
}

void clearUnfinished(const QString& instanceRoot)
{
    const QDir folder(folderOf(instanceRoot));
    if (!folder.exists())
        return;
    const auto lock = lockOf(instanceRoot);
    if (!lock)
        return;
    for (const QString& name : folder.entryList({ QLatin1Char('*') + kNew }, QDir::Files))
        QFile::remove(folder.filePath(name));
    dropUnusedPacks(instanceRoot);
}

bool worthTrying(const QString& instanceRoot, const BackupFile& backup)
{
    QFile tried(folderOf(instanceRoot) + QLatin1Char('/') + kTried);
    return !tried.open(QIODevice::ReadOnly) || !tried.readAll().split('\n').contains(triedLine(instanceRoot, backup.path));
}

Tally tallyOf(const QString& instanceRoot, const QList<BackupFile>& files)
{
    Tally out;
    for (const Shrunk& one : shrunkOf(instanceRoot)) {
        if (one.both)
            continue;
        out.count++;
        out.were += one.zipBytes;
    }
    out.bytes = bytesOf(instanceRoot);
    for (const BackupFile& file : shrinkable(files)) {
        if (!worthTrying(instanceRoot, file))
            continue;
        out.more++;
        out.moreBytes += file.bytes;
    }
    return out;
}

Run shrinkAll(const QString& instanceRoot, const Watch& watch)
{
    Run out;
    clearUnfinished(instanceRoot);
    QList<BackupFile> todo = shrinkable(PortalSettings::worldBackupsOf(instanceRoot, QDateTime::currentMSecsSinceEpoch()));
    todo.removeIf([&instanceRoot](const BackupFile& file) { return !worthTrying(instanceRoot, file); });
    qint64 all = 0;
    for (const BackupFile& file : std::as_const(todo))
        all += file.bytes;
    const qint64 before = bytesOf(instanceRoot);
    qint64 were = 0;
    qint64 done = 0;
    for (const BackupFile& file : std::as_const(todo)) {
        const auto whole = static_cast<double>(std::max<qint64>(all, 1));
        const End end = shrink(instanceRoot, file, part(watch, { static_cast<double>(done) / whole, static_cast<double>(done + file.bytes) / whole }));
        done += file.bytes;
        if (end == End::Done) {
            out.count++;
            were += file.bytes;
        } else if (end == End::NothingToGain || end == End::NotTheSame || end == End::Unreadable) {
            out.kept++;
            QFile tried(folderOf(instanceRoot) + QLatin1Char('/') + kTried);
            if (tried.open(QIODevice::Append))
                tried.write(triedLine(instanceRoot, file.path) + '\n');
        } else if (end != End::Busy) {
            out.end = end;
            break;
        } else {
            out.end = end;
        }
    }
    clearUnfinished(instanceRoot);
    out.saved = std::max<qint64>(0, were - (bytesOf(instanceRoot) - before));
    return out;
}

Run putAllBack(const QString& instanceRoot, const Watch& watch)
{
    Run out;
    const QList<Shrunk> all = shrunkOf(instanceRoot);
    for (qsizetype i = 0; i < all.size(); i++) {
        const auto count = static_cast<double>(all.size());
        const End end = putBack(instanceRoot, all.at(i), part(watch, { static_cast<double>(i) / count, static_cast<double>(i + 1) / count }));
        if (end == End::Done) {
            out.count++;
            continue;
        }
        out.end = end;
        if (end == End::Stopped || end == End::NoRoom)
            break;
        out.kept++;
    }
    return out;
}

End shrink(const QString& instanceRoot, const BackupFile& backup, const Watch& watch)
{
    const auto lock = lockOf(instanceRoot);
    if (!lock)
        return End::Busy;
    const QFileInfo before(backup.path);
    const QDir folder(folderOf(instanceRoot));
    QFile zip(backup.path);
    if (before.isSymLink() || !QDir().mkpath(folder.path()) || !zip.open(QIODevice::ReadOnly))
        return End::Unreadable;
    if (const QStorageInfo drive(folder.path()); drive.isValid() && drive.bytesAvailable() < zip.size() + kSpare)
        return End::NoRoom;

    Shrunk about;
    about.origin = before.absoluteFilePath();
    about.world = backup.world;
    about.maker = backup.maker;
    about.zipBytes = zip.size();
    about.madeMs = before.lastModified().toMSecsSinceEpoch();
    about.sum = sumOf(backup.path, watch);
    if (about.sum.isEmpty())
        return watch.stopped() ? End::Stopped : End::Unreadable;

    Known known;
    QList<Shrunk> others = shrunkOf(instanceRoot);
    std::reverse(others.begin(), others.end());
    for (const Shrunk& other : std::as_const(others)) {
        if (other.origin == about.origin && other.sum == about.sum) {
            // Cut off before its last step. What is there has to prove itself again.
            const End proof = verify(folder.path(), other, watch);
            if (proof == End::Done) {
                zip.close();
                return letGo(other, before);
            }
            if (proof == End::Stopped)
                return proof;
            // The zip is here and whole, so a list that does not make it is worth nothing.
            QFile::remove(other.list);
            continue;
        }
        Body body;
        if (readList(other.list, instanceRoot, &body))
            remember(&known, body);
    }
    watch.say(0.05);

    const auto files = filesIn(zip);
    if (!files || files->isEmpty())
        return End::Unreadable;
    Body body;
    qint64 at = 0;
    for (const ZipFile& file : *files) {
        Entry entry;
        entry.gap = file.at - at;
        body.skeleton.append(readAt(zip, at, entry.gap));
        body.places.append(file.name);
        body.entries.append(entry);
        at = file.at + file.packed;
    }
    body.skeleton.append(readAt(zip, at, zip.size() - at));

    const QString name = QString::fromLatin1(about.sum.toHex().first(24));
    const QString packPath = folder.filePath(name + kPack);
    const QString listPath = folder.filePath(name + kList);
    // The same zip twice: the second is not worth the trouble of two lists under one name.
    if (QFileInfo::exists(listPath))
        return End::NothingToGain;
    const auto clear = qScopeGuard([&] {
        QFile::remove(packPath + kNew);
        QFile::remove(listPath + kNew);
    });
    PackWriter pack(packPath + kNew);
    if (!pack.open())
        return End::Failed;

    // Small files in batches, so they are packed together; a region is a batch by itself.
    QList<QList<qsizetype>> jobs;
    qint64 batch = 0;
    bool openBatch = false;
    for (qsizetype i = 0; i < files->size(); i++) {
        const ZipFile& file = files->at(i);
        if (file.name.endsWith(QLatin1String(".mca")) || file.size > kBatchBytes) {
            jobs.append(QList<qsizetype>{ i });
            openBatch = false;
            continue;
        }
        if (!openBatch || batch + file.size > kBatchBytes || jobs.last().size() >= kBatchFiles) {
            jobs.append(QList<qsizetype>());
            batch = 0;
            openBatch = true;
        }
        jobs.last().append(i);
        batch += file.size;
    }

    std::vector<Entry> entries(body.entries.cbegin(), body.entries.cend());
    std::vector<QList<Frame>> made(static_cast<size_t>(jobs.size()));
    {
        FrameSource source(folder.path(), known.packs, known.frames);
        Guesses guesses;
        std::atomic<qsizetype> next{ 0 };
        std::atomic<qsizetype> done{ 0 };
        std::atomic<End> end{ End::Done };
        QThreadPool pool;
        pool.setMaxThreadCount(workers());
        pool.setThreadPriority(watch.awaited ? QThread::NormalPriority : QThread::LowPriority);
        QList<QFuture<void>> running;
        for (int w = 0; w < workers(); w++) {
            running.append(QtConcurrent::run(&pool, [&] {
                QFile own(backup.path);
                if (!own.open(QIODevice::ReadOnly)) {
                    end = End::Busy;
                    return;
                }
                for (qsizetype j = next++; j < jobs.size() && end.load() == End::Done; j = next++) {
                    Collector to(known, source, pack);
                    for (const qsizetype i : jobs.at(j)) {
                        End why = End::Failed;
                        if (watch.stopped()) {
                            end = End::Stopped;
                            return;
                        }
                        if (!takeFile(own, files->at(i), &entries[static_cast<size_t>(i)], to, guesses, &why)) {
                            end = why;
                            return;
                        }
                    }
                    if (!to.finish()) {
                        end = End::Failed;
                        return;
                    }
                    made[static_cast<size_t>(j)] = to.frames();
                    watch.say(0.05 + 0.55 * static_cast<double>(++done) / static_cast<double>(jobs.size()));
                }
            }));
        }
        for (QFuture<void>& one : running)
            one.waitForFinished();
        if (end.load() != End::Done)
            return pack.full() ? End::NoRoom : end.load();
    }
    if (!pack.close() || !WorldKeep::flushFile(packPath + kNew))
        return pack.full() ? End::NoRoom : End::Failed;

    // One list of the frames this backup is made of: its own, and those of others.
    const auto packName = QFileInfo(packPath).fileName();
    const auto knownCount = static_cast<qint32>(known.frames.size());
    QHash<qint32, qint32> numbers;
    const std::function<void(Blob&, const QList<Frame>&)> renumber = [&](Blob& blob, const QList<Frame>& own) {
        if (blob.size == 0)
            return;
        const bool mine = blob.frame >= knownCount;
        if (!mine) {
            if (const auto it = numbers.constFind(blob.frame); it != numbers.cend()) {
                blob.frame = *it;
                return;
            }
        }
        Frame frame = mine ? own.at(blob.frame - knownCount) : known.frames.at(blob.frame);
        const QString in = frame.pack < known.packs.size() ? known.packs.at(frame.pack) : packName;
        qsizetype index = body.packs.indexOf(in);
        if (index < 0) {
            index = body.packs.size();
            body.packs.append(in);
        }
        frame.pack = static_cast<qint32>(index);
        for (Blob& base : frame.before)
            renumber(base, own);
        body.frames.append(frame);
        const auto number = static_cast<qint32>(body.frames.size() - 1);
        if (!mine)
            numbers.insert(blob.frame, number);
        blob.frame = number;
    };
    for (qsizetype j = 0; j < jobs.size(); j++) {
        const QList<Frame>& own = made[static_cast<size_t>(j)];
        QHash<qint32, qint32> ownNumbers;
        const auto place = [&](Blob& blob) {
            if (blob.size == 0)
                return;
            const qint32 was = blob.frame;
            if (was >= knownCount) {
                if (const auto it = ownNumbers.constFind(was); it != ownNumbers.cend()) {
                    blob.frame = *it;
                    return;
                }
            }
            renumber(blob, own);
            if (was >= knownCount)
                ownNumbers.insert(was, blob.frame);
        };
        for (const qsizetype i : jobs.at(j)) {
            Entry& entry = entries[static_cast<size_t>(i)];
            for (Named& block : entry.blocks)
                place(block.blob);
            for (Chunk& chunk : entry.chunks)
                place(chunk.what.blob);
        }
    }
    body.entries = QList<Entry>(entries.cbegin(), entries.cend());
    about.packs = body.packs;
    if (about.maker == BackupFile::Maker::Ftb)
        about.ftbLine = PortalSettings::ftbLinesOf(before.absolutePath(), { before.fileName() });
    about.list = listPath;
    if (!writeList(listPath + kNew, instanceRoot, about, body) || !WorldKeep::flushFile(listPath + kNew))
        return End::Failed;
    if (QFileInfo(packPath + kNew).size() + QFileInfo(listPath + kNew).size() > about.zipBytes / 100 * 95)
        return End::NothingToGain;
    // The pack first: a list without its pack would be a promise nobody keeps.
    QFile::remove(packPath);
    if (!QFile::rename(packPath + kNew, packPath) || !QFile::rename(listPath + kNew, listPath))
        return End::Failed;

    const End proof = verify(folder.path(), about, part(watch, { 0.6, 1.0 }));
    if (proof != End::Done) {
        QFile::remove(listPath);
        dropUnusedPacks(instanceRoot);
        if (proof != End::Stopped)
            qWarning() << "Shrinking backups: kept" << backup.path << "as it is, because it did not come back the same";
        return proof == End::Stopped ? End::Stopped : End::NotTheSame;
    }
    zip.close();
    if (!body.packs.contains(packName))
        QFile::remove(packPath);
    return letGo(about, before);
}

End writeZip(const QString& instanceRoot, const Shrunk& shrunk, const QString& path, const Watch& watch)
{
    Body body;
    if (!readList(shrunk.list, instanceRoot, &body))
        return End::Unreadable;
    if (QFileInfo::exists(path) || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return End::Failed;
    if (const QStorageInfo drive(QFileInfo(path).absolutePath()); drive.isValid() && drive.bytesAvailable() < shrunk.zipBytes + kSpare)
        return End::NoRoom;
    const QString work = path + kNew;
    const auto clear = qScopeGuard([&work] { QFile::remove(work); });
    {
        QFile out(work);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return End::Failed;
        QCryptographicHash sum(QCryptographicHash::Sha256);
        const End end = rebuild(
            folderOf(instanceRoot), body,
            [&out, &sum](QByteArrayView bytes) {
                sum.addData(bytes);
                return out.write(bytes.data(), bytes.size()) == bytes.size();
            },
            watch);
        if (end != End::Done)
            return out.error() == QFileDevice::ResourceError ? End::NoRoom : end;
        if (sum.result() != shrunk.sum)
            return End::NotTheSame;
        if (!out.flush())
            return End::NoRoom;
        static_cast<void>(out.setFileTime(QDateTime::fromMSecsSinceEpoch(shrunk.madeMs), QFileDevice::FileModificationTime));
    }
    if (!WorldKeep::flushFile(work) || !QFile::rename(work, path))
        return End::Failed;
    return End::Done;
}

End putBack(const QString& instanceRoot, const Shrunk& shrunk, const Watch& watch)
{
    const auto lock = lockOf(instanceRoot);
    if (!lock)
        return End::Busy;
    if (!QFileInfo::exists(shrunk.origin)) {
        if (const End end = writeZip(instanceRoot, shrunk, shrunk.origin, watch); end != End::Done)
            return end;
    } else if (sumOf(shrunk.origin, watch) != shrunk.sum) {
        return watch.stopped() ? End::Stopped : End::Busy;
    }
    if (shrunk.maker == BackupFile::Maker::Ftb)
        PortalSettings::returnToFtbList(QFileInfo(shrunk.origin).absolutePath(), shrunk.ftbLine);
    if (!QFile::remove(shrunk.list))
        return End::Failed;
    dropUnusedPacks(instanceRoot);
    return End::Done;
}

}  // namespace WorldShrink
