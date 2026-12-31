// SPDX-License-Identifier: GPL-3.0-only
#include "YearBook.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>

namespace Portal::Evenings {

namespace {

constexpr qint64 kDay = 24 * 3600'000ll;
constexpr int kListed = 12;
constexpr int kAdvancements = 60;

QJsonArray firstOf(const QJsonValue& list, int count)
{
    QJsonArray out;
    for (const QJsonValue& one : list.toArray()) {
        if (out.size() >= count)
            break;
        out.append(one);
    }
    return out;
}

}  // namespace

void YearBook::load()
{
    if (const auto data = m_file.read(); data && !take(*data))
        m_file.damaged();
}

bool YearBook::ready()
{
    return !m_later && m_file.ready([this](const QByteArray& data) { return take(data); }) && !m_later;
}

void YearBook::put(const QString& account, int year, const Copy& copy)
{
    m_years[account].insert(year, copy);
}

bool YearBook::forget(const QString& account)
{
    m_forgotten = true;
    if (!account.isEmpty())
        return m_years.remove(account);
    const bool any = !m_years.isEmpty();
    m_years.clear();
    return any;
}

bool YearBook::due(const QString& account, int year, qint64 now, const QTimeZone& zone) const
{
    const Copy there = copy(account, year);
    // A clock that was set back leaves a copy from the future, which would stand for ever.
    if (there.at <= 0 || there.at > now)
        return true;
    const qint64 whole = QDate(year + 1, 1, 15).startOfDay(zone).toMSecsSinceEpoch();
    return there.at < whole && now - there.at >= kDay;
}

QJsonObject YearBook::slim(const QJsonObject& answer)
{
    QJsonObject out;
    for (const char* key : { "year", "plays", "seconds", "crashes", "longest", "first", "months", "firstEver", "previous", "shots" }) {
        if (answer.contains(QLatin1String(key)))
            out.insert(QLatin1String(key), answer.value(QLatin1String(key)));
    }
    int played = 0;
    for (const QJsonValue& day : answer.value(QLatin1String("days")).toArray())
        played += day.toObject().value(QLatin1String("seconds")).toDouble() > 0 ? 1 : 0;
    out.insert(QStringLiteral("daysPlayed"), played);
    for (const char* key : { "sources", "mods", "friends" })
        out.insert(QLatin1String(key), firstOf(answer.value(QLatin1String(key)), kListed));
    out.insert(QStringLiteral("hosts"), firstOf(answer.value(QLatin1String("joins")).toObject().value(QLatin1String("hosts")), kListed));
    const QJsonObject done = answer.value(QLatin1String("advancements")).toObject();
    out.insert(QStringLiteral("advancementCount"), done.value(QLatin1String("count")).toInt());
    out.insert(QStringLiteral("advancements"), firstOf(done.value(QLatin1String("list")), kAdvancements));
    return out;
}

QByteArray YearBook::toBytes() const
{
    QJsonObject accounts;
    for (auto account = m_years.cbegin(); account != m_years.cend(); ++account) {
        QJsonObject years;
        for (auto it = account->cbegin(); it != account->cend(); ++it)
            years.insert(QString::number(it.key()), QJsonObject{ { QStringLiteral("at"), static_cast<double>(it->at) }, { QStringLiteral("body"), it->body } });
        accounts.insert(account.key(), years);
    }
    return QJsonDocument(QJsonObject{ { QStringLiteral("formatVersion"), kFormat }, { QStringLiteral("accounts"), accounts } }).toJson(QJsonDocument::Compact);
}

bool YearBook::take(const QByteArray& data)
{
    const QJsonObject root = QJsonDocument::fromJson(data).object();
    const int format = root.value(QStringLiteral("formatVersion")).toInt();
    if (format < 1 || !root.value(QStringLiteral("accounts")).isObject())
        return false;
    m_later = format > kFormat;
    if (m_forgotten)
        return true;
    const QJsonObject accounts = root.value(QStringLiteral("accounts")).toObject();
    for (auto account = accounts.constBegin(); account != accounts.constEnd(); ++account) {
        const QJsonObject years = account.value().toObject();
        for (auto it = years.constBegin(); it != years.constEnd(); ++it) {
            const Copy copy{ static_cast<qint64>(it.value().toObject().value(QStringLiteral("at")).toDouble()), it.value().toObject().value(QStringLiteral("body")).toObject() };
            const int year = it.key().toInt();
            // What was fetched in this run is newer than the file.
            if (year > 0 && !copy.body.isEmpty() && copy.at > this->copy(account.key(), year).at)
                m_years[account.key()].insert(year, copy);
        }
    }
    return true;
}

}  // namespace Portal::Evenings
