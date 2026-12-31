// SPDX-License-Identifier: GPL-3.0-only
#include "Stake.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

#include "shots/ShotBook.h"
#include "stats/GameStats.h"

namespace Portal::Stake {

namespace {

constexpr int kAtMostMs = 1500;

struct Words {
    Q_DECLARE_TR_FUNCTIONS(Portal::Stake)
};

void sortWorlds(QList<Inside::World>& worlds)
{
    std::stable_sort(worlds.begin(), worlds.end(), [](const Inside::World& a, const Inside::World& b) { return a.hours > b.hours; });
}

// Everybody who played there has a file named after them. Friends who came along played the same evenings, so the longest
// counts and not the sum.
int hoursIn(const QString& world, QString* name)
{
    QSet<QString> players;
    for (const char* folder : { "players/stats", "stats" }) {
        const QStringList files = QDir(QDir(world).filePath(QString::fromLatin1(folder))).entryList({ QStringLiteral("*.json") }, QDir::Files);
        for (const QString& file : files)
            players.insert(QFileInfo(file).completeBaseName());
    }
    double longest = 0;
    for (const QString& uuid : std::as_const(players)) {
        const GameStats::Place place = GameStats::readWorld(world, { uuid }, nullptr, 1);
        *name = place.name;
        longest = std::max(longest, GameStats::playedSeconds(place.custom));
    }
    return static_cast<int>(longest / 3600);
}

}  // namespace

void Inside::add(const Inside& other)
{
    worlds.append(other.worlds);
    sortWorlds(worlds);
    pictures += other.pictures;
}

Inside look(const QString& instanceRoot, const QString& gameRoot)
{
    QElapsedTimer since;
    since.start();
    Inside inside;

    Shots::Book book(instanceRoot);
    book.load();
    const QDir pictures(QDir(gameRoot).filePath(QStringLiteral("screenshots")));
    for (const QString& path : book.starred()) {
        if (QFileInfo::exists(pictures.filePath(path)))
            inside.pictures++;
    }

    const QDir saves(QDir(gameRoot).filePath(QStringLiteral("saves")));
    // The ones played last first: with very many worlds the time runs out over old ones.
    const QStringList folders = saves.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (const QString& folder : folders) {
        if (since.elapsed() > kAtMostMs)
            break;
        const QString world = saves.filePath(folder);
        if (!QFileInfo::exists(QDir(world).filePath(QStringLiteral("level.dat"))))
            continue;
        QString name = folder;
        const int hours = hoursIn(world, &name);
        if (hours >= kHoursWorthAsking)
            inside.worlds.append({ name, hours });
    }
    sortWorlds(inside.worlds);
    return inside;
}

QString said(const Inside& inside, bool many)
{
    if (inside.nothing())
        return {};
    const auto named = [&](int at) {
        return Words::tr("%1 (%2)").arg(inside.worlds.at(at).name, Words::tr("%n hours", nullptr, inside.worlds.at(at).hours));
    };
    QString worlds;
    const int count = static_cast<int>(inside.worlds.size());
    if (count == 1)
        worlds = Words::tr("the world %1").arg(named(0));
    else if (count == 2)
        worlds = Words::tr("the worlds %1 and %2").arg(named(0), named(1));
    else if (count > 2)
        worlds = Words::tr("the world %1 and %n others you played for a long time", nullptr, count - 1).arg(named(0));
    const QString pictures = inside.pictures > 0 ? Words::tr("%n favorite screenshots", nullptr, inside.pictures) : QString();
    const QString all = worlds.isEmpty() ? pictures : pictures.isEmpty() ? worlds : Words::tr("%1, and %2").arg(worlds, pictures);
    return many ? Words::tr("They hold %1.").arg(all) : Words::tr("It holds %1.").arg(all);
}

}  // namespace Portal::Stake
