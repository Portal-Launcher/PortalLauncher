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

constexpr float Tick = 1.0f / 120.0f;
constexpr float Gravity = 130.0f;   // texels per second squared; a little under real, it is cloth
constexpr float Drag = 3.2f;        // per second
constexpr float RestAngle = 6.0f;   // the game hangs a cape this far off the back
constexpr float BackPlane = -2.0f;  // the back of the torso, in the body's space
constexpr float StillSpeed = 0.35f; // texels per second
constexpr float StillFor = 0.25f;

// Where the cape is pinned, in the body's joint space: the nape of the neck.
const QVector3D pin(0, 0, BackPlane);

float slopeFor(float lift)
{
    return std::tan(qDegreesToRadians(std::clamp(RestAngle + lift * 0.55f, 0.0f, 80.0f)));
}

}  // namespace

void Cloth::reset(const QMatrix4x4& shoulders, float lift)
{
    const float slope = slopeFor(lift);
    const QVector3D hang = QVector3D(0, -1, -slope).normalized();
    for (int i = 0; i < Nodes; i++)
        m_now[i] = m_before[i] = shoulders.map(pin + hang * (Segment * float(i)));
    m_shoulders = shoulders;
    m_lift = lift;
    m_owed = 0;
    m_still = StillFor;
    m_fastest = 0;
    m_started = true;
}

bool Cloth::step(const QMatrix4x4& shoulders, float lift, float seconds)
{
    if (!m_started) {
        reset(shoulders, lift);
        return false;
    }
    const bool moved = !qFuzzyCompare(shoulders, m_shoulders) || std::abs(lift - m_lift) > 0.01f;
    if (!moved && m_still >= StillFor)
        return false;

    const QMatrix4x4 from = m_shoulders;
    const float liftFrom = m_lift;
    m_owed += std::min(seconds, 0.1f);
    const int ticks = int(m_owed / Tick);
    m_owed -= float(ticks) * Tick;
    for (int i = 0; i < ticks; i++) {
        // The body gets to where it is going over the frame, not in one jump at its start.
        const float t = float(i + 1) / float(ticks);
        QMatrix4x4 between;
        for (int k = 0; k < 16; k++)
            between.data()[k] = from.constData()[k] + (shoulders.constData()[k] - from.constData()[k]) * t;
        tick(between, between.inverted(), liftFrom + (lift - liftFrom) * t, Tick);
    }
    if (ticks > 0) {
        m_shoulders = shoulders;
        m_lift = lift;
        m_still = m_fastest < StillSpeed ? m_still + float(ticks) * Tick : 0.0f;
    }
    return m_still < StillFor;
}

void Cloth::tick(const QMatrix4x4& shoulders, const QMatrix4x4& toBody, float lift, float dt)
{
    m_clock += dt;
    const float keep = std::exp(-Drag * dt);
    const QVector3D fall(0, -Gravity * dt * dt, 0);
    // A pose that throws the cape back does it with wind, so the cloth ripples instead of hanging at an angle like a board.
    const float gust = std::max(0.0f, lift - 4.0f);
    const QVector3D behind = shoulders.mapVector(QVector3D(0, 0, -1));

    const std::array<QVector3D, Nodes> was = m_now;
    for (int i = 1; i < Nodes; i++) {
        const QVector3D speed = (m_now[i] - m_before[i]) * keep;
        const float ripple = 1.0f + 0.35f * std::sin(m_clock * 9.0f - float(i) * 0.9f);
        m_before[i] = m_now[i];
        m_now[i] += speed + fall + behind * (gust * 3.0f * ripple * dt * dt);
    }

    const float slope = slopeFor(lift);
    m_now[0] = shoulders.map(pin);
    for (int pass = 0; pass < 6; pass++) {
        // Each link keeps its length. The pinned end does not give.
        for (int i = 1; i < Nodes; i++) {
            QVector3D link = m_now[i] - m_now[i - 1];
            const float length = link.length();
            if (length < 1e-5f)
                continue;
            link *= (length - Segment) / length;
            if (i == 1) {
                m_now[i] -= link;
            } else {
                m_now[i - 1] += link * 0.5f;
                m_now[i] -= link * 0.5f;
            }
        }
        // Cloth does not fold flat: every other point stays most of two links apart.
        for (int i = 2; i < Nodes; i++) {
            QVector3D span = m_now[i] - m_now[i - 2];
            const float length = span.length();
            const float least = Segment * 1.86f;
            if (length >= least || length < 1e-5f)
                continue;
            span *= (least - length) / length;
            if (i == 2) {
                m_now[i] += span;
            } else {
                m_now[i - 2] -= span * 0.5f;
                m_now[i] += span * 0.5f;
            }
        }
        // And it cannot pass through the back or the legs: it stays behind a plane that leans out from the neck.
        for (int i = 1; i < Nodes; i++) {
            QVector3D local = toBody.map(m_now[i]);
            const float limit = BackPlane + std::min(local.y(), 0.0f) * slope;
            if (local.z() > limit) {
                local.setZ(limit);
                m_now[i] = shoulders.map(local);
            }
        }
    }

    m_fastest = 0;
    for (int i = 1; i < Nodes; i++)
        m_fastest = std::max(m_fastest, (m_now[i] - was[i]).length() / dt);
}

namespace {

struct Corner {
    QVector3D position;
    QVector3D normal;
    float u;
    float v;
};

void addQuad(std::vector<Vertex>& out, const Corner c[4], const QVector3D& facing, const QRectF& rect)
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
        v.info[0] = float(Cape);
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

}  // namespace SkinKit
