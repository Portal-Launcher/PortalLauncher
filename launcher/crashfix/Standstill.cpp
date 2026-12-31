// SPDX-License-Identifier: GPL-3.0-only
#include "Standstill.h"

#include <algorithm>

namespace Standstill {

namespace {

constexpr qint64 kPlayingMs = 60 * 1000;
constexpr qint64 kLoadingMs = 3 * 60 * 1000;
// Still this soon after a world was joined, it is taken for loading.
constexpr qint64 kSettleMs = 60 * 1000;
// The helper itself was not heard for this long: the PC slept, or Java stood still as a whole. The time in between is not
// counted, as nobody saw it.
constexpr qint64 kGapMs = 5000;

// The "at ..." lines of the first of these threads that is there.
QStringList framesOf(const QStringList& threads, const QStringList& names)
{
    for (const QString& name : names) {
        const QString head = QLatin1Char('"') + name + QLatin1Char('"');
        const auto start = std::find_if(threads.cbegin(), threads.cend(), [&head](const QString& line) { return line.trimmed().startsWith(head); });
        if (start == threads.cend())
            continue;
        QStringList out;
        for (auto it = start + 1; it != threads.cend(); ++it) {
            const QString line = it->trimmed();
            // The next thread, or the empty line in front of it.
            if (line.isEmpty() || line.startsWith(QLatin1Char('"')))
                break;
            if (line.startsWith(QLatin1String("at ")))
                out.append(QLatin1Char('\t') + line);
        }
        if (!out.isEmpty())
            return out;
    }
    return {};
}

QString asError(const QStringList& frames)
{
    return QStringLiteral("Description: The picture stood still\n\njava.lang.Error: Not answering\n") + frames.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

}  // namespace

void Meter::feed(const QByteArray& piece)
{
    m_rest += piece;
    qsizetype at = 0;
    for (qsizetype end = m_rest.indexOf('\n'); end >= 0; end = m_rest.indexOf('\n', at)) {
        const QList<QByteArray> words = m_rest.mid(at, end - at).simplified().split(' ');
        at = end + 1;
        if (words.size() == 4 && words[0] == "#" && words[1] == "portal-frames") {
            m_world = m_from = m_last = -1;
        } else if (words.size() == 3 && words[0] == "#" && words[1] == "world") {
            m_world = words[2].toLongLong();
        } else if (words.size() == 5 && !words[0].startsWith('#')) {
            bool ok = false;
            const qint64 now = words[0].toLongLong(&ok);
            if (!ok || now < 0)
                continue;
            if (words[1].toLongLong() > 0)
                m_from = -1;
            else if (m_from < 0 || now - m_last > kGapMs)
                m_from = m_last >= 0 && now - m_last <= kGapMs ? m_last : now;
            m_last = now;
        }
    }
    m_rest.remove(0, at);
}

int Meter::still() const
{
    return m_from < 0 ? 0 : static_cast<int>((m_last - m_from) / 1000);
}

bool Meter::stuck() const
{
    if (m_world < 0 || m_from < 0)
        return false;
    return m_last - m_from >= (m_from < m_world + kSettleMs ? kLoadingMs : kPlayingMs);
}

Place placeIn(const QStringList& threads, const CrashTrace::Owners& owners)
{
    Place out;
    // Older versions draw on the "Client thread".
    out.frames = framesOf(threads, { QStringLiteral("Render thread"), QStringLiteral("Client thread") });
    if (out.frames.isEmpty())
        return out;
    out.known = true;
    for (qsizetype i = 0; i < std::min<qsizetype>(3, out.frames.size()); i++) {
        if (out.frames.at(i).contains(QLatin1String("SwapBuffers("), Qt::CaseInsensitive))
            out.onScreen = true;
    }
    CrashTrace::Place where = CrashTrace::placeOf(CrashTrace::crashIn(asError(out.frames)), owners);
    if (where.file.isEmpty()) {
        // The picture often only waits for the world, which has a thread of its own.
        const QStringList world = framesOf(threads, { QStringLiteral("Server thread") });
        const CrashTrace::Place there = world.isEmpty() ? CrashTrace::Place() : CrashTrace::placeOf(CrashTrace::crashIn(asError(world)), owners);
        if (!there.file.isEmpty()) {
            where = there;
            out.frames = world;
        }
    }
    if (!where.file.isEmpty()) {
        out.mod = where.mod;
        out.file = where.file;
    }
    return out;
}

QString reportOf(const Place& place, int seconds, const QStringList& threads, const QDateTime& now)
{
    QString out = QLatin1String(kHead) + QStringLiteral("\n\nTime: ") + now.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) + QStringLiteral("\nWithout a picture for: ") + QString::number(seconds) + QStringLiteral(" s\n");
    out += asError(place.frames);
    if (!threads.isEmpty())
        out += QStringLiteral("\n-- All threads --\n") + threads.join(QLatin1Char('\n')) + QLatin1Char('\n');
    return out;
}

}  // namespace Standstill
