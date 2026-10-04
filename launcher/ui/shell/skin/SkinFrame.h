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

#include <QColor>
#include <QImage>
#include <QMatrix4x4>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QVector4D>

#include <array>

// Everything the render thread needs to draw one frame. The view fills it in
// on the GUI thread; the renderer only ever sees its own copy.
struct SkinFrame {
    QMatrix4x4 projection;
    QMatrix4x4 view;
    std::array<QMatrix4x4, SkinKit::PartCount> parts;
    QVector4D feet;
    float planted[2] = { 1, 1 };

    bool slim = false;
    bool hat = true;
    bool jacket = true;
    bool sleeves = true;
    bool pants = true;
    bool cape = false;
    bool elytra = false;
    bool floor = false;
    bool shadow = true;
    bool figure = true;  // false draws the pedestal and shadow alone

    float skinFade = 1;
    float capeFade = 1;
    float grid = 0;
    QRectF cursor;
    QRectF mirrorCursor;
    QRectF highlight;

    QColor floorTop;
    QColor floorSide;
    QColor floorLine;
    QColor shadowColor;
    QColor rimColor;
    float floorRadius = 12.5f;
    float floorThickness = 1.6f;
};

// Textures that changed since the last frame. Null images mean no change.
struct SkinUploads {
    QImage skin;
    bool skinCrossFade = false;
    QImage cape;
    bool capeCrossFade = false;
};

namespace SkinKit {

constexpr float FieldOfView = 30.0f;

// Where the camera stands. Distances are chosen so the whole figure, and its
// pedestal when there is one, fits both ways at zoom 1.
struct Camera {
    float yaw = 0;
    float pitch = 0;
    float zoom = 1;
    QPointF pan;
    bool floor = false;
    bool spread = false;  // arms held out, which is half again as wide
};

// Fills in the projection and view of a frame and returns the distance from the figure.
float placeCamera(SkinFrame& frame, const Camera& camera, const QSizeF& size);

}  // namespace SkinKit
