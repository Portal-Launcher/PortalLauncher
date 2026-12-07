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

#include "SkinCape.h"

#include "SkinShell.h"

#include <QMatrix4x4>

#include <algorithm>
#include <cmath>

namespace SkinKit {

namespace {

constexpr float PinZ = -2.36f;  // the back of the torso, over the jacket, where the hinge is
constexpr float Half = 5.0f;    // half the board's width
constexpr float Row = 2.0f;     // texels between rows down it
constexpr float TexelsPerBlock = 16.0f;
constexpr float GameTicks = 20.0f;
// The cloak closes a quarter of its gap each tick, after the player has moved, so at a steady speed it trails
// by three ticks' worth of travel.
constexpr float Chase = 0.25f;
constexpr float Trail = (1.0f - Chase) / Chase;

// How quickly the board's angles follow, as the natural frequency of a critically damped spring. At 12 a
// change is all but done in half a second and never swings past.
constexpr float Follow = 12.0f;
// The hem follows the hinge on a softer spring, and the gap between them is the bend.
constexpr float HemFollow = 9.0f;
constexpr float MostLag = 4.0f;
// How far down the board, in radians of the stride, the bob has got to by the hem.
constexpr float WaveDelay = 1.0f;
// A fast turn lifts it, by this much of the side angle past a little: a pose's own sway is not a turn.
constexpr float SpinLift = 0.25f;
constexpr float SpinCalm = 4.0f;
// Moved further than this in a tick, or turned faster than this, the figure was put somewhere, not moved there.
constexpr float Jump = 1.5f;
constexpr float MostTurn = 4000.0f;  // degrees a second
constexpr float FloorGap = 0.06f;

QMatrix4x4 turned(float degrees)
{
    QMatrix4x4 m;
    m.rotate(degrees, 0, 1, 0);
    return m;
}

QVector3D hingeOf(const Rig& rig)
{
    return rig.shoulders.map(QVector3D(0, 0, PinZ));
}

// The game's bob: how high a stride throws the cape, from the step's length up to a tenth of a block.
float bobSize(float speed)
{
    return 32.0f * std::min(0.1f, std::max(0.0f, speed) / GameTicks);
}

// The game's numbers from the gap between the player and the cloak, in blocks, in the figure's frame.
CapeAngles fromGap(const QVector3D& gap, float bob, float crouch)
{
    const float out = std::clamp(gap.z() * 100.0f, 0.0f, 150.0f);
    const float side = std::clamp(gap.x() * 100.0f, -20.0f, 20.0f);
    const float rise = std::clamp(-gap.y() * 10.0f, -6.0f, 32.0f) + bob + 25.0f * crouch;
    return { 6.0f + out / 2.0f + rise, -side / 2.0f, side / 2.0f };
}

QVector3D lerp(const QVector3D& a, const QVector3D& b, float t)
{
    return a + (b - a) * t;
}

}  // namespace

// ---- the game's rule

CapeAngles GameCape::settled(const CapeInput& in)
{
    const QVector3D gap(0, 0, Trail * in.speed / GameTicks);
    return fromGap(gap, in.bob.x() * bobSize(in.speed), in.crouch);
}

void GameCape::reset(const CapeInput& in)
{
    const QMatrix4x4 room = turned(in.turn);
    m_travel = QVector3D();
    m_player[0] = m_player[1] = room.map(hingeOf(in.rig)) / TexelsPerBlock;
    // Already trailing as far as it would at this speed.
    m_cloak[0] = m_cloak[1] = m_player[1] - room.mapVector(QVector3D(0, 0, Trail * in.speed / GameTicks));
    m_turn[0] = m_turn[1] = in.turn;
    m_bob[0] = m_bob[1] = in.bob;
    m_bobSize[0] = m_bobSize[1] = bobSize(in.speed);
    m_owed = 0;
    m_started = true;
    show(in);
}

bool GameCape::step(const CapeInput& in, float seconds)
{
    if (!m_started) {
        reset(in);
        return false;
    }
    m_owed = std::min(m_owed + seconds, 10.0f / GameTicks);
    while (m_owed >= 1.0f / GameTicks) {
        m_owed -= 1.0f / GameTicks;
        tick(in);
    }
    show(in);
    return (m_cloak[1] - m_cloak[0]).lengthSquared() > 1e-10f || (m_player[1] - m_player[0]).lengthSquared() > 1e-10f || in.speed > 0 ||
           m_bobSize[1] > 1e-4f || m_turn[1] != in.turn;
}

void GameCape::tick(const CapeInput& in)
{
    m_player[0] = m_player[1];
    m_cloak[0] = m_cloak[1];
    m_turn[0] = m_turn[1];
    m_bob[0] = m_bob[1];
    m_bobSize[0] = m_bobSize[1];

    const QMatrix4x4 room = turned(in.turn);
    m_travel += room.mapVector(QVector3D(0, 0, in.speed / GameTicks));
    m_player[1] = m_travel + room.map(hingeOf(in.rig)) / TexelsPerBlock;
    // The game gives up on a cloak that has fallen far behind and puts it back on the player.
    if ((m_player[1] - m_cloak[1]).length() > 10.0f)
        m_cloak[1] = m_player[1];
    m_cloak[1] += (m_player[1] - m_cloak[1]) * Chase;
    m_bobSize[1] += (bobSize(in.speed) - m_bobSize[1]) * 0.4f;
    if (m_bobSize[1] < 1e-4f)
        m_bobSize[1] = 0;
    m_bob[1] = in.bob;
    m_turn[1] = in.turn;

    // Walking on the spot for hours would leave the numbers too big to subtract well.
    if (m_travel.length() > 512.0f) {
        const QVector3D back = m_travel;
        m_travel = QVector3D();
        for (int i = 0; i < 2; i++) {
            m_player[i] -= back;
            m_cloak[i] -= back;
        }
    }
}

void GameCape::show(const CapeInput& in)
{
    const float t = m_owed * GameTicks;
    const QVector3D gap = lerp(m_player[0], m_player[1], t) - lerp(m_cloak[0], m_cloak[1], t);
    const float turn = m_turn[0] + (m_turn[1] - m_turn[0]) * t;
    const float bob = (m_bob[0].x() + (m_bob[1].x() - m_bob[0].x()) * t) * (m_bobSize[0] + (m_bobSize[1] - m_bobSize[0]) * t);
    m_angles = fromGap(turned(-turn).mapVector(gap), bob, in.crouch);
}

// ---- the cape on the stage

void StageCape::Spring::step(float goal, float stiffness, float seconds)
{
    v += (stiffness * stiffness * (goal - x) - 2.0f * stiffness * v) * seconds;
    x += v * seconds;
}

bool StageCape::Spring::still(float goal) const
{
    return std::abs(goal - x) < 0.01f && std::abs(v) < 0.05f;
}

CapeAngles StageCape::target(const CapeInput& in, const QVector3D& hingeSpeed, float turning)
{
    // The game's numbers where its cloak settles for this speed, the speed being the pose's walking on the spot
    // and whatever the hinge itself is doing, in blocks a second. The cloak trails the way the figure was going a
    // moment ago, so a figure walking round a turn has it trailing off to one side.
    const float lag = qDegreesToRadians(std::clamp(turning * Trail / GameTicks, -90.0f, 90.0f));
    // Round a turn the cloak cuts the corner, chasing a hinge that goes round a small circle, and trails it by less.
    const float corner = Trail / GameTicks * qDegreesToRadians(turning);
    const QVector3D speed = QVector3D(-std::sin(lag), 0, std::cos(lag)) * in.speed + hingeSpeed / std::sqrt(1.0f + corner * corner);
    CapeAngles goal = fromGap(speed * (Trail / GameTicks), 0, in.crouch);
    goal.out += SpinLift * std::max(0.0f, std::abs(goal.yaw * 2.0f) - SpinCalm);
    return goal;
}

namespace {

// The stride's bob as it reaches each row, a moment later the further down the board.
std::array<float, CapeRows - 1> wave(const CapeInput& in)
{
    std::array<float, CapeRows - 1> out{};
    const float size = bobSize(in.speed);
    if (size <= 0)
        return out;
    for (int k = 1; k < CapeRows - 1; k++) {
        const float delay = WaveDelay * float(k) / float(CapeRows - 2);
        const float later = in.bob.x() * std::cos(delay) - in.bob.y() * std::sin(delay);
        out[k] = (later - in.bob.x()) * size;
    }
    return out;
}

}  // namespace

CapePoints StageCape::rest(const CapeInput& in)
{
    CapeAngles angles = target(in, QVector3D(), 0);
    angles.out += in.bob.x() * bobSize(in.speed);
    return layCape(in, angles, wave(in), true);
}

void StageCape::reset(const CapeInput& in)
{
    const CapeAngles goal = target(in, QVector3D(), 0);
    m_out = { goal.out, 0 };
    m_roll = { goal.roll, 0 };
    m_yaw = { goal.yaw, 0 };
    m_hem = m_out;
    m_hinge = turned(in.turn).map(hingeOf(in.rig));
    m_turn = in.turn;
    m_since = 0;
    m_owed = 0;
    m_asleep = true;
    m_started = true;
    shape(in);
}

bool StageCape::step(const CapeInput& in, float seconds)
{
    if (!m_started) {
        reset(in);
        return false;
    }
    m_owed = std::min(m_owed + seconds, Tick * 24);
    m_since += seconds;
    const int ticks = int(m_owed / Tick + 0.001f);
    m_owed = std::max(0.0f, m_owed - float(ticks) * Tick);
    if (ticks > 0) {
        // How fast the hinge and the turn went since they were last read, by the clock rather than by the ticks,
        // which a frame holds one or two of by turns.
        const QVector3D hinge = turned(in.turn).map(hingeOf(in.rig));
        QVector3D speed = turned(-in.turn).mapVector(hinge - m_hinge) / (m_since * TexelsPerBlock);
        float turning = (in.turn - m_turn) / m_since;
        if ((hinge - m_hinge).length() > Jump * float(ticks) || std::abs(turning) > MostTurn) {
            speed = QVector3D();
            turning = 0;
        }
        m_hinge = hinge;
        m_turn = in.turn;
        m_since = 0;
        const CapeAngles goal = target(in, speed, turning);
        const bool calm = speed.isNull() && turning == 0 && m_out.still(goal.out) && m_roll.still(goal.roll) && m_yaw.still(goal.yaw) && m_hem.still(goal.out);
        if (m_asleep && !calm)
            m_asleep = false;
        if (!m_asleep) {
            for (int i = 0; i < ticks; i++) {
                m_out.step(goal.out, Follow, Tick);
                m_roll.step(goal.roll, Follow, Tick);
                m_yaw.step(goal.yaw, Follow, Tick);
                m_hem.step(m_out.x, HemFollow, Tick);
            }
            if (calm) {
                // Asleep exactly where this pose always rests, not a hair off it.
                m_out = { goal.out, 0 };
                m_roll = { goal.roll, 0 };
                m_yaw = { goal.yaw, 0 };
                m_hem = m_out;
                m_asleep = true;
            }
        }
    }
    shape(in);
    return !m_asleep;
}

CapeAngles StageCape::angles() const
{
    return { m_out.x, m_roll.x, m_yaw.x };
}

void StageCape::shape(const CapeInput& in)
{
    CapeAngles now = angles();
    now.out += in.bob.x() * bobSize(in.speed);
    std::array<float, CapeRows - 1> bends = wave(in);
    const float lag = std::clamp(m_hem.x - m_out.x, -MostLag, MostLag);
    float least = 0;
    float most = 0;
    for (int k = 0; k < CapeRows - 1; k++) {
        bends[k] += lag * float(k) / float(CapeRows - 2);
        least = std::min(least, bends[k]);
        most = std::max(most, bends[k]);
    }
    m_bend = most - least;
    m_points = layCape(in, now, bends, true);
}

// ---- laying the board out

namespace {

struct Leg {
    QMatrix4x4 fromBack;  // the back's frame to the leg's
    QVector3D lo;
    QVector3D hi;
    QVector3D centre;  // in the back's frame, with the radius of a ball the box fits in, for a quick miss
    float reach = 0;
};

}  // namespace

CapePoints layCape(const CapeInput& in, const CapeAngles& angles, const std::array<float, CapeRows - 1>& bends, bool collide)
{
    const QMatrix4x4& back = in.rig.shoulders;
    // The game measures the angle from the upright figure; the board hangs from the back, which may be bent.
    // Never quite straight out from the back. No pose or turn comes near that, and past it the board would go on up over the head.
    QMatrix4x4 turn;
    turn.rotate(std::min(angles.out - in.rig.hunch, 85.0f), 1, 0, 0);
    turn.rotate(angles.roll, 0, 0, 1);
    turn.rotate(angles.yaw, 0, 1, 0);
    const QVector3D across = turn.mapVector(QVector3D(1, 0, 0));
    const QVector3D down = turn.mapVector(QVector3D(0, -1, 0));
    const QVector3D away = turn.mapVector(QVector3D(0, 0, -1));

    // Rolled or turned about its middle, one top corner would rise over the shoulders or dip into the back.
    // The board is moved down and back by just enough that neither does.
    QVector3D hinge(0, 0, PinZ);
    {
        const QVector3D a = across * Half;
        const float high = std::max(a.y(), -a.y());
        const float forward = std::max(a.z(), -a.z());
        hinge -= QVector3D(0, high, forward);
    }

    std::vector<Leg> legs;
    // The floor, as a height in the back's frame: up in the figure, read in the back's frame.
    QVector3D up;
    float floor = -1e9f;
    if (collide) {
        for (const Box& box : boxes()) {
            if (box.overlay || box.sheet != SkinSheet || (box.part != RightLeg && box.part != LeftLeg))
                continue;
            // Kept clear of the trousers and a little more.
            const float grow = 0.35f;
            Leg leg{ in.rig.parts[box.part].inverted() * back, box.min - QVector3D(grow, grow, grow), box.max + QVector3D(grow, grow, grow), {}, 0 };
            leg.centre = back.inverted().map(in.rig.parts[box.part].map((leg.lo + leg.hi) / 2));
            leg.reach = (leg.hi - leg.lo).length() / 2;
            legs.push_back(leg);
        }
        if (in.floor) {
            up = QVector3D(back(1, 0), back(1, 1), back(1, 2));
            floor = FloorY + FloorGap - back(1, 3);
        }
    }
    auto blocked = [&](const QVector3D& from, const QVector3D& along) {
        // The back, the shoulders and the floor are flat, so a straight stretch that clears them at both far
        // corners clears them all along.
        for (const float u : { -Half, Half }) {
            const QVector3D p = from + across * u + along * Row;
            if (p.z() > PinZ + 0.001f || p.y() > 0.001f || QVector3D::dotProduct(up, p) < floor)
                return true;
        }
        const QVector3D middle = from + along * (Row / 2);
        for (const Leg& leg : legs) {
            if ((middle - leg.centre).length() > leg.reach + Half + Row)
                continue;
            for (int t = 1; t <= 3; t++) {
                for (int u = -4; u <= 4; u++) {
                    const QVector3D q = leg.fromBack.map(from + across * (Half * float(u) / 4) + along * (Row * float(t) / 3));
                    if (q.x() > leg.lo.x() && q.x() < leg.hi.x() && q.y() > leg.lo.y() && q.y() < leg.hi.y() && q.z() > leg.lo.z() && q.z() < leg.hi.z())
                        return true;
                }
            }
        }
        return false;
    };    auto direction = [&](float degrees) {
        const float r = qDegreesToRadians(degrees);
        return down * std::cos(r) + away * std::sin(r);
    };

    std::array<QVector3D, CapeRows> rows;
    rows[0] = hinge;
    float rested = -1000.0f;
    for (int k = 0; k + 1 < CapeRows; k++) {
        float bend = bends[k];
        if (collide && blocked(rows[k], direction(bend))) {
            // Turned out from whatever it met until it is clear, then back in to where it just touches. Resting on
            // something, the stretch above has usually just found the angle this one needs, so that is tried first.
            float touching = bend;
            float clear = bend;
            bool found = rested > bend && !blocked(rows[k], direction(rested));
            if (found)
                clear = rested;
            while (!found && clear < bend + 150.0f) {
                touching = clear;
                clear += 15.0f;
                found = !blocked(rows[k], direction(clear));
            }
            if (found) {
                for (int i = 0; i < 7; i++) {
                    const float mid = (touching + clear) / 2;
                    (blocked(rows[k], direction(mid)) ? touching : clear) = mid;
                }
                bend = clear;
            }
        }
        rested = bend;
        rows[k + 1] = rows[k] + direction(bend) * Row;
    }

    CapePoints points;
    for (int r = 0; r < CapeRows; r++) {
        points[r * 2] = back.map(rows[r] - across * Half);
        points[r * 2 + 1] = back.map(rows[r] + across * Half);
    }
    return points;
}

// ---- meshes

namespace {

QVector3D unit(const QVector3D& v)
{
    const float s = v.length();
    return s > 1e-6f ? v / s : v;
}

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
    static const int flipped[6] = { 0, 3, 2, 0, 2, 1 };
    const int* order = QVector3D::dotProduct(lie, facing) > 0 ? same : flipped;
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

void buildCape(const CapePoints& points, std::vector<Vertex>& out)
{
    constexpr float thick = 1.0f;
    auto at = [&points](int r, int side) { return points[r * 2 + side]; };

    // Per row: across the board, down it, and out of it away from the back.
    std::array<QVector3D, CapeRows> across;
    std::array<QVector3D, CapeRows> along;
    std::array<QVector3D, CapeRows> away;
    for (int r = 0; r < CapeRows; r++) {
        across[r] = unit(at(r, 1) - at(r, 0));
        const int a = std::max(r - 1, 0);
        const int b = std::min(r + 1, CapeRows - 1);
        along[r] = unit((at(b, 0) + at(b, 1)) - (at(a, 0) + at(a, 1)));
        away[r] = unit(QVector3D::crossProduct(across[r], along[r]));
    }
    auto outer = [&](int r, int side) { return at(r, side) + away[r] * thick; };

    // The texture as the game lays a cape out: outside, inside, the two edges, top and bottom. Side 0 is the
    // right shoulder, the -x side; seen from behind, the outside reads from the left shoulder across.
    const QRectF outside(1, 1, 10, 16);
    const QRectF inside(12, 1, 10, 16);
    const QRectF leftEdge(0, 1, 1, 16);
    const QRectF rightEdge(11, 1, 1, 16);
    const QRectF top(1, 0, 10, 1);
    const QRectF bottom(11, 0, 10, 1);
    auto v = [](int r) { return 1.0f + Row * float(r); };
    const float uOut[2] = { 11, 1 };
    const float uIn[2] = { 12, 22 };

    for (int r = 0; r + 1 < CapeRows; r++) {
        const QVector3D facing = away[r] + away[r + 1];
        const Corner back[4] = {
            { outer(r, 0), away[r], uOut[0], v(r) },
            { outer(r, 1), away[r], uOut[1], v(r) },
            { outer(r + 1, 1), away[r + 1], uOut[1], v(r + 1) },
            { outer(r + 1, 0), away[r + 1], uOut[0], v(r + 1) },
        };
        addQuad(out, back, facing, outside);
        const Corner front[4] = {
            { at(r, 0), -away[r], uIn[0], v(r) },
            { at(r, 1), -away[r], uIn[1], v(r) },
            { at(r + 1, 1), -away[r + 1], uIn[1], v(r + 1) },
            { at(r + 1, 0), -away[r + 1], uIn[0], v(r + 1) },
        };
        addQuad(out, front, -facing, inside);
        const Corner right[4] = {
            { outer(r, 0), -across[r], 11, v(r) },
            { at(r, 0), -across[r], 12, v(r) },
            { at(r + 1, 0), -across[r + 1], 12, v(r + 1) },
            { outer(r + 1, 0), -across[r + 1], 11, v(r + 1) },
        };
        addQuad(out, right, -(across[r] + across[r + 1]), rightEdge);
        const Corner left[4] = {
            { at(r, 1), across[r], 0, v(r) },
            { outer(r, 1), across[r], 1, v(r) },
            { outer(r + 1, 1), across[r + 1], 1, v(r + 1) },
            { at(r + 1, 1), across[r + 1], 0, v(r + 1) },
        };
        addQuad(out, left, across[r] + across[r + 1], leftEdge);
    }
    {
        const Corner lid[4] = {
            { at(0, 0), -along[0], uOut[0], 0 },
            { at(0, 1), -along[0], uOut[1], 0 },
            { outer(0, 1), -along[0], uOut[1], 1 },
            { outer(0, 0), -along[0], uOut[0], 1 },
        };
        addQuad(out, lid, -along[0], top);
        const int r = CapeRows - 1;
        const Corner hem[4] = {
            { at(r, 0), along[r], uOut[0] + 10, 0 },
            { at(r, 1), along[r], uOut[1] + 10, 0 },
            { outer(r, 1), along[r], uOut[1] + 10, 1 },
            { outer(r, 0), along[r], uOut[0] + 10, 1 },
        };
        addQuad(out, hem, along[r], bottom);
    }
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
        QVector3D normal = unit(QVector3D::crossProduct(p[1] - p[0], p[3] - p[0]));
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
