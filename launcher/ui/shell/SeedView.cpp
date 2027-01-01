// SPDX-License-Identifier: GPL-3.0-only
#include "SeedView.h"

#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QLocale>
#include <QRandomGenerator>
#include <QThread>
#include <QThreadPool>
#include <QtQml>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

#include "InstanceItem.h"
#include "ShellNotice.h"
#include "WorldMapImages.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "worldspace/Nbt.h"
#include "worldspace/WorldFiles.h"

namespace Portal {

using namespace WorldSpace;

namespace {

constexpr int REACH = 20000;
constexpr int MOST_MARKS = 300;

QString nameOf(Spot spot)
{
    switch (spot) {
        case Spot::Village:
            return SeedView::tr("Village");
        case Spot::Outpost:
            return SeedView::tr("Pillager outpost");
        case Spot::Mansion:
            return SeedView::tr("Woodland mansion");
        case Spot::Monument:
            return SeedView::tr("Ocean monument");
        case Spot::AncientCity:
            return SeedView::tr("Ancient city");
        case Spot::TrialChambers:
            return SeedView::tr("Trial chambers");
        case Spot::TrailRuins:
            return SeedView::tr("Trail ruins");
        case Spot::Camp:
            return SeedView::tr("Abandoned camp");
        case Spot::Stronghold:
            return SeedView::tr("Stronghold");
        case Spot::DesertPyramid:
            return SeedView::tr("Desert pyramid");
        case Spot::JungleTemple:
            return SeedView::tr("Jungle temple");
        case Spot::Igloo:
            return SeedView::tr("Igloo");
        case Spot::SwampHut:
            return SeedView::tr("Witch hut");
        case Spot::Shipwreck:
            return SeedView::tr("Shipwreck");
        case Spot::RuinedPortal:
        case Spot::NetherPortal:
            return SeedView::tr("Ruined portal");
        case Spot::Fortress:
            return SeedView::tr("Nether fortress");
        case Spot::Bastion:
            return SeedView::tr("Bastion");
        case Spot::EndCity:
            return SeedView::tr("End city");
    }
    return {};
}

QString iconOf(Spot spot)
{
    switch (spot) {
        case Spot::Village:
            return QStringLiteral("wheat");
        case Spot::Outpost:
            return QStringLiteral("flag");
        case Spot::Mansion:
            return QStringLiteral("castle");
        case Spot::Monument:
            return QStringLiteral("waves");
        case Spot::AncientCity:
            return QStringLiteral("skull");
        case Spot::TrialChambers:
            return QStringLiteral("key-round");
        case Spot::TrailRuins:
            return QStringLiteral("pickaxe");
        case Spot::Camp:
            return QStringLiteral("tent");
        case Spot::Stronghold:
            return QStringLiteral("eye");
        case Spot::DesertPyramid:
            return QStringLiteral("pyramid");
        case Spot::JungleTemple:
            return QStringLiteral("tree-palm");
        case Spot::Igloo:
            return QStringLiteral("snowflake");
        case Spot::SwampHut:
            return QStringLiteral("flask-conical");
        case Spot::Shipwreck:
            return QStringLiteral("ship");
        case Spot::RuinedPortal:
        case Spot::NetherPortal:
            return QStringLiteral("door-open");
        case Spot::Fortress:
            return QStringLiteral("flame");
        case Spot::Bastion:
            return QStringLiteral("gem");
        case Spot::EndCity:
            return QStringLiteral("building-2");
    }
    return {};
}

// "minecraft:old_growth_pine_taiga" as the game writes it: "Old Growth Pine Taiga"
QString titled(const QByteArray& id)
{
    QStringList words = QString::fromLatin1(id).section(QLatin1Char(':'), -1).split(QLatin1Char('_'), Qt::SkipEmptyParts);
    for (QString& word : words) {
        if (word != QLatin1String("of") && word != QLatin1String("the"))
            word[0] = word.at(0).toUpper();
    }
    return words.join(QLatin1Char(' '));
}

// How far and which way, for somebody who walks. North is towards smaller z.
QString wayTo(double dx, double dz)
{
    const double away = std::hypot(dx, dz);
    if (away < 48)
        return SeedView::tr("Right here");
    const int step = away < 1000 ? 10 : 100;
    const QString blocks = QLocale().toString(static_cast<int>(std::round(away / step)) * step);
    switch ((static_cast<int>(std::round(std::atan2(dx, -dz) / (std::numbers::pi / 4))) + 8) % 8) {
        case 0:
            return SeedView::tr("%1 blocks north").arg(blocks);
        case 1:
            return SeedView::tr("%1 blocks northeast").arg(blocks);
        case 2:
            return SeedView::tr("%1 blocks east").arg(blocks);
        case 3:
            return SeedView::tr("%1 blocks southeast").arg(blocks);
        case 4:
            return SeedView::tr("%1 blocks south").arg(blocks);
        case 5:
            return SeedView::tr("%1 blocks southwest").arg(blocks);
        case 6:
            return SeedView::tr("%1 blocks west").arg(blocks);
        default:
            return SeedView::tr("%1 blocks northwest").arg(blocks);
    }
}

QString saidOf(SeedAgreement::Word word)
{
    switch (word) {
        case SeedAgreement::Word::Same:
            return QStringLiteral("same");
        case SeedAgreement::Word::Partly:
            return QStringLiteral("partly");
        case SeedAgreement::Word::Moved:
            return QStringLiteral("moved");
        case SeedAgreement::Word::Different:
            return QStringLiteral("different");
        default:
            return QStringLiteral("untested");
    }
}

void stop(std::shared_ptr<std::atomic_bool>& flag)
{
    if (flag)
        *flag = true;
    flag.reset();
}

constexpr std::array GROUNDS{ "minecraft:overworld", "minecraft:the_nether", "minecraft:the_end" };

// Those worth starting near. Which of them there are depends on the version.
constexpr std::array NEARBY{ "cherry_grove", "flower_forest", "mushroom_fields", "pale_garden",  "meadow",          "plains",      "sunflower_plains", "forest",
                             "birch_forest", "dark_forest",   "taiga",           "old_growth_pine_taiga", "snowy_plains", "ice_spikes", "jungle", "bamboo_jungle",
                             "savanna",      "desert",        "badlands",        "swamp",        "mangrove_swamp",  "warm_ocean" };

}  // namespace

// Goes on by itself on its threads; the view only looks in.
struct SeedView::Search {
    std::atomic_bool stop{ false };
    std::atomic_int tried{ 0 };
};

SeedView::SeedView(QObject* parent) : QObject(parent)
{
    // The instance and the world are both set before anything starts.
    m_begin.setSingleShot(true);
    m_begin.setInterval(0);
    connect(&m_begin, &QTimer::timeout, this, &SeedView::begin);
    m_count.setInterval(150);
    connect(&m_count, &QTimer::timeout, this, &SeedView::searchMoved);
}

SeedView::~SeedView()
{
    stop(m_reading);
    stop(m_lookingStop);
    stop(m_markingStop);
    if (m_search)
        m_search->stop = true;
}

void SeedView::registerTypes(const char* uri)
{
    qmlRegisterType<SeedView>(uri, 1, 0, "SeedView");
}

QObject* SeedView::instance() const
{
    return m_item;
}

void SeedView::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    m_item = item;
    emit targetChanged();
    m_begin.start();
}

void SeedView::setFolder(const QString& folder)
{
    if (folder == m_folder)
        return;
    m_folder = folder;
    emit targetChanged();
    m_begin.start();
}

void SeedView::setOn(bool on)
{
    if (on == m_on)
        return;
    m_on = on;
    emit targetChanged();
    m_begin.start();
}

void SeedView::drop()
{
    stop(m_reading);
    stop(m_lookingStop);
    stop(m_markingStop);
    m_map.reset();
    m_known.reset();
    m_pictures.clear();
    m_dimensions.clear();
    m_places.clear();
    m_marks.clear();
    m_looking = false;
}

void SeedView::begin()
{
    drop();
    stopSearch();
    auto* game = m_item ? m_item->instance() : nullptr;
    if (!m_on || !game) {
        m_state = QStringLiteral("off");
    } else if (m_folder.isEmpty()) {
        m_minecraft = game->getPackProfile() ? game->getPackProfile()->getComponentVersion(QStringLiteral("net.minecraft")) : QString();
        m_state = SeedMap::knows(m_minecraft) ? QStringLiteral("none") : QStringLiteral("version");
    } else {
        m_state = QStringLiteral("reading");
        const QString world = QDir(game->worldDir()).filePath(m_folder);
        m_reading = std::make_shared<std::atomic_bool>(false);
        QThreadPool::globalInstance()->start([self = QPointer(this), quit = m_reading, world] {
            const LevelFacts facts = readLevel(world);
            const LandType type = landTypeOf(world);
            QString state = QStringLiteral("ready");
            auto map = std::make_shared<SeedMap>(facts.seed, facts.minecraft, type == LandType::Large);
            auto known = std::make_shared<Known>();
            if (!facts.valid || facts.seed == 0) {
                state = QStringLiteral("seed");
            } else if (type == LandType::Flat) {
                state = QStringLiteral("flat");
            } else if (!map->good()) {
                state = QStringLiteral("version");
            } else {
                const Content content = contentOf(world, quit.get());
                for (const Dimension& one : content.dimensions) {
                    const auto ground = groundOf(one.id);
                    if (!ground || one.leftBehind)
                        continue;
                    known->agreements.insert(one.id, agreementOf(*map, *ground, one.land, quit.get()));
                    Trodden trodden;
                    for (const RegionFile& file : one.land) {
                        if (*quit)
                            return;
                        trodden.add(file);
                    }
                    known->trodden.insert(one.id, trodden);
                }
            }
            QMetaObject::invokeMethod(
                qApp,
                [self, quit, state, map, known, minecraft = facts.minecraft] {
                    if (!self || *quit)
                        return;
                    self->m_minecraft = minecraft;
                    self->m_state = state;
                    if (state == QLatin1String("ready")) {
                        self->m_known = known;
                        self->take(map);
                    }
                    emit self->changed();
                },
                Qt::QueuedConnection);
        });
    }
    emit changed();
    emit placesChanged();
    emit marksChanged();
}

void SeedView::take(const std::shared_ptr<SeedMap>& map)
{
    m_map = map;
    m_pictures = WorldMapImages::lend(map);
}

int SeedView::ground(const QString& dimension) const
{
    const auto ground = groundOf(dimension);
    return m_map && ground ? static_cast<int>(*ground) : -1;
}

QString SeedView::agreement(const QString& dimension) const
{
    return m_known ? saidOf(m_known->agreements.value(dimension).word()) : QStringLiteral("untested");
}

void SeedView::look(const QString& dimension, double x, double z, bool fresh)
{
    stop(m_lookingStop);
    const auto ground = groundOf(dimension);
    if (!m_map || !ground) {
        m_places.clear();
        m_looking = false;
        emit placesChanged();
        return;
    }
    m_looking = true;
    emit placesChanged();
    m_lookingStop = std::make_shared<std::atomic_bool>(false);
    QThreadPool::globalInstance()->start([self = QPointer(this), quit = m_lookingStop, map = m_map, known = m_known, ground = *ground, dimension, x, z, fresh] {
        struct Near {
            SeedPlace place;
            double away = 0;
            bool seen = false;
        };
        const Trodden trodden = known ? known->trodden.value(dimension) : Trodden();
        const auto seen = [&trodden](const SeedPlace& place) { return trodden.has(place.x >> 4, place.z >> 4); };
        QList<Near> near;
        for (const Spot spot : SeedMap::spotsIn(ground)) {
            const auto place = map->nearest(
                spot, static_cast<int>(x), static_cast<int>(z), REACH, [&](const SeedPlace& one) { return !fresh || !seen(one); }, quit.get());
            if (*quit)
                return;
            if (place)
                near.append({ *place, std::hypot(place->x - x, place->z - z), seen(*place) });
        }
        std::sort(near.begin(), near.end(), [](const Near& a, const Near& b) { return a.away < b.away; });
        QMetaObject::invokeMethod(
            qApp,
            [self, quit, near, x, z] {
                if (!self || *quit)
                    return;
                self->m_places.clear();
                for (const Near& one : near) {
                    self->m_places.append(QVariantMap{ { "kind", WorldSpace::wordOf(one.place.spot) },
                                                       { "name", nameOf(one.place.spot) },
                                                       { "icon", iconOf(one.place.spot) },
                                                       { "x", one.place.x },
                                                       { "z", one.place.z },
                                                       { "where", wayTo(one.place.x - x, one.place.z - z) },
                                                       { "seen", one.seen } });
                }
                self->m_looking = false;
                emit self->placesChanged();
            },
            Qt::QueuedConnection);
    });
}

void SeedView::mark(const QString& dimension, const QString& kind, double x0, double z0, double x1, double z1)
{
    stop(m_markingStop);
    const auto ground = groundOf(dimension);
    if (!m_map || !ground)
        return;
    const QList<Spot> spots = SeedMap::spotsIn(*ground);
    const auto spot = std::find_if(spots.cbegin(), spots.cend(), [&kind](Spot one) { return WorldSpace::wordOf(one) == kind; });
    if (spot == spots.cend())
        return;
    m_markingStop = std::make_shared<std::atomic_bool>(false);
    const QRect blocks(QPoint(static_cast<int>(x0), static_cast<int>(z0)), QPoint(static_cast<int>(x1), static_cast<int>(z1)));
    QThreadPool::globalInstance()->start([self = QPointer(this), quit = m_markingStop, map = m_map, known = m_known, ground = *ground, spot = *spot, dimension, blocks] {
        const Trodden trodden = known ? known->trodden.value(dimension) : Trodden();
        const QList<SeedPlace> places = map->within(ground, blocks, MOST_MARKS, quit.get(), { spot });
        if (*quit)
            return;
        QVariantList marks;
        for (const SeedPlace& place : places)
            marks.append(QVariantMap{ { "x", place.x }, { "z", place.z }, { "icon", iconOf(spot) }, { "seen", trodden.has(place.x >> 4, place.z >> 4) } });
        QMetaObject::invokeMethod(
            qApp,
            [self, quit, marks] {
                if (!self || *quit)
                    return;
                self->m_marks = marks;
                emit self->marksChanged();
            },
            Qt::QueuedConnection);
    });
}

void SeedView::unmark()
{
    stop(m_markingStop);
    if (m_marks.isEmpty())
        return;
    m_marks.clear();
    emit marksChanged();
}

QString SeedView::biome(const QString& dimension, double x, double z) const
{
    const auto ground = groundOf(dimension);
    return m_map && ground ? titled(m_map->biomeAt(*ground, static_cast<int>(std::floor(x)), static_cast<int>(std::floor(z)))) : QString();
}

void SeedView::copy(const QString& text, const QString& said)
{
    QGuiApplication::clipboard()->setText(text);
    say(QStringLiteral("success"), said, text);
}

void SeedView::type(const QString& seed)
{
    if (!m_on || !m_folder.isEmpty() || !SeedMap::knows(m_minecraft))
        return;
    drop();
    stopSearch();
    const auto number = SeedMap::seedFrom(seed);
    m_state = number ? QStringLiteral("ready") : QStringLiteral("none");
    if (number) {
        take(std::make_shared<SeedMap>(*number, m_minecraft));
        const SeedPlace spawn = m_map->spawn();
        int index = 0;
        for (const char* id : GROUNDS) {
            const QString name = QString::fromLatin1(id);
            const int shrink = groundOf(name) == Ground::Nether ? 8 : 1;
            const bool end = groundOf(name) == Ground::End;
            const int x = end ? 0 : spawn.x / shrink;
            const int z = end ? 0 : spawn.z / shrink;
            constexpr int ROUND = 4;  // regions each way that "the whole map" shows
            m_dimensions.append(QVariantMap{ { "index", index++ },
                                             { "id", name },
                                             { "name", nameOfDimension(name) },
                                             { "regions", 1 },
                                             { "left", false },
                                             { "minX", x / 512 - ROUND },
                                             { "minZ", z / 512 - ROUND },
                                             { "maxX", x / 512 + ROUND },
                                             { "maxZ", z / 512 + ROUND },
                                             { "spawnX", x },
                                             { "spawnZ", z },
                                             { "player", false } });
        }
    }
    emit changed();
    emit placesChanged();
    emit marksChanged();
}

void SeedView::roll()
{
    type(QString::number(static_cast<qint64>(QRandomGenerator::global()->generate64())));
}

QVariantList SeedView::wishes() const
{
    QVariantList out;
    for (const Spot spot : SeedMap::spotsIn(Ground::Overworld)) {
        // A stronghold is never closer to the middle than 1280 blocks.
        if (spot != Spot::Stronghold && SeedMap::has(m_minecraft, spot))
            out.append(QVariantMap{ { "value", WorldSpace::wordOf(spot) }, { "label", nameOf(spot) }, { "icon", iconOf(spot) } });
    }
    return out;
}

QVariantList SeedView::biomes() const
{
    QVariantList out;
    for (const char* name : NEARBY) {
        const QByteArray id = QByteArray("minecraft:") + name;
        if (SeedMap::has(m_minecraft, id))
            out.append(QVariantMap{ { "value", QString::fromLatin1(id) }, { "label", titled(id) } });
    }
    return out;
}

void SeedView::search(const QStringList& kinds, const QString& biome, int reach)
{
    stopSearch();
    QList<Spot> spots;
    for (const Spot spot : SeedMap::spotsIn(Ground::Overworld)) {
        if (kinds.contains(WorldSpace::wordOf(spot)))
            spots.append(spot);
    }
    if (!m_on || !m_folder.isEmpty() || !SeedMap::knows(m_minecraft) || (spots.isEmpty() && biome.isEmpty()))
        return;
    // The ones there are fewest of first: most seeds fall at them, before the longer looks.
    const auto rare = [](Spot spot) { return spot == Spot::Mansion ? 0 : spot == Spot::Stronghold ? 1 : spot == Spot::AncientCity || spot == Spot::Monument ? 2 : 3; };
    std::stable_sort(spots.begin(), spots.end(), [&rare](Spot a, Spot b) { return rare(a) < rare(b); });
    m_search = std::make_shared<Search>();
    m_count.start();
    emit searchMoved();
    // One is left for whatever else this PC is doing.
    const int threads = std::clamp(QThread::idealThreadCount() - 1, 1, 8);
    for (int i = 0; i < threads; i++) {
        QThreadPool::globalInstance()->start([self = QPointer(this), search = m_search, minecraft = m_minecraft, spots, biome = biome.toLatin1(), reach] {
            QRandomGenerator dice(QRandomGenerator::global()->generate());
            while (!search->stop) {
                const SeedMap map(static_cast<qint64>(dice.generate64()), minecraft);
                search->tried++;
                // Spawn is close to the middle as good as always, and finding out where takes longest: so it comes last.
                const bool near = std::all_of(spots.cbegin(), spots.cend(), [&](Spot spot) { return map.nearest(spot, 0, 0, reach + 400, {}, &search->stop).has_value(); });
                if (!near || search->stop)
                    continue;
                const SeedPlace spawn = map.spawn();
                if (!biome.isEmpty() && !map.biomeWithin(biome, spawn.x, spawn.z, std::min(reach, 300)))
                    continue;
                if (!std::all_of(spots.cbegin(), spots.cend(), [&](Spot spot) { return map.nearest(spot, spawn.x, spawn.z, reach, {}, &search->stop).has_value(); }))
                    continue;
                if (search->stop.exchange(true))
                    return;
                QMetaObject::invokeMethod(
                    qApp,
                    [self, search, seed = map.seed()] {
                        // Stopped by hand in the meantime, or another one runs.
                        if (!self || self->m_search != search)
                            return;
                        self->type(QString::number(seed));
                        emit self->found();
                    },
                    Qt::QueuedConnection);
                return;
            }
        });
    }
}

int SeedView::tried() const
{
    return m_search ? m_search->tried.load() : 0;
}

void SeedView::stopSearch()
{
    if (!m_search)
        return;
    m_search->stop = true;
    m_search.reset();
    m_count.stop();
    emit searchMoved();
}

}  // namespace Portal
