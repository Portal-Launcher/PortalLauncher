// SPDX-License-Identifier: GPL-3.0-only
#include "ReviewWords.h"

#include <QJsonArray>
#include <QRegularExpression>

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

QVariantMap ratingOf(const QJsonObject& ratings, const QStringList& projects)
{
    double all = 0;
    double good = 0;
    double lately = 0;
    bool moved = false;
    for (const QString& project : projects) {
        const QJsonArray one = ratings.value(project).toArray();
        const double about = one.at(0).toDouble();
        if (one.size() < 2 || about <= 0)
            continue;
        const double tenths = qBound(0.0, one.at(1).toDouble(), 10.0);
        all += about;
        good += about * tenths;
        lately += about * (one.size() > 2 ? qBound(0.0, one.at(2).toDouble(), 10.0) : tenths);
        moved = moved || one.size() > 2;
    }
    if (all <= 0)
        return {};
    QVariantMap out{ { QStringLiteral("about"), qRound(all) }, { QStringLiteral("of10"), qRound(good / all) } };
    if (moved && qRound(lately / all) != qRound(good / all))
        out.insert(QStringLiteral("lately"), qRound(lately / all));
    return out;
}

}  // namespace Discovery
