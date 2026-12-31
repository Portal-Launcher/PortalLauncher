// SPDX-License-Identifier: GPL-3.0-only
#include "PlayedRecord.h"

#include <algorithm>

namespace Discovery {

namespace {
constexpr int kVersion = 1;
}

PlayedRecord::PlayedRecord(const QJsonObject& file)
{
    const int version = file.value(QLatin1String("v")).toInt(kVersion);
    m_writable = version <= kVersion;
    m_begun = file.value(QLatin1String("begun")).toBool();
    const QJsonObject all = file.value(QLatin1String("projects")).toObject();
    for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
        const QJsonObject one = it.value().toObject();
        const qint64 seconds = static_cast<qint64>(one.value(QLatin1String("s")).toDouble());
        if (!it.key().isEmpty() && seconds > 0)
            m_all.insert(it.key(), { seconds, one.value(QLatin1String("v")).toString(), one.value(QLatin1String("g")).toString(), static_cast<qint64>(one.value(QLatin1String("at")).toDouble()) });
    }
}

QJsonObject PlayedRecord::json() const
{
    QJsonObject all;
    for (auto it = m_all.constBegin(); it != m_all.constEnd(); ++it)
        all.insert(it.key(), QJsonObject{ { "s", static_cast<double>(it->seconds) }, { "v", it->version }, { "g", it->game }, { "at", static_cast<double>(it->last) } });
    return { { "v", kVersion }, { "begun", m_begun }, { "projects", all } };
}

void PlayedRecord::add(const QString& key, qint64 seconds, const QString& version, const QString& game, qint64 at)
{
    if (key.isEmpty() || seconds <= 0)
        return;
    One& one = m_all[key];
    one.seconds += seconds;
    if (at < one.last)
        return;
    one.last = at;
    if (!version.isEmpty())
        one.version = version;
    if (!game.isEmpty())
        one.game = game;
}

void PlayedRecord::begin(const QHash<QString, One>& before)
{
    if (m_begun)
        return;
    m_begun = true;
    for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
        if (it.key().isEmpty() || it->seconds <= 0)
            continue;
        One& one = m_all[it.key()];
        // The hours of an instance hold those already written down here.
        one.seconds = std::max(one.seconds, it->seconds);
        if (one.last < it->last) {
            one.last = it->last;
            one.version = it->version;
            one.game = it->game;
        }
    }
}

}  // namespace Discovery
