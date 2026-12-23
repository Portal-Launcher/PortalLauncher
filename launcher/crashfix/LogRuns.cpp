// SPDX-License-Identifier: GPL-3.0-only
#include "LogRuns.h"

#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

#include "crashfix/RunStage.h"
#include "logs/CrashAnalyzer.h"

namespace LogRuns {

namespace {

constexpr qsizetype kTail = 16 * 1024;
// A line longer than this is a registry somebody printed; its start says enough.
constexpr qsizetype kLongLine = 64 * 1024;

QString spanOf(int seconds)
{
    const int minutes = (seconds + 30) / 60;
    if (minutes < 1)
        return Words::tr("less than a minute");
    if (minutes < 60)
        return Words::tr("%1 min").arg(minutes);
    return minutes % 60 == 0 ? Words::tr("%1 h").arg(minutes / 60) : Words::tr("%1 h %2 min").arg(minutes / 60).arg(minutes % 60);
}

}  // namespace

void Reader::feed(const QByteArray& piece)
{
    m_rest += piece;
    qsizetype at = 0;
    for (qsizetype end = m_rest.indexOf('\n'); end >= 0; end = m_rest.indexOf('\n', at)) {
        take(m_rest.mid(at, end - at));
        at = end + 1;
    }
    m_rest.remove(0, at);
    if (m_rest.size() > kLongLine)
        m_rest.truncate(kLongLine);
}

void Reader::take(const QByteArray& line)
{
    if (const int now = RunStage::clockOf(line); now >= 0) {
        if (m_first < 0)
            m_first = now;
        // Threads write a second or two out of order; half a day back is another day.
        if (m_last - now > 12 * 3600)
            m_midnight = true;
        m_last = now;
    }
    if (line.contains("Stopping!"))
        m_stopping = true;
    m_tail += line.left(2048);
    m_tail += '\n';
    if (m_tail.size() > 2 * kTail)
        m_tail = m_tail.right(kTail);
}

Run Reader::finish(const QString& name, double changed)
{
    if (!m_rest.isEmpty())
        take(m_rest);
    m_rest.clear();
    Run out;
    const bool error = CrashAnalyzer::endsInError(QString::fromUtf8(m_tail));
    out.end = error ? End::Crashed : m_stopping ? End::Fine : End::Unknown;
    if (m_first < 0)
        return out;
    const int seconds = m_last - m_first + (m_midnight ? 24 * 3600 : 0);
    if (seconds < 0)
        return out;
    static const QRegularExpression dated(QStringLiteral("^(\\d{4}-\\d{2}-\\d{2})-\\d+\\.log(\\.gz)?$"));
    if (const auto match = dated.match(name); match.hasMatch()) {
        // The day in the name is one day; a game that went past midnight had two, and nobody says which it is.
        const QDate day = QDate::fromString(match.captured(1), Qt::ISODate);
        if (m_midnight || !day.isValid())
            return out;
        out.start = static_cast<double>(QDateTime(day, QTime(0, 0)).addSecs(m_first).toMSecsSinceEpoch());
        out.seconds = seconds;
        return out;
    }
    // The last line was written when the file was. When the two disagree, somebody copied it or the game has another clock.
    const int clock = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(changed)).time().msecsSinceStartOfDay() / 1000;
    const int apart = std::abs(clock - m_last);
    if (std::min(apart, 24 * 3600 - apart) > 180)
        return out;
    out.start = changed - seconds * 1000.0;
    out.seconds = seconds;
    return out;
}

bool isGameLog(const QString& name)
{
    static const QRegularExpression game(QStringLiteral("^(latest\\.log|\\d{4}-\\d{2}-\\d{2}-\\d+\\.log(\\.gz)?)$"));
    return game.match(name).hasMatch();
}

double timeOfReport(const QString& name, double changed)
{
    static const QRegularExpression stamp(QStringLiteral("^crash-(\\d{4}-\\d{2}-\\d{2})_(\\d{2})\\.(\\d{2})\\.(\\d{2})-"));
    const auto match = stamp.match(name);
    const QDateTime when(QDate::fromString(match.captured(1), Qt::ISODate), QTime(match.captured(2).toInt(), match.captured(3).toInt(), match.captured(4).toInt()));
    return match.hasMatch() && when.isValid() ? static_cast<double>(when.toMSecsSinceEpoch()) : changed;
}

bool within(const Run& run, double when)
{
    // The report is written at the very end, now and then after the last line of the log. A game that stood still said
    // nothing for minutes before it was ended.
    const double after = run.end == End::Fine ? 60000 : 10 * 60000;
    return run.start > 0 && run.seconds >= 0 && when >= run.start - 1000 && when <= run.start + run.seconds * 1000.0 + after;
}

QString whenOf(double when, const QDateTime& now, bool begins)
{
    const QDateTime at = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(when));
    const QString clock = QLocale().toString(at.time(), QLocale::ShortFormat);
    const qint64 days = at.date().daysTo(now.date());
    if (days == 0)
        return (begins ? Words::tr("Today %1") : Words::tr("today %1")).arg(clock);
    if (days == 1)
        return (begins ? Words::tr("Yesterday %1") : Words::tr("yesterday %1")).arg(clock);
    return QLocale().toString(at, QStringLiteral("ddd d MMM")) + QLatin1Char(' ') + clock;
}

QString nameOf(const Run& run, const QDateTime& now)
{
    if (run.start <= 0 || run.seconds < 0)
        return {};
    const QString when = whenOf(run.start, now, true);
    const QString span = spanOf(run.seconds);
    if (run.end == End::Crashed)
        return Words::tr("%1, crashed after %2", "when a game began and how long it ran").arg(when, span);
    if (run.end == End::Fine)
        return Words::tr("%1, %2, fine", "when a game began and how long it ran").arg(when, span);
    return Words::tr("%1, %2", "when a game began and how long it ran").arg(when, span);
}

QString kindOf(const QString& line)
{
    // "[20:14:03] [Render thread/WARN] [net.minecraft.Util/]: " in front, any number of brackets.
    static const QRegularExpression front(QStringLiteral("^(\\s*\\[[^\\]]*\\])+:?\\s*"));
    static const QRegularExpression numbers(QStringLiteral("0x[0-9a-fA-F]+|@[0-9a-fA-F]{5,}|[0-9a-fA-F]{8}-[0-9a-fA-F-]{27}|-?\\d+"));
    QString out = line.left(400);
    out.remove(front);
    out.replace(numbers, QStringLiteral("#"));
    return out.trimmed();
}

QList<int> newKinds(const QStringList& lines, const QList<int>& marked, const QSet<QString>& before)
{
    QList<int> out;
    QSet<QString> said = before;
    for (const int at : marked) {
        if (at < 0 || at >= lines.size())
            continue;
        const QString kind = kindOf(lines.at(at));
        if (kind.isEmpty() || said.contains(kind))
            continue;
        said.insert(kind);
        out.append(at);
    }
    return out;
}

}  // namespace LogRuns
