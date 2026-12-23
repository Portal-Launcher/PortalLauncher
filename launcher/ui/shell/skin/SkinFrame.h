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

#include "SkinCape.h"
#include "SkinGeometry.h"
#include "SkinShell.h"

#include <QColor>
#include <QImage>
#include <QMatrix4x4>
#include <QPointF>
#include <QRectF>
#include <QSizeF>

#include <array>
#include <vector>

// Everything the render thread needs to draw one frame. The view fills it in
// on the GUI thread; the renderer only ever sees its own copy.
struct SkinFrame {
    // A floor that reaches a little way round the feet, or one that runs back into the dark of a stage.
    enum Floor { NoFloor, Close, Wide };

    QMatrix4x4 projection;
    QMatrix4x4 view;
    float turn = 0;  // degrees the figure is turned in the room, which its key light stays fixed in
    bool keyRight = false;  // the key light stands on the right, and everything about it with it
    std::array<QMatrix4x4, SkinKit::PartCount> parts;

    bool hat = true;
    bool jacket = true;
    bool sleeves = true;
    bool pants = true;
    bool cape = false;
    bool elytra = false;
    bool shadow = true;
    bool figure = true;  // false draws the floor and shadow alone
    // Body parts taken off so a brush can reach what is behind them. Head, body, arms, legs.
    std::array<bool, 6> hidden{};
    int floor = NoFloor;

    // A change of skin: 0 as the new one starts to arrive, 1 once it is all there.
    float arrival = 1;
    float capeFade = 1;
    float grid = 0;
    QRectF cursor;
    QRectF mirrorCursor;
    QRectF highlight;

    QColor floorColor;
    QColor shadowColor;
    QColor rimColor;
    QColor glowColor = QColor(255, 255, 255);

    // The cape for this frame, laid out as it hangs. Empty when there is none.
    std::vector<SkinKit::Vertex> capeMesh;
    // Its rows, both ends of each on the inside, for the shade it puts on the body. Only read while capeMesh is full.
    SkinKit::CapePoints capeRows{};
    // The elytra for this frame, both wings, shaped by how far they are spread.
    std::vector<SkinKit::Vertex> wings;
};

// What changed since the last frame. A null look or image means no change.
struct SkinUploads {
    SkinKit::LookPtr look;
    bool dissolve = false;  // the look replaces the one showing, a texel at a time
    QImage cape;
    bool capeCrossFade = false;
};

namespace SkinKit {

constexpr float FieldOfView = 30.0f;

// Where the camera stands. The distance is chosen so a figure `tall` by `wide`
// fits both ways at zoom 1, inside whatever the insets leave of the picture.
struct Camera {
    float yaw = 0;
    float pitch = 0;
    float zoom = 1;
    QPointF pan;
    float tall = 36.5f;
    float wide = 19.5f;
    float mid = 16.1f;   // the height the camera looks at
    float top = 0;       // pixels at the top and bottom that belong to something else
    float bottom = 0;
    float left = 0;      // and at the sides
    float right = 0;
};

// Fills in the projection and view of a frame and returns the distance from the figure.
float placeCamera(SkinFrame& frame, const Camera& camera, const QSizeF& size);

// How high the eye is above the figure's feet for this camera, in the figure's units.
float eyeHeight(const Camera& camera, const QSizeF& size);

// The lowest pitch the camera may take so the eye stays `above` the top of the floor: looking along
// the ground is the limit, looking up at it from underneath is not allowed. Never lower than `least`.
float lowestPitch(Camera camera, const QSizeF& size, float above = 1.2f, float least = -18.0f);

// A wing texture for an elytra shown without a cape to take its pattern from.
QImage plainWings(const QColor& tone);

}  // namespace SkinKit