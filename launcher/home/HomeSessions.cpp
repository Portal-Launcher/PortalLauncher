// SPDX-License-Identifier: GPL-3.0-only
#include "HomeSessions.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>

namespace Portal::Home {

namespace {

constexpr int formatVersion = 1;
constexpr qint64 dayMs = 86400000;
// A game left open for longer than this is a clock that jumped, not play.
constexpr qint64 longestSession = 30 * 86400;

}  // namespace

SessionLog::SessionLog(const QString& path) : m_path(path) {}

bool SessionLog::load()
{
    m_sessions.clear();
    m_setAside.clear();
    m_blocked = false;

    QFile file(m_path);
    if (!file.exists())
        return true;

    bool readable = file.open(QIODevice::ReadOnly);
    QJsonObject root;
    if (readable) {
        QJsonParseError error;
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
        // A file from a newer launcher is left alone rather than read wrongly.
        readable = error.error == QJsonParseError::NoError && doc.isObject() && doc.object().value("sessions").isArray() &&
                   doc.object().value("formatVersion").toInt(formatVersion) <= formatVersion;
        root = doc.object();
    }
    if (!readable) {
        file.close();
        const QString bad = m_path + QStringLiteral(".bad");
        QFile::remove(bad);
        if (QFile::rename(m_path, bad) || QFile::copy(m_path, bad))
            m_setAside = bad;
        else
            m_blocked = true;
        return false;
    }

    const QJsonArray list = root.value("sessions").toArray();
    m_sessions.reserve(list.size());
    for (const QJsonValue& value : list) {
        const QJsonObject object = value.toObject();
        const QString id = object.value("id").toString();
        if (id.isEmpty() || !object.value("start").isDouble() || !object.value("seconds").isDouble())
            continue;
        Session session{ id, static_cast<qint64>(object.value("start").toDouble()), static_cast<qint64>(object.value("seconds").toDouble()) };
        session.ended = object.value("ended").toString();
        session.mc = object.value("mc").toString();
        session.loader = object.value("loader").toString();
        if (session.start > 0 && session.seconds > 0)
            m_sessions.append(session);
    }
    std::stable_sort(m_sessions.begin(), m_sessions.end(), [](const Session& a, const Session& b) { return a.start < b.start; });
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

bool SessionLog::append(const Session& session, qint64 nowMs)
{
    m_sessions.append(session);
    m_sessions = pruned(m_sessions, nowMs);
    return save();
}

bool SessionLog::save()
{
    // A damaged file that could not even be copied aside is not written over.
    if (m_blocked)
        return false;

    QJsonArray list;
    for (const Session& session : std::as_const(m_sessions)) {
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
        list.append(entry);
    }
    const QJsonObject root{ { "formatVersion", formatVersion }, { "sessions", list } };

    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    return file.commit();
}

void SessionTracker::started(const QString& instanceId, qint64 nowMs)
{
    // A second start without an end in between means the first end was missed;
    // the new start is the one that counts.
    m_started.insert(instanceId, nowMs);
}

std::optional<Session> SessionTracker::ended(const QString& instanceId, qint64 nowMs)
{
    const auto it = m_started.find(instanceId);
    if (it == m_started.end())
        return std::nullopt;
    const qint64 start = it.value();
    m_started.erase(it);

    const qint64 length = nowMs - start;
    if (length < 0)
        return std::nullopt;
    const qint64 seconds = (length + 500) / 1000;
    if (seconds < 1 || seconds > longestSession)
        return std::nullopt;
    return Session{ instanceId, start, seconds };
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

}  // namespace Portal::Home
