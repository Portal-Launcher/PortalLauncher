// SPDX-License-Identifier: GPL-3.0-only
#include "WorldDoor.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

#include <algorithm>

namespace PortalAccount {

namespace {

QJsonArray sorted(const QSet<QString>& ids)
{
    QStringList list(ids.begin(), ids.end());
    list.sort();
    return QJsonArray::fromStringList(list);
}

QSet<QString> setOf(const QJsonValue& list)
{
    QSet<QString> out;
    for (const QJsonValue& one : list.toArray()) {
        if (!one.toString().isEmpty())
            out.insert(one.toString());
    }
    return out;
}

}  // namespace

WorldDoor WorldDoor::read(const QJsonValue& kept, const People& people)
{
    WorldDoor door;
    if (kept.isObject()) {
        door.m_known = setOf(kept.toObject().value(QStringLiteral("known")));
        door.m_asked = setOf(kept.toObject().value(QStringLiteral("asked")));
    } else {
        for (const Person& one : people.friends()) {
            if (one.confirmed)
                door.m_known.insert(one.id);
        }
    }
    return door;
}

QJsonValue WorldDoor::json() const
{
    return QJsonObject{ { QStringLiteral("known"), sorted(m_known) }, { QStringLiteral("asked"), sorted(m_asked) } };
}

void WorldDoor::meet(const QString& id)
{
    if (!id.isEmpty())
        m_known.insert(id);
}

void WorldDoor::asked(const QString& name)
{
    if (!name.trimmed().isEmpty())
        m_asked.insert(name.trimmed().toLower());
}

bool WorldDoor::recognise(const People& people)
{
    if (m_asked.isEmpty())
        return false;
    const auto look = [this](const QString& id, const QString& name) {
        if (name.isEmpty() || !m_asked.remove(name.toLower()))
            return false;
        meet(id);
        return true;
    };
    bool any = false;
    for (const Request& one : people.outgoing())
        any |= look(one.id, one.name);
    for (const Person& one : people.friends())
        any |= look(one.id, one.name);
    return any;
}

void WorldDoor::forget(const QString& id)
{
    m_known.remove(id);
    m_welcome.remove(id);
}

void WorldDoor::newWorld()
{
    m_welcome.clear();
    m_away.clear();
}

void WorldDoor::welcome(const QString& id)
{
    m_welcome.insert(id);
    m_away.remove(id);
}

void WorldDoor::sendAway(const QString& id)
{
    m_welcome.remove(id);
    m_away.insert(id);
}

void WorldDoor::keepOnly(const People& people)
{
    m_welcome.removeIf([&](const QString& id) { return people.find(id) == nullptr; });
}

void WorldDoor::setAudience(const QString& audience)
{
    m_audience = audience == QLatin1String("friends") || audience == QLatin1String("ask") ? audience : QStringLiteral("off");
    if (m_audience == QLatin1String("off"))
        m_welcome.clear();
}

bool WorldDoor::straightIn(const QString& id) const
{
    if (m_audience == QLatin1String("off") || m_away.contains(id) || !allows(id))
        return false;
    return m_welcome.contains(id) || (m_audience == QLatin1String("friends") && m_known.contains(id));
}

QString WorldDoor::told(const People& people) const
{
    if (m_audience != QLatin1String("friends"))
        return m_audience;
    const auto& friends = people.friends();
    // Whoever may not be in this world at all doesn't knock either.
    const bool all = std::all_of(friends.begin(), friends.end(), [&](const Person& one) { return !allows(one.id) || (one.confirmed && straightIn(one.id)); });
    return all ? m_audience : QStringLiteral("ask");
}

}  // namespace PortalAccount
