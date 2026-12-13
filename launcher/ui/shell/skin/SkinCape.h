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

#include <QImage>
#include <QVector2D>
#include <QVector3D>

#include <array>
#include <vector>

// The cape: still the one every Minecraft player knows, but worn instead of hinged.
//
// The game hangs a flat board from a hinge behind the back and swings it out by a few angles it works out from how
// the player moves. Standing it rests 6 degrees off the back, so from the side there is a wedge of air between the
// board and the legs. GameCape below is that rule as it stands, kept as a yardstick for side by side pictures.
//
// StageCape is what the stage shows. It is the same ten by sixteen texels, one thick, cut into eight panels of two
// texels each. A panel never bends across, only where it meets the next, so it stays blocky and crisp. The top edge
// is sewn along the shoulders, right on the back's surface. Every panel is pulled the way the cape would hang: down,
// tipped by how the shoulders are moving, and out by the air of walking on the spot. It lies on the back because the
// back is in the way, and hangs straight just clear of the legs below it. Each panel partly carries on the lean of the
// one above, so it curves like something with a little stiffness, and follows on a damped spring that is quicker at
// the top than at the hem, so the hem trails a turn and settles once. Whatever is in its way (torso, legs, arms, head,
// floor) turns it out until it just clears, and hands it the speed it was pushed with.
namespace SkinKit {

// The game's board: degrees out from the back about the hinge, the hem swung toward +x, and the +x edge turned back.
struct CapeAngles {
    float out = 6;
    float roll = 0;
    float yaw = 0;
};

// How far the skin's outer layer stands off the body where the cape lies on it, in texels. The jacket and the
// sleeves meet the cape at the back, the trousers below it, and the hat over its collar when the head tips back.
// Nothing painted there, nothing in the way.
struct CapeFit {
    float back = 0.27f;
    float legs = 0.25f;
    float hat = 0.5f;
};
CapeFit capeFit(const QImage& skin, bool slim, bool jacket = true, bool sleeves = true, bool pants = true, bool hat = true);

struct CapeInput {
    Rig rig;
    float turn = 0;     // degrees the figure is turned in the room: the view's yaw
    float speed = 0;    // blocks a second the pose would carry the figure forward
    QVector2D bob;      // the stride's bob, as the sine and cosine of its phase
    float crouch = 0;   // 0 to 1
    bool floor = true;  // there is ground under the figure
    bool slim = false;
    CapeFit fit;
};

constexpr int CapeRows = 9;  // a row every two texels down the sixteen
constexpr int CapePanels = CapeRows - 1;
using CapePoints = std::array<QVector3D, CapeRows * 2>;  // row by row from the top, the -x edge then the +x edge, on the inside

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

    QVector3D m_travel;     // how far the figure would have walked, in blocks
    QVector3D m_player[2];  // the hinge in the room, a tick ago and now
    QVector3D m_cloak[2];
    float m_turn[2] = {};
    QVector2D m_bob[2];
    float m_bobSize[2] = {};
    float m_owed = 0;
    CapeAngles m_angles;
    bool m_started = false;
};

// The game's board laid out from its angles, through whatever is in the way as the game draws it.
CapePoints layBoard(const CapeInput& input, const CapeAngles& angles);

// Which way one panel hangs from its top edge, in degrees: out from straight down (behind the figure is positive)
// and over toward the figure's left. Measured in the figure's upright frame turned with its shoulders.
struct CapeLean {
    float out = 0;
    float side = 0;
};
using CapeLeans = std::array<CapeLean, CapePanels>;

class StageCape {
   public:
    static constexpr float Tick = 1.0f / 240.0f;

    // Hung as it rests for this input, and asleep.
    void reset(const CapeInput& input);
    // Returns true while the cape is still moving.
    bool step(const CapeInput& input, float seconds);
    bool started() const { return m_started; }
    bool asleep() const { return m_asleep; }
    const CapePoints& points() const { return m_points; }
    // How each panel hangs as shown, after whatever it lies on.
    const CapeLeans& leans() const { return m_shown; }
    // How far, in texels, the top edge has been pushed down the back by the head tipping back over it.
    float slide() const { return m_slide; }

    // The shape it rests in for this input: what cards, photos and reduced motion show, and where it goes to sleep.
    static CapePoints rest(const CapeInput& input);
    // Which way the cape would hang with nothing in its way, for shoulders moving at `velocity` and speeding up by
    // `shove`, both in blocks in the frame the leans are measured in. `weight` is how hard it is pulled that way,
    // 1 for gravity alone.
    static CapeLean hang(const CapeInput& input, const QVector3D& velocity, const QVector3D& shove, float* weight = nullptr);

   private:
    struct Spring {
        float x = 0;
        float v = 0;
    };
    void settle(const CapeInput& input);
    bool sameAsSeen(const CapeInput& input) const;
    void see(const CapeInput& input);

    std::array<Spring, CapePanels> m_out;
    std::array<Spring, CapePanels> m_side;
    CapeLeans m_shown;
    CapePoints m_points;
    float m_slide = 0;
    QVector3D m_hinge;     // the top of the back in the room, in blocks, as last read
    QVector3D m_velocity;  // the shoulders' speed and how it is changing, smoothed, in blocks in the room
    QVector3D m_shove;
    float m_turn = 0;
    float m_since = 0;  // seconds since the hinge was last read
    float m_owed = 0;
    // What the cape went to sleep on. Asleep, it wakes when any of it changes.
    CapeInput m_seen;
    bool m_asleep = false;
    bool m_started = false;
};

// The cape's mesh: each panel one texel thick, inside, outside, both edges, the top and the hem. `sewn` is the way
// straight out of the back the top edge is sewn along; left out, the top edge turns with the first panel, as the
// game's board does.
constexpr int CapeVertices = ((CapeRows - 1) * 4 + 2) * 6;
QVector3D capeSewn(const Rig& rig);
void buildCape(const CapePoints& points, std::vector<Vertex>& out, const QVector3D& sewn = QVector3D());

// An elytra wing as a mesh in its own joint space. Folded it is the flat board the game draws.
// As it spreads it takes a shallow curve along its length and sweeps back toward the tip, like a wing.
constexpr int WingVertices = (5 * 4 + 2) * 6;
void buildWing(bool left, float spread, std::vector<Vertex>& out);

}  // namespace SkinKit
