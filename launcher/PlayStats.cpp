// SPDX-License-Identifier: GPL-3.0-only
#include "PlayStats.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>

const QString PlayStats::FileName = QStringLiteral("portal-playtime.json");

namespace {

// Minecraft is not older than this; neither is anybody's play time.
constexpr qint64 kOldest = 1242259200000;

qint64 number(const QJsonObject& object, const char* key, qint64 most)
{
    const double value = object.value(QLatin1String(key)).toDouble(0);
    return value > 0 && value < 9e15 ? std::min(static_cast<qint64>(value), most) : 0;
}

}  // namespace

QByteArray PlayStats::toJson() const
{
    QJsonObject out{ { QStringLiteral("format"), 1 },
                     { QStringLiteral("totalSeconds"), totalSeconds },
                     { QStringLiteral("lastSeconds"), lastSeconds },
                     { QStringLiteral("lastLaunch"), lastLaunch } };
    if (!origin.isEmpty()) {
        out.insert(QStringLiteral("origin"), origin);
        out.insert(QStringLiteral("undated"), undated);
        out.insert(QStringLiteral("owner"), owner);
    }
    return QJsonDocument(out).toJson();
}

std::optional<PlayStats> PlayStats::fromJson(const QByteArray& bytes, qint64 nowMs)
{
    const QJsonObject object = QJsonDocument::fromJson(bytes).object();
    if (object.value(QLatin1String("format")).toInt() != 1)
        return {};
    PlayStats out;
    const qint64 most = std::max<qint64>(0, (nowMs - kOldest) / 1000);
    out.totalSeconds = number(object, "totalSeconds", most);
    out.lastSeconds = std::min(number(object, "lastSeconds", most), out.totalSeconds);
    out.lastLaunch = number(object, "lastLaunch", nowMs);
    if (out.lastLaunch < kOldest)
        out.lastLaunch = 0;
    static const QRegularExpression plain(QStringLiteral("^[0-9a-f-]{1,40}$"));
    const QString origin = object.value(QLatin1String("origin")).toString();
    if (plain.match(origin).hasMatch()) {
        out.origin = origin;
        out.undated = std::min(number(object, "undated", most), out.totalSeconds);
        const QString owner = object.value(QLatin1String("owner")).toString();
        // Nobody named: somebody's, and nothing says that it is this player's.
        out.owner = plain.match(owner).hasMatch() ? owner : QStringLiteral("-");
    }
    return out;
}

std::optional<PlayStats> PlayStats::take(const QString& folder, qint64 nowMs)
{
    QFile file(QDir(folder).filePath(FileName));
    if (!file.exists())
        return {};
    std::optional<PlayStats> out;
    if (file.size() <= 4096 && file.open(QIODevice::ReadOnly)) {
        out = fromJson(file.readAll(), nowMs);
        file.close();
    }
    file.remove();
    return out;
}

QByteArray PlayStats::without(const QByteArray& instanceCfg)
{
    QByteArray out;
    out.reserve(instanceCfg.size());
    for (qsizetype start = 0; start < instanceCfg.size();) {
        const qsizetype end = instanceCfg.indexOf('\n', start);
        const QByteArray line = instanceCfg.mid(start, end < 0 ? -1 : end - start + 1);
        start += line.size();
        const QByteArray key = line.left(line.indexOf('=')).trimmed();
        if (key != "totalTimePlayed" && key != "lastTimePlayed" && key != "lastLaunchTime" && key != "countedSession")
            out.append(line);
    }
    return out;
}
