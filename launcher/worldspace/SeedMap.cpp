// SPDX-License-Identifier: GPL-3.0-only
#include "SeedMap.h"

#include <QHash>
#include <QMutex>
#include <QVersionNumber>

// The C headers the seed library asks for, before it is read inside a namespace further down.
#include <inttypes.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <vector>

#include "Blocks.h"

// C, and names of its own for much: Dimension, Pos, Range. They stay in this file.
#ifdef _MSC_VER
#pragma warning(push, 0)
#pragma warning(disable : 4068 4201)
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
namespace {
namespace Cub {
extern "C" {
#include <cubiomes/finders.h>
#include <cubiomes/generator.h>
#include <cubiomes/util.h>
}
}  // namespace Cub
}  // namespace
#ifdef _MSC_VER
#pragma warning(pop)
#else
#pragma GCC diagnostic pop
#endif

namespace WorldSpace {

namespace {

// Above every hill, so a cave biome is never taken for the land over it. In cells of four blocks.
constexpr int ABOVE = 64;

int numberOf(Ground ground)
{
    return ground == Ground::Nether ? Cub::DIM_NETHER : ground == Ground::End ? Cub::DIM_END : Cub::DIM_OVERWORLD;
}

int kindOf(Spot spot)
{
    switch (spot) {
        case Spot::Village:
            return Cub::Village;
        case Spot::Outpost:
            return Cub::Outpost;
        case Spot::Mansion:
            return Cub::Mansion;
        case Spot::Monument:
            return Cub::Monument;
        case Spot::AncientCity:
            return Cub::Ancient_City;
        case Spot::TrialChambers:
            return Cub::Trial_Chambers;
        case Spot::TrailRuins:
            return Cub::Trail_Ruins;
        case Spot::Camp:
            return Cub::Abandoned_Camp;
        case Spot::Stronghold:
            return Cub::Stronghold;
        case Spot::DesertPyramid:
            return Cub::Desert_Pyramid;
        case Spot::JungleTemple:
            return Cub::Jungle_Temple;
        case Spot::Igloo:
            return Cub::Igloo;
        case Spot::SwampHut:
            return Cub::Swamp_Hut;
        case Spot::Shipwreck:
            return Cub::Shipwreck;
        case Spot::RuinedPortal:
            return Cub::Ruined_Portal;
        case Spot::Fortress:
            return Cub::Fortress;
        case Spot::Bastion:
            return Cub::Bastion;
        case Spot::NetherPortal:
            return Cub::Ruined_Portal_N;
        case Spot::EndCity:
            return Cub::End_City;
    }
    return Cub::Village;
}

Ground groundOf(Spot spot)
{
    switch (spot) {
        case Spot::Fortress:
        case Spot::Bastion:
        case Spot::NetherPortal:
            return Ground::Nether;
        case Spot::EndCity:
            return Ground::End;
        default:
            return Ground::Overworld;
    }
}

// Which of the library's versions makes the same land. 0 for one it does not know: a wrong map is worse than none.
int gameOf(const QString& minecraft)
{
    qsizetype rest = 0;
    const QVersionNumber v = QVersionNumber::fromString(minecraft, &rest);
    if (rest != minecraft.size() || v.segmentCount() < 2)
        return 0;
    const int patch = v.microVersion();
    if (v.majorVersion() == 26) {
        switch (v.minorVersion()) {
            case 1:
                return Cub::MC_26_1;
            case 2:
                return Cub::MC_26_2;
            case 3:
                return Cub::MC_26_3;
            case 4:
                return Cub::MC_26_4;
            default:
                return 0;
        }
    }
    if (v.majorVersion() != 1)
        return 0;
    switch (v.minorVersion()) {
        case 7:
            return Cub::MC_1_7;
        case 8:
            return Cub::MC_1_8;
        case 9:
            return Cub::MC_1_9;
        case 10:
            return Cub::MC_1_10;
        case 11:
            return Cub::MC_1_11;
        case 12:
            return Cub::MC_1_12;
        case 13:
            return Cub::MC_1_13;
        case 14:
            return Cub::MC_1_14;
        case 15:
            return Cub::MC_1_15;
        case 16:
            return patch <= 1 ? Cub::MC_1_16_1 : Cub::MC_1_16_5;
        case 17:
            return Cub::MC_1_17;
        case 18:
            return Cub::MC_1_18;
        case 19:
            return patch <= 2 ? Cub::MC_1_19_2 : Cub::MC_1_19_4;
        case 20:
            return Cub::MC_1_20;
        case 21:
            return patch <= 1    ? Cub::MC_1_21_1
                   : patch <= 3  ? Cub::MC_1_21_3
                   : patch == 4  ? Cub::MC_1_21_4
                   : patch == 5  ? Cub::MC_1_21_5
                   : patch <= 8  ? Cub::MC_1_21_6
                   : patch <= 10 ? Cub::MC_1_21_9
                   : patch == 11 ? Cub::MC_1_21_11
                                 : 0;
        default:
            return 0;
    }
}

// Roughly what a biome looks like from above, toned down: land somebody has been to stands out against it.
QRgb colourOf(const QByteArray& biome)
{
    const auto has = [&biome](const char* word) { return biome.contains(word); };
    const BiomeLook look = Blocks::biomeLookOf(biome);
    QRgb c = look.grass;
    if (has("nether_wastes"))
        c = 0xff7a2f2f;
    else if (has("crimson"))
        c = 0xff9c2338;
    else if (has("warped"))
        c = 0xff1f7f78;
    else if (has("soul_sand"))
        c = 0xff5c4a3c;
    else if (has("basalt"))
        c = 0xff58545c;
    else if (has("ocean") || has("river"))
        c = has("frozen") ? 0xff9fb8dc : has("warm") && !has("lukewarm") ? 0xff3fa9c9 : has("lukewarm") ? 0xff3b8fc4 : has("cold") ? 0xff3657a8 : look.water;
    else if (has("badlands"))
        c = has("wooded") ? 0xffa8743f : 0xffc2692f;
    else if (has("desert") || has("beach"))
        c = has("snowy") ? 0xffdfe4e0 : 0xffdbcf94;
    else if (has("ice") || has("snowy_plains") || has("snowy_slopes") || has("frozen_peaks") || has("jagged_peaks") || has("snowy_tundra") || has("snowy_mountains"))
        c = 0xffe6eef2;
    else if (has("grove") && !has("cherry"))
        c = 0xffb9cfc8;
    else if (has("snowy"))
        c = 0xff9dbcae;
    else if (has("stony") || has("windswept_gravelly") || has("stone_shore"))
        c = 0xff8d9095;
    else if (has("mushroom"))
        c = 0xffa58aa8;
    else if (has("cherry"))
        c = 0xffe3a6c4;
    else if (has("pale_garden"))
        c = 0xffa9b0a6;
    else if (has("dark_forest"))
        c = 0xff3f5f2a;
    else if (has("jungle") || has("forest") || has("taiga"))
        c = look.leaves;
    else if (has("swamp"))
        c = 0xff5f6f3c;
    else if (has("the_void") || has("small_end_islands"))
        c = 0xff1d1a2b;
    else if (has("end"))
        c = has("barrens") ? 0xffa9a97c : 0xffd3d59a;
    const auto toned = [](int value, int base) { return (value * 68 + base * 32) / 100; };
    return qRgb(toned(qRed(c), 20), toned(qGreen(c), 18), toned(qBlue(c), 34));
}

int floorDiv(int a, int b)
{
    return a / b - (a % b != 0 && (a < 0) != (b < 0) ? 1 : 0);
}

double away(const SeedPlace& place, int x, int z)
{
    return std::hypot(static_cast<double>(place.x) - x, static_cast<double>(place.z) - z);
}

}  // namespace

std::optional<Ground> groundOf(const QString& dimension)
{
    if (dimension == QLatin1String("minecraft:overworld"))
        return Ground::Overworld;
    if (dimension == QLatin1String("minecraft:the_nether"))
        return Ground::Nether;
    if (dimension == QLatin1String("minecraft:the_end"))
        return Ground::End;
    return std::nullopt;
}

QString wordOf(Spot spot)
{
    switch (spot) {
        case Spot::Village:
            return QStringLiteral("village");
        case Spot::Outpost:
            return QStringLiteral("outpost");
        case Spot::Mansion:
            return QStringLiteral("mansion");
        case Spot::Monument:
            return QStringLiteral("monument");
        case Spot::AncientCity:
            return QStringLiteral("ancient_city");
        case Spot::TrialChambers:
            return QStringLiteral("trial_chambers");
        case Spot::TrailRuins:
            return QStringLiteral("trail_ruins");
        case Spot::Camp:
            return QStringLiteral("abandoned_camp");
        case Spot::Stronghold:
            return QStringLiteral("stronghold");
        case Spot::DesertPyramid:
            return QStringLiteral("desert_pyramid");
        case Spot::JungleTemple:
            return QStringLiteral("jungle_pyramid");
        case Spot::Igloo:
            return QStringLiteral("igloo");
        case Spot::SwampHut:
            return QStringLiteral("swamp_hut");
        case Spot::Shipwreck:
            return QStringLiteral("shipwreck");
        case Spot::RuinedPortal:
        case Spot::NetherPortal:
            return QStringLiteral("ruined_portal");
        case Spot::Fortress:
            return QStringLiteral("fortress");
        case Spot::Bastion:
            return QStringLiteral("bastion");
        case Spot::EndCity:
            return QStringLiteral("end_city");
    }
    return {};
}

// Set up once for a seed, which takes longer than what is asked of it. One thread uses it at a time.
struct SeedMap::Maker {
    Cub::Generator g;
    Cub::SurfaceNoise surface;
    std::array<QRgb, 256> colours{};
    std::array<bool, 256> coloured{};
};

struct SeedMap::Kept {
    QMutex lock;
    std::array<std::vector<std::unique_ptr<Maker>>, 3> free;
    std::once_flag holdsKnown;
    QList<SeedPlace> holds;
};

class SeedMap::Loan {
   public:
    Loan(const SeedMap& map, Ground ground) : m_kept(*map.m_kept), m_at(static_cast<size_t>(ground))
    {
        {
            const QMutexLocker locked(&m_kept.lock);
            auto& free = m_kept.free[m_at];
            if (!free.empty()) {
                m_maker = std::move(free.back());
                free.pop_back();
                return;
            }
        }
        m_maker = std::make_unique<Maker>();
        Cub::setupGenerator(&m_maker->g, map.m_game, map.m_large ? static_cast<uint32_t>(Cub::LARGE_BIOMES) : 0U);
        Cub::applySeed(&m_maker->g, numberOf(ground), static_cast<uint64_t>(map.m_seed));
        if (ground == Ground::End)
            Cub::initSurfaceNoise(&m_maker->surface, Cub::DIM_END, static_cast<uint64_t>(map.m_seed), map.m_game);
    }
    ~Loan()
    {
        const QMutexLocker locked(&m_kept.lock);
        m_kept.free[m_at].push_back(std::move(m_maker));
    }
    Loan(const Loan&) = delete;
    Loan& operator=(const Loan&) = delete;
    Maker& operator*() const { return *m_maker; }
    Maker* operator->() const { return m_maker.get(); }

   private:
    Kept& m_kept;
    size_t m_at;
    std::unique_ptr<Maker> m_maker;
};

SeedMap::SeedMap(qint64 seed, const QString& minecraft, bool large)
    : m_seed(seed), m_game(gameOf(minecraft)), m_large(large), m_kept(std::make_unique<Kept>())
{}

SeedMap::~SeedMap() = default;

bool SeedMap::knows(const QString& minecraft)
{
    return gameOf(minecraft) > 0;
}

bool SeedMap::has(const QString& minecraft, Spot spot)
{
    const int game = gameOf(minecraft);
    Cub::StructureConfig config;
    return game > 0 && (spot == Spot::Stronghold || Cub::getStructureConfig(kindOf(spot), game, &config));
}

bool SeedMap::has(const QString& minecraft, const QByteArray& biome)
{
    const int game = gameOf(minecraft);
    for (int id = 0; game > 0 && id < 256; id++) {
        const char* name = Cub::biomeExists(game, id) ? Cub::biome2str(game, id) : nullptr;
        if (name && biome == QByteArray("minecraft:") + name)
            return true;
    }
    return false;
}

std::optional<qint64> SeedMap::seedFrom(const QString& typed)
{
    const QString text = typed.trimmed();
    if (text.isEmpty())
        return std::nullopt;
    bool number = false;
    const qint64 seed = text.toLongLong(&number);
    if (number)
        return seed;
    quint32 hash = 0;
    for (const QChar c : text)
        hash = hash * 31 + c.unicode();
    return static_cast<qint32>(hash);
}

QImage SeedMap::tile(Ground ground, int level, int x, int z) const
{
    if (!good() || level < 0 || level > FARTHEST)
        return {};
    const Loan maker(*this, ground);
    std::vector<int> ids(static_cast<size_t>(TILE) * TILE, -1);
    const int step = 1 << level;  // cells between two dots
    if (ground == Ground::Overworld && m_game < Cub::MC_1_18) {
        // These versions make land in layers, and a whole square at once is far quicker than its dots.
        int scale = 4;
        int apart = step;
        while (apart >= 4 && scale < 256) {
            scale *= 4;
            apart /= 4;
        }
        const int side = TILE * apart;
        const Cub::Range range{ scale, x * side, z * side, side, side, 0, 1 };
        int* cells = Cub::allocCache(&maker->g, range);
        if (!cells)
            return {};
        if (Cub::genBiomes(&maker->g, cells, range) == 0) {
            for (int row = 0; row < TILE; row++) {
                for (int column = 0; column < TILE; column++)
                    ids[static_cast<size_t>(row) * TILE + column] = cells[static_cast<size_t>(row) * apart * side + static_cast<size_t>(column) * apart];
            }
        }
        std::free(cells);
    } else {
        for (int row = 0; row < TILE; row++) {
            for (int column = 0; column < TILE; column++)
                ids[static_cast<size_t>(row) * TILE + column] = Cub::getBiomeAt(&maker->g, 4, (x * TILE + column) * step, ABOVE, (z * TILE + row) * step);
        }
    }
    QImage out(TILE, TILE, QImage::Format_ARGB32_Premultiplied);
    for (int row = 0; row < TILE; row++) {
        auto* line = reinterpret_cast<QRgb*>(out.scanLine(row));
        for (int column = 0; column < TILE; column++) {
            const int id = ids[static_cast<size_t>(row) * TILE + column];
            if (id < 0 || id > 255) {
                line[column] = 0;
                continue;
            }
            const auto at = static_cast<size_t>(id);
            if (!maker->coloured[at]) {
                maker->coloured[at] = true;
                const char* name = Cub::biome2str(m_game, id);
                maker->colours[at] = name ? colourOf(QByteArray("minecraft:") + name) : qRgb(60, 60, 70);
            }
            line[column] = maker->colours[at];
        }
    }
    return out;
}

QByteArray SeedMap::biomeOfCell(Ground ground, int x, int y, int z) const
{
    if (!good())
        return {};
    const Loan maker(*this, ground);
    const int id = Cub::getBiomeAt(&maker->g, 4, x, y, z);
    const char* name = id < 0 ? nullptr : Cub::biome2str(m_game, id);
    return name ? QByteArray("minecraft:") + name : QByteArray();
}

QByteArray SeedMap::biomeAt(Ground ground, int blockX, int blockZ) const
{
    return biomeOfCell(ground, floorDiv(blockX, 4), ABOVE, floorDiv(blockZ, 4));
}

bool SeedMap::biomeWithin(const QByteArray& biome, int blockX, int blockZ, int reach) const
{
    constexpr int APART = 48;
    for (int z = -reach; z <= reach; z += APART) {
        for (int x = -reach; x <= reach; x += APART) {
            if (biomeAt(Ground::Overworld, blockX + x, blockZ + z) == biome)
                return true;
        }
    }
    return false;
}

SeedPlace SeedMap::spawn() const
{
    if (!good())
        return {};
    const Loan maker(*this, Ground::Overworld);
    const Cub::Pos at = Cub::estimateSpawn(&maker->g, nullptr);
    return { Spot::Village, at.x, at.z };
}

QList<Spot> SeedMap::spotsIn(Ground ground)
{
    switch (ground) {
        case Ground::Nether:
            return { Spot::Fortress, Spot::Bastion, Spot::NetherPortal };
        case Ground::End:
            return { Spot::EndCity };
        default:
            return { Spot::Village,       Spot::Stronghold,   Spot::AncientCity, Spot::TrialChambers, Spot::Mansion,   Spot::Monument,     Spot::Outpost, Spot::TrailRuins,
                     Spot::DesertPyramid, Spot::JungleTemple, Spot::Igloo,       Spot::SwampHut,      Spot::Camp,      Spot::Shipwreck,    Spot::RuinedPortal };
    }
}

QList<SeedPlace> SeedMap::firstStrongholds(int count) const
{
    QList<SeedPlace> out;
    const Loan maker(*this, Ground::Overworld);
    Cub::StrongholdIter next;
    Cub::initFirstStronghold(&next, m_game, static_cast<uint64_t>(m_seed));
    for (int i = 0; i < count; i++) {
        // It says how many come after the one it is at.
        const int left = Cub::nextStronghold(&next, &maker->g);
        out.append({ Spot::Stronghold, next.pos.x, next.pos.z });
        if (left <= 0)
            break;
    }
    return out;
}

// All of them, 128 since 1.9. That takes a second, once.
QList<SeedPlace> SeedMap::strongholds() const
{
    std::call_once(m_kept->holdsKnown, [this] { m_kept->holds = firstStrongholds(128); });
    return m_kept->holds;
}

std::optional<SeedPlace> SeedMap::inRegion(Maker& maker, Spot spot, int regionX, int regionZ) const
{
    const int kind = kindOf(spot);
    Cub::Pos at;
    if (!Cub::getStructurePos(kind, m_game, static_cast<uint64_t>(m_seed), regionX, regionZ, &at))
        return std::nullopt;
    if (!Cub::isViableStructurePos(kind, &maker.g, at.x, at.z, 0))
        return std::nullopt;
    if (spot == Spot::EndCity && !Cub::isViableEndCityTerrain(&maker.g, &maker.surface, at.x, at.z))
        return std::nullopt;
    if (groundOf(spot) == Ground::Overworld && m_game >= Cub::MC_1_18 && !Cub::isViableStructureTerrain(kind, &maker.g, at.x, at.z))
        return std::nullopt;
    return SeedPlace{ spot, at.x, at.z };
}

QList<SeedPlace> SeedMap::within(Ground ground, const QRect& blocks, qsizetype most, const std::atomic_bool* stop, const QList<Spot>& only) const
{
    QList<SeedPlace> out;
    if (!good() || blocks.isEmpty())
        return out;
    const auto stopped = [&] { return out.size() >= most || (stop && stop->load(std::memory_order_relaxed)); };
    const auto wanted = [&only](Spot spot) { return only.isEmpty() || only.contains(spot); };
    if (ground == Ground::Overworld && wanted(Spot::Stronghold)) {
        for (const SeedPlace& hold : strongholds()) {
            if (blocks.contains(hold.x, hold.z) && !stopped())
                out.append(hold);
        }
    }
    const Loan maker(*this, ground);
    for (const Spot spot : spotsIn(ground)) {
        Cub::StructureConfig config;
        if (spot == Spot::Stronghold || !wanted(spot) || !Cub::getStructureConfig(kindOf(spot), m_game, &config))
            continue;
        const int side = config.regionSize * 16;
        for (int rz = floorDiv(blocks.top(), side); rz <= floorDiv(blocks.bottom(), side); rz++) {
            for (int rx = floorDiv(blocks.left(), side); rx <= floorDiv(blocks.right(), side); rx++) {
                if (stopped())
                    return out;
                const auto found = inRegion(*maker, spot, rx, rz);
                if (found && blocks.contains(found->x, found->z))
                    out.append(*found);
            }
        }
    }
    return out;
}

std::optional<SeedPlace> SeedMap::nearest(Spot spot, int x, int z, int reach, const std::function<bool(const SeedPlace&)>& counts, const std::atomic_bool* stop) const
{
    std::optional<SeedPlace> best;
    if (!good())
        return best;
    const auto take = [&](const SeedPlace& place) {
        const double far = away(place, x, z);
        if (far <= reach && (!best || far < away(*best, x, z)) && (!counts || counts(place)))
            best = place;
    };
    if (spot == Spot::Stronghold) {
        // The first ring has three, and the second begins at 4352 blocks.
        const bool inFirst = std::hypot(static_cast<double>(x), static_cast<double>(z)) + reach < 4000;
        const QList<SeedPlace> holds = inFirst ? firstStrongholds(3) : strongholds();
        for (const SeedPlace& hold : holds)
            take(hold);
        return best;
    }
    Cub::StructureConfig config;
    if (!Cub::getStructureConfig(kindOf(spot), m_game, &config))
        return best;
    const Loan maker(*this, groundOf(spot));
    const int side = config.regionSize * 16;
    const int midX = floorDiv(x, side);
    const int midZ = floorDiv(z, side);
    // Rings of regions around where somebody stands. Everything in ring n is at least n - 1 regions away.
    for (int ring = 0; (ring - 1) * side <= reach; ring++) {
        if (best && away(*best, x, z) <= static_cast<double>(ring - 1) * side)
            break;
        for (int dz = -ring; dz <= ring; dz++) {
            const int across = std::abs(dz) == ring ? 1 : std::max(1, 2 * ring);
            for (int dx = -ring; dx <= ring; dx += across) {
                if (stop && stop->load(std::memory_order_relaxed))
                    return std::nullopt;
                if (const auto found = inRegion(*maker, spot, midX + dx, midZ + dz))
                    take(*found);
            }
        }
    }
    return best;
}

}  // namespace WorldSpace
