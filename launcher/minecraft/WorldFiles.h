// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDir>
#include <QFileInfo>
#include <QString>

// Where a world keeps the files of its players. Minecraft 26.1 moved them into players/. A world that has been opened
// there has the new ones, one that has not has the old, so whoever reads them asks here.
namespace WorldFiles {

namespace Detail {
// An upgrade or a backup put back over it can leave both: the one the game wrote last is the one it uses.
inline QString inForce(const QString& world, const QString& now, const QString& before)
{
    const QDir dir(world);
    const QFileInfo a(dir.filePath(now));
    const QFileInfo b(dir.filePath(before));
    return a.exists() && (!b.exists() || a.lastModified() >= b.lastModified()) ? a.filePath() : b.filePath();
}
}  // namespace Detail

// `uuid` is the dashed one. A path that is not there when the player has none.
inline QString stats(const QString& world, const QString& uuid)
{
    return Detail::inForce(world, QStringLiteral("players/stats/%1.json").arg(uuid), QStringLiteral("stats/%1.json").arg(uuid));
}

inline QString advancements(const QString& world, const QString& uuid)
{
    return Detail::inForce(world, QStringLiteral("players/advancements/%1.json").arg(uuid), QStringLiteral("advancements/%1.json").arg(uuid));
}

}  // namespace WorldFiles
