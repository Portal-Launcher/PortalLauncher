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

#include "SkinGeometry.h"

#include <QImage>

#include <memory>
#include <vector>

// The outer layer of a skin (hat, jacket, sleeves, trousers) as real geometry.
// The game draws it as a paper-thin box floating over the body. Here every
// texel of it that has paint on it becomes a small block that reaches from the
// body out to where the game would draw it, with walls wherever its neighbour
// is empty. It reads as cloth with thickness from every angle.
namespace SkinKit {

// Texels at least this opaque are solid blocks. Anything fainter is a pane of glass.
constexpr int SolidAlpha = 250;

struct ShellRange {
    int solidFirst = 0;
    int solidCount = 0;
    int glassFirst = 0;
    int glassCount = 0;
};

// Vertex::info[1] says what a vertex belongs to.
// ClothInsideKind is the side of a cape that lies against the body, which is shaded as the body shades it.
enum Kind { BaseKind = 0, ShellCapKind = 1, ShellWallKind = 2, ClothKind = 3, ClothInsideKind = 4 };

struct Shell {
    std::vector<Vertex> vertices;
    // One entry per box of boxes(), empty for everything that is not an outer layer box in this arm style.
    std::vector<ShellRange> ranges;
    int solidTexels = 0;
    int glassTexels = 0;
};

// `skin` is 64x64 with alpha in the fourth byte of each pixel (the display format, or ARGB32).
Shell buildShell(const QImage& skin, bool slim);

// How much the outer layer shades the body under it, one value per base texel
// in the red channel: full where the layer covers a texel, part of the way
// beside its edges. Sampled smoothly, it draws the soft line of shadow a real
// collar or brim would leave.
QImage bakeShade(const QImage& skin, bool slim);

// True when two skins would build the same shell: only the outer layer areas are compared.
bool sameOuterLayer(const QImage& a, const QImage& b);

// One skin, ready to draw: the texture, the shade under its outer layer and the
// outer layer itself. Built once on whichever thread has the image, then only read.
struct Look {
    QImage skin;   // RGBA8888 premultiplied, 64x64
    QImage shade;  // RGBA8888, 64x64
    std::shared_ptr<const Shell> shell;
    bool slim = false;
};

using LookPtr = std::shared_ptr<const Look>;

// `display` is what forDisplay() returns.
LookPtr makeLook(const QImage& display, bool slim);
// Same texture, so the same shell: only repaints what changed. Used while a brush is down.
LookPtr remakeLook(const LookPtr& before, const QImage& display, bool slim);

}  // namespace SkinKit
