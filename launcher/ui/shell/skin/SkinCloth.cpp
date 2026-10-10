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

#include "SkinCloth.h"

#include "SkinShell.h"

#include <algorithm>
#include <cmath>

namespace SkinKit {

namespace {

constexpr float RestAngle = 6.0f;   // the game hangs a cape this far off the back
constexpr float BackPlane = -2.0f;  // the back of the torso, in the body's space
constexpr float Room = 0.7f;        // kept between the cloth and whatever is behind the body

float approach(float current, float goal, float seconds, float lag)
{
    return current + (goal - current) * (1.0f - std::exp(-seconds / lag));
}

// One step of a damped spring. Returns true while it is still moving.
bool spring(float& value, float& speed, float goal, float stiffness, float damping, float seconds)
{
    speed += (stiffness * (goal - value) - damping * speed) * seconds;
    value += speed * seconds;
    if (std::abs(goal - value) < 0.03f && std::abs(speed) < 0.25f) {
        value = goal;
        speed = 0;
        return false;
    }
    return true;
}

}  // namespace

std::vector<Cloth::Behind> Cloth::behind(const Input& in)
{
    std::vector<Behind> out;
    const QMatrix4x4 toHinge = in.rig.shoulders.inverted();
    for (const Box& box : boxes()) {
        // The legs are what a cape can hit: they swing back under it. The arms hang beside it, and the head and
        // torso are what it hangs from.
        if (box.overlay || box.sheet != SkinSheet || (box.part != RightLeg && box.part != LeftLeg))
            continue;
        const QMatrix4x4 place = toHinge * in.rig.parts[box.part];
        // Along every edge of the limb: the point that matters is on an edge, and not always at a corner.
        for (int axis = 0; axis < 3; axis++) {
            for (int corner = 0; corner < 4; corner++) {
                QVector3D from = box.min;
                from[(axis + 1) % 3] = (corner & 1) ? box.max[(axis + 1) % 3] : box.min[(axis + 1) % 3];
                from[(axis + 2) % 3] = (corner & 2) ? box.max[(axis + 2) % 3] : box.min[(axis + 2) % 3];
                QVector3D to = from;
                to[axis] = box.max[axis];
                for (int k = 0; k <= 8; k++) {
                    const QVector3D p = place.map(from + (to - from) * (float(k) / 8.0f));
                    if (std::abs(p.x()) <= 5.4f && -p.y() > 2.0f && -p.y() < Length + 2.0f)
                        out.push_back({ -p.y(), -p.z() });
                }
            }
        }
    }
    return out;
}
void Cloth::aim(const Input& in, float& angle, float& sway) const
{
    // Speed throws it back, a turn swings it out, and whatever is behind the body holds it off.
    // Standing, it breathes: a fraction of a degree, slowly.
    angle = RestAngle + std::max(in.lift, -5.0f) + std::min(std::abs(in.turnRate) * 0.03f, 20.0f);
    angle += 0.55f * in.wind * std::sin(m_clock * 1.7f);
    angle = std::clamp(angle, 0.0f, 86.0f);
    sway = std::clamp(in.turnRate * 0.03f, -14.0f, 14.0f);
}

void Cloth::reset(const Input& in)
{
    m_behind = behind(in);
    aim(in, m_angle, m_sway);
    m_angleSpeed = m_swaySpeed = 0;
    m_hem = m_sway;
    m_curl = -(m_angle - RestAngle) * 0.16f;
    m_owed = 0;
    m_moving = false;
    m_started = true;
    shape(in);
}

bool Cloth::step(const Input& in, float seconds)
{
    if (!m_started) {
        reset(in);
        return false;
    }
    m_owed = std::min(m_owed + seconds, Tick * 60);
    bool ticked = false;
    while (m_owed >= Tick) {
        m_owed -= Tick;
        m_moving = tick(in);
        ticked = true;
    }
    if (ticked) {
        m_behind = behind(in);
        shape(in);
    }
    return m_moving;
}

bool Cloth::tick(const Input& in)
{
    if (in.wind > 0.01f)
        m_clock += Tick;
    float angle;
    float sway;
    aim(in, angle, sway);

    // Heavy and smooth: both arrive at their mark and stay, with no carry past it.
    bool moving = spring(m_angle, m_angleSpeed, angle, 40.0f, 12.4f, Tick);
    moving |= spring(m_sway, m_swaySpeed, sway, 30.0f, 10.6f, Tick);

    // The little that is cloth. A cape held out sags a few degrees toward its hem, the hem trails a
    // change of lift by a few degrees more, and it follows a change of side a moment late.
    const float curl = -(m_angle - RestAngle) * 0.16f + std::clamp(-m_angleSpeed * 0.035f, -5.0f, 5.0f);
    const float curlBefore = m_curl;
    const float hemBefore = m_hem;
    m_curl = approach(m_curl, curl, Tick, 0.1f);
    m_hem = approach(m_hem, m_sway, Tick, 0.13f);
    moving |= std::abs(m_curl - curlBefore) > 0.0005f || std::abs(m_hem - hemBefore) > 0.0005f;
    return moving || in.wind > 0.01f;
}

void Cloth::shape(const Input& in)
{
    QVector3D at(0, 0, BackPlane);
    std::array<QVector3D, Nodes> local;
    local[0] = at;
    for (int i = 1; i < Nodes; i++) {
        const float s = float(i) / float(Nodes - 1);
        float a = qDegreesToRadians(m_angle + m_curl * s * s);
        // Whatever of the legs lies within this link's reach holds it out: the cloth goes round behind it, with
        // a little room that grows down the cape. Above the hips nothing does, so the cape lies along the back
        // first and only then steps out, the way cloth drapes.
        const float down = -at.y();
        const float back = -at.z();
        for (const Behind& point : m_behind) {
            const float reach = point.down - down;
            if (reach < 0.4f || reach > Segment + 1.2f)
                continue;
            const float room = Room * std::min(point.down / 10.0f, 1.0f);
            a = std::max(a, std::atan2(point.back + room - back, reach));
        }
        a = std::min(a, qDegreesToRadians(86.0f));
        // The top leans with the sway and the hem with where the sway was a moment ago.
        const float side = qDegreesToRadians(m_sway + (m_hem - m_sway) * s);
        at += QVector3D(std::sin(side) * std::cos(a), -std::cos(a) * std::cos(side), -std::sin(a)) * Segment;
        local[i] = at;
    }

    const QVector3D behind = in.rig.shoulders.mapVector(QVector3D(0, 0, -1));
    QVector3D flat(behind.x(), 0, behind.z());
    flat = flat.lengthSquared() > 1e-6f ? flat.normalized() : QVector3D(0, 0, -1);
    const float ground = FloorY + 0.4f;
    m_nodes[0] = in.rig.shoulders.map(local[0]);
    for (int i = 1; i < Nodes; i++) {
        QVector3D p = in.rig.shoulders.map(local[i]);
        if (in.floor) {
            // Keep the link's length from wherever the one above ended up, then lay it on the ground if it would go under.
            QVector3D link = p - in.rig.shoulders.map(local[i - 1]);
            p = m_nodes[i - 1] + link;
            if (p.y() < ground) {
                const float dy = std::max(ground - m_nodes[i - 1].y(), -Segment);
                const float along = std::sqrt(std::max(Segment * Segment - dy * dy, 0.0f));
                QVector3D out(link.x(), 0, link.z());
                out = out.lengthSquared() > 0.04f ? out.normalized() : flat;
                p = m_nodes[i - 1] + out * along + QVector3D(0, dy, 0);
            }
        }
        m_nodes[i] = p;
    }
}
namespace {

struct Corner {
    QVector3D position;
    QVector3D normal;
    float u;
    float v;
};

void addQuad(std::vector<Vertex>& out, const Corner c[4], const QVector3D& facing, const QRectF& rect, Part part = Cape)
{
    const QVector3D lie = QVector3D::crossProduct(c[1].position - c[0].position, c[3].position - c[0].position);
    static const int same[6] = { 0, 1, 2, 0, 2, 3 };
    static const int turned[6] = { 0, 3, 2, 0, 2, 1 };
    const int* order = QVector3D::dotProduct(lie, facing) > 0 ? same : turned;
    for (int i = 0; i < 6; i++) {
        const Corner& k = c[order[i]];
        Vertex v;
        v.position[0] = k.position.x();
        v.position[1] = k.position.y();
        v.position[2] = k.position.z();
        v.normal[0] = k.normal.x();
        v.normal[1] = k.normal.y();
        v.normal[2] = k.normal.z();
        v.uv[0] = k.u;
        v.uv[1] = k.v;
        v.rect[0] = float(rect.left());
        v.rect[1] = float(rect.top());
        v.rect[2] = float(rect.right());
        v.rect[3] = float(rect.bottom());
        v.info[0] = float(part);
        v.info[1] = float(ClothKind);
        v.info[2] = 1.0f;
        out.push_back(v);
    }
}

}  // namespace

void buildCape(const std::array<QVector3D, Cloth::Nodes>& nodes, const QVector3D& across, std::vector<Vertex>& out)
{
    constexpr int last = Cloth::Nodes - 1;
    constexpr float half = 5.0f;
    constexpr float thick = 1.0f;

    // Out of the cloth at every point, away from the body.
    std::array<QVector3D, Cloth::Nodes> away;
    std::array<QVector3D, Cloth::Nodes> along;
    for (int i = 0; i <= last; i++) {
        along[i] = (nodes[std::min(i + 1, last)] - nodes[std::max(i - 1, 0)]).normalized();
        away[i] = QVector3D::crossProduct(across, along[i]).normalized();
    }

    const QVector3D side = across * half;
    const float rows = Cloth::Length / float(last);
    // The sheet as the game lays a cape out: outside, inside, the two edges, top and bottom.
    const QRectF outside(1, 1, 10, 16);
    const QRectF inside(12, 1, 10, 16);
    const QRectF leftEdge(0, 1, 1, 16);
    const QRectF rightEdge(11, 1, 1, 16);
    const QRectF top(1, 0, 10, 1);
    const QRectF bottom(11, 0, 10, 1);

    for (int i = 0; i < last; i++) {
        const QVector3D a = nodes[i];
        const QVector3D b = nodes[i + 1];
        const QVector3D na = away[i];
        const QVector3D nb = away[i + 1];
        const float v0 = 1.0f + rows * float(i);
        const float v1 = 1.0f + rows * float(i + 1);

        const Corner back[4] = {
            { a + side + na * thick, na, 1, v0 },
            { a - side + na * thick, na, 11, v0 },
            { b - side + nb * thick, nb, 11, v1 },
            { b + side + nb * thick, nb, 1, v1 },
        };
        addQuad(out, back, na + nb, outside);

        const Corner front[4] = {
            { a - side, -na, 12, v0 },
            { a + side, -na, 22, v0 },
            { b + side, -nb, 22, v1 },
            { b - side, -nb, 12, v1 },
        };
        addQuad(out, front, -(na + nb), inside);

        const Corner left[4] = {
            { a + side, across, 0, v0 },
            { a + side + na * thick, across, 1, v0 },
            { b + side + nb * thick, across, 1, v1 },
            { b + side, across, 0, v1 },
        };
        addQuad(out, left, across, leftEdge);

        const Corner right[4] = {
            { a - side + na * thick, -across, 11, v0 },
            { a - side, -across, 12, v0 },
            { b - side, -across, 12, v1 },
            { b - side + nb * thick, -across, 11, v1 },
        };
        addQuad(out, right, -across, rightEdge);
    }

    const QVector3D up = -along[0];
    const Corner lid[4] = {
        { nodes[0] + side, up, 1, 0 },
        { nodes[0] - side, up, 11, 0 },
        { nodes[0] - side + away[0] * thick, up, 11, 1 },
        { nodes[0] + side + away[0] * thick, up, 1, 1 },
    };
    addQuad(out, lid, up, top);

    const QVector3D down = along[last];
    const Corner hem[4] = {
        { nodes[last] + side, down, 11, 0 },
        { nodes[last] - side, down, 21, 0 },
        { nodes[last] - side + away[last] * thick, down, 21, 1 },
        { nodes[last] + side + away[last] * thick, down, 11, 1 },
    };
    addQuad(out, hem, down, bottom);
}

void buildWing(bool left, float spread, std::vector<Vertex>& out)
{
    // The wing box of the game: 10 wide, 20 long, 2 thick, grown by 1 all round. It hangs from y = 1 down to -21.
    constexpr int rings = 6;
    constexpr float x0 = -11.0f;
    constexpr float x1 = 1.0f;
    // The game's wing is four deep once grown, and on a figure this size that reads as a slab.
    // Here it is a plate one texel thick about the same middle, the size of the game's wing across and along.
    constexpr float z0 = -1.5f;
    constexpr float z1 = -0.5f;
    const float heights[rings] = { 1.0f, -4.0f, -8.0f, -12.0f, -16.0f, -21.0f };
    const float side = left ? 1.0f : -1.0f;
    const Part part = left ? LeftWing : RightWing;

    // Each stretch of the wing turns a little further than the one before: back toward the trailing edge,
    // and cupped out of its own plane. Folded, every turn is nothing and the wing is the plain board.
    QMatrix4x4 frames[rings];
    for (int i = 1; i < rings; i++) {
        frames[i] = frames[i - 1];
        frames[i].translate(0, heights[i] - heights[i - 1], 0);
        frames[i].translate(-5, 0, 0);
        frames[i].rotate(-spread * 4.0f, 0, 0, 1);
        frames[i].rotate(spread * 3.5f, 1, 0, 0);
        frames[i].translate(5, 0, 0);
    }
    frames[0].translate(0, heights[0], 0);
    for (int i = 1; i < rings; i++) {
        QMatrix4x4 lifted;
        lifted.translate(0, heights[0], 0);
        frames[i] = lifted * frames[i];
    }

    auto at = [&](int ring, float x, float z) {
        const QVector3D p = frames[ring].map(QVector3D(x, 0, z));
        return QVector3D(p.x() * side, p.y(), p.z());
    };
    auto row = [&](int ring) { return 2.0f + (heights[0] - heights[ring]) / 22.0f * 20.0f; };

    const QRectF front(24, 2, 10, 20);
    const QRectF back(36, 2, 10, 20);
    const QRectF outer(22, 2, 2, 20);
    const QRectF inner(34, 2, 2, 20);
    const QRectF top(24, 0, 10, 2);
    const QRectF bottom(34, 0, 10, 2);

    auto quad = [&](const QVector3D p[4], const float uv[4][2], const QRectF& rect, const QVector3D& middle) {
        const QVector3D centre = (p[0] + p[1] + p[2] + p[3]) / 4;
        QVector3D normal = QVector3D::crossProduct(p[1] - p[0], p[3] - p[0]).normalized();
        if (QVector3D::dotProduct(normal, centre - middle) < 0)
            normal = -normal;
        const Corner c[4] = { { p[0], normal, uv[0][0], uv[0][1] },
                              { p[1], normal, uv[1][0], uv[1][1] },
                              { p[2], normal, uv[2][0], uv[2][1] },
                              { p[3], normal, uv[3][0], uv[3][1] } };
        addQuad(out, c, normal, rect, part);
    };

    for (int i = 0; i + 1 < rings; i++) {
        const QVector3D middle = (at(i, -5, -1) + at(i + 1, -5, -1)) / 2;
        const float v0 = row(i);
        const float v1 = row(i + 1);
        {
            const QVector3D p[4] = { at(i, x0, z1), at(i, x1, z1), at(i + 1, x1, z1), at(i + 1, x0, z1) };
            const float uv[4][2] = { { 24, v0 }, { 34, v0 }, { 34, v1 }, { 24, v1 } };
            quad(p, uv, front, middle);
        }
        {
            const QVector3D p[4] = { at(i, x1, z0), at(i, x0, z0), at(i + 1, x0, z0), at(i + 1, x1, z0) };
            const float uv[4][2] = { { 36, v0 }, { 46, v0 }, { 46, v1 }, { 36, v1 } };
            quad(p, uv, back, middle);
        }
        {
            const QVector3D p[4] = { at(i, x0, z0), at(i, x0, z1), at(i + 1, x0, z1), at(i + 1, x0, z0) };
            const float uv[4][2] = { { 22, v0 }, { 24, v0 }, { 24, v1 }, { 22, v1 } };
            quad(p, uv, outer, middle);
        }
        {
            const QVector3D p[4] = { at(i, x1, z1), at(i, x1, z0), at(i + 1, x1, z0), at(i + 1, x1, z1) };
            const float uv[4][2] = { { 34, v0 }, { 36, v0 }, { 36, v1 }, { 34, v1 } };
            quad(p, uv, inner, middle);
        }
    }
    {
        const QVector3D p[4] = { at(0, x0, z0), at(0, x1, z0), at(0, x1, z1), at(0, x0, z1) };
        const float uv[4][2] = { { 24, 0 }, { 34, 0 }, { 34, 2 }, { 24, 2 } };
        quad(p, uv, top, at(1, -5, -1));
    }
    {
        const int last = rings - 1;
        const QVector3D p[4] = { at(last, x0, z0), at(last, x1, z0), at(last, x1, z1), at(last, x0, z1) };
        const float uv[4][2] = { { 34, 0 }, { 44, 0 }, { 44, 2 }, { 34, 2 } };
        quad(p, uv, bottom, at(last - 1, -5, -1));
    }
}
}  // namespace SkinKit
