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
#include <limits>

namespace SkinKit {

namespace {

constexpr float Half = 5.0f;   // half the cape's width
constexpr float Row = 2.0f;    // texels down each panel
constexpr float Thick = 1.0f;  // and through it
constexpr float TexelsPerBlock = 16.0f;
constexpr float TorsoLength = 12.27f;  // shoulders to hips, the jacket included
constexpr float JacketDepth = 0.27f;
// Down the back the rows run with the shoulders; from the waist, over the rest of the cape, they come round to the hips.
constexpr float HipsFrom = 12.0f;
constexpr float HipsOver = 4.0f;

// The game's board hangs from here, behind the jacket.
constexpr float GamePinZ = -2.36f;
constexpr float GameTicks = 20.0f;
// The game's cloak closes a quarter of its gap each tick, after the player has moved, so at a steady speed it
// trails by three ticks' worth of travel.
constexpr float Chase = 0.25f;
constexpr float Trail = (1.0f - Chase) / Chase;

// The cape lies this far off the back's surface: no light gets between them, and they never fight over a pixel.
constexpr float Clear = 0.04f;
// Kept this far outside any body part's box, so the sampling below cannot miss a corner by a hair.
constexpr float Margin = 0.02f;
constexpr float FloorGap = 0.06f;

// Blocks a second squared: what makes things fall in the game.
constexpr float Gravity = 32.0f;
// The most the shoulders speeding up or turning counts for. A hard flick flares the cape out; counted in full it
// would fling it over the shoulders.
constexpr float MostShove = Gravity * 0.6f;
// Whatever the figure does, the cape is pulled down by at least this, so it can never turn over the head.
constexpr float LeastDown = Gravity * 0.4f;
// The air on the cape, a part growing with speed and a part with its square: walking (4.317 blocks a second) lifts
// it about 22 degrees and sprinting (5.612) about 30, short of the game's 38 and 48 because this cape is worn.
constexpr float Drag = 2.0f;
constexpr float DragSquared = 0.23f;
// Falling, the air comes from below, and the only way it can push a cape lying on the back is out.
constexpr float FallLift = 1.0f;
// How much of the lean of the panel above each panel carries on, and how much the top panel keeps to the back it
// is sewn to. Together they make the curve: hugging the shoulders, easing out, never a hinge.
constexpr float Carry = 0.5f;
constexpr float Sewn = 0.3f;
// Sewn along its whole top edge, the top panel swings to the side much less than it lifts.
constexpr float SewnAcross = 0.6f;
// The springs each panel follows its lean on: the top quick and firm, the hem slower, with one small settle. Natural
// frequencies per second, and how much of critical damping.
constexpr float TopRate = 13.0f;
constexpr float HemRate = 7.5f;
constexpr float TopDamping = 0.9f;
constexpr float HemDamping = 0.68f;
// The fastest a leg or an arm can throw a panel out, in degrees a second.
constexpr float MostPush = 240.0f;
constexpr float MostSide = 25.0f;
// How long the shoulders' speed and how it is changing take to read, in seconds. Shorter and the stride's jolts
// come through as jitter; longer and a turn is felt late.
constexpr float SpeedSmoothing = 0.025f;
constexpr float ShoveSmoothing = 0.04f;
// Moved further than this in a tick, or turned faster than this, the figure was put somewhere, not moved there.
constexpr float Jump = 1.5f;
constexpr float MostTurn = 4000.0f;  // degrees a second
// How far down the cape, in radians of the stride, the bob has got to by the hem.
constexpr float WaveDelay = 1.0f;
// Asleep once every panel is this close to where it rests, in degrees, and slower than this, in degrees a second.
constexpr float RestNear = 0.03f;
constexpr float RestStill = 0.3f;
// Where something holds a panel out, the angle it rests at is found on this grid, in degrees, so a pose held still
// comes to exactly the same shape every time.
constexpr float Grid = 1.0f / 32.0f;

QMatrix4x4 turned(float degrees)
{
    QMatrix4x4 m;
    m.rotate(degrees, 0, 1, 0);
    return m;
}

QVector3D unit(const QVector3D& v)
{
    const float s = v.length();
    return s > 1e-6f ? v / s : v;
}

QVector3D lerp(const QVector3D& a, const QVector3D& b, float t)
{
    return a + (b - a) * t;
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

bool anyPainted(const QImage& skin, const QRect& area)
{
    const QRect inside = area & skin.rect();
    for (int y = inside.top(); y <= inside.bottom(); y++) {
        for (int x = inside.left(); x <= inside.right(); x++) {
            // The same line the outer layer is drawn by: anything more than a breath of alpha is there.
            if (qAlpha(skin.pixel(x, y)) > 4)
                return true;
        }
    }
    return false;
}

// The stride's bob as it reaches each panel, a moment later the further down.
std::array<float, CapePanels> bobOf(const CapeInput& in)
{
    std::array<float, CapePanels> out{};
    const float size = bobSize(in.speed);
    if (size <= 0)
        return out;
    for (int k = 0; k < CapePanels; k++) {
        const float delay = WaveDelay * float(k) / float(CapePanels - 1);
        out[k] = (in.bob.x() * std::cos(delay) - in.bob.y() * std::sin(delay)) * size;
    }
    return out;
}

// Where panel k heads for: the free hang, plus part of how far the panel above it is off its own. For the top
// panel, "above" is the back.
CapeLean goalFor(int k, const CapeLean& above, const CapeLean& free, const std::array<float, CapePanels>& bobs)
{
    const CapeLean target{ free.out + bobs[k], free.side };
    if (k == 0)
        return { target.out + Sewn * (above.out - target.out), target.side + SewnAcross * (above.side - target.side) };
    const CapeLean prior{ free.out + bobs[k - 1], free.side };
    return { target.out + Carry * (above.out - prior.out), target.side + Carry * (above.side - prior.side) };
}

// The figure's upright frame turned with its shoulders: up is up, and x lies along the shoulders seen from above.
// Leans are measured in it, so the cape turns with the torso and still falls the way things fall.
struct HangFrame {
    QVector3D x;
    QVector3D z;

    explicit HangFrame(const Rig& rig)
    {
        const QVector3D along = rig.shoulders.mapVector(QVector3D(1, 0, 0));
        const QVector3D level(along.x(), 0, along.z());
        x = level.length() > 0.3f ? level.normalized() : QVector3D(1, 0, 0);
        z = QVector3D::crossProduct(x, QVector3D(0, 1, 0));
    }
    QVector3D into(const QVector3D& v) const { return { QVector3D::dotProduct(v, x), v.y(), QVector3D::dotProduct(v, z) }; }
    QVector3D direction(const CapeLean& lean) const
    {
        const float out = qDegreesToRadians(lean.out);
        const float side = qDegreesToRadians(lean.side);
        return x * std::sin(side) + (QVector3D(0, -std::cos(out), 0) - z * std::sin(out)) * std::cos(side);
    }
    CapeLean leanOf(const QVector3D& d) const
    {
        const QVector3D h = into(unit(d));
        return { qRadiansToDegrees(std::atan2(-h.z(), -h.y())), qRadiansToDegrees(std::asin(std::clamp(h.x(), -1.0f, 1.0f))) };
    }
};

// The figure as the cape meets it, worked out once for an input: where the back is, which parts could be in the
// way and where the floor is. Then it lays the panels down the back one by one.
class Drape {
   public:
    explicit Drape(const CapeInput& in) : m_frame(in.rig), m_back(in.rig.shoulders), m_toBack(in.rig.shoulders.inverted())
    {
        m_backZ = -(2.0f + std::max(0.0f, in.fit.back) + Clear);
        m_across = unit(m_back.mapVector(QVector3D(1, 0, 0)));
        m_sewn = unit(m_back.mapVector(QVector3D(0, 0, -1)));
        // The hips, which a twisted chest does not turn: the cape's hem eases round to them.
        const QVector3D legs = in.rig.parts[RightLeg].mapVector(QVector3D(1, 0, 0)) + in.rig.parts[LeftLeg].mapVector(QVector3D(1, 0, 0));
        const QVector3D level(legs.x(), 0, legs.z());
        m_hips = level.length() > 0.3f ? level.normalized() : m_across;
        m_backLean = m_frame.leanOf(-m_back.mapVector(QVector3D(0, 1, 0)));
        m_floor = in.floor ? FloorY + FloorGap : -1e9f;
        for (const Box& box : boxes()) {
            if (box.overlay || box.sheet != SkinSheet || !box.usedWith(in.slim))
                continue;
            Obstacle part;
            part.lo = box.min;
            part.hi = box.max;
            switch (box.part) {
                case Head:
                    // A hat stands off the head on every side but the bottom: its rim lies over the shoulders, on the
                    // line the cape is sewn along, as the head itself does.
                    part.lo -= QVector3D(in.fit.hat, 0, in.fit.hat);
                    part.hi += QVector3D(in.fit.hat, in.fit.hat, in.fit.hat);
                    // Allowed to brush the collar: the head sits right on the line the cape is sewn along.
                    part.lo += QVector3D(0.01f, 0.01f, 0.01f);
                    part.hi -= QVector3D(0.01f, 0.01f, 0.01f);
                    part.head = true;
                    break;
                case RightArm:
                case LeftArm: {
                    // The sleeves are only in the way where the cape lies on them, which is when the back has its layer.
                    const float grow = (in.fit.back > 0 ? 0.22f : 0.0f) + Margin;
                    part.lo -= QVector3D(grow, grow, grow);
                    part.hi += QVector3D(grow, grow, grow);
                    // The arm from where it turns down. Above that is the top of the shoulder, which the cape is worn
                    // over: swinging forward it tips back under the cape's corner, inside its thickness, never out of it.
                    part.hi.setY(0);
                    break;
                }
                case RightLeg:
                case LeftLeg: {
                    const float grow = std::max(0.0f, in.fit.legs) + Margin;
                    part.lo -= QVector3D(grow, grow, grow);
                    part.hi += QVector3D(grow, grow, grow);
                    break;
                }
                default:
                    continue;
            }
            part.toPart = in.rig.parts[box.part].inverted();
            part.centre = in.rig.parts[box.part].map((part.lo + part.hi) / 2);
            part.reach = (part.hi - part.lo).length() / 2;
            m_parts.push_back(part);
        }
    }

    // The middle of the top edge before anything pushes it down the back.
    QVector3D anchor() const { return m_back.map(QVector3D(0, 0, m_backZ)); }
    const HangFrame& frame() const { return m_frame; }
    const CapeLean& backLean() const { return m_backLean; }

    // Lays the panels out from the top. `wanted(k, above)` says how panel k would like to hang, given how the one above
    // it ended up (for the top panel, the back). Each is turned out from whatever it would go into until it just
    // clears. `hints`, where the panels ended up last time, only makes that quicker. Returns how far the head pushed
    // the top edge down the back.
    template <class Wanted>
    float lay(Wanted wanted, CapePoints& points, CapeLeans& shown, const CapeLeans* hints = nullptr) const
    {
        const float slide = topSlide();
        std::array<QVector3D, CapeRows> middle;
        std::array<QVector3D, CapeRows> across;
        middle[0] = m_back.map(QVector3D(0, -slide, m_backZ));
        across[0] = m_across;
        CapeLean above = m_backLean;
        QVector3D outAbove = m_sewn;
        for (int k = 0; k < CapePanels; k++) {
            CapeLean lean = wanted(k, above);
            lean.out = std::clamp(lean.out, -60.0f, 175.0f);
            lean.side = std::clamp(lean.side, -MostSide, MostSide);
            // Tested a hair further in, on the grid: a panel that rests in contact then stays exactly there, instead of
            // drifting off and back by less than a step each tick.
            if (blocked(middle[k], across[k], outAbove, { std::floor(lean.out / Grid) * Grid, lean.side }))
                lean = clearOf(middle[k], across[k], outAbove, lean, hints ? (*hints)[k].out : above.out, above.out);
            shown[k] = lean;
            above = lean;
            const QVector3D along = m_frame.direction(lean);
            middle[k + 1] = middle[k] + along * Row;
            outAbove = unit(QVector3D::crossProduct(across[k], along));
            across[k + 1] = acrossUnder(middle[k + 1], along);
        }
        for (int r = 0; r < CapeRows; r++) {
            points[r * 2] = middle[r] - across[r] * Half;
            points[r * 2 + 1] = middle[r] + across[r] * Half;
        }
        return slide;
    }

   private:
    struct Obstacle {
        QMatrix4x4 toPart;
        QVector3D lo;
        QVector3D hi;
        QVector3D centre;
        float reach = 0;
        bool head = false;
    };

    // The row at t, under a panel hanging long: square to the panel, so the cape stays ten texels wide, and as
    // level as it can be. Down the back it runs with the shoulders; past the waist it eases round to the hips, so a
    // chest turned over still hips leaves the hem hanging square behind the legs instead of corner first into them.
    QVector3D acrossUnder(const QVector3D& at, const QVector3D& along) const
    {
        const float k = std::clamp((-m_toBack.map(at).y() - HipsFrom) / HipsOver, 0.0f, 1.0f);
        const QVector3D want = unit(m_across + (m_hips - m_across) * (k * k * (3 - 2 * k)));
        return unit(want - along * QVector3D::dotProduct(want, along));
    }

    static bool inside(const Obstacle& part, const QVector3D& p)
    {
        const QVector3D q = part.toPart.map(p);
        return q.x() > part.lo.x() && q.x() < part.hi.x() && q.y() > part.lo.y() && q.y() < part.hi.y() && q.z() > part.lo.z() && q.z() < part.hi.z();
    }

    // Whether a panel hung from `from` this way would go into anything, on either face. Its outside starts where the
    // panel above left it (`outAbove`) and turns to its own by the bottom, the way the mesh is made.
    bool blocked(const QVector3D& from, const QVector3D& across, const QVector3D& outAbove, const CapeLean& lean) const
    {
        const QVector3D along = m_frame.direction(lean);
        const QVector3D own = unit(QVector3D::crossProduct(across, along));
        const QVector3D below = acrossUnder(from + along * Row, along);
        auto at = [&](int t, int face, float u) {
            const float down = float(t) / 8;
            return from + along * (Row * down) + (across + (below - across) * down) * u + (outAbove + (own - outAbove) * down) * (Thick * float(face));
        };
        // The floor, the line of the shoulders and the back are flat, so the panel's edges tell all about them.
        for (int t = 2; t <= 8; t += 2) {
            for (int face = 0; face < 2; face++) {
                for (const float u : { -Half, Half }) {
                    const QVector3D p = at(t, face, u);
                    if (p.y() < m_floor)
                        return true;
                    const QVector3D q = m_toBack.map(p);
                    if (q.y() > 0.001f || (q.y() > -TorsoLength && q.z() > m_backZ + 0.0005f))
                        return true;
                }
            }
        }
        // The head and limbs near enough to touch it, every half texel across and every quarter down.
        const QVector3D middle = from + along * (Row / 2) + own * (Thick / 2);
        std::array<const Obstacle*, 5> nearby{};
        int count = 0;
        for (const Obstacle& part : m_parts) {
            if ((middle - part.centre).length() <= part.reach + Half + Row && count < int(nearby.size()))
                nearby[count++] = &part;
        }
        for (int i = 0; i < count; i++) {
            const Obstacle& part = *nearby[i];
            // The panel's corners in the part's own space first: only a panel whose box meets the part's is looked at closely.
            QVector3D lo(1e9f, 1e9f, 1e9f);
            QVector3D hi(-1e9f, -1e9f, -1e9f);
            for (const int t : { 0, 8 }) {
                for (int face = 0; face < 2; face++) {
                    for (const float u : { -Half, Half }) {
                        const QVector3D q = part.toPart.map(at(t, face, u));
                        lo = QVector3D(std::min(lo.x(), q.x()), std::min(lo.y(), q.y()), std::min(lo.z(), q.z()));
                        hi = QVector3D(std::max(hi.x(), q.x()), std::max(hi.y(), q.y()), std::max(hi.z(), q.z()));
                    }
                }
            }
            if (hi.x() <= part.lo.x() || lo.x() >= part.hi.x() || hi.y() <= part.lo.y() || lo.y() >= part.hi.y() || hi.z() <= part.lo.z() ||
                lo.z() >= part.hi.z())
                continue;
            for (int t = 1; t <= 8; t++) {
                for (int face = 0; face < 2; face++) {
                    for (int u = -10; u <= 10; u++) {
                        if (inside(part, at(t, face, float(u) / 2)))
                            return true;
                    }
                }
            }
        }
        return false;
    }

    // Where a blocked panel goes instead. First the least lean out at which it clears everything: on a fixed grid of
    // angles, from where it wanted to be upward, so the same pose always comes to the same answer however the search
    // began. Where it cleared last time (`hint`) or where the panel above lies (`above`) is usually it, and is tried
    // first. If nothing further out is clear, something is over it as well as under it (the head over the top panel,
    // or the line of the shoulders over a corner swung up), and it comes back in to the furthest out that is clear.
    // Swung to one side and still stuck, it hangs straight instead. No pose gets past that.
    CapeLean clearOf(const QVector3D& from, const QVector3D& across, const QVector3D& outAbove, const CapeLean& lean, float hint, float above) const
    {
        for (const float side : { lean.side, 0.0f }) {
            auto clear = [&](int i) { return !blocked(from, across, outAbove, { float(i) * Grid, side }); };
            if (const int out = outward(lean.out, hint, above, clear); out != Stuck)
                return { float(out) * Grid, side };
            if (const int in = inward(lean.out, clear); in != Stuck)
                return { float(in) * Grid, side };
            if (side == 0)
                break;
        }
        return lean;
    }

    static constexpr int Stuck = std::numeric_limits<int>::min();

    template <class Clear>
    static int outward(float wanted, float hint, float above, Clear clear)
    {
        // Narrow enough to find the gap between an arm swung back and the line of the shoulders.
        const int step = int(5.0f / Grid);
        int lo = int(std::floor(wanted / Grid));
        int hi = Stuck;
        for (const float guess : { hint, above }) {
            const int g = int(std::lround(guess / Grid));
            if (g <= lo)
                continue;
            if (!clear(g)) {
                lo = g;
                continue;
            }
            if (g - 1 == lo || !clear(g - 1))
                return g;
            hi = g - 1;
            break;
        }
        if (hi == Stuck) {
            const int last = int(std::min(wanted + 150.0f, 179.0f) / Grid);
            for (int probe = std::min(lo + step, last); hi == Stuck; probe = std::min(probe + step, last)) {
                if (clear(probe))
                    hi = probe;
                else if (probe == last)
                    return Stuck;
                else
                    lo = probe;
            }
        }
        while (hi - lo > 1) {
            const int mid = lo + (hi - lo) / 2;
            (clear(mid) ? hi : lo) = mid;
        }
        return hi;
    }

    template <class Clear>
    static int inward(float wanted, Clear clear)
    {
        const int step = int(5.0f / Grid);
        const int least = int(-60.0f / Grid);
        int blockedAt = int(std::floor(wanted / Grid));
        int clearAt = Stuck;
        for (int probe = std::max(blockedAt - step, least); clearAt == Stuck; probe = std::max(probe - step, least)) {
            if (clear(probe))
                clearAt = probe;
            else if (probe == least)
                return Stuck;
            else
                blockedAt = probe;
        }
        while (blockedAt - clearAt > 1) {
            const int mid = clearAt + (blockedAt - clearAt) / 2;
            (clear(mid) ? clearAt : blockedAt) = mid;
        }
        return clearAt;
    }

    // The head tipped back comes down over the collar. The top of the cape gives way down the back instead of going
    // into it, by as much as keeps the first panel, lying on the back, clear of the head.
    float topSlide() const
    {
        auto clearAt = [&](float slide) {
            for (const Obstacle& part : m_parts) {
                if (!part.head)
                    continue;
                for (int t = 0; t <= 4; t++) {
                    for (int face = 0; face < 2; face++) {
                        for (int u = -10; u <= 10; u++) {
                            const QVector3D p(float(u) / 2, -slide - Row * float(t) / 4, m_backZ - Thick * float(face));
                            if (inside(part, m_back.map(p)))
                                return false;
                        }
                    }
                }
            }
            return true;
        };
        if (clearAt(0))
            return 0;
        float touching = 0;
        float clear = 0.5f;
        while (clear < 8.0f && !clearAt(clear)) {
            touching = clear;
            clear += 0.5f;
        }
        for (int i = 0; i < 10; i++) {
            const float mid = (touching + clear) / 2;
            (clearAt(mid) ? clear : touching) = mid;
        }
        return clear;
    }

    HangFrame m_frame;
    QMatrix4x4 m_back;
    QMatrix4x4 m_toBack;
    QVector3D m_across;
    QVector3D m_sewn;  // straight out of the back: the top edge's thickness keeps to it, however the cape lifts
    QVector3D m_hips;
    CapeLean m_backLean;
    float m_backZ = 0;
    float m_floor = 0;
    std::vector<Obstacle> m_parts;
};

}  // namespace

CapeFit capeFit(const QImage& skin, bool slim, bool jacket, bool sleeves, bool pants, bool hat)
{
    CapeFit fit{ 0, 0, 0 };
    if (skin.isNull())
        return fit;
    for (const Box& box : boxes()) {
        if (!box.overlay || box.sheet != SkinSheet || !box.usedWith(slim))
            continue;
        const QRect back = box.faceRect(Back);
        // A brim painted on the front never reaches the cape; the back, the sides and the underside of the hat can.
        if (box.part == Head) {
            if (hat && (anyPainted(skin, back) || anyPainted(skin, box.faceRect(Left)) || anyPainted(skin, box.faceRect(Right)) || anyPainted(skin, box.faceRect(Bottom))))
                fit.hat = box.inflate;
            continue;
        }
        // Sleeves sit a little lower than the jacket, but the cape's edge lies on both, so either puts it on the jacket.
        if ((box.part == Body && jacket) || ((box.part == RightArm || box.part == LeftArm) && sleeves)) {
            if (anyPainted(skin, back))
                fit.back = JacketDepth;
        } else if ((box.part == RightLeg || box.part == LeftLeg) && pants && anyPainted(skin, back))
            fit.legs = std::max(fit.legs, box.inflate);
    }
    return fit;
}

// ---- the game's rule

CapeAngles GameCape::settled(const CapeInput& in)
{
    const QVector3D gap(0, 0, Trail * in.speed / GameTicks);
    return fromGap(gap, in.bob.x() * bobSize(in.speed), in.crouch);
}

namespace {

QVector3D gameHinge(const Rig& rig)
{
    return rig.shoulders.map(QVector3D(0, 0, GamePinZ));
}

}  // namespace

void GameCape::reset(const CapeInput& in)
{
    const QMatrix4x4 room = turned(in.turn);
    m_travel = QVector3D();
    m_player[0] = m_player[1] = room.map(gameHinge(in.rig)) / TexelsPerBlock;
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
    m_player[1] = m_travel + room.map(gameHinge(in.rig)) / TexelsPerBlock;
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

CapePoints layBoard(const CapeInput& in, const CapeAngles& angles)
{
    const QMatrix4x4& back = in.rig.shoulders;
    // The game measures the angle from the upright figure; the board hangs from the back, which may be bent.
    QMatrix4x4 turn;
    turn.rotate(std::min(angles.out - in.rig.hunch, 85.0f), 1, 0, 0);
    turn.rotate(angles.roll, 0, 0, 1);
    turn.rotate(angles.yaw, 0, 1, 0);
    const QVector3D across = turn.mapVector(QVector3D(1, 0, 0));
    const QVector3D down = turn.mapVector(QVector3D(0, -1, 0));
    CapePoints points;
    for (int r = 0; r < CapeRows; r++) {
        const QVector3D middle = QVector3D(0, 0, GamePinZ) + down * (Row * float(r));
        points[r * 2] = back.map(middle - across * Half);
        points[r * 2 + 1] = back.map(middle + across * Half);
    }
    return points;
}

// ---- the cape on the stage

CapeLean StageCape::hang(const CapeInput& in, const QVector3D& velocity, const QVector3D& shove, float* weight)
{
    const HangFrame frame(in.rig);
    QVector3D pull(0, -Gravity, 0);
    // The shoulders speeding up one way feel, to the cape, like a pull the other way.
    QVector3D push = shove;
    const float hard = push.length();
    if (hard > 1e-6f)
        push *= MostShove * std::tanh(hard / MostShove) / hard;
    pull -= push;
    // The air: walking on the spot is the figure going forward, and the shoulders move through it as well.
    const QVector3D air = frame.into(QVector3D(0, 0, 1)) * in.speed + velocity;
    const float drag = Drag + DragSquared * air.length();
    pull -= air * drag;
    pull.setZ(pull.z() - FallLift * std::max(0.0f, -air.y()) * drag);
    pull.setY(std::min(pull.y(), -LeastDown));
    if (weight)
        *weight = std::clamp(pull.length() / Gravity, 0.6f, 1.4f);
    pull.normalize();
    return { qRadiansToDegrees(std::atan2(-pull.z(), -pull.y())), qRadiansToDegrees(std::asin(std::clamp(pull.x(), -1.0f, 1.0f))) };
}

CapePoints StageCape::rest(const CapeInput& in)
{
    const Drape drape(in);
    const CapeLean free = hang(in, QVector3D(), QVector3D());
    const std::array<float, CapePanels> bobs = bobOf(in);
    CapePoints points;
    CapeLeans shown;
    drape.lay([&](int k, const CapeLean& above) { return goalFor(k, above, free, bobs); }, points, shown);
    return points;
}

void StageCape::settle(const CapeInput& in)
{
    const Drape drape(in);
    const CapeLean free = hang(in, QVector3D(), QVector3D());
    const std::array<float, CapePanels> bobs = bobOf(in);
    m_slide = drape.lay([&](int k, const CapeLean& above) { return goalFor(k, above, free, bobs); }, m_points, m_shown);
    for (int k = 0; k < CapePanels; k++) {
        m_out[k] = { m_shown[k].out, 0 };
        m_side[k] = { m_shown[k].side, 0 };
    }
    m_velocity = QVector3D();
    m_shove = QVector3D();
    m_asleep = true;
    see(in);
}

void StageCape::see(const CapeInput& in)
{
    m_seen = in;
}

bool StageCape::sameAsSeen(const CapeInput& in) const
{
    return in.rig.parts == m_seen.rig.parts && in.rig.shoulders == m_seen.rig.shoulders && in.speed == m_seen.speed && in.floor == m_seen.floor &&
           in.slim == m_seen.slim && in.fit.back == m_seen.fit.back && in.fit.legs == m_seen.fit.legs && in.fit.hat == m_seen.fit.hat;
}

void StageCape::reset(const CapeInput& in)
{
    m_hinge = turned(in.turn).map(Drape(in).anchor()) / TexelsPerBlock;
    m_turn = in.turn;
    m_since = 0;
    m_owed = 0;
    m_started = true;
    settle(in);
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
    if (ticks == 0)
        return !m_asleep;

    const Drape drape(in);
    // How fast the shoulders and the turn went since they were last read, by the clock rather than by the ticks, which
    // a frame holds one or two of by turns.
    const QVector3D hinge = turned(in.turn).map(drape.anchor()) / TexelsPerBlock;
    const float turning = (in.turn - m_turn) / m_since;
    QVector3D velocity = (hinge - m_hinge) / m_since;
    const bool put = (hinge - m_hinge).length() * TexelsPerBlock > Jump * float(ticks) || std::abs(turning) > MostTurn;
    m_hinge = hinge;
    m_turn = in.turn;
    m_since = 0;
    if (put)
        velocity = m_velocity;
    const bool still = velocity.isNull() && turning == 0 && in.speed == 0;

    if (m_asleep) {
        if (still && sameAsSeen(in))
            return false;
        m_asleep = false;
    }

    const QMatrix4x4 toFigure = turned(-in.turn);
    const std::array<float, CapePanels> bobs = bobOf(in);
    const float keepSpeed = std::exp(-Tick / SpeedSmoothing);
    const float keepShove = std::exp(-Tick / ShoveSmoothing);
    for (int i = 0; i < ticks; i++) {
        const QVector3D before = m_velocity;
        m_velocity = velocity + (m_velocity - velocity) * keepSpeed;
        const QVector3D shove = put ? QVector3D() : (m_velocity - before) / Tick;
        m_shove = shove + (m_shove - shove) * keepShove;

        float weight = 1;
        const CapeLean free = hang(in, drape.frame().into(toFigure.mapVector(m_velocity)), drape.frame().into(toFigure.mapVector(m_shove)), &weight);
        // Pulled harder, it swings back quicker; nearly weightless at the top of a jump, it drifts.
        const float pace = std::sqrt(weight);
        for (int k = 0; k < CapePanels; k++) {
            const CapeLean goal = goalFor(k, k == 0 ? drape.backLean() : m_shown[k - 1], free, bobs);
            const float down = float(k) / float(CapePanels - 1);
            const float rate = (TopRate + (HemRate - TopRate) * down) * pace;
            const float damping = TopDamping + (HemDamping - TopDamping) * down;
            for (auto [spring, to] : { std::pair{ &m_out[k], goal.out }, std::pair{ &m_side[k], goal.side } }) {
                spring->v += (rate * rate * (to - spring->x) - 2.0f * damping * rate * spring->v) * Tick;
                spring->x += spring->v * Tick;
            }
            m_side[k].x = std::clamp(m_side[k].x, -MostSide, MostSide);
            m_out[k].x = std::clamp(m_out[k].x, -60.0f, 175.0f);
        }

        CapeLeans shown;
        m_slide = drape.lay([&](int k, const CapeLean&) { return CapeLean{ m_out[k].x, m_side[k].x }; }, m_points, shown, &m_shown);
        // Where something held a panel out, that is where it is now, and it was thrown as fast as it was pushed. A rise
        // of a step or two of the grid is the panel settling onto what holds it, not a push.
        for (int k = 0; k < CapePanels; k++) {
            if (shown[k].out > m_out[k].x + 1e-4f) {
                const float rise = shown[k].out - m_shown[k].out;
                const float pushed = put || rise <= 2.0f * Grid ? 0.0f : std::min(rise / Tick, MostPush);
                m_out[k] = { shown[k].out, pushed };
            }
        }
        m_shown = shown;
    }

    if (still && m_velocity.length() < 1e-3f && m_shove.length() < 1e-2f) {
        // Nothing moves the figure any more. Once every panel is a hair from where it rests, it goes to sleep exactly
        // there, so a resting cape is the same shape however it got there.
        StageCape resting;
        resting.m_started = true;
        resting.settle(in);
        bool close = true;
        for (int k = 0; k < CapePanels && close; k++) {
            close = std::abs(m_shown[k].out - resting.m_shown[k].out) < RestNear && std::abs(m_shown[k].side - resting.m_shown[k].side) < RestNear &&
                   std::abs(m_out[k].v) < RestStill && std::abs(m_side[k].v) < RestStill;
        }
        if (close) {
            m_out = resting.m_out;
            m_side = resting.m_side;
            m_shown = resting.m_shown;
            m_points = resting.m_points;
            m_slide = resting.m_slide;
            m_velocity = QVector3D();
            m_shove = QVector3D();
            m_asleep = true;
            see(in);
        }
    }
    return !m_asleep;
}

// ---- meshes

namespace {

struct Corner {
    QVector3D position;
    QVector3D normal;
    float u;
    float v;
};

void addQuad(std::vector<Vertex>& out, const Corner c[4], const QVector3D& facing, const QRectF& rect, Part part = Cape, Kind kind = ClothKind)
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
        v.info[1] = float(kind);
        v.info[2] = 1.0f;
        out.push_back(v);
    }
}

}  // namespace

QVector3D capeSewn(const Rig& rig)
{
    return unit(rig.shoulders.mapVector(QVector3D(0, 0, -1)));
}

void buildCape(const CapePoints& points, std::vector<Vertex>& out, const QVector3D& sewn)
{
    auto at = [&points](int r, int side) { return points[r * 2 + side]; };

    // Per row: across the cape, down it, and out of it away from the back. Each row is as thick as the panel above
    // it is, so a panel lifting turns its own bottom edge and leaves its top where the panel above put it. The top
    // row keeps to the back it is sewn to: lifting, the cape opens from the shoulders instead of tipping its top
    // edge up into the head.
    std::array<QVector3D, CapeRows> across;
    std::array<QVector3D, CapeRows> along;
    std::array<QVector3D, CapeRows> away;
    for (int r = 0; r < CapeRows; r++) {
        across[r] = unit(at(r, 1) - at(r, 0));
        const int a = std::max(r - 1, 0);
        const int b = std::min(r + 1, CapeRows - 1);
        along[r] = unit((at(b, 0) + at(b, 1)) - (at(a, 0) + at(a, 1)));
    }
    auto panelOut = [&](int k) { return unit(QVector3D::crossProduct(across[k], (at(k + 1, 0) + at(k + 1, 1)) - (at(k, 0) + at(k, 1)))); };
    away[0] = sewn.isNull() ? panelOut(0) : unit(sewn);
    for (int r = 1; r < CapeRows; r++)
        away[r] = panelOut(r - 1);
    auto outer = [&](int r, int side) { return at(r, side) + away[r] * Thick; };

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
        addQuad(out, front, -facing, inside, Cape, ClothInsideKind);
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
        const QVector3D up = unit(QVector3D::crossProduct(across[0], away[0]));
        const Corner lid[4] = {
            { at(0, 0), up, uOut[0], 0 },
            { at(0, 1), up, uOut[1], 0 },
            { outer(0, 1), up, uOut[1], 1 },
            { outer(0, 0), up, uOut[0], 1 },
        };
        addQuad(out, lid, up, top);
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
