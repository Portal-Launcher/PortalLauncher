// SPDX-License-Identifier: GPL-3.0-only
#include "PackPieces.h"

#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QtEndian>

#include <zlib.h>

#include <algorithm>
#include <limits>

#include "FileSystem.h"

namespace PackPieces {

namespace {

constexpr quint32 LOCAL = 0x04034b50U;
constexpr quint32 LISTED = 0x02014b50U;
constexpr quint32 END = 0x06054b50U;
constexpr qsizetype LOCAL_SIZE = 30;
constexpr qsizetype LISTED_SIZE = 46;
constexpr quint16 STORED = 0;
constexpr quint16 DEFLATED = 8;
constexpr quint16 ENCRYPTED = 1U << 0U;
constexpr quint16 SIZES_BEHIND = 1U << 3U;
constexpr quint16 UTF8_NAMES = 1U << 11U;
constexpr quint16 LIST_HIDDEN = 1U << 13U;
// Two stretches closer than this are asked for as one: what lies between costs less than another question.
constexpr qint64 CLOSE = 64 * 1024;
// A connection that breaks loses no more than this.
constexpr qint64 LONGEST = 16 * 1024 * 1024;
constexpr qint64 CHUNK = 256 * 1024;

quint16 two(QByteArrayView bytes, qsizetype at)
{
    return qFromLittleEndian<quint16>(bytes.data() + at);
}
quint32 four(QByteArrayView bytes, qsizetype at)
{
    return qFromLittleEndian<quint32>(bytes.data() + at);
}
void put2(QByteArray* to, quint32 value)
{
    const quint16 little = qToLittleEndian(static_cast<quint16>(value));
    to->append(reinterpret_cast<const char*>(&little), 2);
}
void put4(QByteArray* to, quint32 value)
{
    const quint32 little = qToLittleEndian(value);
    to->append(reinterpret_cast<const char*>(&little), 4);
}

quint32 crcOn(quint32 crc, const QByteArray& bytes)
{
    return static_cast<quint32>(::crc32(crc, reinterpret_cast<const Bytef*>(bytes.constData()), static_cast<uInt>(bytes.size())));
}

// These are for the log: the player gets the whole pack instead and never sees one.
std::unexpected<QString> odd(const Entry& entry, const char* what)
{
    return std::unexpected(QStringLiteral("%1: %2").arg(QString::fromUtf8(entry.name), QLatin1String(what)));
}

bool sameContent(const QString& path, const Entry& entry, const Stopped& stopped)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.size() != entry.size)
        return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    quint32 crc = 0;
    while (!file.atEnd()) {
        if (stopped && stopped())
            return false;
        const QByteArray bytes = file.read(CHUNK);
        if (bytes.isEmpty())
            return false;
        crc = crcOn(crc, bytes);
    }
    return crc == entry.crc;
}

QByteArray head(const Entry& entry, bool stored)
{
    QByteArray out;
    put4(&out, LOCAL);
    put2(&out, 20);
    put2(&out, entry.flags & UTF8_NAMES);
    put2(&out, stored ? STORED : entry.method);
    put4(&out, entry.stamp);
    put4(&out, entry.crc);
    put4(&out, static_cast<quint32>(stored ? entry.size : entry.packed));
    put4(&out, static_cast<quint32>(entry.size));
    put2(&out, static_cast<quint32>(entry.name.size()));
    put2(&out, 0);
    return out + entry.name;
}

QByteArray listed(const Entry& entry, bool stored, qint64 at)
{
    QByteArray out;
    put4(&out, LISTED);
    put2(&out, entry.madeBy);
    put2(&out, 20);
    put2(&out, entry.flags & UTF8_NAMES);
    put2(&out, stored ? STORED : entry.method);
    put4(&out, entry.stamp);
    put4(&out, entry.crc);
    put4(&out, static_cast<quint32>(stored ? entry.size : entry.packed));
    put4(&out, static_cast<quint32>(entry.size));
    put2(&out, static_cast<quint32>(entry.name.size()));
    put2(&out, 0);
    put2(&out, 0);
    put2(&out, 0);
    put2(&out, 0);
    put4(&out, entry.attributes);
    put4(&out, static_cast<quint32>(at));
    return out + entry.name;
}

// Unpacks as it copies, only to see that it is what the list says.
class Unpacked {
   public:
    explicit Unpacked(bool stored) : m_stored(stored)
    {
        m_ok = stored || inflateInit2(&m_stream, -MAX_WBITS) == Z_OK;
        m_open = m_ok && !stored;
    }
    ~Unpacked()
    {
        if (m_open)
            inflateEnd(&m_stream);
    }
    Q_DISABLE_COPY_MOVE(Unpacked)

    void take(const QByteArray& bytes, qint64 most)
    {
        if (m_stored) {
            m_crc = crcOn(m_crc, bytes);
            m_size += bytes.size();
            return;
        }
        m_stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(bytes.constData()));
        m_stream.avail_in = static_cast<uInt>(bytes.size());
        while (m_ok && !m_done && m_size <= most) {
            m_room.resize(CHUNK);
            m_stream.next_out = reinterpret_cast<Bytef*>(m_room.data());
            m_stream.avail_out = static_cast<uInt>(m_room.size());
            const int result = inflate(&m_stream, Z_NO_FLUSH);
            m_room.resize(m_room.size() - static_cast<qsizetype>(m_stream.avail_out));
            m_crc = crcOn(m_crc, m_room);
            m_size += m_room.size();
            m_done = result == Z_STREAM_END;
            if (result == Z_BUF_ERROR || (result == Z_OK && m_stream.avail_in == 0 && m_stream.avail_out != 0))
                break;
            m_ok = result == Z_OK || m_done;
        }
        // Something behind the end of the packed file is not part of it.
        m_ok = m_ok && (!m_done || m_stream.avail_in == 0);
    }
    bool is(const Entry& entry) const { return m_ok && (m_stored || m_done) && m_size == entry.size && m_crc == entry.crc; }

   private:
    bool m_stored;
    bool m_ok = false;
    bool m_open = false;
    bool m_done = false;
    z_stream m_stream{};
    QByteArray m_room;
    quint32 m_crc = 0;
    qint64 m_size = 0;
};

}  // namespace

std::optional<End> findEnd(QByteArrayView tail, qint64 whole)
{
    for (qsizetype at = tail.size() - 22; at >= 0; --at) {
        if (tail.at(at) != 'P' || four(tail, at) != END || at + 22 + two(tail, at + 20) != tail.size())
            continue;
        const quint16 count = two(tail, at + 10);
        End end{ four(tail, at + 16), four(tail, at + 12), count };
        const bool volumes = two(tail, at + 4) != 0 || two(tail, at + 6) != 0 || two(tail, at + 8) != count;
        // All ones: the real numbers are somewhere else, in the big kind.
        const bool big = count == 0xffff || end.at == 0xffffffffLL || end.size == 0xffffffffLL;
        if (volumes || big || end.at + end.size != whole - (tail.size() - at))
            return std::nullopt;
        return end;
    }
    return std::nullopt;
}

std::optional<QList<Entry>> readList(QByteArrayView list, const End& end)
{
    QList<Entry> out;
    QSet<QByteArray> names;
    qsizetype at = 0;
    for (int i = 0; i < end.count; ++i) {
        if (at + LISTED_SIZE > list.size() || four(list, at) != LISTED)
            return std::nullopt;
        Entry entry;
        entry.madeBy = two(list, at + 4);
        entry.flags = two(list, at + 8);
        entry.method = two(list, at + 10);
        entry.stamp = four(list, at + 12);
        entry.crc = four(list, at + 16);
        entry.packed = four(list, at + 20);
        entry.size = four(list, at + 24);
        entry.attributes = four(list, at + 38);
        entry.offset = four(list, at + 42);
        const qsizetype name = two(list, at + 28);
        const qsizetype extra = two(list, at + 30);
        const qsizetype next = at + LISTED_SIZE + name + extra + two(list, at + 32);
        if (next > list.size() || name == 0)
            return std::nullopt;
        entry.name = list.sliced(at + LISTED_SIZE, name).toByteArray();
        // Another name for the same file in there would be lost, so such a zip is left whole.
        for (qsizetype from = at + LISTED_SIZE + name; from + 4 <= at + LISTED_SIZE + name + extra; from += 4 + two(list, from + 2)) {
            if (two(list, from) == 0x7075 || two(list, from) == 0x0001)
                return std::nullopt;
        }
        const bool known = entry.method == DEFLATED || (entry.method == STORED && entry.packed == entry.size);
        if (!known || (entry.flags & (ENCRYPTED | LIST_HIDDEN)) != 0 || names.contains(entry.name))
            return std::nullopt;
        names.insert(entry.name);
        out.append(entry);
        at = next;
    }
    if (at != list.size())
        return std::nullopt;
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.offset < b.offset; });
    for (qsizetype i = 0; i < out.size(); ++i) {
        Entry& entry = out[i];
        entry.room = (i + 1 < out.size() ? out.at(i + 1).offset : end.at) - entry.offset;
        if (entry.room < LOCAL_SIZE + entry.name.size() + entry.packed)
            return std::nullopt;
    }
    return out;
}

QString placeOf(const Entry& entry)
{
    const QString name = QString::fromUtf8(entry.name);
    for (const QLatin1String folder : { QLatin1String("overrides/"), QLatin1String("client-overrides/") }) {
        if (!name.startsWith(folder))
            continue;
        const QString path = name.mid(folder.size());
        // Whether a path may be unpacked is decided where that is done. Here it only must not lead out of the game's folder.
        const QStringList parts = path.split(QLatin1Char('/'));
        if (path.isEmpty() || path.contains(QLatin1Char('\\')) || path.contains(QLatin1Char(':')) || parts.contains(QStringLiteral("..")) || parts.contains(QString()))
            return {};
        return path;
    }
    return {};
}

Plan planFor(const QList<Entry>& entries, const QString& gameFolder, const Stopped& stopped)
{
    Plan plan;
    plan.entries = entries;
    for (int i = 0; i < entries.size(); ++i) {
        const Entry& entry = entries.at(i);
        if (entry.empty())
            continue;
        if (stopped && stopped())
            return plan;
        if (const QString place = placeOf(entry); !place.isEmpty()) {
            const QString path = FS::PathCombine(gameFolder, place);
            // A mod that was switched off is still the same file.
            if (const QString found = sameContent(path, entry, stopped) ? path : sameContent(path + QStringLiteral(".disabled"), entry, stopped) ? path + QStringLiteral(".disabled") : QString();
                !found.isEmpty()) {
                plan.here.insert(i, found);
                continue;
            }
        }
        Span* last = plan.spans.isEmpty() ? nullptr : &plan.spans.last();
        if (last && entry.offset - (last->from + last->size) <= CLOSE)
            last->size = entry.offset + entry.room - last->from;
        else
            plan.spans.append({ entry.offset, entry.room, 0 });
    }
    QList<Span> cut;
    for (const Span& span : std::as_const(plan.spans)) {
        for (qint64 done = 0; done < span.size; done += LONGEST) {
            cut.append({ span.from + done, std::min(LONGEST, span.size - done), plan.fetch });
            plan.fetch += cut.last().size;
        }
    }
    plan.spans = cut;
    return plan;
}

Result<> assemble(const Plan& plan, const QString& parts, const QString& out, const Stopped& stopped)
{
    QFile from(parts);
    QFile to(out);
    if (!plan.spans.isEmpty() && !from.open(QIODevice::ReadOnly))
        return std::unexpected(from.errorString());
    if (!to.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return std::unexpected(to.errorString());

    // Spans that were cut in two lie behind one another in the file of parts as well.
    const auto fetchedAt = [&plan](qint64 offset) {
        const auto after = std::upper_bound(plan.spans.cbegin(), plan.spans.cend(), offset, [](qint64 value, const Span& span) { return value < span.from; });
        return after == plan.spans.cbegin() ? -1 : std::prev(after)->to + offset - std::prev(after)->from;
    };

    QByteArray list;
    for (int i = 0; i < plan.entries.size(); ++i) {
        const Entry& entry = plan.entries.at(i);
        if (stopped && stopped())
            return std::unexpected(QStringLiteral("stopped"));
        const qint64 at = to.pos();
        const bool here = plan.here.contains(i);
        const bool stored = here || entry.empty() || entry.method == STORED;
        list += listed(entry, stored, at);
        if (to.write(head(entry, stored)) < 0)
            return std::unexpected(to.errorString());
        if (entry.empty())
            continue;

        QFile own(plan.here.value(i));
        QFile* source = here ? &own : &from;
        qint64 left = here ? entry.size : entry.packed;
        if (here) {
            if (!own.open(QIODevice::ReadOnly))
                return odd(entry, "could not be read any more");
        } else {
            const qint64 start = fetchedAt(entry.offset);
            if (start < 0 || !from.seek(start))
                return odd(entry, "was not fetched");
            const QByteArray local = from.read(LOCAL_SIZE + entry.name.size());
            if (local.size() != LOCAL_SIZE + entry.name.size() || four(local, 0) != LOCAL || local.sliced(LOCAL_SIZE) != entry.name || two(local, 8) != entry.method ||
                two(local, 26) != entry.name.size())
                return odd(entry, "is not where the list has it");
            const bool behind = (two(local, 6) & SIZES_BEHIND) != 0;
            if (!behind && (four(local, 14) != entry.crc || four(local, 18) != entry.packed || four(local, 22) != entry.size))
                return odd(entry, "is described in two ways");
            const qint64 extra = two(local, 28);
            if (LOCAL_SIZE + entry.name.size() + extra + entry.packed > entry.room || !from.seek(from.pos() + extra))
                return odd(entry, "is longer than its place");
        }
        Unpacked check(stored);
        while (left > 0) {
            if (stopped && stopped())
                return std::unexpected(QStringLiteral("stopped"));
            const QByteArray bytes = source->read(std::min(left, CHUNK));
            if (bytes.isEmpty())
                return odd(entry, "ends too early");
            check.take(bytes, entry.size);
            if (to.write(bytes) != bytes.size())
                return std::unexpected(to.errorString());
            left -= bytes.size();
        }
        if (!check.is(entry))
            return odd(entry, "is not what the list says");
    }

    const qint64 at = to.pos();
    // Files from here go in as they are, unpacked, and that can be more than this kind of zip holds.
    if (at + list.size() >= std::numeric_limits<quint32>::max())
        return std::unexpected(QStringLiteral("too big to put together"));
    put4(&list, END);
    put2(&list, 0);
    put2(&list, 0);
    put2(&list, static_cast<quint32>(plan.entries.size()));
    put2(&list, static_cast<quint32>(plan.entries.size()));
    put4(&list, static_cast<quint32>(list.size() - 12));
    put4(&list, static_cast<quint32>(at));
    put2(&list, 0);
    if (to.write(list) != list.size() || !to.flush())
        return std::unexpected(to.errorString());
    to.close();
    return to.error() == QFileDevice::NoError ? Result<>() : std::unexpected(to.errorString());
}

}  // namespace PackPieces
