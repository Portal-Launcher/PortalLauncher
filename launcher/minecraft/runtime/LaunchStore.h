// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  The last few launches of each instance, kept in one small JSON file per
 *  instance, so a UI can say "this launch: 18.2 s, usually 24.6 s".
 *
 *  "Usually" is the median of the earlier complete launches (a launch that
 *  reached the title screen), which one slow outlier cannot move. With fewer
 *  than three of them there is nothing honest to compare against and the
 *  summary says so instead of inventing a baseline.
 */
#pragma once

#include <QDateTime>
#include <QList>
#include <QMap>
#include <QString>

#include "minecraft/runtime/LaunchTimeline.h"

namespace Runtime {

struct LaunchRecord {
    QDateTime when;
    qint64 totalMillis = 0;
    bool complete = false;
    qint64 gateWaitMillis = 0;
    /** phase id -> milliseconds, only phases that were measured */
    QMap<QString, qint64> phases;
    /** free text a UI may show, e.g. "Fabric 26.3, 112 mods" */
    QString label;

    static LaunchRecord fromTimeline(const LaunchTimeline& timeline, const QDateTime& when, const QString& label = QString());
};

struct LaunchSummary {
    enum class Verdict {
        NoHistory,   // fewer than three earlier complete launches
        Incomplete,  // this launch never reached the title screen
        Faster,
        Slower,
        Similar,
    };

    Verdict verdict = Verdict::NoHistory;
    qint64 currentMillis = 0;
    /** Median of the earlier complete launches, 0 without history. */
    qint64 usualMillis = 0;
    int launchesCompared = 0;
    /** Positive when this launch was slower. */
    double changePercent = 0.0;
    /** The phase that moved the most against its own median, empty when none stands out. */
    QString biggestPhaseId;
    QString biggestPhaseLabel;
    qint64 biggestPhaseDeltaMillis = 0;
    /** One or two sentences for a person. */
    QString text;
};

class LaunchStore {
   public:
    static constexpr int DefaultKeep = 10;

    explicit LaunchStore(const QString& dir, int keep = DefaultKeep) : m_dir(dir), m_keep(keep) {}

    /** Appends a launch and drops the oldest beyond the limit. */
    bool record(const QString& instanceId, const LaunchRecord& record, QString* error = nullptr) const;
    /** Oldest first. A damaged file is set aside as .bad and reads as empty. */
    // `mayWrite` is false when there is a file that could not be read now: what is in it would be lost.
    QList<LaunchRecord> recent(const QString& instanceId, bool* mayWrite = nullptr) const;
    void remove(const QString& instanceId) const;

    /** The newest record against the ones before it. */
    LaunchSummary summaryForLatest(const QString& instanceId) const;

    /** `current` against `history` (which must not contain it). */
    static LaunchSummary summarize(const LaunchRecord& current, const QList<LaunchRecord>& history);

    QString filePath(const QString& instanceId) const;

   private:
    QString m_dir;
    int m_keep;
};

}  // namespace Runtime
