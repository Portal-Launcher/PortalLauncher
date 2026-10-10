// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - Minecraft Launcher
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <QImage>
#include <QSize>
#include <QString>

// The small decisions around a photo of the figure: how big it is, what the
// file is called, and getting what the graphics card hands back into a shape a
// PNG or the clipboard wants.
namespace SkinKit {

constexpr int LargestPhoto = 4096;

// `shape` is square, portrait (3 by 4) or wide (16 by 9). Anything else is square.
QSize photoSize(int height, const QString& shape);

// The card draws with color already multiplied by alpha. Files and the clipboard want it plain.
QImage finishPhoto(const QImage& drawn);

// "Ember knight wave.png", then "Ember knight wave 2.png" for the next of the same.
QString photoFileName(const QString& skin, const QString& pose, int number);

}  // namespace SkinKit