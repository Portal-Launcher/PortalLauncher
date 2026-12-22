// SPDX-License-Identifier: GPL-3.0-only
#include "care/GameLedger.h"

#include <QJsonArray>

#include <algorithm>

namespace Care {

namespace {

constexpr int VERSION = 1;

#ifdef Q_OS_WIN
constexpr auto PATHS = Qt::CaseInsensitive;
#else
constexpr auto PATHS = Qt::CaseSensitive;
#endif

bool lies(const QString& program, const QString& folder)
{
    const QString plain = QString(program).replace(QLatin1Char('\\'), QLatin1Char('/'));
    return plain.contains(QLatin1Char('/') + folder + QLatin1Char('/'), PATHS) || plain.startsWith(folder + QLatin1Char('/'), PATHS);
}

}  // namespace

bool GameLedger::knows(const QString& root, const QString& stamp) const
{
    const auto it = m_homes.constFind(root);
    return it != m_homes.constEnd() && !stamp.isEmpty() && it->stamp == stamp;
}

void GameLedger::saw(const QString& root, const Home& home)
{
    Kept& kept = m_homes[root];
    kept.name = home.name;
    kept.stamp = home.stamp;
    kept.majors = home.majors;
    kept.java = home.java;
    kept.needs.clear();
    for (const Need& need : home.needs) {
        kept.needs.append(need.path);
        Thing& thing = m_things[need.path];
        // The days start again: it is needed now.
        const qint64 day = thing.day;
        thing = {};
        thing.day = day;
        thing.kind = need.kind == Need::Kind::Assets ? Thing::Kind::Assets : Thing::Kind::File;
        thing.path = need.path;
        thing.name = need.name;
        thing.sha1 = need.sha1;
        thing.url = need.url;
        thing.size = need.size;
    }
}

void GameLedger::chose(const QString& root, const QString& name, const QString& java)
{
    if (const auto it = m_homes.find(root); it != m_homes.end()) {
        it->name = name;
        it->java = java;
    }
}

void GameLedger::forget(const QString& root)
{
    m_homes.remove(root);
}

void GameLedger::sawJava(const QList<Thing>& there)
{
    QSet<QString> now;
    for (const Thing& one : there) {
        now.insert(one.path);
        const Thing before = m_things.value(one.path);
        Thing& thing = m_things[one.path];
        thing = one;
        thing.kind = Thing::Kind::Java;
        // Another build under the same name starts its days again.
        if (before.sha1 == one.sha1) {
            thing.quiet = before.quiet;
            thing.day = before.day;
        }
    }
    m_things.removeIf([&now](QHash<QString, Thing>::iterator it) { return it->kind == Thing::Kind::Java && !now.contains(it.key()); });
}

void GameLedger::looked(qint64 day, const QStringList& chosen)
{
    QSet<QString> needed;
    QSet<int> majors;
    bool anyJava = false;
    QStringList programs = chosen;
    for (const Kept& home : m_homes) {
        for (const QString& path : home.needs)
            needed.insert(path);
        for (const int major : home.majors)
            majors.insert(major);
        anyJava |= home.majors.isEmpty();
        if (!home.java.isEmpty())
            programs.append(home.java);
    }
    for (Thing& thing : m_things) {
        const bool java = thing.kind == Thing::Kind::Java;
        const bool wanted = java ? anyJava || thing.major <= 0 || majors.contains(thing.major) ||
                                       std::any_of(programs.cbegin(), programs.cend(), [&thing](const QString& p) { return lies(p, thing.path); })
                                 : needed.contains(thing.path);
        if (wanted)
            thing.quiet = 0;
        else if (day > thing.day)
            thing.quiet++;
        thing.day = std::max(thing.day, day);
    }
}

QList<GameLedger::Thing> GameLedger::due() const
{
    QList<Thing> out;
    for (const Thing& thing : m_things) {
        if (thing.quiet >= QuietDays)
            out.append(thing);
    }
    std::sort(out.begin(), out.end(), [](const Thing& a, const Thing& b) { return a.path < b.path; });
    return out;
}

QList<GameLedger::Thing> GameLedger::waiting() const
{
    QList<Thing> out;
    for (const Thing& thing : m_things) {
        if (thing.quiet > 0 && thing.quiet < QuietDays)
            out.append(thing);
    }
    std::sort(out.begin(), out.end(), [](const Thing& a, const Thing& b) { return a.quiet != b.quiet ? a.quiet > b.quiet : a.path < b.path; });
    return out;
}

QStringList GameLedger::away(const QSet<QString>& here) const
{
    QStringList names;
    for (auto it = m_homes.constBegin(); it != m_homes.constEnd(); ++it) {
        if (!here.contains(it.key()))
            names.append(it->name);
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

void GameLedger::settle(const QHash<QString, QString>& stampByRoot)
{
    // Only one made of exactly the same can stand for it, so nothing it needs is lost by forgetting the old address.
    QSet<QString> stamps;
    for (const QString& stamp : stampByRoot)
        stamps.insert(stamp);
    m_homes.removeIf([&](QHash<QString, Kept>::iterator it) { return !stampByRoot.contains(it.key()) && stamps.contains(it->stamp); });
}

QJsonObject GameLedger::toJson() const
{
    QJsonArray things;
    QHash<QString, int> place;
    for (const Thing& thing : m_things) {
        place.insert(thing.path, static_cast<int>(things.size()));
        QJsonObject one{ { "path", thing.path }, { "sha1", thing.sha1 }, { "quiet", thing.quiet }, { "day", thing.day } };
        if (thing.kind != Thing::Kind::File)
            one.insert("kind", thing.kind == Thing::Kind::Java ? "java" : "assets");
        if (!thing.name.isEmpty())
            one.insert("name", thing.name);
        if (!thing.url.isEmpty())
            one.insert("url", thing.url);
        if (thing.size > 0)
            one.insert("size", thing.size);
        if (thing.major > 0)
            one.insert("major", thing.major);
        things.append(one);
    }
    QJsonObject homes;
    for (auto it = m_homes.constBegin(); it != m_homes.constEnd(); ++it) {
        QJsonArray needs;
        for (const QString& path : it->needs) {
            // One that was removed since is not in the list any more; the instance was gone before it was.
            if (const auto at = place.constFind(path); at != place.constEnd())
                needs.append(*at);
        }
        QJsonArray majors;
        for (const int major : it->majors)
            majors.append(major);
        homes.insert(it.key(), QJsonObject{ { "name", it->name }, { "stamp", it->stamp }, { "needs", needs }, { "majors", majors }, { "java", it->java } });
    }
    return { { "version", VERSION }, { "things", things }, { "instances", homes } };
}

bool GameLedger::fromJson(const QJsonObject& json)
{
    if (json.value("version").toInt() != VERSION)
        return false;
    QHash<QString, Thing> things;
    QStringList order;
    for (const auto& value : json.value("things").toArray()) {
        const QJsonObject one = value.toObject();
        Thing thing;
        thing.path = one.value("path").toString();
        const QString kind = one.value("kind").toString();
        thing.kind = kind == QLatin1String("java") ? Thing::Kind::Java : kind == QLatin1String("assets") ? Thing::Kind::Assets : Thing::Kind::File;
        thing.name = one.value("name").toString();
        thing.sha1 = one.value("sha1").toString();
        thing.url = one.value("url").toString();
        thing.size = one.value("size").toInteger();
        thing.major = one.value("major").toInt();
        thing.quiet = one.value("quiet").toInt();
        thing.day = one.value("day").toInteger();
        if (thing.path.isEmpty())
            return false;
        order.append(thing.path);
        things.insert(thing.path, thing);
    }
    QHash<QString, Kept> homes;
    const QJsonObject stored = json.value("instances").toObject();
    for (auto it = stored.constBegin(); it != stored.constEnd(); ++it) {
        const QJsonObject one = it->toObject();
        Kept kept;
        kept.name = one.value("name").toString();
        kept.stamp = one.value("stamp").toString();
        kept.java = one.value("java").toString();
        for (const auto& at : one.value("needs").toArray()) {
            const int i = at.toInt(-1);
            // A list that points nowhere would make needed files look unneeded.
            if (i < 0 || i >= order.size())
                return false;
            kept.needs.append(order.at(i));
        }
        for (const auto& major : one.value("majors").toArray())
            kept.majors.append(major.toInt());
        homes.insert(it.key(), kept);
    }
    m_things = things;
    m_homes = homes;
    return true;
}

}  // namespace Care
