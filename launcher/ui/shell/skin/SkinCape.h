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

#include <QVector2D>
#include <QVector3D>

#include <array>
#include <vector>

// The cape: the one every Minecraft player knows, made a little nicer.
//
// What the game does (Java Edition's cape layer). The cape is a board 10 texels wide, 16 long and 1 thick,
// hinged along the top of the back. The player drags a point behind it, the cloak, which closes a quarter of
// its gap to the player every tick, twenty ticks a second. The gap, in blocks, read three ways gives three
// numbers: along the way the body faces times 100, held to 0..150 (call it out); across it times 100, held to
// -20..20 (side); up and down times 10, held to -6..32 (rise). A stride adds sin(distance walked * 6) * 32 *
// bob to the rise, bob being the length of a step up to a tenth of a block, and a crouch adds 25. The board
// is then turned out from the back by 6 + out / 2 + rise, rolled by side / 2 and turned about the up axis by
// side / 2. Standing it hangs 6 degrees off the back, walking it lifts and bobs, sprinting it flies out.
//
// The figure on the stage walks on the spot, so its speed comes from the pose, its stride from the pose's own
// clock, and the one real motion is the mouse turning it, which carries the hinge round a small circle.
// GameCape below is that rule as it stands, kept as the yardstick.
//
// StageCape is what the stage shows: the same numbers, and these small things on top.
// - The three angles move on critically damped springs toward where the game's would settle, in fixed
//   steps, so it is smooth instead of ticking and the same at any frame rate.
// - It bends a little along its length and never across it: the hem trails the hinge by a few degrees when
//   it lifts or drops, and the stride's bob runs down it a moment late.
// - It rests against the back, the legs and the floor instead of going through them.
// - A fast turn lifts it a little.
namespace SkinKit {

// The three angles of the board, in degrees, in the figure's own upright frame.
struct CapeAngles {
    float out = 6;   // out from the back about the hinge; more is further out
    float roll = 0;  // the hem swung toward +x
    float yaw = 0;   // the +x edge turned back
};

struct CapeInput {
    Rig rig;
    float turn = 0;       // degrees the figure is turned in the room: the view's yaw
    float speed = 0;      // blocks a second the pose would carry the figure forward
    QVector2D bob;        // the stride's bob, as the sine and cosine of its phase
    float crouch = 0;     // 0 to 1
    bool floor = true;    // there is ground under the figure
};

constexpr int CapeRows = 9;  // a row every two texels down the sixteen
using CapePoints = std::array<QVector3D, CapeRows * 2>;  // row by row from the hinge down, the -x edge then the +x edge

// The game's rule, ticking at twenty a second and drawn between ticks the way the game draws it.
class GameCape {
   public:
    void reset(const CapeInput& input);
    // Returns true while it is still moving.
    bool step(const CapeInput& input, float seconds);
    bool started() const { return m_started; }
    CapeAngles angles() const { return m_angles; }
    // What the game's numbers come to once nothing changes: walking, still, crouched.
    static CapeAngles settled(const CapeInput& input);

   private:
    void tick(const CapeInput& input);
    void show(const CapeInput& input);

    QVector3D m_travel;      // how far the figure would have walked, in blocks
    QVector3D m_player[2];   // the hinge in the room, a tick ago and now
    QVector3D m_cloak[2];
    float m_turn[2] = {};
    QVector2D m_bob[2];
    float m_bobSize[2] = {};
    float m_owed = 0;
    CapeAngles m_angles;
    bool m_started = false;
};

class StageCape {
   public:
    static constexpr float Tick = 1.0f / 240.0f;

    // Hung as it comes to rest for this input, and asleep.
    void reset(const CapeInput& input);
    // Returns true while the cape is still moving.
    bool step(const CapeInput& input, float seconds);
    bool started() const { return m_started; }
    bool asleep() const { return m_asleep; }
    const CapePoints& points() const { return m_points; }
    // The hinge's angles as they are now.
    CapeAngles angles() const;
    // How far, in degrees, the hem's direction is from the hinge's, not counting where it rests on something.
    float bend() const { return m_bend; }

    // Where the springs head for this input, which is where the game's numbers settle, plus a fast turn's lift.
    // 	urning is how fast the figure turns, in degrees a second.
    static CapeAngles target(const CapeInput& input, const QVector3D& hingeSpeed, float turning);
    // The shape it comes to rest in for this input: what cards, photos and reduced motion show.
    static CapePoints rest(const CapeInput& input);

   private:
    void tick(const CapeInput& input);
    void shape(const CapeInput& input);

    struct Spring {
        float x = 0;
        float v = 0;
        void step(float goal, float stiffness, float seconds);
        bool still(float goal) const;
    };
    Spring m_out;
    Spring m_roll;
    Spring m_yaw;
    Spring m_hem;  // the hem's angle out, which trails the hinge's
    QVector3D m_hinge;  // the hinge in the room, as of the last tick
    float m_turn = 0;
    float m_since = 0;  // seconds since the hinge was last read
    float m_owed = 0;
    float m_bend = 0;
    CapePoints m_points;
    bool m_asleep = false;
    bool m_started = false;
};

// Lays the board out from the hinge: the three angles, then each two-texel stretch down it turned out by its
// own extra angle about the board's width. With `collide` every stretch is turned out further where it would
// go through the torso or the legs, in front of the back, or under the floor.
CapePoints layCape(const CapeInput& input, const CapeAngles& angles, const std::array<float, CapeRows - 1>& bends, bool collide);

// The cape's mesh: the board one texel thick, inside, outside, both edges, the top and the hem.
constexpr int CapeVertices = ((CapeRows - 1) * 4 + 2) * 6;
void buildCape(const CapePoints& points, std::vector<Vertex>& out);

// An elytra wing as a mesh in its own joint space. Folded it is the flat board the game draws.
// As it spreads it takes a shallow curve along its length and sweeps back toward the tip, like a wing.
constexpr int WingVertices = (5 * 4 + 2) * 6;
void buildWing(bool left, float spread, std::vector<Vertex>& out);

}  // namespace SkinKit
