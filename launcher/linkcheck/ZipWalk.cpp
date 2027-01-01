// SPDX-License-Identifier: GPL-3.0-only
#include "ZipWalk.h"

#include <QtEndian>

#include <zlib.h>

#include <algorithm>

namespace LinkCheck {

namespace {

// Nothing a mod brings as one file is bigger. A number made up to fill the memory is.
constexpr quint32 MOST = 256U * 1024 * 1024;
constexpr int STORED = 0;
constexpr int DEFLATED = 8;

quint16 two(QByteArrayView bytes, qsizetype at)
{
    return qFromLittleEndian<quint16>(bytes.data() + at);
}
quint32 four(QByteArrayView bytes, qsizetype at)
{
    return qFromLittleEndian<quint32>(bytes.data() + at);
}

// The list of what is in a zip is at its end, behind it only a comment.
qsizetype endOf(QByteArrayView zip)
{
    const qsizetype last = zip.size() - 22;
    for (qsizetype at = last; at >= 0 && at >= last - 65535; at--) {
        if (zip.at(at) == 'P' && four(zip, at) == 0x06054b50U)
            return at;
    }
    return -1;
}

}  // namespace

QByteArrayView ZipFile::read(QByteArray* into) const
{
    if (m_how == STORED)
        return m_packed.size() == static_cast<qsizetype>(size) ? m_packed : QByteArrayView();
    if (m_how != DEFLATED || size == 0 || size > MOST)
        return {};
    if (into->size() < static_cast<qsizetype>(size))
        into->resize(static_cast<qsizetype>(size));
    z_stream stream{};
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
        return {};
    // zlib takes its input by a pointer it does not write through.
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(m_packed.data()));
    stream.avail_in = static_cast<uInt>(m_packed.size());
    stream.next_out = reinterpret_cast<Bytef*>(into->data());
    stream.avail_out = size;
    const int result = inflate(&stream, Z_FINISH);
    inflateEnd(&stream);
    if (result != Z_STREAM_END || stream.total_out != size)
        return {};
    return QByteArrayView(into->constData(), static_cast<qsizetype>(size));
}

bool walkZip(QByteArrayView zip, const std::function<bool(const ZipFile&)>& take)
{
    const qsizetype end = endOf(zip);
    if (end < 0)
        return false;
    const int count = two(zip, end + 10);
    qsizetype at = four(zip, end + 16);
    // The bigger kind of zip has its numbers elsewhere. No mod is one.
    if (count == 0xffff || at > end)
        return false;
    for (int i = 0; i < count; i++) {
        if (at + 46 > end || four(zip, at) != 0x02014b50U)
            return false;
        ZipFile file;
        file.m_how = two(zip, at + 10);
        const qsizetype packed = four(zip, at + 20);
        file.size = four(zip, at + 24);
        const qsizetype name = two(zip, at + 28);
        const qsizetype start = four(zip, at + 42);
        if (at + 46 + name > end || start + 30 > zip.size())
            return false;
        file.name = zip.sliced(at + 46, name);
        at += 46 + name + two(zip, at + 30) + two(zip, at + 32);
        // How long the name and the rest are is said twice, and the two can differ.
        const qsizetype data = start + 30 + two(zip, start + 26) + two(zip, start + 28);
        if (data + packed > zip.size())
            return false;
        file.m_packed = zip.sliced(data, packed);
        if (!take(file))
            return true;
    }
    return true;
}

}  // namespace LinkCheck
