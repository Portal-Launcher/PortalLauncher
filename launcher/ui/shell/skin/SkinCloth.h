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

// The cape as cloth: a sheet of points across and down, sewn to the shoulders along its top edge.
//
// It lives in the room, not on the figure. The figure turning under the mouse, its shoulders
// rolling with a stride, a change of pose: all of that moves the top edge through the room and
// the rest of the sheet follows as heavy cloth does, a moment late, with gravity and the air
// doing the rest. It keeps its length, it stays outside the body and above the floor, and once
// nothing moves it it settles and goes to sleep, and then costs nothing until something does.
//
// It moves in steps of one fixed length whatever the frame rate, so it looks the same at 60
// frames a second, at 240, and with frames running free.
class Cloth {
   public:
    // A point every two texels: six across the ten of the cape, nine down its sixteen.
    static constexpr int Across = 6;
    static constexpr int Down = 9;
    static constexpr int Points = Across * Down;
    static constexpr float Gap = 2.0f;
    static constexpr float Width = Gap * (Across - 1);
    static constexpr float Length = Gap * (Down - 1);
    static constexpr float Tick = 1.0f / 240.0f;

    struct Input {
        Rig rig;           // where every body part is, in the figure's space
        float turn = 0;    // degrees the figure is turned in the room
        float air = 0;     // degrees the air the figure moves through would throw a hanging cloth back
        float buoyancy = 0;  // how much of its weight the cloth loses, 0 to 1 (under water)
        float wind = 0;    // 0 to 1: the little moving air around a figure that is alive
        bool floor = true;  // there is ground under the figure for the hem to land on
    };

    // Hangs the cape the way it comes to rest for this input, and stops it there.
    void reset(const Input& input);
    // Returns true while the cape is still moving.
    bool step(const Input& input, float seconds);

    bool started() const { return m_started; }
    bool asleep() const { return m_asleep; }
    // How far round the cloth has felt the view go so far. It trails the view in a fast turn.
    float turnFelt() const { return m_turn; }
    // Row by row from the neck down, each row from the right shoulder to the left, in the figure's space.
    const std::array<QVector3D, Points>& points() const { return m_shown; }
    QVector3D point(int row, int column) const { return m_shown[row * Across + column]; }

   private:
    // A body part's box, grown a little. Body parts only ever turn and move, so its own axes take a point in and out of it.
    struct Collider {
        QVector3D origin;
        QVector3D axis[3];
        QVector3D lo;
        QVector3D hi;
        QVector3D centre;  // in the room, with the radius of a ball the box fits in, for a quick miss
        float reach = 0;
        QVector3D local(const QVector3D& p) const
        {
            const QVector3D d = p - origin;
            return { QVector3D::dotProduct(d, axis[0]), QVector3D::dotProduct(d, axis[1]), QVector3D::dotProduct(d, axis[2]) };
        }
        QVector3D room(const QVector3D& q) const { return origin + axis[0] * q.x() + axis[1] * q.y() + axis[2] * q.z(); }
    };

    void place(const Input& input);
    // How the cape comes to rest for this input, in the figure's space. Worked out once a pose and kept.
    static std::array<QVector3D, Points> drapeFor(const Input& input);
    void tick(const Input& input, bool settling);
    void solve(int iterations);
    void keepLength();
    void collide(int i);
    void keepBehind(int i);
    QVector3D pushOut(QVector3D p, const QVector3D& last, bool& touched) const;
    void show(const Input& input);

    std::array<QVector3D, Points> m_x;     // in the room
    std::array<QVector3D, Points> m_last;  // where each point was a tick ago
    std::array<QVector3D, Points> m_speed;
    std::array<QVector3D, Points> m_shown;  // in the figure's space
    std::array<QVector3D, Across> m_pins;   // where the top row is sewn on, in the room
    std::vector<Collider> m_colliders;
    Collider m_back;  // the torso's own frame, for the rule that keeps the cape behind it and below the shoulders
    QMatrix4x4 m_room;                       // the figure's space to the room
    QMatrix4x4 m_shoulders;                  // the shoulders in the room, as of the last tick
    bool m_floor = true;
    float m_owed = 0;
    float m_drift = 1;
    int m_calm = 0;
    float m_jump = 0;  // how far the limbs moved in the last step, at their far ends    // steps, roughly, since anything last moved the figure  // the most any point moved in the last step
    float m_turn = 0;  // how far round the cloth has felt the view go, which trails the view in a hard flick
    float m_clock = 0;
    float m_air = 0;
    int m_quiet = 0;
    bool m_asleep = false;
    bool m_started = false;
};

// The cape's mesh: the sheet one texel thick, inside, outside, both edges, the top and the hem.
constexpr int CapeVertices = ((Cloth::Across - 1) * (Cloth::Down - 1) * 2 + (Cloth::Down - 1) * 2 + (Cloth::Across - 1) * 2) * 6;
void buildCape(const std::array<QVector3D, Cloth::Points>& points, std::vector<Vertex>& out);

// An elytra wing as a mesh in its own joint space. Folded it is the flat board the game draws.
// As it spreads it takes a shallow curve along its length and sweeps back toward the tip, like a wing.
constexpr int WingVertices = (5 * 4 + 2) * 6;
void buildWing(bool left, float spread, std::vector<Vertex>& out);

}  // namespace SkinKit
