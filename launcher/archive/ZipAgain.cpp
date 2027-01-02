// SPDX-License-Identifier: GPL-3.0-only
#include "ZipAgain.h"

#include <QBuffer>
#include <QFile>
#include <QHash>
#include <QMutex>
#include <QThread>
#include <QWaitCondition>
#include <QtEndian>

#include <zlib.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include "exact_deflate.h"

namespace ZipAgain {

namespace {

constexpr quint32 LOCAL = 0x04034b50U;
constexpr quint32 LISTED = 0x02014b50U;
constexpr quint32 END = 0x06054b50U;
constexpr quint32 BIG_END = 0x06064b50U;
constexpr quint32 BIG_END_AT = 0x07064b50U;
constexpr quint32 IN_EXTRA = 0xffffffffU;
constexpr quint16 UTF8 = 0x0800;
constexpr quint16 PACKED = 8;
// The same as all backups so far, which the shrinking of old ones counts on.
constexpr int LEVEL = 6;

constexpr qint64 BLOCK = 1024 * 1024;
// Above this a file is not held in memory.
constexpr qint64 LARGE = 48LL * 1024 * 1024;
// What may wait in memory to be written.
constexpr qint64 WAITING = 128LL * 1024 * 1024;

template <typename T>
T number(const char* at)
{
    return qFromLittleEndian<T>(at);
}

template <typename T>
void put(QByteArray& out, T value)
{
    char bytes[sizeof(T)];
    qToLittleEndian<T>(value, bytes);
    out.append(bytes, sizeof(T));
}

quint32 sumOf(quint32 before, const char* data, qsizetype size)
{
    return static_cast<quint32>(crc32_z(before, reinterpret_cast<const Bytef*>(data), static_cast<z_size_t>(size)));
}

struct Entry {
    quint16 method = 0;
    quint32 crc = 0;
    qint64 packed = 0;
    qint64 size = 0;
    qint64 offset = 0;  // of its header
    bool wide = false;  // its sizes stand in the field for large numbers in any case
};

// What the last zip holds, by name. Nothing when any of it is not as expected: then it is not used.
QHash<QByteArray, Entry> listOf(QFile& zip)
{
    constexpr qint64 tailMost = 22 + 65535 + 20;
    const qint64 whole = zip.size();
    const qint64 tailSize = std::min(whole, tailMost);
    if (!zip.seek(whole - tailSize))
        return {};
    const QByteArray tail = zip.read(tailSize);
    const qsizetype end = tail.lastIndexOf(QByteArray("PK\x05\x06", 4));
    if (tail.size() != tailSize || end < 0 || tail.size() - end < 22)
        return {};
    quint64 count = number<quint16>(tail.constData() + end + 10);
    quint64 size = number<quint32>(tail.constData() + end + 12);
    quint64 at = number<quint32>(tail.constData() + end + 16);
    if (end >= 20 && number<quint32>(tail.constData() + end - 20) == BIG_END_AT) {
        const quint64 place = number<quint64>(tail.constData() + end - 20 + 8);
        if (place > static_cast<quint64>(whole) || !zip.seek(static_cast<qint64>(place)))
            return {};
        const QByteArray big = zip.read(56);
        if (big.size() != 56 || number<quint32>(big.constData()) != BIG_END)
            return {};
        count = number<quint64>(big.constData() + 32);
        size = number<quint64>(big.constData() + 40);
        at = number<quint64>(big.constData() + 48);
    }
    if (size > 512U * 1024 * 1024 || at > static_cast<quint64>(whole) || size > static_cast<quint64>(whole) - at || !zip.seek(static_cast<qint64>(at)))
        return {};
    const QByteArray list = zip.read(static_cast<qint64>(size));
    if (list.size() != static_cast<qsizetype>(size))
        return {};
    QHash<QByteArray, Entry> out;
    qsizetype pos = 0;
    for (quint64 i = 0; i < count; i++) {
        if (list.size() - pos < 46 || number<quint32>(list.constData() + pos) != LISTED)
            return {};
        const char* one = list.constData() + pos;
        const quint16 flags = number<quint16>(one + 8);
        Entry entry{ number<quint16>(one + 10), number<quint32>(one + 16), number<quint32>(one + 20), number<quint32>(one + 24), number<quint32>(one + 42) };
        const qsizetype nameSize = number<quint16>(one + 28);
        const qsizetype extraSize = number<quint16>(one + 30);
        const qsizetype next = pos + 46 + nameSize + extraSize + number<quint16>(one + 32);
        if (next > list.size())
            return {};
        // The numbers that did not fit stand in a field of their own, in this order.
        for (qsizetype x = pos + 46 + nameSize, last = x + extraSize; x + 4 <= last;) {
            const quint16 kind = number<quint16>(list.constData() + x);
            const qsizetype length = number<quint16>(list.constData() + x + 2);
            qsizetype field = x + 4;
            x = field + length;
            if (x > last)
                return {};
            if (kind != 1)
                continue;
            for (qint64* value : { &entry.size, &entry.packed, &entry.offset }) {
                if (*value != IN_EXTRA)
                    continue;
                if (field + 8 > x)
                    return {};
                *value = number<qint64>(list.constData() + field);
                field += 8;
            }
        }
        const bool plain = !(flags & 1) && (entry.method == 0 || entry.method == PACKED) && entry.size >= 0 && entry.packed >= 0 && entry.offset >= 0 && entry.offset < whole;
        if (plain)
            out.insert(list.mid(pos + 46, nameSize), entry);
        pos = next;
    }
    return out;
}

// Where the packed bytes of an entry begin.
std::optional<qint64> dataOf(QFile& zip, const Entry& entry)
{
    if (!zip.seek(entry.offset))
        return std::nullopt;
    const QByteArray head = zip.read(30);
    if (head.size() != 30 || number<quint32>(head.constData()) != LOCAL)
        return std::nullopt;
    const qint64 at = entry.offset + 30 + number<quint16>(head.constData() + 26) + number<quint16>(head.constData() + 28);
    if (at + entry.packed > zip.size())
        return std::nullopt;
    return at;
}

// Whether what is packed there comes out as exactly this file.
bool holds(QFile& zip, const Entry& entry, QIODevice& file)
{
    const auto at = dataOf(zip, entry);
    if (!at || !file.seek(0) || !zip.seek(*at))
        return false;
    QByteArray in(BLOCK, Qt::Uninitialized);
    QByteArray out(BLOCK, Qt::Uninitialized);
    QByteArray own(BLOCK, Qt::Uninitialized);
    qint64 seen = 0;
    const auto same = [&](qint64 size) {
        seen += size;
        return file.read(own.data(), size) == size && std::equal(own.constData(), own.constData() + size, out.constData());
    };
    qint64 left = entry.packed;
    if (entry.method == 0) {
        for (; left > 0; left -= BLOCK) {
            const qint64 size = std::min(left, BLOCK);
            if (zip.read(out.data(), size) != size || !same(size))
                return false;
        }
        return seen == entry.size;
    }
    z_stream stream{};
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
        return false;
    const std::unique_ptr<z_stream, decltype(&inflateEnd)> closed(&stream, &inflateEnd);
    int result = Z_OK;
    while (result != Z_STREAM_END) {
        if (stream.avail_in == 0) {
            const qint64 size = std::min(left, BLOCK);
            if (size <= 0 || zip.read(in.data(), size) != size)
                return false;
            left -= size;
            stream.next_in = reinterpret_cast<Bytef*>(in.data());
            stream.avail_in = static_cast<uInt>(size);
        }
        stream.next_out = reinterpret_cast<Bytef*>(out.data());
        stream.avail_out = static_cast<uInt>(BLOCK);
        result = inflate(&stream, Z_NO_FLUSH);
        if ((result != Z_OK && result != Z_STREAM_END) || !same(BLOCK - static_cast<qint64>(stream.avail_out)))
            return false;
    }
    return left == 0 && stream.avail_in == 0 && seen == entry.size;
}

struct Part {
    enum class Way { Waiting, Taken, Ready, Large, Failed } way = Way::Waiting;
    Entry entry;
    QByteArray bytes;  // packed, for Ready
    qint64 held = 0;
};

class Maker {
   public:
    Maker(const QList<Item>& items, const QString& out, const QString& last) : m_items(items), m_out(out), m_lastPath(last), m_parts(static_cast<size_t>(items.size())) {}

    std::expected<Made, QString> run()
    {
        if (!m_out.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return std::unexpected(QString());
        if (!m_lastPath.isEmpty()) {
            m_last.setFileName(m_lastPath);
            if (m_last.open(QIODevice::ReadOnly))
                m_had = listOf(m_last);
        }
        const int cores = std::clamp(QThread::idealThreadCount() / 2, 1, 6);
        {
            std::vector<std::thread> workers;
            for (int i = 0; i < std::min<qsizetype>(cores, m_items.size()); i++)
                workers.emplace_back([this] { work(); });
            writeAll();
            {
                const QMutexLocker locked(&m_lock);
                m_over = true;
                m_moved.wakeAll();
            }
            for (std::thread& worker : workers)
                worker.join();
        }
        if (m_failed)
            return std::unexpected(m_trouble);
        return m_made;
    }

   private:
    void work()
    {
        QFile last(m_lastPath);
        const bool lastOpen = !m_had.isEmpty() && last.open(QIODevice::ReadOnly);
        for (;;) {
            size_t index = 0;
            {
                const QMutexLocker locked(&m_lock);
                if (m_over || m_next >= m_parts.size())
                    return;
                index = m_next++;
            }
            Part part = prepare(m_items.at(static_cast<qsizetype>(index)), lastOpen ? &last : nullptr, index);
            const QMutexLocker locked(&m_lock);
            m_parts[index] = std::move(part);
            m_moved.wakeAll();
            if (m_over)
                return;
        }
    }

    Part prepare(const Item& item, QFile* last, size_t index)
    {
        Part part;
        QFile file(item.path);
        if (!file.open(QIODevice::ReadOnly)) {
            part.way = Part::Way::Failed;
            return part;
        }
        const qint64 size = file.size();
        const auto had = last ? m_had.constFind(item.name.toUtf8()) : m_had.constEnd();
        const bool maybe = had != m_had.constEnd() && had->size == size && size > 0;
        if (size > LARGE) {
            part.way = Part::Way::Large;
            if (maybe && holds(*last, *had, file)) {
                part.way = Part::Way::Taken;
                part.entry = *had;
            }
            return part;
        }
        part.held = size;
        {
            // The one that is to be written next always goes ahead, or nothing would.
            QMutexLocker locked(&m_lock);
            while (!m_over && m_waiting + size > WAITING && index != m_written)
                m_moved.wait(&m_lock);
            m_waiting += size;
        }
        QByteArray data = file.readAll();
        if (data.size() != size || file.error() != QFileDevice::NoError) {
            part.way = Part::Way::Failed;
            return part;
        }
        const quint32 crc = sumOf(0, data.constData(), data.size());
        if (maybe && had->crc == crc) {
            QBuffer read(&data);
            read.open(QIODevice::ReadOnly);
            if (holds(*last, *had, read)) {
                part.way = Part::Way::Taken;
                part.entry = *had;
                return part;
            }
        }
        part.way = Part::Way::Ready;
        part.entry = { 0, crc, size, size, 0 };
        if (size > 0) {
            QByteArray packed(static_cast<qsizetype>(exact_deflate_room(static_cast<size_t>(size))), Qt::Uninitialized);
            const auto length = static_cast<qsizetype>(exact_deflate(data.constData(), static_cast<size_t>(size), packed.data(), static_cast<size_t>(packed.size()), LEVEL, 1));
            if (length > 0 && length < size) {
                packed.resize(length);
                packed.squeeze();
                part.entry.method = PACKED;
                part.entry.packed = length;
                part.bytes = packed;
                return part;
            }
        }
        part.bytes = data;
        return part;
    }

    void fail(const QString& file)
    {
        m_failed = true;
        m_trouble = file;
    }

    bool write(const QByteArray& bytes)
    {
        m_at += bytes.size();
        return m_out.write(bytes) == bytes.size();
    }

    static QByteArray headOf(const Item& item, const Entry& entry, bool listed)
    {
        const QByteArray name = item.name.toUtf8();
        const QDateTime local = item.changed.toLocalTime();
        const int year = std::clamp(local.date().year(), 1980, 2107);
        const auto date = static_cast<quint16>((year - 1980) << 9 | local.date().month() << 5 | local.date().day());
        const auto time = static_cast<quint16>(local.time().hour() << 11 | local.time().minute() << 5 | local.time().second() / 2);
        const bool big = entry.wide || entry.size >= IN_EXTRA || entry.packed >= IN_EXTRA;
        const bool far = listed && entry.offset >= IN_EXTRA;
        QByteArray extra;
        // The time in UTC, next to the local one that zips have had from the start.
        put<quint16>(extra, 0x5455);
        put<quint16>(extra, 5);
        extra.append('\x01');
        put<qint32>(extra, static_cast<qint32>(std::clamp<qint64>(item.changed.toMSecsSinceEpoch() / 1000, 0, 0x7fffffff)));
        if (big || far) {
            put<quint16>(extra, 1);
            put<quint16>(extra, static_cast<quint16>((big ? 16 : 0) + (far ? 8 : 0)));
            if (big) {
                put<qint64>(extra, entry.size);
                put<qint64>(extra, entry.packed);
            }
            if (far)
                put<qint64>(extra, entry.offset);
        }
        const quint16 needs = big || far ? 45 : 20;
        QByteArray out;
        put<quint32>(out, listed ? LISTED : LOCAL);
        if (listed)
            put<quint16>(out, 3 << 8 | needs);
        put<quint16>(out, needs);
        put<quint16>(out, UTF8);
        put<quint16>(out, entry.method);
        put<quint16>(out, time);
        put<quint16>(out, date);
        put<quint32>(out, entry.crc);
        put<quint32>(out, big ? IN_EXTRA : static_cast<quint32>(entry.packed));
        put<quint32>(out, big ? IN_EXTRA : static_cast<quint32>(entry.size));
        put<quint16>(out, static_cast<quint16>(name.size()));
        put<quint16>(out, static_cast<quint16>(extra.size()));
        if (listed) {
            put<quint16>(out, 0);  // no comment
            put<quint16>(out, 0);  // in the first volume
            put<quint16>(out, 0);
            put<quint32>(out, 0100644U << 16);
            put<quint32>(out, far ? IN_EXTRA : static_cast<quint32>(entry.offset));
        }
        return out + name + extra;
    }

    bool copyTaken(const Entry& from)
    {
        const auto at = dataOf(m_last, from);
        if (!at || !m_last.seek(*at))
            return false;
        QByteArray block(static_cast<qsizetype>(std::min(from.packed, BLOCK)), Qt::Uninitialized);
        for (qint64 left = from.packed; left > 0; left -= BLOCK) {
            const qint64 size = std::min(left, BLOCK);
            if (m_last.read(block.data(), size) != size || m_out.write(block.constData(), size) != size)
                return false;
            m_at += size;
        }
        return true;
    }

    // One that does not go through memory: its header is written again once it is known what it came to.
    bool packLarge(const Item& item, Entry& entry, bool* unread)
    {
        QFile file(item.path);
        *unread = !file.open(QIODevice::ReadOnly);
        if (*unread)
            return false;
        const qint64 start = m_at;
        const qint64 whole = file.size();
        // Packing can make a file a little larger.
        entry = { PACKED, 0, 0, whole, 0, whole > 0xf0000000LL };
        const QByteArray head = headOf(item, entry, false);
        if (!write(head))
            return false;
        z_stream stream{};
        if (deflateInit2(&stream, LEVEL, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
            return false;
        const std::unique_ptr<z_stream, decltype(&deflateEnd)> closed(&stream, &deflateEnd);
        QByteArray in(BLOCK, Qt::Uninitialized);
        QByteArray out(BLOCK, Qt::Uninitialized);
        qint64 seen = 0;
        int result = Z_OK;
        while (result != Z_STREAM_END) {
            const qint64 wanted = std::min(BLOCK, whole - seen);
            const qint64 size = file.read(in.data(), wanted);
            *unread = size != wanted;
            if (*unread)
                return false;
            seen += size;
            entry.crc = sumOf(entry.crc, in.constData(), size);
            stream.next_in = reinterpret_cast<Bytef*>(in.data());
            stream.avail_in = static_cast<uInt>(size);
            const int flush = seen == whole ? Z_FINISH : Z_NO_FLUSH;
            do {
                stream.next_out = reinterpret_cast<Bytef*>(out.data());
                stream.avail_out = static_cast<uInt>(BLOCK);
                result = deflate(&stream, flush);
                if (result == Z_STREAM_ERROR)
                    return false;
                const qint64 made = BLOCK - static_cast<qint64>(stream.avail_out);
                if (m_out.write(out.constData(), made) != made)
                    return false;
                m_at += made;
                entry.packed += made;
            } while (stream.avail_out == 0);
        }
        const QByteArray again = headOf(item, entry, false);
        return again.size() == head.size() && m_out.seek(start) && m_out.write(again) == again.size() && m_out.seek(m_at);
    }

    void writeAll()
    {
        QByteArray list;
        for (size_t i = 0; i < m_parts.size(); i++) {
            Part part;
            {
                QMutexLocker locked(&m_lock);
                while (m_parts[i].way == Part::Way::Waiting)
                    m_moved.wait(&m_lock);
                part = std::move(m_parts[i]);
                m_parts[i] = {};
            }
            const Item& item = m_items.at(static_cast<qsizetype>(i));
            const qint64 start = m_at;
            bool unread = part.way == Part::Way::Failed;
            bool fine = !unread;
            if (part.way == Part::Way::Taken) {
                fine = write(headOf(item, part.entry, false)) && copyTaken(part.entry);
                m_made.taken++;
                m_made.takenBytes += part.entry.size;
            } else if (part.way == Part::Way::Large) {
                fine = packLarge(item, part.entry, &unread);
            } else if (fine) {
                fine = write(headOf(item, part.entry, false)) && write(part.bytes);
            }
            if (!fine) {
                fail(unread ? item.name : QString());
                return;
            }
            part.entry.offset = start;
            list += headOf(item, part.entry, true);
            m_made.files++;
            m_made.bytes += part.entry.size;
            const QMutexLocker locked(&m_lock);
            m_waiting -= part.held;
            m_written = i + 1;
            m_moved.wakeAll();
        }
        const qint64 at = m_at;
        const auto count = static_cast<quint64>(m_parts.size());
        QByteArray end;
        const bool big = count >= 0xffffU || at >= IN_EXTRA || list.size() >= IN_EXTRA;
        if (big) {
            put<quint32>(end, BIG_END);
            put<quint64>(end, 44);
            put<quint16>(end, 3 << 8 | 45);
            put<quint16>(end, 45);
            put<quint32>(end, 0);
            put<quint32>(end, 0);
            put<quint64>(end, count);
            put<quint64>(end, count);
            put<quint64>(end, static_cast<quint64>(list.size()));
            put<quint64>(end, static_cast<quint64>(at));
            put<quint32>(end, BIG_END_AT);
            put<quint32>(end, 0);
            put<quint64>(end, static_cast<quint64>(at + list.size()));
            put<quint32>(end, 1);
        }
        put<quint32>(end, END);
        put<quint32>(end, 0);
        const auto few = static_cast<quint16>(std::min<quint64>(count, 0xffffU));
        put<quint16>(end, few);
        put<quint16>(end, few);
        put<quint32>(end, big ? IN_EXTRA : static_cast<quint32>(list.size()));
        put<quint32>(end, big ? IN_EXTRA : static_cast<quint32>(at));
        put<quint16>(end, 0);
        if (!write(list) || !write(end) || !m_out.flush())
            fail({});
    }

    const QList<Item>& m_items;
    QFile m_out;
    qint64 m_at = 0;
    QString m_lastPath;
    QFile m_last;  // for the thread that writes
    QHash<QByteArray, Entry> m_had;

    QMutex m_lock;
    QWaitCondition m_moved;
    std::vector<Part> m_parts;
    size_t m_next = 0;
    size_t m_written = 0;
    qint64 m_waiting = 0;
    bool m_over = false;

    Made m_made;
    bool m_failed = false;
    QString m_trouble;
};

}  // namespace

std::expected<Made, QString> make(const QList<Item>& items, const QString& out, const QString& last)
{
    return Maker(items, out, last).run();
}

}  // namespace ZipAgain
