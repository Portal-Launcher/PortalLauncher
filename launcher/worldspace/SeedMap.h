// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QRect>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

// What Minecraft makes from a seed: which biome is where, and the places it puts there. Worked out, not read, so it
// also knows the land nobody has been to. Only for a world Minecraft makes by itself; SeedCheck says whether one is.
// Any thread.
namespace WorldSpace {

enum class Ground { Overworld, Nether, End };
std::optional<Ground> groundOf(const QString& dimension);

enum class Spot {
    Village,
    Outpost,
    Mansion,
    Monument,
    AncientCity,
    TrialChambers,
    TrailRuins,
    Camp,
    Stronghold,
    DesertPyramid,
    JungleTemple,
    Igloo,
    SwampHut,
    Shipwreck,
    RuinedPortal,
    Fortress,
    Bastion,
    NetherPortal,
    EndCity,
};
QString wordOf(Spot spot);

struct SeedPlace {
    Spot spot = Spot::Village;
    int x = 0;
    int z = 0;
    bool operator==(const SeedPlace&) const = default;
};

class SeedMap {
   public:
    // `minecraft` is a release, as "1.21.4". `large` is the world type Large Biomes.
    SeedMap(qint64 seed, const QString& minecraft, bool large = false);
    ~SeedMap();
    SeedMap(const SeedMap&) = delete;
    SeedMap& operator=(const SeedMap&) = delete;

    // Whether Portal can tell for this version. Everything else is empty without it.
    static bool knows(const QString& minecraft);
    static bool has(const QString& minecraft, Spot spot);
    static bool has(const QString& minecraft, const QByteArray& biome);
    bool good() const { return m_game > 0; }
    qint64 seed() const { return m_seed; }

    // The seed a player typed, read as the game reads it: a number, or any other text by its Java hash. Nothing for none.
    static std::optional<qint64> seedFrom(const QString& typed);

    // A square of the map, numbered as those of MapBook: at level 0 it is 512 blocks wide, each level up doubles that.
    // It has a dot for every four blocks of level 0.
    QImage tile(Ground ground, int level, int x, int z) const;
    static constexpr int TILE = 128;
    static constexpr int FARTHEST = 7;

    // "minecraft:cherry_grove", as seen from above, or at a cell of 4 by 4 by 4 blocks.
    QByteArray biomeAt(Ground ground, int blockX, int blockZ) const;
    QByteArray biomeOfCell(Ground ground, int x, int y, int z) const;

    // Whether a biome comes up within so many blocks. It looks every 48.
    bool biomeWithin(const QByteArray& biome, int blockX, int blockZ, int reach) const;

    // About where a new player comes in. The game looks for a dry spot near it.
    SeedPlace spawn() const;

    static QList<Spot> spotsIn(Ground ground);
    QList<SeedPlace> within(Ground ground, const QRect& blocks, qsizetype most, const std::atomic_bool* stop = nullptr, const QList<Spot>& only = {}) const;
    // The nearest one that `counts`, no further than `reach` blocks.
    std::optional<SeedPlace> nearest(Spot spot, int x, int z, int reach, const std::function<bool(const SeedPlace&)>& counts = {},
                                     const std::atomic_bool* stop = nullptr) const;

   private:
    struct Maker;
    struct Kept;
    class Loan;
    QList<SeedPlace> strongholds() const;
    QList<SeedPlace> firstStrongholds(int count) const;
    // The one place a spot can be in one of its regions, if it is there.
    std::optional<SeedPlace> inRegion(Maker& maker, Spot spot, int regionX, int regionZ) const;

    qint64 m_seed = 0;
    int m_game = 0;
    bool m_large = false;
    std::unique_ptr<Kept> m_kept;
};

}  // namespace WorldSpace
