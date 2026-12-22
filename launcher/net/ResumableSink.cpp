// SPDX-License-Identifier: GPL-3.0-only
#include "ResumableSink.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>

#include <expected>
#include <utility>

#include "FileSystem.h"
#include "net/Logging.h"

namespace Net {

namespace {

QString say(const char* text)
{
    return QCoreApplication::translate("ResumableSink", text);
}

}  // namespace

ResumableSink::ResumableSink(QString filename) : m_filename(std::move(filename)) {}

QString ResumableSink::partOf(const QString& filename)
{
    return filename + QStringLiteral(".part");
}

void ResumableSink::startOver(const QString& filename)
{
    QFile::remove(partOf(filename));
}

auto ResumableSink::init(QNetworkRequest& request) -> InitResult
{
    m_file.close();
    m_from = 0;
    m_answer = Answer::Ignore;
    if (!FS::ensureFilePathExists(m_filename))
        return std::unexpected(say(QT_TRANSLATE_NOOP("ResumableSink", "Could not create the folder for %1")).arg(m_filename));
    m_file.setFileName(partOf(m_filename));
    if (!m_file.open(QIODevice::ReadWrite))
        return std::unexpected(say(QT_TRANSLATE_NOOP("ResumableSink", "Could not write %1: %2")).arg(m_file.fileName(), m_file.errorString()));
    m_had = m_file.size();

    // A packed answer would count its bytes differently from the file.
    request.setRawHeader("Accept-Encoding", "identity");
    if (m_had > 0) {
        qCDebug(taskNetLogC) << "Going on with" << m_filename << "from byte" << m_had;
        request.setRawHeader("Range", "bytes=" + QByteArray::number(m_had) + "-");
    }
    return InitType::Ok;
}

auto ResumableSink::answerFor(int status, const QByteArray& contentRange, qint64 had) -> Answer
{
    // 0 is an address without HTTP, which always gives the whole file.
    if (status == 0 || status == 200 || status == 203)
        return Answer::Restart;
    if (status == 206) {
        static const QRegularExpression s_range(QStringLiteral("^\\s*bytes\\s+(\\d+)-"));
        const QRegularExpressionMatch match = s_range.match(QString::fromLatin1(contentRange));
        return match.hasMatch() && match.captured(1).toLongLong() == had ? Answer::Append : Answer::Discard;
    }
    if (status == 416)
        return Answer::Discard;
    return Answer::Ignore;
}

auto ResumableSink::begin(QNetworkReply& reply) -> Result<>
{
    const int status = reply.attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    m_answer = answerFor(status, reply.rawHeader("Content-Range"), m_had);
    switch (m_answer) {
        case Answer::Append:
            // The rest only fits right behind what is here. When the file will not go there, writing on would put
            // it in the wrong place: this try ends, what is here goes with it (see abort), and the next one asks
            // for the whole file.
            if (!m_file.seek(m_had)) {
                m_answer = Answer::Discard;
                return std::unexpected(say(QT_TRANSLATE_NOOP("ResumableSink", "Could not write %1: %2")).arg(m_file.fileName(), m_file.errorString()));
            }
            m_from = m_had;
            break;
        case Answer::Restart:
            if (!m_file.resize(0) || !m_file.seek(0))
                return std::unexpected(say(QT_TRANSLATE_NOOP("ResumableSink", "Could not write %1: %2")).arg(m_file.fileName(), m_file.errorString()));
            break;
        case Answer::Discard:
            return std::unexpected(say(QT_TRANSLATE_NOOP("ResumableSink", "The server could not go on with the download")));
        case Answer::Ignore:
            break;
    }
    return {};
}

auto ResumableSink::write(const QByteArray& data) -> Result<>
{
    if (m_answer != Answer::Append && m_answer != Answer::Restart)
        return {};
    if (m_file.write(data) != data.size())
        return std::unexpected(say(QT_TRANSLATE_NOOP("ResumableSink", "Could not write %1: %2")).arg(m_file.fileName(), m_file.errorString()));
    return {};
}

auto ResumableSink::finalize(QNetworkReply& /*reply*/) -> Result<>
{
    if (m_answer != Answer::Append && m_answer != Answer::Restart)
        return std::unexpected(say(QT_TRANSLATE_NOOP("ResumableSink", "The server did not send the file")));
    const bool written = m_file.flush();
    const QString problem = m_file.errorString();
    m_file.close();
    if (!written)
        return std::unexpected(say(QT_TRANSLATE_NOOP("ResumableSink", "Could not write %1: %2")).arg(m_file.fileName(), problem));
    if (QFileInfo::exists(m_filename) && !QFile::remove(m_filename))
        return std::unexpected(say(QT_TRANSLATE_NOOP("ResumableSink", "Could not replace %1")).arg(m_filename));
    if (!m_file.rename(m_filename))
        return std::unexpected(say(QT_TRANSLATE_NOOP("ResumableSink", "Could not write %1: %2")).arg(m_filename, m_file.errorString()));
    return {};
}

void ResumableSink::abort()
{
    m_file.close();
    if (m_answer == Answer::Discard || QFileInfo(partOf(m_filename)).size() == 0)
        startOver(m_filename);
}

bool ResumableSink::hasLocalData()
{
    const QFileInfo info(m_filename);
    return info.exists() && info.size() != 0;
}

}  // namespace Net
