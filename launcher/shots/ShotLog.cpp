// SPDX-License-Identifier: GPL-3.0-only
#include "ShotLog.h"

#include <QFile>
#include <QHostAddress>
#include <QRegularExpression>

#include "GZip.h"
#include "logs/GameLogText.h"
#include "portalaccount/PlaySession.h"

namespace Shots {

namespace {

// More than any evening writes. A log a broken mod filled is not read past this.
constexpr qint64 kMost = 64ll * 1024 * 1024;
// A line longer than this says nothing we look for.
constexpr qsizetype kLongestLine = 4096;

}  // namespace

qint64 timeOf(QStringView line)
{
    static const QRegularExpression clock(QStringLiteral("^\\[(?:[^\\]\\s]+ )?(\\d{2}):(\\d{2}):(\\d{2})"));
    const auto match = clock.matchView(line);
    if (!match.hasMatch())
        return -1;
    return (match.capturedView(1).toInt() * 3600ll + match.capturedView(2).toInt() * 60ll + match.capturedView(3).toInt()) * 1000;
}

void LogReader::leave()
{
    m_here = {};
    m_unnamed.clear();
    m_visit.clear();
    m_ownWorld = false;
    m_inside = false;
    m_arrived = false;
}

void LogReader::line(const QString& line)
{
    using Says = PortalAccount::LogLine::Says;
    const PortalAccount::LogLine said = PortalAccount::readLogLine(line);
    if (m_sinceRealms < 1000)
        m_sinceRealms++;
    switch (said.says) {
        case Says::OwnWorld:
            leave();
            m_ownWorld = true;
            m_inside = true;
            return;
        case Says::Connecting:
            leave();
            // A bare number right after Realms spoke: whose it is cannot be told.
            if (m_sinceRealms < 12 && !QHostAddress(said.what).isNull())
                return;
            m_inside = true;
            // A friend's world comes in through this PC, on another port each time: it is no server of its own.
            if (said.what == QLatin1String("127.0.0.1"))
                m_here = { Place::Kind::Friend, {} };
            else
                m_here = { Place::Kind::Server, said.port == 25565 ? said.what.toLower() : QStringLiteral("%1:%2").arg(said.what.toLower()).arg(said.port) };
            return;
        case Says::Realms:
            // Said again and again by the menu as well, so it only counts with an address.
            m_sinceRealms = 0;
            if (!said.what.isEmpty()) {
                leave();
                m_inside = true;
                m_here = { Place::Kind::Realms, {} };
            }
            return;
        default:
            break;
    }

    const qsizetype cut = line.indexOf(QLatin1String("]: "));
    if (cut < 0)
        return;
    const QStringView who = QStringView(line).left(cut);
    const QStringView text = QStringView(line).mid(cut + 3);

    const qsizetype chat = text.startsWith(QLatin1String("[CHAT] ")) ? 0 : text.indexOf(QLatin1String(" [CHAT] "));
    if (chat >= 0 && chat < 60) {
        // "Saved screenshot as 2026-10-02_14.31.52.png", in whatever language the game speaks.
        static const QRegularExpression picture(QStringLiteral("(?<![\\w.-])(\\d{4}-\\d{2}-\\d{2}_\\d{2}\\.\\d{2}\\.\\d{2}(?:_\\d{1,4})?\\.png)(?![\\w-])"));
        const auto match = picture.matchView(text);
        if (!match.hasMatch()) {
            m_arrived = true;
            return;
        }
        // What somebody else says has their name in front of it.
        if (text.mid(chat).contains(QLatin1Char('<')) || !m_inside)
            return;
        const QString file = match.captured(1);
        if (m_ownWorld)
            m_visit.insert(file, timeOf(who));
        if (m_ownWorld && m_here.kind == Place::Kind::None)
            m_unnamed.append(file);
        else if (m_ownWorld || m_arrived)
            m_found.insert(file, m_here);
        return;
    }

    if (m_ownWorld && who.contains(QLatin1String("Server thread"))) {
        // "Saving chunks for level 'ServerLevel[Home]'/minecraft:overworld", and before 1.16 "... level 'Home'/overworld".
        static const QRegularExpression saving(QStringLiteral("^Saving chunks for level '(?:ServerLevel\\[(.*)\\]|(.*))'/"));
        const auto match = saving.matchView(text);
        if (match.hasMatch()) {
            const QString name = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
            if (!name.isEmpty()) {
                m_here = { Place::Kind::World, name };
                for (const QString& file : std::as_const(m_unnamed))
                    m_found.insert(file, m_here);
                m_unnamed.clear();
                // Said with every save, so the last one before leaving is what stays. Past midnight the clock starts again.
                constexpr qint64 day = 24 * 3600'000ll;
                const qint64 now = timeOf(who);
                for (auto it = m_visit.cbegin(); it != m_visit.cend(); ++it) {
                    if (const auto found = m_found.find(it.key()); found != m_found.end() && now >= 0 && it.value() >= 0)
                        found->stayed = (now - it.value() + day) % day;
                }
            }
            return;
        }
        if (text.startsWith(QLatin1String("Stopping server")) || text.startsWith(QLatin1String("Stopping singleplayer server"))) {
            m_inside = false;
            return;
        }
    }
    if (!m_ownWorld && (text.startsWith(QLatin1String("Client disconnected with reason")) || text.startsWith(QLatin1String("Couldn't connect to server")) ||
                        text.startsWith(QLatin1String("Disconnecting from server"))))
        leave();
}

QHash<QString, Place> LogReader::finish()
{
    leave();
    return std::exchange(m_found, {});
}

bool eachLine(const QString& path, const std::function<void(const QString& line)>& each)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QByteArray rest;
    qint64 seen = 0;
    bool skipping = false;
    const auto take = [&](const QByteArray& piece) {
        seen += piece.size();
        rest += piece;
        qsizetype from = 0;
        for (qsizetype end; (end = rest.indexOf('\n', from)) >= 0; from = end + 1) {
            if (!skipping && end - from <= kLongestLine)
                each(gameLogText(QByteArrayView(rest.constData() + from, end - from)).trimmed());
            skipping = false;
        }
        rest.remove(0, from);
        // A line without an end is not collected without an end.
        if (rest.size() > kLongestLine) {
            rest.clear();
            skipping = true;
        }
        return seen < kMost;
    };
    if (path.endsWith(QLatin1String(".gz"), Qt::CaseInsensitive)) {
        const QString error = GZip::readGzFileByBlocks(&file, take);
        // One that was cut off still says what it says up to there.
        if (!error.isEmpty() && seen == 0)
            return false;
    } else {
        while (!file.atEnd()) {
            const QByteArray piece = file.read(1024 * 1024);
            if (piece.isEmpty() || !take(piece))
                break;
        }
    }
    if (!skipping && !rest.isEmpty())
        each(gameLogText(rest).trimmed());
    return true;
}

QHash<QString, Place> readLog(const QString& path, bool* ok)
{
    LogReader reader;
    const bool read = eachLine(path, [&reader](const QString& line) { reader.line(line); });
    if (ok)
        *ok = read;
    return reader.finish();
}

}  // namespace Shots
