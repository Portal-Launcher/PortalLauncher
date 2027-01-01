// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

/*
 * A settings file that both the player and an update of the pack have changed, put together value by value.
 *
 * Most mods write their settings anew when the game runs, with other spaces, another order and lines the pack never had.
 * So the text says nothing about who changed what, and the values are compared instead: what is not what the pack once
 * brought is the player's. It goes into the pack's new file, whose comments and order stay as they are.
 *
 * Reads TOML, JSON with or without comments, the .cfg files of older Forge, and lists of names with a value each.
 */
namespace SettingsMerge {

// Worth keeping the pack's own copy of.
bool reads(const QString& path, qint64 size);

struct Merged {
    QByteArray text;
    // False when a value of the player's is not in it, since the pack has changed the same one.
    bool whole = true;
};

// `before` is what the pack brought last time, `mine` what is there now and `theirs` what the pack brings. Nothing when one
// of them cannot be followed to its end: a guess would be worse than either file.
std::optional<Merged> merge(const QString& path, const QByteArray& before, const QByteArray& mine, const QByteArray& theirs);

}  // namespace SettingsMerge
