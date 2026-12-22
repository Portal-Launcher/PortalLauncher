// SPDX-License-Identifier: GPL-3.0-only
#include "PrivatePlay.h"

#include <QDnsLookup>

#include <algorithm>
#include <memory>

#include "PrivateServers.h"

namespace PortalAccount {

QJsonArray sessionsWithoutPrivate(const QJsonArray& sessions, const PrivateServers::Store& servers)
{
    if (servers.isEmpty())
        return sessions;
    QJsonArray out;
    for (const auto& value : sessions) {
        QJsonObject session = value.toObject();
        QJsonArray joins;
        bool changed = false;
        for (const auto& one : session.value(QStringLiteral("joins")).toArray()) {
            QJsonObject join = one.toObject();
            const QString host = join.value(QStringLiteral("host")).toString();
            if (!host.isEmpty() && servers.hidesHost(host)) {
                join.remove(QStringLiteral("host"));
                changed = true;
            }
            // Two servers without a name are one entry, as when they are played on.
            if (!joins.contains(join))
                joins.append(join);
        }
        if (changed)
            session.insert(QStringLiteral("joins"), joins);
        out.append(session);
    }
    return out;
}

QJsonObject worldsWithoutPrivate(const QJsonObject& worlds, const PrivateServers::Store& servers)
{
    if (servers.isEmpty())
        return worlds;
    QJsonObject out;
    for (auto it = worlds.constBegin(); it != worlds.constEnd(); ++it) {
        const QString host = it.value().toObject().value(QStringLiteral("host")).toString();
        if (host.isEmpty() || !servers.hidesHost(host))
            out.insert(it.key(), it.value());
    }
    return out;
}

void behindPrivate(const QString& name, QObject* context, const std::function<void(bool)>& then)
{
    const PrivateServers::Store& servers = PrivateServers::Store::get();
    if (servers.isEmpty()) {
        then(false);
        return;
    }
    // An address of numbers has no other name to lead to.
    QStringList hosts = servers.hosts();
    hosts.removeIf([](const QString& host) {
        return host.startsWith(QLatin1Char('[')) || !host.contains(QLatin1Char('.')) || host.back().isDigit();
    });
    if (!servers.trouble().isEmpty() || hosts.isEmpty()) {
        then(!servers.trouble().isEmpty());
        return;
    }
    struct Asked {
        qsizetype left = 0;
        bool hidden = false;
    };
    auto asked = std::make_shared<Asked>();
    asked->left = hosts.size();
    const QString wanted = PrivateServers::host(name);
    for (const QString& host : std::as_const(hosts)) {
        auto* lookup = new QDnsLookup(QDnsLookup::SRV, QStringLiteral("_minecraft._tcp.") + host, context);
        QObject::connect(lookup, &QDnsLookup::finished, context, [lookup, asked, wanted, then] {
            lookup->deleteLater();
            // Most servers have no second name; that is an answer too.
            const bool answered = lookup->error() == QDnsLookup::NoError || lookup->error() == QDnsLookup::NotFoundError;
            const QList<QDnsServiceRecord> records = lookup->serviceRecords();
            asked->hidden = asked->hidden || !answered ||
                            std::any_of(records.cbegin(), records.cend(), [&wanted](const QDnsServiceRecord& record) {
                                return PrivateServers::host(record.target()) == wanted;
                            });
            if (--asked->left == 0)
                then(asked->hidden);
        });
        lookup->lookup();
    }
}

}  // namespace PortalAccount
