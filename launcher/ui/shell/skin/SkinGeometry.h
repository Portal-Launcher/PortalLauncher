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

#include <QMatrix4x4>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QVector3D>

#include <vector>

// The player model as data: which boxes it is made of, where each box face
// lives in the texture, and the math to go from a ray back to a texel.
// The renderer, the picker and the editor all read the same table.
namespace SkinKit {

enum Part { Head, Body, RightArm, LeftArm, RightLeg, LeftLeg, Cape, LeftWing, RightWing, PartCount };

// Left and right are the character's own, so Left is the +x side.
enum Face { Front, Back, Left, Right, Top, Bottom, FaceCount };

enum Sheet { SkinSheet, CapeSheet };
enum ArmStyle { AnyArms, ClassicArms, SlimArms };

struct Box {
    Part part;
    bool overlay;
    ArmStyle arms;
    Sheet sheet;
    QVector3D min;  // relative to the part's joint
    QVector3D max;
    int u;  // top left of the unwrapped box in the texture
    int v;
    int w;  // size of the box in texels
    int h;
    int d;
    float inflate;
    bool mirror;

    QRect faceRect(Face face) const;
    // Top left, top right, bottom right and bottom left of the face as its texture sees it.
    void corners(Face face, QVector3D out[4]) const;
    bool usedWith(bool slim) const { return arms == AnyArms || (arms == SlimArms) == slim; }
};

struct Vertex {
    float position[3];
    float normal[3];
    float uv[2];    // texels
    float rect[4];  // the face's texel rect, so filtering never bleeds across faces
    float info[3];  // part, overlay, sheet
};

constexpr int VerticesPerBox = 36;
// The ground sits a hair under the soles so the trouser overlay does not poke through it.
constexpr float FloorY = -0.3f;

const std::vector<Box>& boxes();
// 36 vertices per box, in table order.
const std::vector<Vertex>& vertices();

QVector3D joint(Part part, bool slim);

struct Ray {
    QVector3D origin;
    QVector3D direction;
};

struct Crossing {
    float distance;
    Face face;
    QPoint texel;
};

// Where a ray (given in the box's joint space) enters and leaves the box.
// Returns how many crossings were written.
int intersect(const Box& box, const Ray& ray, Crossing out[2]);

struct Region {
    int box = -1;  // index into boxes(), -1 when the texel belongs to nothing
    Face face = Front;
    QRect rect;
};

Region regionAt(QPoint texel, bool slim);
// The same spot on the other side of the body, or the texel itself when it has none.
QPoint mirrored(QPoint texel, bool slim);

QString partKey(Part part);
QString partName(Part part);
QString faceName(Face face);

}  // namespace SkinKit
