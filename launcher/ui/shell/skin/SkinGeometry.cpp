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

#include "SkinGeometry.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <limits>

namespace SkinKit {

namespace {

// One unit is one skin texel. The feet stand on y = 0 and the character looks
// along +z, so its right arm is on the -x side.
//
// Overlay boxes are grown by slightly different amounts. Two overlays that
// would otherwise share a plane (sleeve and jacket fronts, the two trouser
// legs) then never fight over depth while a limb swings.
std::vector<Box> makeBoxes()
{
    return {
        { Head, false, AnyArms, SkinSheet, { -4, 0, -4 }, { 4, 8, 4 }, 0, 0, 8, 8, 8, 0, false },
        { Body, false, AnyArms, SkinSheet, { -4, -12, -2 }, { 4, 0, 2 }, 16, 16, 8, 12, 4, 0, false },
        { RightLeg, false, AnyArms, SkinSheet, { -2, -12, -2 }, { 2, 0, 2 }, 0, 16, 4, 12, 4, 0, false },
        { LeftLeg, false, AnyArms, SkinSheet, { -2, -12, -2 }, { 2, 0, 2 }, 16, 48, 4, 12, 4, 0, false },
        { RightArm, false, ClassicArms, SkinSheet, { -3, -10, -2 }, { 1, 2, 2 }, 40, 16, 4, 12, 4, 0, false },
        { LeftArm, false, ClassicArms, SkinSheet, { -1, -10, -2 }, { 3, 2, 2 }, 32, 48, 4, 12, 4, 0, false },
        { RightArm, false, SlimArms, SkinSheet, { -2, -10, -2 }, { 1, 2, 2 }, 40, 16, 3, 12, 4, 0, false },
        { LeftArm, false, SlimArms, SkinSheet, { -1, -10, -2 }, { 2, 2, 2 }, 32, 48, 3, 12, 4, 0, false },

        { Head, true, AnyArms, SkinSheet, { -4, 0, -4 }, { 4, 8, 4 }, 32, 0, 8, 8, 8, 0.5f, false },
        { Body, true, AnyArms, SkinSheet, { -4, -12, -2 }, { 4, 0, 2 }, 16, 32, 8, 12, 4, 0.27f, false },
        { RightLeg, true, AnyArms, SkinSheet, { -2, -12, -2 }, { 2, 0, 2 }, 0, 32, 4, 12, 4, 0.25f, false },
        { LeftLeg, true, AnyArms, SkinSheet, { -2, -12, -2 }, { 2, 0, 2 }, 0, 48, 4, 12, 4, 0.235f, false },
        { RightArm, true, ClassicArms, SkinSheet, { -3, -10, -2 }, { 1, 2, 2 }, 40, 32, 4, 12, 4, 0.22f, false },
        { LeftArm, true, ClassicArms, SkinSheet, { -1, -10, -2 }, { 3, 2, 2 }, 48, 48, 4, 12, 4, 0.22f, false },
        { RightArm, true, SlimArms, SkinSheet, { -2, -10, -2 }, { 1, 2, 2 }, 40, 32, 3, 12, 4, 0.22f, false },
        { LeftArm, true, SlimArms, SkinSheet, { -1, -10, -2 }, { 2, 2, 2 }, 48, 48, 3, 12, 4, 0.22f, false },

        // The cape and wings are modelled facing forward and turned around by their joint.
        { Cape, true, AnyArms, CapeSheet, { -5, -16, 0 }, { 5, 0, 1 }, 0, 0, 10, 16, 1, 0, false },
        { LeftWing, true, AnyArms, CapeSheet, { -10, -20, -2 }, { 0, 0, 0 }, 22, 0, 10, 20, 2, 1.0f, false },
        { RightWing, true, AnyArms, CapeSheet, { 0, -20, -2 }, { 10, 0, 0 }, 22, 0, 10, 20, 2, 1.0f, true },
    };
}

QVector3D faceNormal(const QVector3D c[4])
{
    return QVector3D::crossProduct(c[3] - c[0], c[1] - c[0]).normalized();
}

std::vector<Vertex> makeVertices()
{
    std::vector<Vertex> out;
    const auto& table = boxes();
    out.reserve(table.size() * VerticesPerBox);

    for (const Box& box : table) {
        const QVector3D centre = (box.min + box.max) / 2;
        for (int f = 0; f < FaceCount; f++) {
            const Face face = static_cast<Face>(f);
            QVector3D c[4];
            box.corners(face, c);
            const QRect r = box.faceRect(face);
            const float uv[4][2] = {
                { float(r.left()), float(r.top()) },
                { float(r.left() + r.width()), float(r.top()) },
                { float(r.left() + r.width()), float(r.top() + r.height()) },
                { float(r.left()), float(r.top() + r.height()) },
            };

            // Mirrored boxes and the underside come out wound the other way.
            QVector3D normal = faceNormal(c);
            const QVector3D middle = (c[0] + c[1] + c[2] + c[3]) / 4;
            const bool flipped = QVector3D::dotProduct(normal, middle - centre) < 0;
            if (flipped)
                normal = -normal;
            static const int ccw[6] = { 0, 3, 2, 0, 2, 1 };
            static const int cw[6] = { 0, 2, 3, 0, 1, 2 };
            const int* order = flipped ? cw : ccw;

            for (int i = 0; i < 6; i++) {
                const int k = order[i];
                Vertex v;
                v.position[0] = c[k].x();
                v.position[1] = c[k].y();
                v.position[2] = c[k].z();
                v.normal[0] = normal.x();
                v.normal[1] = normal.y();
                v.normal[2] = normal.z();
                v.uv[0] = uv[k][0];
                v.uv[1] = uv[k][1];
                v.rect[0] = float(r.left());
                v.rect[1] = float(r.top());
                v.rect[2] = float(r.left() + r.width());
                v.rect[3] = float(r.top() + r.height());
                v.info[0] = float(box.part);
                v.info[1] = box.overlay ? 1.0f : 0.0f;
                v.info[2] = box.sheet == CapeSheet ? 1.0f : 0.0f;
                out.push_back(v);
            }
        }
    }
    return out;
}

Part mirrorPart(Part part)
{
    switch (part) {
        case RightArm:
            return LeftArm;
        case LeftArm:
            return RightArm;
        case RightLeg:
            return LeftLeg;
        case LeftLeg:
            return RightLeg;
        default:
            return part;
    }
}

}  // namespace

QRect Box::faceRect(Face face) const
{
    switch (face) {
        case Top:
            return { u + d, v, w, d };
        case Bottom:
            return { u + d + w, v, w, d };
        case Right:
            return { u, v + d, d, h };
        case Front:
            return { u + d, v + d, w, h };
        case Left:
            return { u + d + w, v + d, d, h };
        case Back:
            return { u + 2 * d + w, v + d, w, h };
        default:
            return {};
    }
}

void Box::corners(Face face, QVector3D out[4]) const
{
    float x0 = min.x() - inflate;
    float x1 = max.x() + inflate;
    if (mirror)
        std::swap(x0, x1);
    const float y0 = min.y() - inflate;
    const float y1 = max.y() + inflate;
    const float z0 = min.z() - inflate;
    const float z1 = max.z() + inflate;

    switch (face) {
        case Front:
            out[0] = { x0, y1, z1 };
            out[1] = { x1, y1, z1 };
            out[2] = { x1, y0, z1 };
            out[3] = { x0, y0, z1 };
            break;
        case Back:
            out[0] = { x1, y1, z0 };
            out[1] = { x0, y1, z0 };
            out[2] = { x0, y0, z0 };
            out[3] = { x1, y0, z0 };
            break;
        case Left:
            out[0] = { x1, y1, z1 };
            out[1] = { x1, y1, z0 };
            out[2] = { x1, y0, z0 };
            out[3] = { x1, y0, z1 };
            break;
        case Right:
            out[0] = { x0, y1, z0 };
            out[1] = { x0, y1, z1 };
            out[2] = { x0, y0, z1 };
            out[3] = { x0, y0, z0 };
            break;
        case Top:
            out[0] = { x0, y1, z0 };
            out[1] = { x1, y1, z0 };
            out[2] = { x1, y1, z1 };
            out[3] = { x0, y1, z1 };
            break;
        default:
            out[0] = { x0, y0, z0 };
            out[1] = { x1, y0, z0 };
            out[2] = { x1, y0, z1 };
            out[3] = { x0, y0, z1 };
            break;
    }
}

const std::vector<Box>& boxes()
{
    static const std::vector<Box> table = makeBoxes();
    return table;
}

const std::vector<Vertex>& vertices()
{
    static const std::vector<Vertex> mesh = makeVertices();
    return mesh;
}

QVector3D joint(Part part, bool slim)
{
    switch (part) {
        case Head:
        case Body:
            return { 0, 24, 0 };
        case RightArm:
            return { -5, slim ? 21.5f : 22.0f, 0 };
        case LeftArm:
            return { 5, slim ? 21.5f : 22.0f, 0 };
        case RightLeg:
            return { -2, 12, 0 };
        case LeftLeg:
            return { 2, 12, 0 };
        case Cape:
            return { 0, 24, -2 };
        case LeftWing:
            return { 5, 24, -2 };
        case RightWing:
            return { -5, 24, -2 };
        default:
            return {};
    }
}

int intersect(const Box& box, const Ray& ray, Crossing out[2])
{
    const QVector3D grow(box.inflate, box.inflate, box.inflate);
    const QVector3D lo = box.min - grow;
    const QVector3D hi = box.max + grow;

    float tNear = -std::numeric_limits<float>::max();
    float tFar = std::numeric_limits<float>::max();
    int axisNear = 0;
    int axisFar = 0;
    for (int axis = 0; axis < 3; axis++) {
        const float o = ray.origin[axis];
        const float dir = ray.direction[axis];
        if (std::abs(dir) < 1e-7f) {
            if (o < lo[axis] || o > hi[axis])
                return 0;
            continue;
        }
        float t0 = (lo[axis] - o) / dir;
        float t1 = (hi[axis] - o) / dir;
        if (t0 > t1)
            std::swap(t0, t1);
        if (t0 > tNear) {
            tNear = t0;
            axisNear = axis;
        }
        if (t1 < tFar) {
            tFar = t1;
            axisFar = axis;
        }
    }
    if (tNear > tFar || tFar < 0)
        return 0;

    auto cross = [&](float t, int axis) {
        const QVector3D p = ray.origin + ray.direction * t;
        const bool high = std::abs(p[axis] - hi[axis]) < std::abs(p[axis] - lo[axis]);
        Face face;
        if (axis == 0)
            face = (high != box.mirror) ? Left : Right;
        else if (axis == 1)
            face = high ? Top : Bottom;
        else
            face = high ? Front : Back;

        QVector3D c[4];
        box.corners(face, c);
        const QVector3D across = c[1] - c[0];
        const QVector3D down = c[3] - c[0];
        const float s = QVector3D::dotProduct(p - c[0], across) / across.lengthSquared();
        const float v = QVector3D::dotProduct(p - c[0], down) / down.lengthSquared();
        const QRect r = box.faceRect(face);
        const int x = std::clamp(int(std::floor(s * r.width())), 0, r.width() - 1);
        const int y = std::clamp(int(std::floor(v * r.height())), 0, r.height() - 1);
        return Crossing{ t, face, QPoint(r.left() + x, r.top() + y) };
    };

    int count = 0;
    if (tNear >= 0)
        out[count++] = cross(tNear, axisNear);
    out[count++] = cross(tFar, axisFar);
    return count;
}

Region regionAt(QPoint texel, bool slim)
{
    const auto& table = boxes();
    for (int i = 0; i < int(table.size()); i++) {
        const Box& box = table[i];
        if (box.sheet != SkinSheet || !box.usedWith(slim))
            continue;
        for (int f = 0; f < FaceCount; f++) {
            const QRect r = box.faceRect(static_cast<Face>(f));
            if (r.contains(texel))
                return { i, static_cast<Face>(f), r };
        }
    }
    return {};
}

QPoint mirrored(QPoint texel, bool slim)
{
    const Region here = regionAt(texel, slim);
    if (here.box < 0)
        return texel;

    const auto& table = boxes();
    const Box& box = table[here.box];
    const Part otherPart = mirrorPart(box.part);
    Face otherFace = here.face;
    if (here.face == Left)
        otherFace = Right;
    else if (here.face == Right)
        otherFace = Left;

    for (const Box& other : table) {
        if (other.part != otherPart || other.overlay != box.overlay || other.sheet != SkinSheet || !other.usedWith(slim))
            continue;
        const QRect r = other.faceRect(otherFace);
        const int column = here.rect.width() - 1 - (texel.x() - here.rect.left());
        return { r.left() + column, r.top() + (texel.y() - here.rect.top()) };
    }
    return texel;
}

QString partKey(Part part)
{
    switch (part) {
        case Head:
            return QStringLiteral("head");
        case Body:
            return QStringLiteral("body");
        case RightArm:
            return QStringLiteral("rightArm");
        case LeftArm:
            return QStringLiteral("leftArm");
        case RightLeg:
            return QStringLiteral("rightLeg");
        case LeftLeg:
            return QStringLiteral("leftLeg");
        case Cape:
            return QStringLiteral("cape");
        default:
            return QStringLiteral("wing");
    }
}

QString partName(Part part)
{
    switch (part) {
        case Head:
            return QCoreApplication::translate("Skin", "Head");
        case Body:
            return QCoreApplication::translate("Skin", "Body");
        case RightArm:
            return QCoreApplication::translate("Skin", "Right arm");
        case LeftArm:
            return QCoreApplication::translate("Skin", "Left arm");
        case RightLeg:
            return QCoreApplication::translate("Skin", "Right leg");
        case LeftLeg:
            return QCoreApplication::translate("Skin", "Left leg");
        case Cape:
            return QCoreApplication::translate("Skin", "Cape");
        default:
            return QCoreApplication::translate("Skin", "Elytra");
    }
}

QString faceName(Face face)
{
    switch (face) {
        case Front:
            return QCoreApplication::translate("Skin", "front");
        case Back:
            return QCoreApplication::translate("Skin", "back");
        case Left:
            return QCoreApplication::translate("Skin", "left side");
        case Right:
            return QCoreApplication::translate("Skin", "right side");
        case Top:
            return QCoreApplication::translate("Skin", "top");
        default:
            return QCoreApplication::translate("Skin", "bottom");
    }
}

}  // namespace SkinKit
