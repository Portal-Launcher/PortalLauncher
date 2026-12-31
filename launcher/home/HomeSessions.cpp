// SPDX-License-Identifier: GPL-3.0-only
#include "HomeSessions.h"

#include <QDateTime>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <utility>

namespace Portal::Home {

namespace {

constexpr int formatVersion = 1;
constexpr qint64 dayMs = 86400000;

QJsonObject toJson(const Session& session)
{
    QJsonObject entry{ { "id", session.instanceId },
                       { "start", static_cast<double>(session.start) },
                       { "seconds", static_cast<double>(session.seconds) } };
    // Only what is known. An older launcher reads the same file and passes these over.
    if (!session.ended.isEmpty())
        entry.insert("ended", session.ended);
    if (!session.mc.isEmpty())
        entry.insert("mc", session.mc);
    if (!session.loader.isEmpty())
        entry.insert("loader", session.loader);
    return entry;
}

std::optional<Session> sessionOf(const QJsonObject& object)
{
    const QString id = object.value("id").toString();
    if (id.isEmpty() || !object.value("start").isDouble() || !object.value("seconds").isDouble())
        return std::nullopt;
    Session session{ id, object.value("start").toInteger(), object.value("seconds").toInteger() };
    session.ended = object.value("ended").toString();
    session.mc = object.value("mc").toString();
    session.loader = object.value("loader").toString();
    if (session.start <= 0 || session.seconds <= 0)
        return std::nullopt;
    return session;
}

// The list a file holds under `key`. Nothing when it is damaged, or from a newer launcher: that is left alone rather
// than read wrongly.
std::optional<QJsonArray> listOf(const QByteArray& data, const QString& key)
{
    QJsonParseError error;
    const QJsonObject root = QJsonDocument::fromJson(data, &error).object();
    if (error.error != QJsonParseError::NoError || !root.value(key).isArray() ||
        root.value("formatVersion").toInt(formatVersion) > formatVersion)
        return std::nullopt;
    return root.value(key).toArray();
}

// A session cannot end in the future. A minute is left for a clock that is being set right.
bool overBy(const Session& session, qint64 nowMs)
{
    return session.seconds <= (nowMs + 60000 - session.start) / 1000;
}

bool sameSession(const Session& a, const Session& b)
{
    return a.start == b.start && a.instanceId == b.instanceId;
}

}  // namespace

SessionLog::SessionLog(const QString& path) : m_file(path) {}

bool SessionLog::load()
{
    m_sessions.clear();
    m_aside.clear();
    m_file = KeptFile(m_file.path());
    const std::optional<QByteArray> data = m_file.read();
    if (!data)
        return !blocked();
    if (take(*data))
        return true;
    m_file.damaged();
    return false;
}

bool SessionLog::tryAgain()
{
    return m_file.tryAgain([this](const QByteArray& data) { return take(data); });
}

bool SessionLog::take(const QByteArray& data)
{
    const std::optional<QJsonArray> list = listOf(data, QStringLiteral("sessions"));
    if (!list)
        return false;
    const QList<Session> newer = std::exchange(m_sessions, {});
    m_sessions.reserve(list->size() + newer.size());
    for (const QJsonValue& value : *list) {
        if (const std::optional<Session> session = sessionOf(value.toObject()))
            m_sessions.append(*session);
    }
    const qsizetype read = m_sessions.size();
    for (const Session& session : newer) {
        const auto end = m_sessions.cbegin() + read;
        if (std::none_of(m_sessions.cbegin(), end, [&session](const Session& one) { return sameSession(one, session); }))
            m_sessions.append(session);
    }
    std::stable_sort(m_sessions.begin(), m_sessions.end(), [](const Session& a, const Session& b) { return a.start < b.start; });
    // A repeated or overlapping record for the same running game earns no extra time.
    const QList<Session> all = std::exchange(m_sessions, {});
    m_sessions.reserve(all.size());
    m_aside.clear();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QHash<QString, qint64> ends;
    QSet<std::pair<qint64, QString>> seen;
    for (const Session& session : all) {
        // The same one twice is once.
        if (seen.contains({ session.start, session.instanceId }))
            continue;
        seen.insert({ session.start, session.instanceId });
        qint64& end = ends[session.instanceId];
        if (overBy(session, now) && session.start >= end - 500) {
            end = session.start + session.seconds * 1000;
            m_sessions.append(session);
        } else {
            m_aside.append(session);
        }
    }
    return true;
}

QList<Session> SessionLog::pruned(const QList<Session>& sessions, qint64 nowMs)
{
    const qint64 cutoff = nowMs - static_cast<qint64>(keptDays) * dayMs;
    QList<Session> out;
    out.reserve(sessions.size());
    for (const Session& session : sessions) {
        if (session.start + session.seconds * 1000 >= cutoff)
            out.append(session);
    }
    return out;
}

bool SessionLog::contains(const Session& session) const
{
    const auto same = [&session](const Session& one) { return sameSession(one, session); };
    return std::any_of(m_sessions.cbegin(), m_sessions.cend(), same) || std::any_of(m_aside.cbegin(), m_aside.cend(), same);
}

bool SessionLog::append(const Session& session, qint64 nowMs)
{
    if (!contains(session))
        (overBy(session, nowMs) ? m_sessions : m_aside).append(session);
    return save(nowMs);
}

bool SessionLog::save(qint64 nowMs)
{
    // Not before it is known what the file holds.
    if (!m_file.ready([this](const QByteArray& data) { return take(data); }))
        return false;

    if (m_sessions.size() >= sureOfTheDate) {
        QList<qint64> ends;
        ends.reserve(m_sessions.size());
        for (const Session& session : std::as_const(m_sessions))
            ends.append(session.start + session.seconds * 1000);
        std::nth_element(ends.begin(), ends.begin() + (sureOfTheDate - 1), ends.end(), std::greater<>());
        const qint64 today = std::min(nowMs, ends.at(sureOfTheDate - 1));
        m_sessions = pruned(m_sessions, today);
        m_aside = pruned(m_aside, today);
    }

    QJsonArray list;
    for (const Session& session : std::as_const(m_sessions))
        list.append(toJson(session));
    for (const Session& session : std::as_const(m_aside))
        list.append(toJson(session));
    const QJsonObject root{ { "formatVersion", formatVersion }, { "sessions", list } };
    const QString why = m_file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (!why.isEmpty())
        qWarning().noquote() << "The play history could not be written to" << m_file.path() << ":" << why;
    return why.isEmpty();
}

QByteArray marksOf(const QList<Stretch>& stretches)
{
    QJsonArray list;
    for (const Stretch& stretch : stretches) {
        QJsonObject entry = toJson(stretch.session);
        if (stretch.before > 0)
            entry.insert("before", static_cast<double>(stretch.before));
        if (stretch.counted)
            entry.insert("counted", true);
        list.append(entry);
    }
    return QJsonDocument(QJsonObject{ { "formatVersion", formatVersion }, { "open", list } }).toJson(QJsonDocument::Compact);
}

std::optional<QList<Stretch>> stretchesOf(const QByteArray& marks)
{
    const std::optional<QJsonArray> list = listOf(marks, QStringLiteral("open"));
    if (!list)
        return std::nullopt;
    QList<Stretch> out;
    for (const QJsonValue& value : *list) {
        const QJsonObject object = value.toObject();
        if (const std::optional<Session> session = sessionOf(object))
            out.append(Stretch{ *session, std::max<qint64>(0, static_cast<qint64>(object.value("before").toDouble())), object.value("counted").toBool() });
    }
    return out;
}

void SessionTracker::started(const QString& instanceId, const Moment& now, const QString& mc, const QString& loader)
{
    // A second start without an end in between means the first end was missed;
    // the new start is the one that counts.
    Open open;
    open.stretch.session = Session{ instanceId, now.wall, 0, QString(), mc, loader };
    open.last = now;
    m_open.insert(instanceId, open);
}

bool SessionTracker::count(Open& open, const Moment& now)
{
    const qint64 steady = now.steady - open.last.steady;
    const qint64 wall = now.wall - open.last.wall;
    if (steady < 0 || steady > longestGapMs || std::abs(wall - steady) > longestGapMs)
        return false;
    open.playedMs += steady;
    open.stretch.session.seconds = (open.playedMs + 500) / 1000;
    open.last = now;
    return true;
}

std::optional<Stretch> SessionTracker::closed(const Open& open)
{
    if (open.stretch.session.seconds < 1)
        return std::nullopt;
    return open.stretch;
}

std::optional<Stretch> SessionTracker::looked(const QString& instanceId, const Moment& now)
{
    const auto it = m_open.find(instanceId);
    if (it == m_open.end() || count(it.value(), now))
        return std::nullopt;
    const Open over = it.value();
    started(instanceId, now, over.stretch.session.mc, over.stretch.session.loader);
    m_open[instanceId].stretch.before = over.stretch.before + over.stretch.session.seconds;
    return closed(over);
}

std::optional<Stretch> SessionTracker::ended(const QString& instanceId, const Moment& now)
{
    const auto it = m_open.find(instanceId);
    if (it == m_open.end())
        return std::nullopt;
    Open open = it.value();
    m_open.erase(it);
    // Gone by the time the PC woke up: it ends with the last look.
    count(open, now);
    return closed(open);
}

std::optional<Stretch> SessionTracker::at(const QString& instanceId) const
{
    const auto it = m_open.constFind(instanceId);
    if (it == m_open.constEnd())
        return std::nullopt;
    return it->stretch;
}

Week summarize(const QList<Session>& sessions, qint64 nowMs, const QTimeZone& zone, const std::function<bool(const QString&)>& wanted)
{
    constexpr int span = 14;
    constexpr int half = span / 2;

    // Local midnights from thirteen days ago to the end of today.
    const QDate today = QDateTime::fromMSecsSinceEpoch(nowMs, zone).date();
    qint64 edge[span + 1];
    for (int i = 0; i <= span; i++)
        edge[i] = today.addDays(i - (span - 1)).startOfDay(zone).toMSecsSinceEpoch();

    QHash<QString, qint64> spent[span];
    for (const Session& session : sessions) {
        if (session.seconds <= 0)
            continue;
        const qint64 from = session.start;
        const qint64 to = session.start + session.seconds * 1000;
        if (to <= edge[0] || from >= edge[span])
            continue;
        for (int i = 0; i < span; i++) {
            const qint64 lo = std::max(from, edge[i]);
            const qint64 hi = std::min(to, edge[i + 1]);
            if (hi > lo)
                spent[i][session.instanceId] += hi - lo;
        }
    }

    Week week;
    QHash<QString, qint64> tally;
    for (int i = 0; i < span; i++) {
        Day day;
        day.day = edge[i];
        for (auto it = spent[i].cbegin(); it != spent[i].cend(); ++it) {
            const qint64 seconds = (it.value() + 500) / 1000;
            if (seconds <= 0)
                continue;
            day.played.append({ it.key(), seconds });
            day.seconds += seconds;
        }
        std::sort(day.played.begin(), day.played.end(), [](const Played& a, const Played& b) {
            return a.seconds != b.seconds ? a.seconds > b.seconds : a.instanceId < b.instanceId;
        });
        if (!day.played.isEmpty())
            day.top = day.played.first().instanceId;

        if (i < half) {
            week.previous += day.seconds;
        } else {
            week.total += day.seconds;
            for (const Played& p : std::as_const(day.played))
                tally[p.instanceId] += p.seconds;
            week.days.append(day);
        }
    }

    for (auto it = tally.cbegin(); it != tally.cend(); ++it) {
        if (wanted && !wanted(it.key()))
            continue;
        if (it.value() > week.topSeconds || (it.value() == week.topSeconds && it.key() < week.topId)) {
            week.topId = it.key();
            week.topSeconds = it.value();
        }
    }
    return week;
}

std::optional<Visit> lastVisit(const QList<Session>& sessions, const QString& instanceId)
{
    QList<Session> own;
    for (const Session& session : sessions) {
        if (session.instanceId == instanceId && session.seconds > 0)
            own.append(session);
    }
    if (own.isEmpty())
        return std::nullopt;
    std::sort(own.begin(), own.end(), [](const Session& a, const Session& b) { return a.start > b.start; });
    Visit visit{ own.first().start, own.first().start + own.first().seconds * 1000, own.first().seconds };
    for (qsizetype i = 1; i < own.size(); i++) {
        const Session& before = own.at(i);
        if (visit.start - (before.start + before.seconds * 1000) > sameVisitMs)
            break;
        visit.start = before.start;
        visit.seconds += before.seconds;
    }
    return visit;
}

}  // namespace Portal::Home
