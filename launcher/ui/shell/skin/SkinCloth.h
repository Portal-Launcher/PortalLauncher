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
#include "SkinPose.h"

#include <QMatrix4x4>
#include <QVector3D>

#include <array>
#include <vector>

namespace SkinKit {

// The cape: a heavy panel of cloth hinged at the shoulders, the way the game
// hangs one, with enough give along its length to read as cloth.
//
// It is not a free simulation. Two springs carry everything that moves: how far
// the panel stands off the back, and how far it leans to one side. Both are
// damped so they arrive without bouncing. What they aim for comes from the
// pose (speed throws the cape back), from how fast the figure is being turned,
// and from the body itself: the panel is never allowed nearer than the legs and
// arms behind it. The bend along the length follows from how fast the panel is
// moving, so the hem trails. Nothing here can jitter, and it comes to a dead
// stop a moment after the body does.
class Cloth {
   public:
    static constexpr int Nodes = 9;
    static constexpr float Length = 16.0f;
    static constexpr float Segment = Length / (Nodes - 1);

    struct Input {
        Rig rig;              // where every body part is, in the figure's space
        bool slim = false;
        float lift = 0;       // degrees the pose throws the cape back (speed, mostly)
        float turnRate = 0;   // degrees per second the figure is turning in the room
        float wind = 1;       // 0 to 1: how alive the air is. 0 once the figure has slowed to a stop.
        bool floor = true;    // there is ground under the figure for the hem to land on
    };

    // Puts the cape where it would come to rest for this input.
    void reset(const Input& input);
    // Returns true while the cape is still moving.
    bool step(const Input& input, float seconds);

    bool started() const { return m_started; }
    // The centre line from the neck to the hem, in the figure's space.
    const std::array<QVector3D, Nodes>& nodes() const { return m_nodes; }
    float angle() const { return m_angle; }
    float sway() const { return m_sway; }

    // The least angle, in degrees off the back, at which the panel clears the legs and arms behind it.
    static float clearance(const Input& input);

   private:
    void aim(const Input& input, float& angle, float& sway) const;
    void shape(const Input& input);

    std::array<QVector3D, Nodes> m_nodes;
    float m_angle = 6;
    float m_angleSpeed = 0;
    float m_sway = 0;
    float m_swaySpeed = 0;
    float m_curl = 0;
    float m_clear = 0;
    float m_clock = 0;
    bool m_started = false;
};

// The cape's mesh along its centre line. `across` is the unit vector from the figure's right shoulder to its left.
void buildCape(const std::array<QVector3D, Cloth::Nodes>& nodes, const QVector3D& across, std::vector<Vertex>& out);

// An elytra wing as a mesh in its own joint space. Folded it is the flat board the game draws.
// As it spreads it takes a shallow curve along its length and sweeps back toward the tip, like a wing.
constexpr int WingVertices = (5 * 4 + 2) * 6;
void buildWing(bool left, float spread, std::vector<Vertex>& out);

}  // namespace SkinKit