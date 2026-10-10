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

#include <QMatrix4x4>
#include <QVector3D>

#include <array>
#include <vector>

namespace SkinKit {

// The cape as cloth: a chain of points hanging from the shoulders, stepped with
// verlet integration. It lives in the room the figure stands in, not in the
// figure's own space, so turning the figure or starting to run leaves the cape
// behind for a moment and it swings back on its own.
class Cloth {
   public:
    static constexpr int Nodes = 9;
    static constexpr float Length = 16.0f;
    static constexpr float Segment = Length / (Nodes - 1);

    // `shoulders` places the body's joint space in the room.
    void reset(const QMatrix4x4& shoulders, float lift = 0);
    // `lift` is how far, in degrees, the pose alone holds the cape off the back.
    // Returns true while the cloth is still moving.
    bool step(const QMatrix4x4& shoulders, float lift, float seconds);

    bool started() const { return m_started; }
    const std::array<QVector3D, Nodes>& nodes() const { return m_now; }
    float fastest() const { return m_fastest; }

   private:
    void tick(const QMatrix4x4& shoulders, const QMatrix4x4& toBody, float lift, float dt);

    std::array<QVector3D, Nodes> m_now;
    std::array<QVector3D, Nodes> m_before;
    QMatrix4x4 m_shoulders;
    float m_lift = 0;
    float m_owed = 0;
    float m_clock = 0;
    float m_still = 0;
    float m_fastest = 0;
    bool m_started = false;
};

// The cape's mesh along a chain of points given in the figure's own space.
// `across` is the unit vector from the figure's right shoulder to its left.
void buildCape(const std::array<QVector3D, Cloth::Nodes>& nodes, const QVector3D& across, std::vector<Vertex>& out);

}  // namespace SkinKit
