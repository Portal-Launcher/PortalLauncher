// SPDX-License-Identifier: GPL-3.0-only
#include "InstallsLeft.h"

#include <QJsonObject>

#include <algorithm>

namespace Discovery {

namespace {
// Somebody who queued more than this has the pack's page for it.
constexpr int kAtMost = 60;
}  // namespace

QJsonArray writeLeft(const QList<InstallLeft>& all)
{
    QJsonArray out;
    for (const InstallLeft& one : all) {
        if (out.size() >= kAtMost)
            break;
        QJsonArray hits;
        for (const QVariantMap& hit : one.hits)
            hits.append(QJsonObject::fromVariantMap(hit));
        out.append(QJsonObject{ { "key", one.key },
                                { "instance", one.instance },
                                { "version", one.version },
                                { "title", one.title },
                                { "many", QJsonArray::fromStringList(one.many) },
                                { "hits", hits },
                                { "since", static_cast<double>(one.since) } });
    }
    return out;
}

QList<InstallLeft> readLeft(const QJsonArray& all, qint64 now)
{
    QList<InstallLeft> out;
    for (const QJsonValue& value : all) {
        const QJsonObject json = value.toObject();
        InstallLeft one;
        one.key = json.value("key").toString();
        one.instance = json.value("instance").toString();
        one.version = json.value("version").toString();
        one.title = json.value("title").toString();
        for (const QJsonValue& key : json.value("many").toArray())
            one.many.append(key.toString());
        for (const QJsonValue& hit : json.value("hits").toArray())
            one.hits.append(hit.toObject().toVariantMap());
        one.since = static_cast<qint64>(json.value("since").toDouble());
        // A clock that was put back must not keep one for ever.
        if (one.key.isEmpty() || one.hits.isEmpty() || one.since > now || now - one.since > kInstallsLeftFor)
            continue;
        out.append(one);
    }
    return out;
}

QList<InstallLeft> stillWanted(const QList<InstallLeft>& all, const std::function<bool(const QString&, const QString&)>& has,
                               const std::function<bool(const QString&)>& there)
{
    QList<InstallLeft> out;
    for (InstallLeft one : all) {
        if (!one.instance.isEmpty() && !there(one.instance))
            continue;
        if (one.many.isEmpty()) {
            if (!has(one.key, one.instance))
                out.append(one);
            continue;
        }
        one.many.removeIf([&](const QString& key) { return has(key, one.instance); });
        if (!one.many.isEmpty())
            out.append(one);
    }
    return out;
}

QList<InstallLeft> together(QList<InstallLeft> first, const QList<InstallLeft>& then)
{
    for (const InstallLeft& one : then) {
        if (std::none_of(first.cbegin(), first.cend(), [&](const InstallLeft& known) { return known.sameAs(one); }))
            first.append(one);
    }
    return first;
}

}  // namespace Discovery
