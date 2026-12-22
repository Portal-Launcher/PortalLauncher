// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QList>
#include <QRgb>

#include <array>

// What a block looks like from above. A colour comes, in this order, from the game's and the mods' own textures (learned,
// see BlockTextures), from a table of what vanilla looks like, or from what its name says it is made of: a mod's
// "ebony_planks" is wood, whoever made it.
namespace WorldSpace {

enum class See : quint8 {
    Through,  // air, glass panes, grass and flowers: what is under it is what one sees
    Water,
    Solid,
    Bedrock,  // solid, and maybe the roof of a dimension
};
enum class Tint : quint8 { None, Grass, Leaves, Water };

struct BlockLook {
    QRgb colour = 0xff7f7f7f;
    See see = See::Solid;
    Tint tint = Tint::None;
};

struct BiomeLook {
    QRgb grass = 0xff91bd59;
    QRgb leaves = 0xff77ab2f;
    QRgb water = 0xff3f76e4;
};

using Colours = QHash<QByteArray, QRgb>;

// One for each thread that reads: it remembers the names it has seen, and nobody else touches it.
class Blocks {
   public:
    // `learned` by full name ("minecraft:stone"); `numbers` is what the ids of a world before 1.13 stand for.
    explicit Blocks(Colours learned = {}, QHash<int, QByteArray> numbers = {});

    quint16 idOf(QByteArrayView name);
    quint16 idOfNumber(int number, int meta);
    const BlockLook& look(quint16 id) const { return m_looks.at(id); }

    quint16 biomeOf(QByteArrayView name);
    quint16 biomeOfNumber(int number);
    const BiomeLook& biome(quint16 id) const { return m_biomes.at(id); }

    // What a name comes to without anything learned.
    static BlockLook lookOf(QByteArrayView name);
    static BiomeLook biomeLookOf(QByteArrayView name);

   private:
    Colours m_learned;
    QHash<int, QByteArray> m_numbers;
    QHash<QByteArray, quint16> m_ids;
    QHash<int, quint16> m_numberIds;
    QList<BlockLook> m_looks;
    QHash<QByteArray, quint16> m_biomeIds;
    QList<BiomeLook> m_biomes;
};

}  // namespace WorldSpace
