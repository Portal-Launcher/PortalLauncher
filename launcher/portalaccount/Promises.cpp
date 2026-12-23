// SPDX-License-Identifier: GPL-3.0-only
#include "Promises.h"

#include <QJsonArray>

#include <algorithm>
#include <utility>

#include "SameMods.h"

namespace PortalAccount {

namespace {

constexpr int kVersion = 1;
// As many as the service takes for one evening.
constexpr int kMost = 50;

}  // namespace

bool sameAsked(const Game& asked, const Game& played)
{
    if (!played.valid())
        return false;
    if (!asked.pack.isEmpty())
        return samePack(asked.pack, played.pack);
    if (asked.name.isEmpty() && !asked.valid())
        return true;
    return asked.name.trimmed().compare(played.name.trimmed(), Qt::CaseInsensitive) == 0 && asked.loader == played.loader &&
           (asked.minecraft.isEmpty() || asked.minecraft == played.minecraft);
}

Promises Promises::read(const QJsonValue& kept, qint64 now)
{
    Promises out;
    const QJsonObject all = kept.toObject();
    out.m_newer = all.value(QStringLiteral("version")).toInt() > kVersion;
    if (out.m_newer)
        return out;
    for (const QJsonValue& value : all.value(QStringLiteral("people")).toArray()) {
        const QJsonObject one = value.toObject();
        One read;
        read.id = one.value(QStringLiteral("id")).toString();
        read.name = one.value(QStringLiteral("name")).toString();
        read.until = static_cast<qint64>(one.value(QStringLiteral("until")).toDouble());
        read.game = Game::read(one.value(QStringLiteral("game")).toObject());
        if (read.until > now)
            out.add(std::move(read), now);
    }
    return out;
}

std::optional<QJsonObject> Promises::json() const
{
    if (m_newer)
        return std::nullopt;
    QJsonArray people;
    for (const One& one : m_all)
        people.append(QJsonObject{ { QStringLiteral("id"), one.id }, { QStringLiteral("name"), one.name }, { QStringLiteral("until"), static_cast<double>(one.until) }, { QStringLiteral("game"), one.game.json() } });
    return QJsonObject{ { QStringLiteral("version"), kVersion }, { QStringLiteral("people"), people } };
}

void Promises::add(One one, qint64 now)
{
    if (one.id.isEmpty())
        return;
    one.until = std::min(one.until, now + kEvening);
    drop(one.id);
    m_all.removeIf([now](const One& old) { return old.until <= now; });
    if (m_all.size() < kMost)
        m_all.append(std::move(one));
}

bool Promises::drop(const QString& id)
{
    return m_all.removeIf([&id](const One& one) { return one.id == id; }) > 0;
}

bool Promises::clear()
{
    return !std::exchange(m_all, {}).isEmpty();
}

QList<Promises::One> Promises::of(const Game& here, qint64 now) const
{
    QList<One> out;
    for (const One& one : m_all) {
        if (one.until > now && sameAsked(one.game, here))
            out.append(one);
    }
    return out;
}

}  // namespace PortalAccount
