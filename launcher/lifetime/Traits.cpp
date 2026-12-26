// SPDX-License-Identifier: GPL-3.0-only
#include "Traits.h"

#include <QCryptographicHash>
#include <QStringList>

#include <algorithm>

namespace Portal::Lifetime {

namespace {

struct Custom {
    const char* id;
    const char* trait;
};
constexpr Custom kCustom[]{
    { "walk_one_cm", "walked" },     { "sprint_one_cm", "walked" },     { "crouch_one_cm", "walked" },
    { "aviate_one_cm", "flown" },    { "boat_one_cm", "sailed" },       { "minecart_one_cm", "ridden" },
    { "horse_one_cm", "ridden" },    { "pig_one_cm", "ridden" },        { "strider_one_cm", "ridden" },
    { "camel_one_cm", "ridden" },    { "happy_ghast_one_cm", "ridden" }, { "nautilus_one_cm", "ridden" },
    // What the game calls walking on water is swimming at the surface. Before 1.13 it was the only swimming it had.
    { "swim_one_cm", "swum" },       { "walk_on_water_one_cm", "swum" }, { "walk_under_water_one_cm", "swum" },
    { "dive_one_cm", "swum" },       { "mob_kills", "killed" },
    { "fish_caught", "fished" },     { "animals_bred", "bred" },        { "traded_with_villager", "traded" },
    { "enchant_item", "enchanted" }, { "sleep_in_bed", "slept" },       { "jump", "jumped" },
    { "raid_win", "raids" },         { "deaths", "deaths" },
};

struct Usual {
    const char* trait;
    // About what an hour of ordinary survival brings.
    double hour;
};
constexpr Usual kUsual[]{
    { "mined", 420 },     { "placed", 210 },      { "crafted", 160 },   { "walked", 330000 }, { "flown", 120000 }, { "sailed", 26000 },
    { "ridden", 14000 },  { "swum", 16000 },      { "killed", 26 },     { "fished", 1.6 },    { "bred", 1.4 },     { "traded", 2.4 },
    { "enchanted", 0.5 }, { "slept", 0.7 },       { "jumped", 520 },    { "raids", 0.015 },   { "advancements", 0.6 },
};

// Not traits: how long the counts took, in seconds, those of building in every mode and all the others in survival.
constexpr const char* kCountedTime = "counted";
constexpr const char* kBuiltTime = "built";

// The counts as they are sent, and beside the hours how long they took.
QJsonObject statsOf(const QHash<QString, double>& counts, QJsonObject& hours)
{
    QJsonObject out;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        if (it.value() >= 1)
            (it.key() == QLatin1String(kCountedTime) || it.key() == QLatin1String(kBuiltTime) ? hours : out).insert(it.key(), static_cast<qint64>(it.value()));
    }
    return out;
}

struct First {
    const char* advancement;
    const char* key;
};
constexpr First kFirsts[]{
    { "minecraft:story/mine_diamond", "diamonds" },       { "minecraft:story/enter_the_nether", "nether" },
    { "minecraft:story/enter_the_end", "end" },           { "minecraft:end/kill_dragon", "dragon" },
    { "minecraft:end/elytra", "elytra" },                 { "minecraft:nether/summon_wither", "wither" },
    { "minecraft:nether/create_beacon", "beacon" },       { "minecraft:nether/obtain_ancient_debris", "netherite" },
    { "minecraft:story/root", "world" },
};

}  // namespace

QHash<QString, double> traitsOf(const GameStats::Place& place)
{
    QHash<QString, double> out;
    const auto put = [&out](const char* key, double n) {
        if (n > 0)
            out[QString::fromLatin1(key)] += n;
    };
    // Creative builds are building, and nothing else: flight and blocks broken there are not feats.
    const bool creative = place.mode == QLatin1String("creative") || place.mode == QLatin1String("spectator");
    // The time these counts are from, for what an hour brings: hours on a server, or in a world that is gone, bring none.
    const double clock = std::clamp(GameStats::playedSeconds(place.custom), 0.0, 4e8);
    put(kBuiltTime, clock);
    if (!creative)
        put(kCountedTime, clock);
    put("placed", place.totals.value(QStringLiteral("placed")));
    if (creative)
        return out;
    put("mined", place.totals.value(QStringLiteral("mined")));
    put("crafted", place.totals.value(QStringLiteral("crafted")));
    for (const Custom& one : kCustom)
        put(one.trait, place.custom.value(QLatin1String("minecraft:") + QLatin1String(one.id)));
    put("advancements", static_cast<double>(place.advancements.size()));
    return out;
}

QString firstOf(const QString& advancement)
{
    for (const First& one : kFirsts) {
        if (advancement == QLatin1String(one.advancement))
            return QString::fromLatin1(one.key);
    }
    return {};
}

QString lineageOf(qint64 seed, qint64 first)
{
    if (seed == 0 && first <= 0)
        return {};
    // A world from before advancements were dated has its seed. Not its name: that is changed with a click.
    const QString said = QString::number(seed) + QLatin1Char('|') + (first > 0 ? QString::number(first / 1000) : QString());
    return QString::fromLatin1(QCryptographicHash::hash(said.toUtf8(), QCryptographicHash::Sha256).toHex().left(12));
}

WorldSeen seenIn(const GameStats::Place& place, const QString& player, const QString& lineage)
{
    WorldSeen out{ lineage, player, 0, 0, place.lastPlayed, traitsOf(place), {} };
    if (place.kind == QLatin1String("world")) {
        out.bare = lineageOf(place.seed, 0);
        out.clock = static_cast<qint64>(std::clamp(GameStats::playedSeconds(place.custom), 0.0, 4e8));
    }
    for (const GameStats::Advancement& one : place.advancements) {
        if (one.at > 0 && (out.first == 0 || one.at < out.first))
            out.first = one.at;
    }
    return out;
}

QStringList standOut(const QHash<QString, double>& counts, double hours, int count)
{
    QList<QPair<double, QString>> order;
    for (const Usual& one : kUsual) {
        const double n = counts.value(QString::fromLatin1(one.trait));
        // Seven fish in the first hour is luck.
        const double usual = one.hour * std::max(hours, 8.0);
        if (n >= std::max(usual * 0.5, one.hour * 6))
            order.append({ -n / usual, QString::fromLatin1(one.trait) });
    }
    std::stable_sort(order.begin(), order.end());
    QStringList out;
    for (const auto& [rate, key] : std::as_const(order)) {
        if (out.size() < count)
            out.append(key);
    }
    return out;
}

QJsonObject cardOf(const Life& life)
{
    const auto n = [](double value) { return QJsonValue(static_cast<qint64>(value)); };
    QJsonObject out;
    if (life.total > 0) {
        QJsonObject years;
        for (auto it = life.years.cbegin(); it != life.years.cend(); ++it) {
            if (it.value() >= 60)
                years.insert(QString::number(it.key()), it.value());
        }
        QJsonObject hours{ { QStringLiteral("total"), life.total }, { QStringLiteral("since"), life.since }, { QStringLiteral("years"), years } };
        statsOf(life.counts, hours);
        out.insert(QStringLiteral("hours"), hours);
    }
    QJsonArray best;
    for (const QString& key : standOut(life.counts, static_cast<double>(life.total) / 3600, 4))
        best.append(QJsonObject{ { QStringLiteral("key"), key }, { QStringLiteral("n"), n(life.counts.value(key)) } });
    if (!best.isEmpty())
        out.insert(QStringLiteral("best"), best);

    QList<QPair<qint64, QString>> dates;
    for (auto it = life.firsts.cbegin(); it != life.firsts.cend(); ++it)
        dates.append({ it.value(), it.key() });
    std::sort(dates.begin(), dates.end());
    QJsonArray firstsOut;
    for (const auto& [at, key] : std::as_const(dates)) {
        if (firstsOut.size() < 9)
            firstsOut.append(QJsonObject{ { QStringLiteral("key"), key }, { QStringLiteral("at"), at } });
    }
    if (!firstsOut.isEmpty())
        out.insert(QStringLiteral("firsts"), firstsOut);

    QList<QPair<qint64, QString>> order;
    for (auto it = life.packs.cbegin(); it != life.packs.cend(); ++it) {
        // An hour, as the page says: a pack somebody only looked into is nobody's business.
        if (it.value() >= 60 * 60)
            order.append({ -it.value(), it.key() });
    }
    std::sort(order.begin(), order.end());
    QJsonArray packs;
    for (const auto& [seconds, key] : std::as_const(order)) {
        if (packs.size() == 12)
            break;
        QJsonObject pack{ { QStringLiteral("key"), key }, { QStringLiteral("seconds"), -seconds } };
        const QJsonObject stats = statsOf(life.packCounts.value(key), pack);
        if (!stats.isEmpty())
            pack.insert(QStringLiteral("stats"), stats);
        packs.append(pack);
    }
    if (!packs.isEmpty())
        out.insert(QStringLiteral("packs"), packs);
    QJsonObject unsaid;
    const QJsonObject stats = statsOf(life.counts, unsaid);
    if (!stats.isEmpty())
        out.insert(QStringLiteral("stats"), stats);
    return out;
}

}  // namespace Portal::Lifetime
