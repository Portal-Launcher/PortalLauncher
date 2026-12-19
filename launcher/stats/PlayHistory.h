// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QPair>
#include <QString>
#include <QTimeZone>
#include <QVector>

#include <functional>

#include "home/HomeSessions.h"

// The play history Portal keeps on this PC (every session of every instance, see Home::SessionLog) turned into what
// the statistics views draw: time by day, week and month, the hours of the week played, streaks, how sessions ended.
// Plain Qt, no files and no window, so all of it can be tested.
namespace Portal::PlayHistory {

// A stretch of time and what was played in it.
struct Bucket {
    qint64 start = 0;  // local midnight it begins on, ms since 1970
    qint64 seconds = 0;
    QHash<QString, qint64> by;  // seconds by instance
};

struct Report {
    int sessions = 0;
    qint64 seconds = 0;  // every session in the history added up
    qint64 longest = 0;
    qint64 longestAt = 0;
    qint64 first = 0;  // when the first session began; 0 without one
    qint64 lastStart = 0;
    qint64 lastSeconds = 0;

    QList<Bucket> days;    // the last 30 days, oldest first; the last is today
    qint64 daysBefore = 0;  // the 30 days before those
    QList<Bucket> weeks;   // the last 12 weeks, from the locale's first day of the week; the last is this one
    qint64 weeksBefore = 0;  // the 12 weeks before those
    QList<Bucket> months;  // the last 12 calendar months; the last is this one
    // One number a day, seconds, from the first day of the week 52 weeks ago to today.
    qint64 calendarStart = 0;
    QList<qint64> calendar;
    // Seconds by hour of the week: (day of the week, Monday 0) * 24 + the hour, local time.
    QVector<qint64> hours = QVector<qint64>(7 * 24, 0);

    int daysPlayed = 0;
    // Days in a row with play, up to today; a day not played yet today does not break it.
    int streak = 0;
    int bestStreak = 0;
    qint64 bestStreakEnd = 0;  // local midnight of its last day

    // How the sessions that say so ended.
    int crashes = 0;
    // Crashes after which the same instance later closed cleanly.
    int recovered = 0;
    int closed = 0;
    int killed = 0;
    // When each crash was, oldest first (the last kCrashesListed), and whether a later clean game followed it.
    struct Crash {
        qint64 at = 0;
        bool recovered = false;
    };
    QList<Crash> crashList;

    QHash<QString, qint64> byInstance;
    QHash<QString, int> sessionsBy;
    QHash<QString, qint64> lastBy;
    // Seconds by Minecraft version and by loader ("vanilla" for none), as each session was played.
    QHash<QString, qint64> byVersion;
    QHash<QString, qint64> byLoader;
};

constexpr int kCrashesListed = 200;

// The version and loader of an instance now, for sessions written down before Portal noted them per session.
using VersionOf = std::function<QPair<QString, QString>(const QString& instanceId)>;

// The history of one instance (`instanceId`), or of all of them (empty), at `nowMs` in `zone`. A session that crosses
// midnight is split between the two days, and one that crosses the hour between the two hours.
Report report(const QList<Home::Session>& sessions, qint64 nowMs, const QTimeZone& zone, const QString& instanceId = {},
              Qt::DayOfWeek firstDay = Qt::Monday, const VersionOf& versionOf = nullptr);

// Seconds played each of the last `count` days for every instance, oldest first, today last: the small charts on
// cards and rows. Built in one pass over the history.
QHash<QString, QList<qint64>> recentDays(const QList<Home::Session>& sessions, qint64 nowMs, const QTimeZone& zone, int count);

// The instances with the most time in `buckets`, most first, at most `count`.
QStringList leaders(const QList<Bucket>& buckets, int count);

}  // namespace Portal::PlayHistory
