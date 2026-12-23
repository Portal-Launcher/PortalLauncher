// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <utility>

// The parts of reviews that need neither a network nor a window: what a project is called where they are kept,
// and what its rating says.
namespace Discovery {

// "AANobbMI" → "modrinth:AANobbMI", "cf:238222" → "curseforge:238222". Empty for what is no ID: Discover may only
// know a project by the word in its address.
QString reviewKey(const QString& key);
QString keyFromReview(const QString& project);

// How many recommend a project, of how many who answered.
struct Tally {
    int yes = 0;
    int all = 0;
    bool operator==(const Tally&) const = default;
};
// In percent: never 100 when somebody said no, never 0 when somebody said yes. The service rounds the same way.
int percentOf(const Tally& tally);
// What a page shows of it: { percent, yes, all, lately? }, or nothing while nobody answered.
QVariantMap ratingOf(const Tally& tally, int lately = -1);

// The service's list of how everything is rated: { v, made, r: { project: [yes, all, lately?] }, twins: { curseforge:
// modrinth }, best: { kind: [project] } }. `twins` are the CurseForge projects that are filed under Modrinth's name.
class RatingList {
   public:
    RatingList() = default;
    explicit RatingList(QJsonObject list) : m_list(std::move(list)) {}
    static bool fits(const QJsonObject& list) { return list.value(QLatin1String("v")).toInt() == 1 && list.value(QLatin1String("r")).isObject(); }

    const QJsonObject& json() const { return m_list; }
    // When the service made it, in its own time.
    qint64 made() const { return static_cast<qint64>(m_list.value(QLatin1String("made")).toDouble()); }
    // The names a project is rated under: one where the service knows that the two are the same, both where it does not.
    QStringList under(const QStringList& projects) const;
    Tally tally(const QString& project) const;
    int lately(const QString& project) const;
    // The best rated of a kind, best first.
    QStringList best(const QString& kind) const;

   private:
    QJsonObject m_list;
};

// The same tally with one player's answer as it is now (3 or 2 yes, 1 no, 0 none) in the place of the one in it.
Tally withAnswer(Tally tally, int counted, int now);

}  // namespace Discovery
