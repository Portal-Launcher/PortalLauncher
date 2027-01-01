// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QBitArray>
#include <QHash>
#include <QString>

#include <atomic>

#include "SeedMap.h"
#include "WorldFiles.h"

// Whether a world is what its seed says. Mods and data packs make land of their own, and an older Minecraft made other
// land from the same seed. So what is there already is held against what the seed would give. Only reads.
namespace WorldSpace {

enum class LandType { Usual, Large, Flat, Unsaid };
LandType landTypeOf(const QString& worldFolder);
// The same from the bytes of level.dat or world_gen_settings.dat, unpacked.
LandType landTypeIn(QByteArrayView nbt);

struct SeedAgreement {
    int looked = 0;  // biomes compared
    int same = 0;
    int foreign = 0;  // of a mod or a data pack
    int places = 0;  // that ought to be in land that is there
    int found = 0;

    enum class Word {
        Untested,  // there is too little land to tell
        Same,
        Partly,    // some of it came from elsewhere: an older version, most often
        Moved,     // the land is right, and the places in it are not where they ought to be
        Different,
    };
    Word word() const;
};
// A few regions spread over the land are enough.
SeedAgreement agreementOf(const SeedMap& map, Ground ground, const QList<RegionFile>& land, const std::atomic_bool* stop = nullptr);

// Which chunks of a dimension are there, told from the first bytes of its files.
class Trodden {
   public:
    void add(const RegionFile& file);
    bool has(int chunkX, int chunkZ) const;

   private:
    static quint64 keyOf(int x, int z) { return (static_cast<quint64>(static_cast<quint32>(x)) << 32) | static_cast<quint32>(z); }
    QHash<quint64, QBitArray> m_regions;
};

}  // namespace WorldSpace
