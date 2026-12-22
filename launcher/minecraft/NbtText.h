// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <string>

/*
 * Text in the game's NBT files. Java writes its own kind of UTF-8 there: an emoji is two halves of three bytes each, where
 * everybody else writes four bytes, and Java refuses those four. Accents, Cyrillic and most Chinese are the same in both.
 */
namespace NbtText {

// As the game wrote it. Ordinary UTF-8 is understood as well: Portal used to write that.
QString read(const std::string& bytes);
// As the game can read it.
std::string write(const QString& text);

}  // namespace NbtText
