// SPDX-License-Identifier: GPL-3.0-only
#include "GuestLists.h"

#include <QJsonArray>
#include <QStringList>

namespace PortalAccount {

namespace {

constexpr int kVersion = 1;
// A world that has not been chosen for in a long time makes room; it asks again then.
constexpr int kMostWorlds = 200;

bool isWho(const QString& who)
{
    return who == QLatin1String("off") || who == QLatin1String("ask") || who == QLatin1String("list") || who == QLatin1String("friends");
}

QJsonArray sorted(const QSet<QString>& ids)
{
    QStringList list(ids.begin(), ids.end());
    list.sort();
    return QJsonArray::fromStringList(list);
}

}  // namespace

GuestLists GuestLists::read(const QJsonValue& kept)
{
    GuestLists out;
    const QJsonObject all = kept.toObject();
    out.m_newer = all.value(QStringLiteral("version")).toInt() > kVersion;
    if (!out.m_newer)
        out.m_worlds = all.value(QStringLiteral("worlds")).toObject();
    return out;
}

std::optional<QJsonObject> GuestLists::json() const
{
    if (m_newer)
        return std::nullopt;
    return QJsonObject{ { QStringLiteral("version"), kVersion }, { QStringLiteral("worlds"), m_worlds } };
}

std::optional<GuestLists::Choice> GuestLists::of(const WorldKey& world) const
{
    if (!world.known())
        return std::nullopt;
    const QJsonObject one = m_worlds.value(world.text()).toObject();
    const QString who = one.value(QStringLiteral("who")).toString();
    if (!isWho(who))
        return std::nullopt;
    // Deleted, and a new one made under its name.
    if (world.shared.isEmpty() && static_cast<qint64>(one.value(QStringLiteral("born")).toDouble()) != world.born)
        return std::nullopt;
    Choice out{ who, {} };
    for (const QJsonValue& id : one.value(QStringLiteral("people")).toArray()) {
        if (!id.toString().isEmpty())
            out.people.insert(id.toString());
    }
    return out;
}

void GuestLists::choose(const WorldKey& world, const Choice& choice, qint64 now)
{
    if (!world.known() || !isWho(choice.who))
        return;
    m_worlds.insert(world.text(), QJsonObject{ { QStringLiteral("who"), choice.who },
                                               { QStringLiteral("people"), sorted(choice.people) },
                                               { QStringLiteral("born"), static_cast<double>(world.born) },
                                               { QStringLiteral("at"), static_cast<double>(now) } });
    while (m_worlds.size() > kMostWorlds) {
        QString oldest;
        double at = 0;
        for (auto it = m_worlds.constBegin(); it != m_worlds.constEnd(); ++it) {
            const double then = it.value().toObject().value(QStringLiteral("at")).toDouble();
            if (oldest.isEmpty() || then < at) {
                oldest = it.key();
                at = then;
            }
        }
        m_worlds.remove(oldest);
    }
}

bool GuestLists::keepOnly(const std::function<bool(const QString& id)>& stays)
{
    bool any = false;
    const QStringList worlds = m_worlds.keys();
    for (const QString& key : worlds) {
        QJsonObject one = m_worlds.value(key).toObject();
        QJsonArray left;
        const QJsonArray people = one.value(QStringLiteral("people")).toArray();
        for (const QJsonValue& person : people) {
            if (stays(person.toString()))
                left.append(person);
        }
        if (left.size() == people.size())
            continue;
        one.insert(QStringLiteral("people"), left);
        m_worlds.insert(key, one);
        any = true;
    }
    return any;
}

void GuestLists::clear()
{
    m_worlds = {};
}

GuestLists::Choice GuestLists::inForce(const QString& account, const WorldKey& world, const std::optional<Choice>& choice)
{
    const QString general = account == QLatin1String("ask") || account == QLatin1String("friends") ? account : QStringLiteral("off");
    if (!world.known())
        return { general == QLatin1String("off") ? general : QStringLiteral("ask"), {} };
    if (choice)
        return *choice;
    if (!world.shared.isEmpty() || general == QLatin1String("off"))
        return { general, {} };
    return { QStringLiteral("ask"), {} };
}

}  // namespace PortalAccount
