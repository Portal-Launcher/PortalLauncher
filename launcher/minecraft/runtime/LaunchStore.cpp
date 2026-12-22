// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/LaunchStore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "KeptFile.h"
#include "SetAside.h"

namespace Runtime {

namespace {

constexpr int FormatVersion = 1;
// fewer earlier launches than this and "usually" would be a guess
constexpr int MinHistory = 3;
// a launch within this much of the usual one is not news
constexpr double SimilarPercent = 5.0;
constexpr qint64 SimilarMillis = 300;

qint64 median(QList<qint64> values)
{
    std::sort(values.begin(), values.end());
    const qsizetype n = values.size();
    if (n == 0)
        return 0;
    if (n % 2 == 1)
        return values.at(n / 2);
    return (values.at(n / 2 - 1) + values.at(n / 2)) / 2;
}

QString phaseLabel(const QString& id)
{
    static const struct {
        const char* id;
        const char* label;
    } s_labels[] = {
        { "jvm-boot", "JVM startup" },         { "loading", "Loader and mods" },           { "setup", "Game setup" },
        { "window", "Window to first frame" }, { "title", "First frame to title screen" },
    };
    for (const auto& item : s_labels) {
        if (id == QLatin1String(item.id))
            return QString::fromLatin1(item.label);
    }
    return id;
}

}  // namespace

LaunchRecord LaunchRecord::fromTimeline(const LaunchTimeline& timeline, const QDateTime& when, const QString& label)
{
    LaunchRecord record;
    record.when = when;
    record.totalMillis = timeline.totalMillis;
    record.complete = timeline.complete;
    record.gateWaitMillis = timeline.gateWaitMillis;
    for (const LaunchPhase& phase : timeline.phases)
        record.phases.insert(phase.id, phase.millis);
    record.label = label;
    return record;
}

QString LaunchStore::filePath(const QString& instanceId) const
{
    // instance ids are folder names; percent encoding keeps them readable and legal, and a very long one gets a hash instead
    QString name = QString::fromLatin1(QUrl::toPercentEncoding(instanceId));
    if (name.isEmpty() || name.size() > 100)
        name = QString::fromLatin1(QCryptographicHash::hash(instanceId.toUtf8(), QCryptographicHash::Sha1).toHex());
    return QDir(m_dir).filePath(QStringLiteral("launches-") + name + QStringLiteral(".json"));
}

QList<LaunchRecord> LaunchStore::recent(const QString& instanceId, bool* mayWrite) const
{
    if (mayWrite)
        *mayWrite = true;
    QList<LaunchRecord> records;
    const QString path = filePath(instanceId);
    KeptFile::State state = KeptFile::State::NotRead;
    const QByteArray bytes = KeptFile::bytesOf(path, &state).value_or(QByteArray());
    if (state != KeptFile::State::Read) {
        if (mayWrite)
            *mayWrite = state == KeptFile::State::Missing;
        return records;
    }
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject() ||
        doc.object().value(QLatin1String("formatVersion")).toInt() != FormatVersion) {
        const bool kept = SetAside::keep(path, {});
        if (mayWrite)
            *mayWrite = kept;
        return records;
    }
    for (const QJsonValue& value : doc.object().value(QLatin1String("launches")).toArray()) {
        const QJsonObject object = value.toObject();
        LaunchRecord record;
        record.when = QDateTime::fromString(object.value(QLatin1String("when")).toString(), Qt::ISODateWithMs);
        record.totalMillis = static_cast<qint64>(object.value(QLatin1String("totalMillis")).toDouble());
        record.complete = object.value(QLatin1String("complete")).toBool();
        record.gateWaitMillis = static_cast<qint64>(object.value(QLatin1String("gateWaitMillis")).toDouble());
        record.label = object.value(QLatin1String("label")).toString();
        const QJsonObject phases = object.value(QLatin1String("phases")).toObject();
        for (auto it = phases.constBegin(); it != phases.constEnd(); ++it)
            record.phases.insert(it.key(), static_cast<qint64>(it.value().toDouble()));
        records.append(record);
    }
    return records;
}

bool LaunchStore::record(const QString& instanceId, const LaunchRecord& record, QString* error) const
{
    bool mayWrite = true;
    QList<LaunchRecord> records = recent(instanceId, &mayWrite);
    if (!mayWrite) {
        if (error)
            *error = QStringLiteral("%1 cannot be read right now").arg(QDir::toNativeSeparators(filePath(instanceId)));
        return false;
    }
    records.append(record);
    while (records.size() > m_keep)
        records.removeFirst();

    QJsonArray launches;
    for (const LaunchRecord& item : records) {
        QJsonObject phases;
        for (auto it = item.phases.cbegin(); it != item.phases.cend(); ++it)
            phases.insert(it.key(), static_cast<double>(it.value()));
        launches.append(QJsonObject{
            { QLatin1String("when"), item.when.toUTC().toString(Qt::ISODateWithMs) },
            { QLatin1String("totalMillis"), static_cast<double>(item.totalMillis) },
            { QLatin1String("complete"), item.complete },
            { QLatin1String("gateWaitMillis"), static_cast<double>(item.gateWaitMillis) },
            { QLatin1String("phases"), phases },
            { QLatin1String("label"), item.label },
        });
    }
    const QJsonObject root{ { QLatin1String("formatVersion"), FormatVersion },
                            { QLatin1String("instanceId"), instanceId },
                            { QLatin1String("launches"), launches } };

    const QString path = filePath(instanceId);
    const QString problem = KeptFile::save(path, QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (problem.isEmpty())
        return true;
    if (error)
        *error = QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), problem);
    return false;
}

void LaunchStore::remove(const QString& instanceId) const
{
    QFile::remove(filePath(instanceId));
}

LaunchSummary LaunchStore::summaryForLatest(const QString& instanceId) const
{
    QList<LaunchRecord> records = recent(instanceId);
    if (records.isEmpty())
        return LaunchSummary();
    const LaunchRecord latest = records.takeLast();
    return summarize(latest, records);
}

LaunchSummary LaunchStore::summarize(const LaunchRecord& current, const QList<LaunchRecord>& history)
{
    LaunchSummary summary;
    summary.currentMillis = current.totalMillis;

    if (!current.complete) {
        summary.verdict = LaunchSummary::Verdict::Incomplete;
        summary.text = QStringLiteral("This launch did not reach the title screen, so it has no time to compare.");
        return summary;
    }

    QList<LaunchRecord> usable;
    for (const LaunchRecord& record : history) {
        if (record.complete)
            usable.append(record);
    }
    summary.launchesCompared = static_cast<int>(usable.size());
    if (usable.size() < MinHistory) {
        summary.verdict = LaunchSummary::Verdict::NoHistory;
        summary.text = QStringLiteral("This launch: %1. A few more launches are needed before Portal can say what is usual.")
                           .arg(formatSeconds(current.totalMillis));
        return summary;
    }

    QList<qint64> totals;
    for (const LaunchRecord& record : usable)
        totals.append(record.totalMillis);
    summary.usualMillis = median(totals);
    const qint64 delta = current.totalMillis - summary.usualMillis;
    summary.changePercent = summary.usualMillis > 0 ? 100.0 * static_cast<double>(delta) / static_cast<double>(summary.usualMillis) : 0.0;

    const bool similar = std::abs(summary.changePercent) < SimilarPercent || std::llabs(delta) < SimilarMillis;
    if (similar)
        summary.verdict = LaunchSummary::Verdict::Similar;
    else
        summary.verdict = delta < 0 ? LaunchSummary::Verdict::Faster : LaunchSummary::Verdict::Slower;

    QString text =
        QStringLiteral("This launch: %1, usually %2").arg(formatSeconds(current.totalMillis), formatSeconds(summary.usualMillis));
    switch (summary.verdict) {
        case LaunchSummary::Verdict::Similar:
            text += QStringLiteral(" (about the same).");
            break;
        case LaunchSummary::Verdict::Faster:
            text += QStringLiteral(" (%1% faster).").arg(static_cast<int>(std::lround(std::abs(summary.changePercent))));
            break;
        case LaunchSummary::Verdict::Slower:
            text += QStringLiteral(" (%1% slower).").arg(static_cast<int>(std::lround(std::abs(summary.changePercent))));
            break;
        default:
            text += QLatin1Char('.');
            break;
    }

    // which part of the launch moved most, when one part stands out
    if (summary.verdict == LaunchSummary::Verdict::Faster || summary.verdict == LaunchSummary::Verdict::Slower) {
        qint64 bestDelta = 0;
        QString bestId;
        for (auto it = current.phases.cbegin(); it != current.phases.cend(); ++it) {
            QList<qint64> samples;
            for (const LaunchRecord& record : usable) {
                const auto found = record.phases.constFind(it.key());
                if (found != record.phases.constEnd())
                    samples.append(*found);
            }
            if (samples.size() < MinHistory)
                continue;
            const qint64 change = it.value() - median(samples);
            if (std::llabs(change) > std::llabs(bestDelta)) {
                bestDelta = change;
                bestId = it.key();
            }
        }
        const bool sameDirection = (bestDelta < 0) == (delta < 0);
        if (!bestId.isEmpty() && sameDirection && std::llabs(bestDelta) >= 500 && std::llabs(bestDelta) * 10 >= std::llabs(delta) * 3) {
            summary.biggestPhaseId = bestId;
            summary.biggestPhaseLabel = phaseLabel(bestId);
            summary.biggestPhaseDeltaMillis = bestDelta;
            text += QStringLiteral(" Most of the difference is in \"%1\": %2 %3.")
                        .arg(summary.biggestPhaseLabel, formatSeconds(std::llabs(bestDelta)),
                             bestDelta < 0 ? QStringLiteral("faster") : QStringLiteral("slower"));
        }
    }
    summary.text = text;
    return summary;
}

}  // namespace Runtime
