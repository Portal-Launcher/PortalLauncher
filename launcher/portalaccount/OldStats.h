// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>

// What the statistics of old Minecraft need to be read. Up to 1.7.10 the game counts blocks and items by number
// ("stat.mineBlock.4"), and up to 1.11.2 it keeps achievements among the counts ("achievement.openInventory").
namespace PortalAccount::OldStats {

// The numbers of Minecraft 1.7.10's own blocks and items, as {4: "minecraft:cobblestone"}. They never change, with
// mods or without, and are the same in 1.7.2 to 1.7.10.
const QHash<int, QString>& gameIds();

// Those of one world, its mods' blocks and items included: Forge writes the numbers it gave out into level.dat
// (FML, ItemData). gameIds() for a world without mods. Reads a file: never on the window's thread.
QHash<int, QString> idsOfWorld(const QString& levelDat);

// The numbers to read `flat` with: those of the world in `levelDat` (empty for a server's) when it counts by number
// at all, so no other file has its level.dat opened for nothing.
QHash<int, QString> idsFor(const QJsonObject& flat, const QString& levelDat = {});

// "stat.mineBlock.4" with the block's name instead of its number ("stat.mineBlock.minecraft.cobblestone"), the way
// 1.8 writes it; empty when nobody knows the number. A count that has no number in it comes back as it is.
QString named(const QString& key, const QHash<int, QString>& ids);

// A count's value: a number, or since 1.8 {"value": 1, "progress": [...]} for an achievement with parts. 0 for none.
double valueOf(const QJsonValue& value);

// The achievements a file from before 1.12 holds: "achievement:open_inventory" for achievement.openInventory.
// The game never wrote when they were earned.
QStringList achievementsIn(const QJsonObject& flat);

}  // namespace PortalAccount::OldStats
