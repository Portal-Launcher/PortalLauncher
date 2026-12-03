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

#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QSize>
#include <QString>
#include <QUrl>

// Reading skin files: what counts as a skin, and getting any accepted file
// into the one shape the rest of the code works with (64x64, ARGB32).
namespace SkinKit {

struct Verdict {
    bool ok = false;
    QString code;     // "", "missing", "format", "size"
    QString message;  // ready to show
    QSize size;
    bool legacy = false;
};

QString localPath(const QUrl& url);

Verdict inspect(const QString& path);

// Decodes and normalizes a skin. Returns a null image and fills the verdict when the file is not one.
QImage read(const QString& path, Verdict* verdict = nullptr);
QImage decode(const QByteArray& data, Verdict* verdict = nullptr);

// Capes are 2:1 and are not picky about resolution.
QImage readCape(const QString& path);
QImage decodeCape(const QByteArray& data);
// The outside of a cape as a picture of its own, for a swatch: 10 by 16 at whatever scale the cape is drawn in.
QImage capeFront(const QString& path);
// Whether a cape sheet carries wings of its own. A sheet painted edge to edge is somebody's picture
// laid over the whole file, not a cape with an elytra drawn on it, and does not count.
bool hasElytraArt(const QImage& cape);

// What the renderer uploads: the base layer forced opaque the way the game
// does, premultiplied RGBA.
QImage forDisplay(const QImage& skin);
QImage capeForDisplay(const QImage& cape);

// A plain figure in tones of one color, shown while a skin is on its way and
// when there is none: lighter head, darker legs, two eyes so it has a front.
QImage mannequin(const QColor& color);

}  // namespace SkinKit
