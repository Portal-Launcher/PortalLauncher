// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QString>

#include <expected>
#include <optional>

// Whose belongings the host of a world has.
//
// Until 26.1 the player who opened a world last is in level.dat itself, and Minecraft gives what is there to whoever opens
// it next: a friend who carries a world on would wake up with the owner's things in the owner's bed, and the owner's
// would be gone. Taking that part out is not enough either (MC-267352). Since 26.1 level.dat names the player's file.
//
// So before somebody else opens a world, the last host's part goes into their own file and the new host's file comes into
// level.dat. Everything else in level.dat stays byte for byte what it was.
namespace WorldKeep {

enum class HostTrouble {
    None,
    // Something that has to be read can't be. Nothing was changed.
    Unreadable,
    // Their things are from another Minecraft than the world. In level.dat the game would not bring them up to date and
    // could drop some. Joining once while somebody else has the world open does it.
    OtherVersion,
    CannotWrite,
};

// `uuid` in any way of writing it. The world is not open, and what is changed is the folder the game plays in, never a save.
HostTrouble setHost(const QString& world, const QString& uuid);

// ---- the same without files, for setHost and its test

struct HostParts {
    // The new level.dat, unpacked.
    QByteArray level;
    // The last host's file, unpacked, and whose it is; nothing when it stays as it is.
    std::optional<QByteArray> last;
    QString lastUuid;  // dashed
};
// `player` is the new host's file, unpacked, or nothing when they were never in this world. `namesFile`: the world is laid
// out as since 26.1, which matters when nobody is in level.dat yet.
std::expected<HostParts, HostTrouble> hostParts(QByteArrayView level, const QString& uuid, const std::optional<QByteArray>& player, bool namesFile = false);
// Who is in level.dat, dashed; empty for nobody.
QString hostOf(QByteArrayView level);
// The same level.dat with another name for the world; empty when it can't be read.
QByteArray withName(QByteArrayView level, const QString& name);
// For the folder of a world nobody has open. False when it still has the old name.
bool nameWorld(const QString& world, const QString& name);

}  // namespace WorldKeep
