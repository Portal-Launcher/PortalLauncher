// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  The benchmark model: what one measured run looks like, how it is stored,
 *  and how two runs are compared in plain words. Collecting the numbers is the
 *  in-game side's job; this is everything after that.
 *
 *  A run keeps the startup phases, a frame time histogram, the average frame
 *  rate and the 1% low, memory use, a fingerprint of the settings it was run
 *  with and a hash of the mod set. 1% low here means the frame rate of the
 *  slowest 1% of frames taken together (1000 divided by their mean frame
 *  time), the figure most reviews quote.
 *
 *  Comparing never pretends: a difference below the noise threshold is called
 *  the same, runs with different settings are flagged, and runs too short to
 *  trust say so.
 */
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include <optional>

namespace Runtime {

struct FrameHistogram {
    /** Upper edges in milliseconds; the bucket after the last edge holds everything slower. */
    QList<double> edgesMs;
    QList<qint64> counts;

    static QList<double> defaultEdgesMs();
    static FrameHistogram empty();

    bool isValid() const { return !edgesMs.isEmpty() && counts.size() == edgesMs.size() + 1; }
    void add(double frameMs);
    qint64 frames() const;
};

struct FrameStats {
    qint64 frames = 0;
    double durationSeconds = 0.0;
    double averageFps = 0.0;
    double onePercentLowFps = 0.0;
    double p99FrameMs = 0.0;
    double worstFrameMs = 0.0;
};

/** Frame times in milliseconds, in the order they happened. Zero, negative and non-finite values are ignored. */
FrameStats computeFrameStats(const QList<double>& frameTimesMs);

struct MemoryStats {
    qint64 peakHeapMiB = 0;
    qint64 averageHeapMiB = 0;
    qint64 gcPauseMillis = 0;
    int gcCount = 0;
};

struct ModRef {
    QString id;
    QString version;
};

/** Order independent: the same mods in any order give the same hash. */
QString modSetHash(const QList<ModRef>& mods);
/** A hash of the settings that change what a run measures (render distance, resolution, Java arguments ...). */
QString settingsFingerprint(const QMap<QString, QString>& settings);

struct BenchmarkRun {
    QString id;
    QDateTime when;
    /** What the run was, e.g. "Without Portal's mods". Shown in comparisons. */
    QString label;

    qint64 startupMillis = 0;
    QMap<QString, qint64> startupPhases;

    FrameHistogram histogram = FrameHistogram::empty();
    FrameStats frames;
    MemoryStats memory;

    QString settingsFingerprint;
    QString modSetHash;

    /** Fills histogram and frame statistics from raw frame times. */
    void setFrameTimes(const QList<double>& frameTimesMs);

    QJsonObject toJson() const;
    QByteArray toJsonBytes() const;
    static std::optional<BenchmarkRun> fromJson(const QJsonObject& object);
    static std::optional<BenchmarkRun> fromJsonBytes(const QByteArray& bytes);
};

struct CompareOptions {
    /** A change smaller than this many percent counts as the same. Frame rates, startup and memory each have their own. */
    double averageFpsNoisePercent = 3.0;
    double lowsNoisePercent = 6.0;
    double startupNoisePercent = 5.0;
    double memoryNoisePercent = 5.0;
    /** Runs shorter than this many seconds get a caveat. */
    double minTrustedSeconds = 30.0;
};

struct MetricChange {
    enum class Direction { Better, Worse, Same };

    /** "average-fps", "one-percent-low", "startup", "peak-heap" */
    QString metric;
    double before = 0.0;
    double after = 0.0;
    /** (after - before) / before in percent, positive when the number went up */
    double percent = 0.0;
    Direction direction = Direction::Same;
    /** The noise threshold that was applied. */
    double noisePercent = 0.0;
    /** One sentence for a person. */
    QString text;
};

struct Comparison {
    enum class Verdict { Better, Worse, Mixed, Same, NotComparable };

    Verdict verdict = Verdict::NotComparable;
    QList<MetricChange> changes;
    QStringList caveats;
    /** Headline plus one sentence per metric. */
    QString summary;

    const MetricChange* find(const QString& metric) const;
};

Comparison compareRuns(const BenchmarkRun& baseline, const BenchmarkRun& candidate, const CompareOptions& options = CompareOptions());

}  // namespace Runtime
