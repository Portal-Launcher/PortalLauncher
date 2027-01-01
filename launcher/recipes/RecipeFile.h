// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonValue>
#include <QList>

// One recipe file, as the game and its mods write them. No names and no pictures here, only which things go in and come out.
namespace Recipes {

// How a recipe is drawn. Other is a mod's own machine or ritual, shown as what goes in and what comes out.
enum class Kind : quint8 { Shaped, Shapeless, Smelting, Blasting, Smoking, Campfire, Stonecutting, Smithing, Other };

// Something that goes in or comes out: "minecraft:stick", "#minecraft:planks" for any of a tag, "~minecraft:water" for a
// fluid or whatever else a mod measures by amount, "~#c:milk" for any of those.
struct Stack {
    QByteArray thing;
    qint32 count = 1;
    quint8 percent = 0;  // how often it comes out; 0 is always
    bool operator==(const Stack&) const = default;
};
// One place in a recipe: any of these will do. Empty is a gap in a pattern.
using Slot = QList<Stack>;

struct Recipe {
    QByteArray type;
    Kind kind = Kind::Other;
    quint8 width = 0;  // of a pattern
    quint8 height = 0;
    qint32 ticks = 0;
    float experience = 0;
    QList<Slot> in;
    QList<Slot> out;
    // Under which mods it is there at all, see Conditions. Empty: always.
    QByteArray when;
};

enum class Read {
    Recipe,
    Nothing,     // a recipe the game works out itself, such as dyeing armour, or one that takes another away
    Unreadable,  // it says things in a way Portal does not know
};
Read readRecipe(const QByteArray& json, Recipe* out);

// The conditions mods put on their recipes, as a short text that can be kept: "m:create" a mod is there, "t:c:ingots/tin"
// a tag has something in it, "i:create:shaft" a thing exists, "?" a setting nobody outside the game knows. With
// !(x), &(x,y) and |(x,y).
namespace Conditions {

QByteArray read(const QJsonValue& conditions);

enum class Truth { No, Maybe, Yes };
struct Known {
    virtual ~Known() = default;
    virtual Truth mod(const QByteArray& id) const = 0;
    virtual Truth tag(const QByteArray& id) const = 0;
    virtual Truth item(const QByteArray& id) const = 0;
};
// False only when it is sure that the recipe is not in the game.
bool mayHold(const QByteArray& when, const Known& known);

}  // namespace Conditions

}  // namespace Recipes
