// SPDX-License-Identifier: GPL-3.0-only
#include "RangeSink.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>

#include <expected>
#include <utility>

namespace Net {

RangeSink::RangeSink(std::shared_ptr<File> file, qint64 from, qint64 size, QString path, qint64 to)
    : m_file(std::move(file)), m_from(from), m_size(size), m_to(to), m_out(std::move(path))
{}

bool RangeSink::fits(const QByteArray& contentRange, qint64 from, qint64 size, qint64* whole)
{
    static const QRegularExpression range(QStringLiteral("\\A\\s*bytes\\s+(\\d{1,18})-(\\d{1,18})/(\\d{1,18})\\s*\\z"));
    const QRegularExpressionMatch match = range.match(QString::fromLatin1(contentRange));
    if (!match.hasMatch())
        return false;
    *whole = match.captured(3).toLongLong();
    return match.captured(1).toLongLong() == from && match.captured(2).toLongLong() == from + size - 1 && from + size <= *whole;
}

auto RangeSink::init(QNetworkRequest& request) -> InitResult
{
    m_out.close();
    m_written = 0;
    m_right = false;
    m_secure = m_secure || request.url().scheme() == QLatin1String("https");
    // A packed answer would count its bytes differently from the file.
    request.setRawHeader("Accept-Encoding", "identity");
    // Both ends are named: Modrinth's servers answer "the last so many bytes" with an error.
    request.setRawHeader("Range", "bytes=" + QByteArray::number(m_from) + '-' + QByteArray::number(m_from + m_size - 1));
    if (!m_out.open(QIODevice::ReadWrite) || !m_out.seek(m_to))
        return std::unexpected(m_out.errorString());
    return InitType::Ok;
}

auto RangeSink::begin(QNetworkReply& reply) -> Result<>
{
    const int status = reply.attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    qint64 whole = -1;
    if (status != 206 || !fits(reply.rawHeader("Content-Range"), m_from, m_size, &whole))
        return std::unexpected(QStringLiteral("the server does not give parts of this file (%1)").arg(status));
    // Sent on from an encrypted connection to an open one: anybody on the way could have answered.
    if (m_secure && reply.url().scheme() != QLatin1String("https"))
        return std::unexpected(QStringLiteral("the server sent this on to an open connection"));
    // Without either, nobody could tell that the file was replaced between two questions.
    QByteArray tag = reply.rawHeader("ETag");
    if (tag.isEmpty() || tag.startsWith("W/"))
        tag = reply.rawHeader("Last-Modified");
    if (tag.isEmpty())
        return std::unexpected(QStringLiteral("the server does not say which file this is"));
    if (m_file->size < 0) {
        m_file->size = whole;
        m_file->tag = tag;
    }
    if (m_file->size != whole || m_file->tag != tag)
        return std::unexpected(QStringLiteral("the file changed on the server"));
    m_right = true;
    return {};
}

auto RangeSink::write(const QByteArray& data) -> Result<>
{
    if (!m_right)
        return {};
    m_file->received += data.size();
    m_written += data.size();
    if (m_written > m_size)
        return std::unexpected(QStringLiteral("the server sent more than it was asked for"));
    if (m_out.write(data) != data.size())
        return std::unexpected(m_out.errorString());
    return {};
}

auto RangeSink::finalize(QNetworkReply& /*reply*/) -> Result<>
{
    const bool written = m_out.flush();
    m_out.close();
    if (!m_right || m_written != m_size)
        return std::unexpected(QStringLiteral("the server sent less than it was asked for"));
    return written ? Result<>() : std::unexpected(m_out.errorString());
}

}  // namespace Net
