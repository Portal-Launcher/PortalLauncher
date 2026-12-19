// SPDX-License-Identifier: GPL-3.0-only
#include "PlayHistory.h"

#include <QDate>
#include <QDateTime>
#include <QSet>

#include <algorithm>

namespace Portal::PlayHistory {

namespace {

constexpr qint64 kHourMs = 3600LL * 1000;
// A day counts as played from a minute on.
constexpr qint64 kPlayedMs = 60LL * 1000;
constexpr int kDays = 30;
constexpr int kWeeks = 12;
constexpr int kMonths = 12;
constexpr int kCalendarWeeks = 53;

qint64 midnight(const QDate& day, const QTimeZone& zone)
{
    return day.startOfDay(zone).toMSecsSinceEpoch();
}

// Adds a session to the days it was played on, split at local midnights.
void spread(QHash<qint64, QHash<QString, qint64>>& perDay, const Home::Session& session, const QTimeZone& zone)
{
    const qint64 from = session.start;
    const qint64 to = session.start + session.seconds * 1000;
    QDate day = QDateTime::fromMSecsSinceEpoch(from, zone).date();
    // A session is at most a month long (SessionTracker), so this ends.
    for (int guard = 0; guard < 40; ++guard) {
        const qint64 lo = std::max(from, midnight(day, zone));
        const qint64 hi = std::min(to, midnight(day.addDays(1), zone));
        if (hi > lo)
            perDay[day.toJulianDay()][session.instanceId] += hi - lo;
        if (hi >= to)
            break;
        day = day.addDays(1);
    }
}

// Adds a session to the hours of the week it was played in.
void spreadHours(QVector<qint64>& hours, const Home::Session& session, const QTimeZone& zone)
{
    const qint64 to = session.start + session.seconds * 1000;
    qint64 at = session.start;
    for (int guard = 0; at < to && guard < 24 * 32; ++guard) {
        const QDateTime here = QDateTime::fromMSecsSinceEpoch(at, zone);
        const QDateTime hourStart(here.date(), QTime(here.time().hour(), 0), zone);
        qint64 next = hourStart.addSecs(3600).toMSecsSinceEpoch();
        // A clock that changed under the hour: move on by an hour of real time.
        if (next <= at)
            next = at + kHourMs;
        const qint64 hi = std::min(to, next);
        const int slot = (here.date().dayOfWeek() - 1) * 24 + here.time().hour();
        if (slot >= 0 && slot < hours.size())
            hours[slot] += hi - at;
        at = hi;
    }
}

Bucket bucketOf(const QHash<qint64, QHash<QString, qint64>>& perDay, const QDate& from, const QDate& until, const QTimeZone& zone)
{
    Bucket bucket;
    bucket.start = midnight(from, zone);
    qint64 ms = 0;
    for (QDate day = from; day <= until; day = day.addDays(1)) {
        const auto there = perDay.constFind(day.toJulianDay());
        if (there == perDay.constEnd())
            continue;
        for (auto it = there->constBegin(); it != there->constEnd(); ++it) {
            bucket.by[it.key()] += it.value();
            ms += it.value();
        }
    }
    for (auto it = bucket.by.begin(); it != bucket.by.end(); ++it)
        it.value() = (it.value() + 500) / 1000;
    bucket.seconds = (ms + 500) / 1000;
    return bucket;
}

qint64 msOn(const QHash<qint64, QHash<QString, qint64>>& perDay, qint64 julian)
{
    qint64 ms = 0;
    const auto there = perDay.constFind(julian);
    if (there != perDay.constEnd()) {
        for (auto it = there->constBegin(); it != there->constEnd(); ++it)
            ms += it.value();
    }
    return ms;
}

}  // namespace

Report report(const QList<Home::Session>& sessions, qint64 nowMs, const QTimeZone& zone, const QString& instanceId, Qt::DayOfWeek firstDay,
              const VersionOf& versionOf)
{
    Report r;
    QHash<qint64, QHash<QString, qint64>> perDay;
    QHash<QString, QList<const Home::Session*>> ofInstance;

    for (const Home::Session& session : sessions) {
        if (session.seconds <= 0 || session.start <= 0)
            continue;
        if (!instanceId.isEmpty() && session.instanceId != instanceId)
            continue;
        r.sessions++;
        r.seconds += session.seconds;
        if (session.seconds > r.longest) {
            r.longest = session.seconds;
            r.longestAt = session.start;
        }
        if (r.first == 0 || session.start < r.first)
            r.first = session.start;
        if (session.start >= r.lastStart) {
            r.lastStart = session.start;
            r.lastSeconds = session.seconds;
        }
        r.byInstance[session.instanceId] += session.seconds;
        r.sessionsBy[session.instanceId] += 1;
        r.lastBy[session.instanceId] = std::max(r.lastBy.value(session.instanceId), session.start + session.seconds * 1000);

        QString version = session.mc;
        QString loader = session.loader;
        if ((version.isEmpty() || loader.isEmpty()) && versionOf) {
            const QPair<QString, QString> now = versionOf(session.instanceId);
            if (version.isEmpty())
                version = now.first;
            if (loader.isEmpty())
                loader = now.second;
        }
        if (!version.isEmpty())
            r.byVersion[version] += session.seconds;
        if (!version.isEmpty() || !loader.isEmpty())
            r.byLoader[loader.isEmpty() ? QStringLiteral("vanilla") : loader.toLower()] += session.seconds;

        if (session.ended == QLatin1String("crashed"))
            r.crashes++;
        else if (session.ended == QLatin1String("closed"))
            r.closed++;
        else if (session.ended == QLatin1String("killed"))
            r.killed++;
        ofInstance[session.instanceId].append(&session);

        spread(perDay, session, zone);
        spreadHours(r.hours, session, zone);
    }
    for (qint64& slot : r.hours)
        slot = (slot + 500) / 1000;

    // A crash counts as recovered once a later game of the same instance closed cleanly.
    for (auto it = ofInstance.begin(); it != ofInstance.end(); ++it) {
        QList<const Home::Session*>& list = it.value();
        std::stable_sort(list.begin(), list.end(), [](const Home::Session* a, const Home::Session* b) { return a->start < b->start; });
        bool cleanLater = false;
        for (qsizetype i = list.size() - 1; i >= 0; --i) {
            const QString& ended = list.at(i)->ended;
            if (ended == QLatin1String("crashed")) {
                if (cleanLater)
                    r.recovered++;
                r.crashList.append({ list.at(i)->start, cleanLater });
            }
            if (ended == QLatin1String("closed"))
                cleanLater = true;
        }
    }
    std::sort(r.crashList.begin(), r.crashList.end(), [](const Report::Crash& a, const Report::Crash& b) { return a.at < b.at; });
    if (r.crashList.size() > kCrashesListed)
        r.crashList = r.crashList.mid(r.crashList.size() - kCrashesListed);

    const QDate today = QDateTime::fromMSecsSinceEpoch(nowMs, zone).date();

    for (int i = kDays - 1; i >= 0; --i) {
        const QDate day = today.addDays(-i);
        r.days.append(bucketOf(perDay, day, day, zone));
    }
    r.daysBefore = bucketOf(perDay, today.addDays(-2 * kDays + 1), today.addDays(-kDays), zone).seconds;

    const int back = (today.dayOfWeek() - static_cast<int>(firstDay) + 7) % 7;
    const QDate weekStart = today.addDays(-back);
    for (int i = kWeeks - 1; i >= 0; --i) {
        const QDate from = weekStart.addDays(-7 * i);
        r.weeks.append(bucketOf(perDay, from, std::min(today, from.addDays(6)), zone));
    }
    r.weeksBefore = bucketOf(perDay, weekStart.addDays(-7 * (2 * kWeeks - 1)), weekStart.addDays(-7 * kWeeks + 6), zone).seconds;

    const QDate monthStart(today.year(), today.month(), 1);
    for (int i = kMonths - 1; i >= 0; --i) {
        const QDate from = monthStart.addMonths(-i);
        r.months.append(bucketOf(perDay, from, std::min(today, from.addMonths(1).addDays(-1)), zone));
    }

    const QDate calendarFrom = weekStart.addDays(-7 * (kCalendarWeeks - 1));
    r.calendarStart = midnight(calendarFrom, zone);
    for (QDate day = calendarFrom; day <= today; day = day.addDays(1))
        r.calendar.append((msOn(perDay, day.toJulianDay()) + 500) / 1000);

    // Streaks, by local day.
    QList<qint64> played;
    played.reserve(perDay.size());
    for (auto it = perDay.constBegin(); it != perDay.constEnd(); ++it) {
        if (msOn(perDay, it.key()) >= kPlayedMs)
            played.append(it.key());
    }
    std::sort(played.begin(), played.end());
    r.daysPlayed = static_cast<int>(played.size());
    int run = 0;
    for (qsizetype i = 0; i < played.size(); ++i) {
        run = i > 0 && played.at(i) == played.at(i - 1) + 1 ? run + 1 : 1;
        if (run >= r.bestStreak) {
            r.bestStreak = run;
            r.bestStreakEnd = midnight(QDate::fromJulianDay(played.at(i)), zone);
        }
    }
    const QSet<qint64> playedSet(played.cbegin(), played.cend());
    qint64 day = today.toJulianDay();
    if (!playedSet.contains(day))
        day -= 1;
    while (playedSet.contains(day)) {
        r.streak++;
        day -= 1;
    }
    return r;
}

QHash<QString, QList<qint64>> recentDays(const QList<Home::Session>& sessions, qint64 nowMs, const QTimeZone& zone, int count)
{
    QHash<QString, QList<qint64>> out;
    if (count <= 0)
        return out;
    const QDate today = QDateTime::fromMSecsSinceEpoch(nowMs, zone).date();
    const QDate first = today.addDays(-(count - 1));
    const qint64 from = midnight(first, zone);
    QHash<qint64, QHash<QString, qint64>> perDay;
    for (const Home::Session& session : sessions) {
        if (session.seconds <= 0 || session.start + session.seconds * 1000 <= from)
            continue;
        spread(perDay, session, zone);
    }
    for (auto day = perDay.constBegin(); day != perDay.constEnd(); ++day) {
        const qint64 index = day.key() - first.toJulianDay();
        if (index < 0 || index >= count)
            continue;
        for (auto it = day->constBegin(); it != day->constEnd(); ++it) {
            QList<qint64>& list = out[it.key()];
            if (list.isEmpty())
                list = QList<qint64>(count, 0);
            list[index] += (it.value() + 500) / 1000;
        }
    }
    return out;
}

QStringList leaders(const QList<Bucket>& buckets, int count)
{
    QHash<QString, qint64> total;
    for (const Bucket& bucket : buckets) {
        for (auto it = bucket.by.constBegin(); it != bucket.by.constEnd(); ++it)
            total[it.key()] += it.value();
    }
    QList<QPair<qint64, QString>> order;
    for (auto it = total.constBegin(); it != total.constEnd(); ++it) {
        if (it.value() > 0)
            order.append({ it.value(), it.key() });
    }
    std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    QStringList out;
    for (qsizetype i = 0; i < order.size() && i < count; ++i)
        out.append(order.at(i).second);
    return out;
}

}  // namespace Portal::PlayHistory
