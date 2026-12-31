// SPDX-License-Identifier: GPL-3.0-only
#include "ReviewWords.h"

#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace Discovery {

QString reviewKey(const QString& key)
{
    static const QRegularExpression modrinth(QStringLiteral("^[A-Za-z0-9]{8}$"));
    static const QRegularExpression curseforge(QStringLiteral("^cf:[0-9]{1,10}$"));
    if (curseforge.match(key).hasMatch())
        return QStringLiteral("curseforge:") + key.mid(3);
    return modrinth.match(key).hasMatch() ? QStringLiteral("modrinth:") + key : QString();
}

QString keyFromReview(const QString& project)
{
    if (project.startsWith(QLatin1String("curseforge:")))
        return QStringLiteral("cf:") + project.mid(11);
    return project.startsWith(QLatin1String("modrinth:")) ? project.mid(9) : QString();
}

int percentOf(const Tally& tally)
{
    if (tally.yes >= tally.all)
        return 100;
    return tally.yes <= 0 ? 0 : std::clamp(static_cast<int>(std::lround(100.0 * tally.yes / tally.all)), 1, 99);
}

QVariantMap ratingOf(const Tally& tally, int lately)
{
    if (tally.all <= 0)
        return {};
    QVariantMap out{ { QStringLiteral("percent"), percentOf(tally) }, { QStringLiteral("yes"), tally.yes }, { QStringLiteral("all"), tally.all } };
    if (lately >= 0 && lately != percentOf(tally))
        out.insert(QStringLiteral("lately"), lately);
    return out;
}

QStringList RatingList::under(const QStringList& projects) const
{
    const QJsonObject twins = m_list.value(QLatin1String("twins")).toObject();
    QStringList out;
    for (const QString& project : projects) {
        const QString one = twins.value(project).toString(project);
        if (!out.contains(one))
            out.append(one);
    }
    return out;
}

Tally RatingList::tally(const QString& project) const
{
    const QJsonArray one = m_list.value(QLatin1String("r")).toObject().value(project).toArray();
    const int all = std::max(0, one.at(1).toInt());
    return { std::clamp(one.at(0).toInt(), 0, all), all };
}

int RatingList::lately(const QString& project) const
{
    return std::min(100, m_list.value(QLatin1String("r")).toObject().value(project).toArray().at(2).toInt(-1));
}

QStringList RatingList::best(const QString& kind) const
{
    QStringList out;
    for (const QJsonValue& one : m_list.value(QLatin1String("best")).toObject().value(kind).toArray())
        out.append(one.toString());
    return out;
}

Tally withAnswer(Tally tally, int counted, int now)
{
    if (counted > 0) {
        tally.all = std::max(0, tally.all - 1);
        tally.yes = std::clamp(tally.yes - (counted > 1 ? 1 : 0), 0, tally.all);
    }
    if (now > 0) {
        tally.all++;
        tally.yes += now > 1 ? 1 : 0;
    }
    return tally;
}

}  // namespace Discovery
