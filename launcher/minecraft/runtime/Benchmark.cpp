// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/Benchmark.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <cmath>

#include "minecraft/runtime/LaunchTimeline.h"
#include "minecraft/runtime/RuntimeTypes.h"

namespace Runtime {

namespace {

constexpr int FormatVersion = 1;

QString percentText(double percent)
{
    const double magnitude = std::abs(percent);
    if (magnitude >= 10.0)
        return QString::number(static_cast<int>(std::lround(magnitude)));
    QString text = QString::number(magnitude, 'f', 1);
    if (text.endsWith(QLatin1String(".0")))
        text.chop(2);
    return text;
}

QString fpsText(double fps)
{
    return QString::number(static_cast<int>(std::lround(fps)));
}

QString sha1Hex(const QString& text)
{
    return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha1).toHex());
}

}  // namespace

QList<double> FrameHistogram::defaultEdgesMs()
{
    // 60, 30 and 20 fps sit on edges (16.7, 33.3, 50); the small steps below 16.7 tell fast machines apart
    return { 2, 4, 6, 8, 10, 12, 14, 16.7, 20, 25, 33.3, 50, 66.7, 100, 150, 250, 500 };
}

FrameHistogram FrameHistogram::empty()
{
    FrameHistogram histogram;
    histogram.edgesMs = defaultEdgesMs();
    histogram.counts = QList<qint64>(histogram.edgesMs.size() + 1, 0);
    return histogram;
}

void FrameHistogram::add(double frameMs)
{
    if (!isValid() || !std::isfinite(frameMs) || frameMs <= 0.0)
        return;
    // a frame belongs to the first bucket whose edge is above it
    const auto it = std::upper_bound(edgesMs.cbegin(), edgesMs.cend(), frameMs);
    ++counts[static_cast<qsizetype>(it - edgesMs.cbegin())];
}

qint64 FrameHistogram::frames() const
{
    qint64 total = 0;
    for (qint64 count : counts)
        total += count;
    return total;
}

FrameStats computeFrameStats(const QList<double>& frameTimesMs)
{
    QList<double> times;
    times.reserve(frameTimesMs.size());
    for (double ms : frameTimesMs) {
        if (std::isfinite(ms) && ms > 0.0)
            times.append(ms);
    }
    FrameStats stats;
    if (times.isEmpty())
        return stats;

    double total = 0.0;
    for (double ms : times)
        total += ms;
    stats.frames = times.size();
    stats.durationSeconds = total / 1000.0;
    stats.averageFps = static_cast<double>(times.size()) / (total / 1000.0);

    std::sort(times.begin(), times.end());
    stats.worstFrameMs = times.last();
    const qsizetype n = times.size();
    const qsizetype p99Index = std::min<qsizetype>(n - 1, static_cast<qsizetype>(std::ceil(0.99 * static_cast<double>(n))) - 1);
    stats.p99FrameMs = times.at(std::max<qsizetype>(0, p99Index));

    // the slowest 1% of frames, at least one, as one average
    const qsizetype worstCount = std::max<qsizetype>(1, static_cast<qsizetype>(std::ceil(0.01 * static_cast<double>(n))));
    double worstSum = 0.0;
    for (qsizetype i = n - worstCount; i < n; ++i)
        worstSum += times.at(i);
    stats.onePercentLowFps = 1000.0 / (worstSum / static_cast<double>(worstCount));
    return stats;
}

QString modSetHash(const QList<ModRef>& mods)
{
    QStringList lines;
    for (const ModRef& mod : mods)
        lines.append(mod.id.trimmed().toLower() + QLatin1Char('@') + mod.version.trimmed());
    lines.sort();
    return sha1Hex(lines.join(QLatin1Char('\n')));
}

QString settingsFingerprint(const QMap<QString, QString>& settings)
{
    QStringList lines;
    for (auto it = settings.cbegin(); it != settings.cend(); ++it)
        lines.append(it.key() + QLatin1Char('=') + it.value());
    // QMap iterates in key order already
    return sha1Hex(lines.join(QLatin1Char('\n')));
}

void BenchmarkRun::setFrameTimes(const QList<double>& frameTimesMs)
{
    histogram = FrameHistogram::empty();
    for (double ms : frameTimesMs)
        histogram.add(ms);
    frames = computeFrameStats(frameTimesMs);
}

QJsonObject BenchmarkRun::toJson() const
{
    QJsonObject phases;
    for (auto it = startupPhases.cbegin(); it != startupPhases.cend(); ++it)
        phases.insert(it.key(), static_cast<double>(it.value()));
    QJsonArray edges;
    for (double edge : histogram.edgesMs)
        edges.append(edge);
    QJsonArray counts;
    for (qint64 count : histogram.counts)
        counts.append(static_cast<double>(count));

    return {
        { QLatin1String("formatVersion"), FormatVersion },
        { QLatin1String("id"), id },
        { QLatin1String("when"), when.toUTC().toString(Qt::ISODateWithMs) },
        { QLatin1String("label"), label },
        { QLatin1String("startup"),
          QJsonObject{ { QLatin1String("totalMillis"), static_cast<double>(startupMillis) }, { QLatin1String("phases"), phases } } },
        { QLatin1String("frames"),
          QJsonObject{
              { QLatin1String("count"), static_cast<double>(frames.frames) },
              { QLatin1String("durationSeconds"), frames.durationSeconds },
              { QLatin1String("averageFps"), frames.averageFps },
              { QLatin1String("onePercentLowFps"), frames.onePercentLowFps },
              { QLatin1String("p99FrameMs"), frames.p99FrameMs },
              { QLatin1String("worstFrameMs"), frames.worstFrameMs },
              { QLatin1String("histogram"), QJsonObject{ { QLatin1String("edgesMs"), edges }, { QLatin1String("counts"), counts } } },
          } },
        { QLatin1String("memory"),
          QJsonObject{
              { QLatin1String("peakHeapMiB"), static_cast<double>(memory.peakHeapMiB) },
              { QLatin1String("averageHeapMiB"), static_cast<double>(memory.averageHeapMiB) },
              { QLatin1String("gcPauseMillis"), static_cast<double>(memory.gcPauseMillis) },
              { QLatin1String("gcCount"), memory.gcCount },
          } },
        { QLatin1String("settingsFingerprint"), settingsFingerprint },
        { QLatin1String("modSetHash"), modSetHash },
    };
}

QByteArray BenchmarkRun::toJsonBytes() const
{
    return QJsonDocument(toJson()).toJson(QJsonDocument::Indented);
}

std::optional<BenchmarkRun> BenchmarkRun::fromJson(const QJsonObject& object)
{
    if (object.value(QLatin1String("formatVersion")).toInt(-1) != FormatVersion)
        return std::nullopt;

    BenchmarkRun run;
    run.id = object.value(QLatin1String("id")).toString();
    run.when = QDateTime::fromString(object.value(QLatin1String("when")).toString(), Qt::ISODateWithMs);
    run.label = object.value(QLatin1String("label")).toString();

    const QJsonObject startup = object.value(QLatin1String("startup")).toObject();
    run.startupMillis = static_cast<qint64>(startup.value(QLatin1String("totalMillis")).toDouble());
    const QJsonObject phases = startup.value(QLatin1String("phases")).toObject();
    for (auto it = phases.constBegin(); it != phases.constEnd(); ++it)
        run.startupPhases.insert(it.key(), static_cast<qint64>(it.value().toDouble()));

    const QJsonObject frames = object.value(QLatin1String("frames")).toObject();
    run.frames.frames = static_cast<qint64>(frames.value(QLatin1String("count")).toDouble());
    run.frames.durationSeconds = frames.value(QLatin1String("durationSeconds")).toDouble();
    run.frames.averageFps = frames.value(QLatin1String("averageFps")).toDouble();
    run.frames.onePercentLowFps = frames.value(QLatin1String("onePercentLowFps")).toDouble();
    run.frames.p99FrameMs = frames.value(QLatin1String("p99FrameMs")).toDouble();
    run.frames.worstFrameMs = frames.value(QLatin1String("worstFrameMs")).toDouble();

    const QJsonObject histogram = frames.value(QLatin1String("histogram")).toObject();
    run.histogram.edgesMs.clear();
    run.histogram.counts.clear();
    for (const QJsonValue& edge : histogram.value(QLatin1String("edgesMs")).toArray())
        run.histogram.edgesMs.append(edge.toDouble());
    for (const QJsonValue& count : histogram.value(QLatin1String("counts")).toArray())
        run.histogram.counts.append(static_cast<qint64>(count.toDouble()));
    if (!run.histogram.isValid())
        return std::nullopt;

    const QJsonObject memory = object.value(QLatin1String("memory")).toObject();
    run.memory.peakHeapMiB = static_cast<qint64>(memory.value(QLatin1String("peakHeapMiB")).toDouble());
    run.memory.averageHeapMiB = static_cast<qint64>(memory.value(QLatin1String("averageHeapMiB")).toDouble());
    run.memory.gcPauseMillis = static_cast<qint64>(memory.value(QLatin1String("gcPauseMillis")).toDouble());
    run.memory.gcCount = memory.value(QLatin1String("gcCount")).toInt();

    run.settingsFingerprint = object.value(QLatin1String("settingsFingerprint")).toString();
    run.modSetHash = object.value(QLatin1String("modSetHash")).toString();
    return run;
}

std::optional<BenchmarkRun> BenchmarkRun::fromJsonBytes(const QByteArray& bytes)
{
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject())
        return std::nullopt;
    return fromJson(doc.object());
}

const MetricChange* Comparison::find(const QString& metric) const
{
    for (const MetricChange& change : changes) {
        if (change.metric == metric)
            return &change;
    }
    return nullptr;
}

Comparison compareRuns(const BenchmarkRun& baseline, const BenchmarkRun& candidate, const CompareOptions& options)
{
    Comparison result;

    struct Spec {
        const char* metric;
        double before;
        double after;
        double noise;
        bool higherIsBetter;
    };
    const Spec specs[] = {
        { "average-fps", baseline.frames.averageFps, candidate.frames.averageFps, options.averageFpsNoisePercent, true },
        { "one-percent-low", baseline.frames.onePercentLowFps, candidate.frames.onePercentLowFps, options.lowsNoisePercent, true },
        { "startup", static_cast<double>(baseline.startupMillis), static_cast<double>(candidate.startupMillis), options.startupNoisePercent,
          false },
        { "peak-heap", static_cast<double>(baseline.memory.peakHeapMiB), static_cast<double>(candidate.memory.peakHeapMiB),
          options.memoryNoisePercent, false },
    };

    int better = 0;
    int worse = 0;
    for (const Spec& spec : specs) {
        // a number one of the runs does not have cannot be compared
        if (!(spec.before > 0.0) || !(spec.after > 0.0))
            continue;
        MetricChange change;
        change.metric = QString::fromLatin1(spec.metric);
        change.before = spec.before;
        change.after = spec.after;
        change.noisePercent = spec.noise;
        change.percent = (spec.after - spec.before) / spec.before * 100.0;
        if (std::abs(change.percent) < spec.noise)
            change.direction = MetricChange::Direction::Same;
        else if ((change.percent > 0.0) == spec.higherIsBetter)
            change.direction = MetricChange::Direction::Better;
        else
            change.direction = MetricChange::Direction::Worse;
        better += change.direction == MetricChange::Direction::Better ? 1 : 0;
        worse += change.direction == MetricChange::Direction::Worse ? 1 : 0;

        const QString pct = percentText(change.percent);
        const QString noise = percentText(spec.noise);
        const bool up = change.percent > 0.0;
        const MetricChange::Direction dir = change.direction;
        if (change.metric == QLatin1String("average-fps")) {
            const QString range = QStringLiteral("%1 to %2 FPS").arg(fpsText(spec.before), fpsText(spec.after));
            change.text = dir == MetricChange::Direction::Same
                              ? QStringLiteral("Average frame rate is about the same (%1 vs %2 FPS, within the %3% noise).")
                                    .arg(fpsText(spec.before), fpsText(spec.after), noise)
                              : QStringLiteral("Average frame rate is %1% %2 (%3).")
                                    .arg(pct, up ? QStringLiteral("higher") : QStringLiteral("lower"), range);
        } else if (change.metric == QLatin1String("one-percent-low")) {
            const QString range = QStringLiteral("%1 to %2 FPS").arg(fpsText(spec.before), fpsText(spec.after));
            change.text = dir == MetricChange::Direction::Same
                              ? QStringLiteral("The 1% lows are about the same (%1 vs %2 FPS, within the %3% noise).")
                                    .arg(fpsText(spec.before), fpsText(spec.after), noise)
                              : QStringLiteral("The 1% lows are %1% %2 (%3).")
                                    .arg(pct, up ? QStringLiteral("better") : QStringLiteral("worse"), range);
        } else if (change.metric == QLatin1String("startup")) {
            const QString range =
                QStringLiteral("%1 to %2").arg(formatSeconds(baseline.startupMillis), formatSeconds(candidate.startupMillis));
            change.text =
                dir == MetricChange::Direction::Same
                    ? QStringLiteral("Startup is about the same (%1 vs %2, within the %3% noise).")
                          .arg(formatSeconds(baseline.startupMillis), formatSeconds(candidate.startupMillis), noise)
                    : QStringLiteral("Startup is %1% %2 (%3).").arg(pct, up ? QStringLiteral("slower") : QStringLiteral("faster"), range);
        } else {
            const QString range =
                QStringLiteral("%1 to %2").arg(formatMiB(baseline.memory.peakHeapMiB), formatMiB(candidate.memory.peakHeapMiB));
            change.text = dir == MetricChange::Direction::Same
                              ? QStringLiteral("Peak heap use is about the same (%1 vs %2, within the %3% noise).")
                                    .arg(formatMiB(baseline.memory.peakHeapMiB), formatMiB(candidate.memory.peakHeapMiB), noise)
                              : QStringLiteral("Peak heap use is %1% %2 (%3).")
                                    .arg(pct, up ? QStringLiteral("higher") : QStringLiteral("lower"), range);
        }
        result.changes.append(change);
    }

    QString headline;
    if (result.changes.isEmpty()) {
        result.verdict = Comparison::Verdict::NotComparable;
        headline = QStringLiteral("These runs cannot be compared: no measured number is present in both.");
    } else if (better > 0 && worse > 0) {
        result.verdict = Comparison::Verdict::Mixed;
        headline = QStringLiteral("Mixed result: some numbers improved and others got worse.");
    } else if (better > 0) {
        result.verdict = Comparison::Verdict::Better;
        headline = QStringLiteral("Better overall.");
    } else if (worse > 0) {
        result.verdict = Comparison::Verdict::Worse;
        headline = QStringLiteral("Worse overall.");
    } else {
        result.verdict = Comparison::Verdict::Same;
        headline = QStringLiteral("No real difference: every number is within the noise.");
    }

    if (!baseline.settingsFingerprint.isEmpty() && !candidate.settingsFingerprint.isEmpty() &&
        baseline.settingsFingerprint != candidate.settingsFingerprint)
        result.caveats.append(QStringLiteral("The runs used different settings, so the comparison may not be fair."));
    if (!baseline.modSetHash.isEmpty() && !candidate.modSetHash.isEmpty() && baseline.modSetHash != candidate.modSetHash)
        result.caveats.append(QStringLiteral("The mod sets differ between the runs."));
    const bool shortRun = (baseline.frames.durationSeconds > 0.0 && baseline.frames.durationSeconds < options.minTrustedSeconds) ||
                          (candidate.frames.durationSeconds > 0.0 && candidate.frames.durationSeconds < options.minTrustedSeconds);
    if (shortRun)
        result.caveats.append(QStringLiteral("At least one run is shorter than %1 seconds, so the numbers are noisy.")
                                  .arg(static_cast<int>(options.minTrustedSeconds)));

    QStringList parts{ headline };
    for (const MetricChange& change : result.changes)
        parts.append(change.text);
    result.summary = parts.join(QLatin1Char(' '));
    return result;
}

}  // namespace Runtime
