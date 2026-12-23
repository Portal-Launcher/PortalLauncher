// SPDX-License-Identifier: GPL-3.0-only
#include "WorldNights.h"

#include <QJsonArray>

namespace PortalAccount {

namespace {

constexpr int kVersion = 1;
constexpr int kMostWorlds = 200;
// An evening ends in the early morning.
constexpr qint64 kMorning = 6 * 3600;
const QString kDone = QStringLiteral("done");

}  // namespace

WorldNights WorldNights::read(const QJsonValue& kept)
{
    WorldNights out;
    const QJsonObject all = kept.toObject();
    out.m_newer = all.value(QStringLiteral("version")).toInt() > kVersion;
    if (!out.m_newer)
        out.m_worlds = all.value(QStringLiteral("worlds")).toObject();
    return out;
}

std::optional<QJsonObject> WorldNights::json() const
{
    if (m_newer)
        return std::nullopt;
    return QJsonObject{ { QStringLiteral("version"), kVersion }, { QStringLiteral("worlds"), m_worlds } };
}

QString WorldNights::evening(const QDateTime& now)
{
    return now.addSecs(-kMorning).date().toString(Qt::ISODate);
}

bool WorldNights::note(const WorldKey& world, const QString& name, const QStringList& people, const QString& evening)
{
    if (m_newer || !world.known() || !world.shared.isEmpty() || people.isEmpty())
        return false;
    QJsonObject one = m_worlds.value(world.text()).toObject();
    // Another world under the same folder name starts over.
    if (static_cast<qint64>(one.value(QStringLiteral("born")).toDouble()) != world.born)
        one = {};
    QString asked = one.value(QStringLiteral("asked")).toString();
    if (asked == kDone || (!asked.isEmpty() && asked != evening))
        return false;
    const QString last = one.value(QStringLiteral("last")).toString();
    const bool second = one.value(QStringLiteral("second")).toBool() || (!last.isEmpty() && last != evening);
    if (second)
        asked = evening;
    QStringList who;
    // The same evening again: whoever was in earlier was in tonight as well.
    if (last == evening) {
        for (const QJsonValue& id : one.value(QStringLiteral("people")).toArray())
            who.append(id.toString());
    }
    for (const QString& id : people) {
        if (!who.contains(id))
            who.append(id);
    }
    m_worlds.insert(world.text(), QJsonObject{ { QStringLiteral("instance"), world.instance },
                                               { QStringLiteral("folder"), world.folder },
                                               { QStringLiteral("born"), static_cast<double>(world.born) },
                                               { QStringLiteral("name"), name },
                                               { QStringLiteral("last"), evening },
                                               { QStringLiteral("second"), second },
                                               { QStringLiteral("asked"), asked },
                                               { QStringLiteral("people"), QJsonArray::fromStringList(who) } });
    while (m_worlds.size() > kMostWorlds) {
        QString oldest;
        QString at;
        for (auto it = m_worlds.constBegin(); it != m_worlds.constEnd(); ++it) {
            const QString when = it.value().toObject().value(QStringLiteral("last")).toString();
            if (oldest.isEmpty() || when < at) {
                oldest = it.key();
                at = when;
            }
        }
        m_worlds.remove(oldest);
    }
    return true;
}

std::optional<WorldNights::Offer> WorldNights::offer(const QString& evening) const
{
    for (auto it = m_worlds.constBegin(); it != m_worlds.constEnd(); ++it) {
        const QJsonObject one = it.value().toObject();
        if (evening.isEmpty() || one.value(QStringLiteral("asked")).toString() != evening)
            continue;
        Offer out;
        out.world.instance = one.value(QStringLiteral("instance")).toString();
        out.world.folder = one.value(QStringLiteral("folder")).toString();
        out.world.born = static_cast<qint64>(one.value(QStringLiteral("born")).toDouble());
        out.name = one.value(QStringLiteral("name")).toString();
        for (const QJsonValue& id : one.value(QStringLiteral("people")).toArray())
            out.people.append(id.toString());
        return out;
    }
    return std::nullopt;
}

void WorldNights::done(const WorldKey& world)
{
    QJsonObject one = m_worlds.value(world.text()).toObject();
    if (m_newer || one.isEmpty())
        return;
    one.insert(QStringLiteral("asked"), kDone);
    // Nobody has to be remembered for a question that was answered.
    one.remove(QStringLiteral("people"));
    m_worlds.insert(world.text(), one);
}

}  // namespace PortalAccount
