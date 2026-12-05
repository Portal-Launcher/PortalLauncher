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

#include <QCryptographicHash>
#include <QHash>

#include <algorithm>
#include <cmath>
#include <mutex>

namespace SkinKit {

namespace {

// Qt measures a vector the careful way, safe against overflow; a cape two blocks across needs none of that, and
// it measures thousands of them a tick.
float size(const QVector3D& v)
{
    return std::sqrt(QVector3D::dotProduct(v, v));
}

QVector3D unit(const QVector3D& v)
{
    const float s = size(v);
    return s > 0 ? v / s : v;
}

// One unit is a texel, sixteen to a block, and a block is a metre: this is gravity as the game's people feel it.
constexpr float Gravity = 157.0f;
// How hard still air holds the cloth back, per second. About as much as stops a cape-long pendulum swinging back
// past where it hangs: it trails, comes back once and stays.
constexpr float Drag = 6.0f;
constexpr float SettleDrag = 14.0f;
constexpr int Iterations = 3;
constexpr float PinZ = -2.36f;      // the back of the torso, over the jacket, where the cape is sewn on
constexpr float FloorGap = 0.06f;  // the hem lies on the ground, not in it
constexpr float MostSpeed = 420.0f;
// A point that moves less than this in a tick is still, and the cape sleeps once every point has been still this long.
constexpr float Still = 0.0012f;
constexpr int StillTicks = 60;
constexpr int SettleTicks = 360;
// How fast, in degrees a second, the cloth feels the view going round the figure. The camera orbiting is not the
// figure spinning on the spot, and a cape that felt a hard flick in full would be flung out level. Faster turns
// reach the cloth spread out over a little longer, so it trails them and never whips round.
constexpr float MostTurn = 120.0f;
// Once nothing moves the figure, how fast the cape is drawn the last of the way into its resting drape, per second.
constexpr float Rest = 4.0f;

// What the cloth keeps clear of: each body part's box, grown by the outer layer that covers it and a little more.
float margin(Part part)
{
    switch (part) {
        case Body:
            return 0.34f;
        case RightLeg:
        case LeftLeg:
            return 0.34f;
        default:
            // An arm swings fastest of anything, so it is given the widest berth.
            return 0.36f;
    }
}

struct Link {
    int a;
    int b;
    float rest;
    float stiffness;
    // Worked out once: whether each end can move, and how much of the fix each moving end takes.
    float wa = 1;
    float wb = 1;
    float share = 0;
};

int index(int row, int column)
{
    return row * Cloth::Across + column;
}

// The top edge is sewn on across the back, between the shoulder blades. Its two corners are left free, so an
// arm swinging back lifts a corner instead of going through it.
bool sewn(int i)
{
    return i < Cloth::Across && i > 0 && i < Cloth::Across - 1;
}

// The nearest place the top edge is sewn on, for a column.
int anchorOf(int column)
{
    return std::clamp(column, 1, Cloth::Across - 2);
}

// The threads of the sheet: along and across it, the two diagonals of every square, and a longer reach
// both ways. Across it is stiff, the way a cape's width stays flat; down it is soft, enough to give the hem some
// weight and still let it fold over a knee or a heel.
const std::vector<Link>& links()
{
    static const std::vector<Link> table = [] {
        std::vector<Link> out;
        const float g = Cloth::Gap;
        const float diagonal = g * std::sqrt(2.0f);
        for (int r = 0; r < Cloth::Down; r++) {
            for (int c = 0; c < Cloth::Across; c++) {
                if (c + 1 < Cloth::Across)
                    out.push_back({ index(r, c), index(r, c + 1), g, 1.0f });
                if (r + 1 < Cloth::Down)
                    out.push_back({ index(r, c), index(r + 1, c), g, 1.0f });
                if (r + 1 < Cloth::Down && c + 1 < Cloth::Across) {
                    out.push_back({ index(r, c), index(r + 1, c + 1), diagonal, 0.55f });
                    out.push_back({ index(r, c + 1), index(r + 1, c), diagonal, 0.55f });
                }
                if (c + 2 < Cloth::Across)
                    out.push_back({ index(r, c), index(r, c + 2), 2 * g, 0.45f });
                // Not at the two edges, which have to give way round an arm swung back into them.
                if (r + 2 < Cloth::Down && c > 0 && c + 1 < Cloth::Across)
                    out.push_back({ index(r, c), index(r + 2, c), 2 * g, 0.12f });
            }
        }
        // The seam's own threads hold nothing and are left out.
        std::vector<Link> kept;
        for (Link link : out) {
            link.wa = sewn(link.a) ? 0.0f : 1.0f;
            link.wb = sewn(link.b) ? 0.0f : 1.0f;
            if (link.wa + link.wb == 0)
                continue;
            link.share = link.stiffness / (link.wa + link.wb);
            kept.push_back(link);
        }
        return kept;
    }();
    return table;
}

QMatrix4x4 turned(float degrees)
{
    QMatrix4x4 m;
    m.rotate(degrees, 0, 1, 0);
    return m;
}

// The rest shape of a cape for a pose, in the figure's space, kept so a card or a still view never pays
// for the settling twice. Shared by the GUI and the render thread.
struct Drapes {
    std::mutex lock;
    QHash<QByteArray, std::array<QVector3D, Cloth::Points>> kept;
};

Drapes& drapes()
{
    static Drapes table;
    return table;
}

QByteArray keyOf(const Cloth::Input& in)
{
    QCryptographicHash hash(QCryptographicHash::Md5);
    // The head turning to look at the pointer does not change how the cape hangs, so it is left out.
    for (int part = Body; part <= LeftLeg; part++)
        hash.addData(QByteArrayView(reinterpret_cast<const char*>(in.rig.parts[part].constData()), 16 * sizeof(float)));
    hash.addData(QByteArrayView(reinterpret_cast<const char*>(in.rig.shoulders.constData()), 16 * sizeof(float)));
    const char flags[2] = { char(in.floor), char(in.buoyancy > 0.5f) };
    hash.addData(QByteArrayView(flags, 2));
    return hash.result();
}

}  // namespace

void Cloth::place(const Input& in)
{
    m_room = turned(m_turn);
    m_floor = in.floor;
    const QMatrix4x4 shoulders = m_room * in.rig.shoulders;
    m_back.origin = shoulders.column(3).toVector3D();
    for (int axis = 0; axis < 3; axis++)
        m_back.axis[axis] = unit(shoulders.column(axis).toVector3D());
    for (int c = 0; c < Across; c++)
        m_pins[c] = shoulders.map(QVector3D(-Width / 2 + Gap * float(c), 0, PinZ));
    m_shoulders = shoulders;

    // How far the limbs went since the last step, at their far ends.
    const std::vector<Collider> before = m_colliders;
    m_colliders.clear();
    for (const Box& box : boxes()) {
        // The head sits over the seam, and a hat hangs over the top of the cape the way it does in the game: the cape is
        // kept off the torso, the arms and the legs.
        if (box.overlay || box.sheet != SkinSheet || box.part == Head || box.part > LeftLeg)
            continue;
        // Both arm widths are in the table; the box that fits either is the wider one, which is what the cloth keeps clear of.
        if (!box.usedWith(false))
            continue;
        Collider collider;
        const QMatrix4x4 toRoom = m_room * in.rig.parts[box.part];
        collider.origin = toRoom.column(3).toVector3D();
        for (int axis = 0; axis < 3; axis++)
            collider.axis[axis] = unit(toRoom.column(axis).toVector3D());
        const float grow = margin(box.part);
        collider.lo = box.min - QVector3D(grow, grow, grow);
        collider.hi = box.max + QVector3D(grow, grow, grow);
        collider.centre = collider.room((collider.lo + collider.hi) / 2);
        collider.reach = size(collider.hi - collider.lo) / 2;
        m_colliders.push_back(collider);
    }
    m_jump = 0;
    if (before.size() == m_colliders.size()) {
        for (size_t k = 0; k < before.size(); k++) {
            float turnedBy = 0;
            for (int axis = 0; axis < 3; axis++)
                turnedBy = std::max(turnedBy, size(m_colliders[k].axis[axis] - before[k].axis[axis]));
            m_jump = std::max(m_jump, size(m_colliders[k].origin - before[k].origin) + turnedBy * 12.0f);
        }
    }
}

std::array<QVector3D, Cloth::Points> Cloth::drapeFor(const Input& in)
{
    const QByteArray key = keyOf(in);
    {
        Drapes& table = drapes();
        std::lock_guard<std::mutex> lock(table.lock);
        const auto found = table.kept.constFind(key);
        if (found != table.kept.constEnd())
            return found.value();
    }

    // Laid down the back in the torso's own frame first, so a bent or tipped body starts with the cloth behind it
    // and not through it, then let fall and settle with the air still. Worked out on a cloth of its own.
    Cloth work;
    Input still = in;
    still.turn = 0;
    still.air = 0;
    still.wind = 0;
    work.m_turn = 0;
    work.place(still);
    for (int r = 0; r < Down; r++) {
        for (int c = 0; c < Across; c++) {
            const QVector3D p = in.rig.shoulders.map(QVector3D(-Width / 2 + Gap * float(c), -Gap * float(r), PinZ - 0.4f * float(std::min(r, 1))));
            work.m_x[index(r, c)] = work.m_last[index(r, c)] = p;
            work.m_speed[index(r, c)] = QVector3D();
        }
    }
    for (int i = 0; i < SettleTicks; i++)
        work.tick(still, true);
    for (int i = 0; i < 60; i++)
        work.tick(still, false);

    Drapes& table = drapes();
    std::lock_guard<std::mutex> lock(table.lock);
    if (table.kept.size() > 48)
        table.kept.clear();
    table.kept.insert(key, work.m_x);
    return work.m_x;
}

void Cloth::reset(const Input& in)
{
    m_turn = in.turn;
    place(in);
    const std::array<QVector3D, Points> drape = drapeFor(in);
    for (int i = 0; i < Points; i++) {
        m_x[i] = m_last[i] = m_room.map(drape[i]);
        m_speed[i] = QVector3D();
    }
    m_owed = 0;
    m_quiet = StillTicks;
    m_asleep = true;
    m_air = in.air;
    m_started = true;
    show(in);
}

bool Cloth::step(const Input& in, float seconds)
{
    if (!m_started) {
        reset(in);
        return false;
    }

    const QMatrix4x4 before = m_shoulders;
    const std::array<QVector3D, Across> pinsBefore = m_pins;
    place(in);

    float moved = 0;
    for (int c = 0; c < Across; c++)
        moved = std::max(moved, size(m_pins[c] - pinsBefore[c]));
    // The shoulders went somewhere at once (the view was turned by a number, not by a drag): the cloth goes with
    // them as it hangs instead of being torn after them.
    if (moved > 0.8f) {
        const QMatrix4x4 carry = m_shoulders * before.inverted();
        for (int i = 0; i < Points; i++) {
            m_x[i] = carry.map(m_x[i]);
            m_last[i] = carry.map(m_last[i]);
            m_speed[i] = carry.mapVector(m_speed[i]);
        }
    }

    const bool pushed = in.wind > 0.001f || in.air > 0.05f || std::abs(in.air - m_air) > 0.01f || m_turn != in.turn;
    m_air = in.air;
    if (m_asleep) {
        if (!pushed && moved < 0.0005f) {
            show(in);
            return false;
        }
        m_asleep = false;
        m_quiet = 0;
    }

    // With nothing moving the figure, the cape finds its way into the pose's own resting drape, so how it comes to
    // rest never depends on what it was doing before: the same pose always ends in the same drape.
    const bool calm = !pushed && moved < 0.0005f;
    // Half a second of nothing moving the figure is enough: whatever the cloth is still doing then is rubbing, not swinging.
    m_calm = calm ? m_calm + int(std::lround(seconds / Tick)) : 0;
    std::array<QVector3D, Points> goal;
    if (calm) {
        goal = drapeFor(in);
        for (QVector3D& p : goal)
            p = m_room.map(p);
    }

    m_owed = std::min(m_owed + seconds, Tick * 24);
    float motion = 0;
    int ticks = 0;
    while (m_owed >= Tick * 0.999f) {
        m_owed -= Tick;
        const float pull = 1.0f - std::exp(-Rest * Tick);
        if (calm && (m_drift < 0.01f || m_calm > 120)) {
            // All but still: the last of the way is an easing into the drape, not more falling and rubbing,
            // which could leave it a fold away from where the same pose always rests.
            for (int i = 0; i < Points; i++) {
                m_last[i] = m_x[i];
                if (!sewn(i)) {
                    m_x[i] += (goal[i] - m_x[i]) * pull;
                    keepBehind(i);
                }
                m_speed[i] = (m_x[i] - m_last[i]) / Tick;
            }
        } else {
            // The view's turn reaches the cloth a step at a time, so it is felt the same at any frame rate.
            if (m_turn != in.turn) {
                m_turn += std::clamp(in.turn - m_turn, -MostTurn * Tick, MostTurn * Tick);
                place(in);
            }
            tick(in, false);
            if (calm) {
                for (int i = 0; i < Points; i++) {
                    if (!sewn(i))
                        m_x[i] += (goal[i] - m_x[i]) * pull;
                }
            }
        }
        m_drift = 0;
        for (int i = 0; i < Points; i++)
            m_drift = std::max(m_drift, size(m_x[i] - m_last[i]));
        ticks++;
        for (int i = 0; i < Points; i++)
            motion = std::max(motion, size(m_x[i] - m_last[i]));
    }
    show(in);

    if (!pushed && moved < 0.0005f && motion < Still)
        m_quiet += ticks;
    else
        m_quiet = 0;
    if (m_quiet >= StillTicks) {
        // Asleep exactly in the drape it has been drawn to, not a hair off it.
        for (int i = 0; i < Points; i++) {
            if (calm)
                m_x[i] = goal[i];
            m_speed[i] = QVector3D();
            m_last[i] = m_x[i];
        }
        m_asleep = true;
        show(in);
        return false;
    }
    return true;
}

void Cloth::tick(const Input& in, bool settling)
{
    if (in.wind > 0.001f || in.air > 0.05f)
        m_clock += Tick;

    const float weight = Gravity * (1.0f - std::clamp(in.buoyancy, 0.0f, 0.95f));
    const QVector3D down(0, -weight, 0);
    // The figure walks on the spot, so the air it would walk through comes at it instead.
    QVector3D forward = m_room.mapVector(QVector3D(0, 0, 1));
    const QVector3D side = m_room.mapVector(QVector3D(1, 0, 0));
    const float airSpeed = weight * std::tan(qDegreesToRadians(std::clamp(in.air, 0.0f, 80.0f))) / Drag;
    const QVector3D flow = -forward * airSpeed;
    const float drag = settling ? SettleDrag : Drag;

    // A little air that is never quite still while the figure is alive: a slow sway, and in a stride a ripple
    // that runs down the cloth from the shoulders to the hem.
    const float gust = in.wind * 5.0f * (std::sin(m_clock * 0.9f + 0.3f) * 0.6f + std::sin(m_clock * 2.1f + 1.7f) * 0.4f);
    const float ripple = airSpeed * 0.07f;
    // The ripple's phase at each point is the clock's plus a fixed offset, so one sine and cosine a tick do for all of them.
    static const std::array<std::array<float, 2>, Points> offsets = [] {
        std::array<std::array<float, 2>, Points> out;
        for (int r = 0; r < Down; r++) {
            for (int c = 0; c < Across; c++) {
                const float a = -float(r) * 0.85f + float(c) * 0.35f;
                out[index(r, c)] = { std::sin(a), std::cos(a) };
            }
        }
        return out;
    }();
    const float waveSin = std::sin(m_clock * 10.5f);
    const float waveCos = std::cos(m_clock * 10.5f);

    for (int r = 0; r < Down; r++) {
        for (int c = 0; c < Across; c++) {
            const int i = index(r, c);
            if (sewn(i))
                continue;
            QVector3D air = flow;
            if (!settling) {
                air += side * gust * (0.6f + 0.4f * float(r) / float(Down - 1));
                air += QVector3D(0, ripple * (waveSin * offsets[i][1] + waveCos * offsets[i][0]), 0);
            }
            QVector3D& v = m_speed[i];
            v += (down + (air - v) * drag) * Tick;
            const float speed = size(v);
            if (speed > MostSpeed)
                v *= MostSpeed / speed;
            m_last[i] = m_x[i];
            m_x[i] += v * Tick;
        }
    }
    for (int c = 1; c + 1 < Across; c++) {
        m_last[c] = m_x[c];
        m_x[c] = m_pins[c];
        m_speed[c] = QVector3D();
    }

    solve(Iterations);

    for (int i = 0; i < Points; i++) {
        if (!sewn(i))
            m_speed[i] = (m_x[i] - m_last[i]) / Tick;
    }
}

void Cloth::solve(int iterations)
{
    const auto& threads = links();
    for (int n = 0; n < iterations; n++) {
        for (const Link& link : threads) {
            const QVector3D d = m_x[link.b] - m_x[link.a];
            const float length = size(d);
            if (length < 1e-6f)
                continue;
            const QVector3D fix = d * ((length - link.rest) / length * link.share);
            m_x[link.a] += fix * link.wa;
            m_x[link.b] -= fix * link.wb;
        }
        for (int i = 0; i < Points; i++) {
            if (!sewn(i)) {
                collide(i);
                keepBehind(i);
            }
        }
    }

    // Cloth does not stretch, and nothing of it is inside the body or in front of the back. Over a few rounds, so
    // that none of those has the last word alone: what the springs left too long is taken up, whatever that pulled
    // into a limb is put back out, and the rule about the back is kept. A limb that has jumped onto the cloth (a pose
    // put on at once) gets more rounds. The rule about the back always has the very last word.
    const int rounds = m_jump > 0.8f ? 6 : 2;
    for (int round = 0; round < rounds; round++) {
        keepLength();
        for (int i = 0; i < Points; i++) {
            if (!sewn(i)) {
                collide(i);
                keepBehind(i);
            }
        }
        // Points two texels apart can sit either side of the corner of an arm or a leg with the thread between
        // them through it. The middle of every thread is kept out as well, by moving both its ends.
        for (const Link& link : threads) {
            if (link.rest > Gap * 1.01f)
                continue;
            const QVector3D middle = (m_x[link.a] + m_x[link.b]) / 2;
            bool touched = false;
            const QVector3D out = pushOut(middle, (m_last[link.a] + m_last[link.b]) / 2, touched);
            if (!touched)
                continue;
            const bool fa = !sewn(link.a);
            const bool fb = !sewn(link.b);
            const QVector3D fix = (out - middle) * (fa && fb ? 1.0f : 2.0f);
            if (fa)
                m_x[link.a] += fix;
            if (fb)
                m_x[link.b] += fix;
        }
        for (int i = 0; i < Points; i++) {
            if (!sewn(i))
                keepBehind(i);
        }
    }
}
// The cape hangs from the back of the shoulders, so all of it is behind the plane of the back and none of it above
// the line of the shoulders, whatever the figure does: that is what keeps it from going over the head or round to
// the chest. It is a rule in the torso's own frame, not a body part the cloth could slip past.
void Cloth::keepBehind(int i)
{
    QVector3D p = m_x[i];
    QVector3D q = m_back.local(p);
    if (q.z() > PinZ || q.y() > 0) {
        q.setZ(std::min(q.z(), PinZ));
        q.setY(std::min(q.y(), 0.0f));
        p = m_back.room(q);
    }
    // Moved along the torso, it may have dipped under the ground. Lifted straight up it stays behind the back: the
    // back never faces down.
    if (m_floor)
        p.setY(std::max(p.y(), FloorY + FloorGap));
    m_x[i] = p;
}

// Each point no further from the one above it than a thread allows, no further from where its column is sewn
// on, and no further across from its neighbour toward the middle of the sheet.
void Cloth::keepLength()
{
    constexpr float most = Gap * 1.015f;
    for (int r = 0; r < Down; r++) {
        if (r > 0) {
            for (int c = 0; c < Across; c++) {
                const int i = index(r, c);
                const QVector3D up = m_x[index(r - 1, c)];
                const QVector3D d = m_x[i] - up;
                const float length = size(d);
                if (length > most)
                    m_x[i] = up + d * (most / length);
            }
            // Across, from the middle out: the two middle points share the fix, the rest follow their inner neighbour.
            const int left = index(r, Across / 2 - 1);
            const int right = index(r, Across / 2);
            const QVector3D d = m_x[right] - m_x[left];
            const float length = size(d);
            if (length > most) {
                const QVector3D fix = d * ((length - most) / length / 2);
                m_x[left] += fix;
                m_x[right] -= fix;
            }
            for (int c = Across / 2 - 2; c >= 0; c--) {
                const QVector3D inner = m_x[index(r, c + 1)];
                const QVector3D e = m_x[index(r, c)] - inner;
                if (size(e) > most)
                    m_x[index(r, c)] = inner + e * (most / size(e));
            }
            for (int c = Across / 2 + 1; c < Across; c++) {
                const QVector3D inner = m_x[index(r, c - 1)];
                const QVector3D e = m_x[index(r, c)] - inner;
                if (size(e) > most)
                    m_x[index(r, c)] = inner + e * (most / size(e));
            }
        }
        for (int c = 0; c < Across; c++) {
            const int i = index(r, c);
            if (sewn(i))
                continue;
            const int anchor = anchorOf(c);
            const QVector3D pin = m_pins[anchor];
            const QVector3D d = m_x[i] - pin;
            const float reach = Gap * std::sqrt(float(r * r + (c - anchor) * (c - anchor))) * 1.01f;
            if (size(d) > reach)
                m_x[i] = pin + d * (reach / size(d));
        }
    }
}

QVector3D Cloth::pushOut(QVector3D p, const QVector3D& last, bool& touched) const
{
    for (const Collider& box : m_colliders) {
        if ((p - box.centre).lengthSquared() >= box.reach * box.reach)
            continue;
        QVector3D q = box.local(p);
        if (q.x() <= box.lo.x() || q.x() >= box.hi.x() || q.y() <= box.lo.y() || q.y() >= box.hi.y() || q.z() <= box.lo.z() || q.z() >= box.hi.z())
            continue;
        // Out the way it came in: a face it was outside of a tick ago. Only a point that was already inside
        // (the body moved onto it) takes the nearest way out.
        const QVector3D was = box.local(last);
        int bestAxis = -1;
        float bestValue = 0;
        float bestDepth = 1e9f;
        bool bestCame = false;
        for (int axis = 0; axis < 3; axis++) {
            const float toLo = q[axis] - box.lo[axis];
            const float toHi = box.hi[axis] - q[axis];
            const bool cameLo = was[axis] <= box.lo[axis];
            const bool cameHi = was[axis] >= box.hi[axis];
            auto consider = [&](float depth, float value, bool came) {
                if ((came && !bestCame) || (came == bestCame && depth < bestDepth)) {
                    bestAxis = axis;
                    bestValue = value;
                    bestDepth = depth;
                    bestCame = came;
                }
            };
            // The cape lives behind the body. A limb that moves onto it pushes it out behind, unless another way out is much shorter.
            // Nor is it pushed down past the end of a limb, which would draw it out from the shoulders.
            consider(axis == 2 ? toLo * 0.4f : axis == 1 ? toLo * 2.5f : toLo, box.lo[axis], cameLo);
            consider(toHi, box.hi[axis], cameHi);
        }
        if (bestAxis < 0)
            continue;
        q[bestAxis] = bestValue;
        p = box.room(q);
        touched = true;
    }
    return p;
}

void Cloth::collide(int i)
{
    bool touched = false;
    QVector3D p = pushOut(m_x[i], m_last[i], touched);
    if (m_floor && p.y() < FloorY + FloorGap) {
        p.setY(FloorY + FloorGap);
        // The ground holds what lies on it.
        const QVector3D was = m_last[i];
        p.setX(was.x() + (p.x() - was.x()) * 0.5f);
        p.setZ(was.z() + (p.z() - was.z()) * 0.5f);
        touched = true;
    }
    if (touched) {
        // Cloth drags on what it rubs against instead of sliding off it like ice.
        const QVector3D slide = p - m_last[i];
        p -= slide * 0.08f;
    }
    m_x[i] = p;
}

void Cloth::show(const Input& in)
{
    const QMatrix4x4 back = turned(-m_turn);
    for (int i = 0; i < Points; i++)
        m_shown[i] = back.map(m_x[i]);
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

void buildCape(const std::array<QVector3D, Cloth::Points>& points, std::vector<Vertex>& out)
{
    constexpr int rows = Cloth::Down;
    constexpr int columns = Cloth::Across;
    constexpr float thick = 1.0f;
    auto at = [&points](int r, int c) { return points[r * columns + c]; };

    // Out of the cloth at every point, away from the body it hangs against.
    std::array<QVector3D, Cloth::Points> away;
    std::array<QVector3D, Cloth::Points> across;
    std::array<QVector3D, Cloth::Points> along;
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < columns; c++) {
            QVector3D side = at(r, std::min(c + 1, columns - 1)) - at(r, std::max(c - 1, 0));
            QVector3D down = at(std::min(r + 1, rows - 1), c) - at(std::max(r - 1, 0), c);
            side = side.lengthSquared() > 1e-8f ? unit(side) : QVector3D(1, 0, 0);
            down = down.lengthSquared() > 1e-8f ? unit(down) : QVector3D(0, -1, 0);
            QVector3D n = QVector3D::crossProduct(side, down);
            n = n.lengthSquared() > 1e-8f ? unit(n) : QVector3D(0, 0, -1);
            away[r * columns + c] = n;
            across[r * columns + c] = side;
            along[r * columns + c] = down;
        }
    }
    auto outer = [&](int r, int c) { return at(r, c) + away[r * columns + c] * thick; };
    auto normal = [&](int r, int c) { return away[r * columns + c]; };

    // The sheet as the game lays a cape out: outside, inside, the two edges, top and bottom. Column 0 is the
    // right shoulder, the -x side; seen from behind, the outside reads from the left shoulder across.
    const QRectF outside(1, 1, 10, 16);
    const QRectF inside(12, 1, 10, 16);
    const QRectF leftEdge(0, 1, 1, 16);
    const QRectF rightEdge(11, 1, 1, 16);
    const QRectF top(1, 0, 10, 1);
    const QRectF bottom(11, 0, 10, 1);
    const float step = Cloth::Gap;
    auto v = [step](int r) { return 1.0f + step * float(r); };
    auto uOut = [step](int c) { return 11.0f - step * float(c); };
    auto uIn = [step](int c) { return 12.0f + step * float(c); };

    for (int r = 0; r + 1 < rows; r++) {
        for (int c = 0; c + 1 < columns; c++) {
            const QVector3D facing = normal(r, c) + normal(r, c + 1) + normal(r + 1, c) + normal(r + 1, c + 1);
            const Corner back[4] = {
                { outer(r, c), normal(r, c), uOut(c), v(r) },
                { outer(r, c + 1), normal(r, c + 1), uOut(c + 1), v(r) },
                { outer(r + 1, c + 1), normal(r + 1, c + 1), uOut(c + 1), v(r + 1) },
                { outer(r + 1, c), normal(r + 1, c), uOut(c), v(r + 1) },
            };
            addQuad(out, back, facing, outside);
            const Corner front[4] = {
                { at(r, c), -normal(r, c), uIn(c), v(r) },
                { at(r, c + 1), -normal(r, c + 1), uIn(c + 1), v(r) },
                { at(r + 1, c + 1), -normal(r + 1, c + 1), uIn(c + 1), v(r + 1) },
                { at(r + 1, c), -normal(r + 1, c), uIn(c), v(r + 1) },
            };
            addQuad(out, front, -facing, inside);
        }
    }

    for (int r = 0; r + 1 < rows; r++) {
        // The right edge, on the -x side.
        {
            const int c = 0;
            const QVector3D facing = -(across[r * columns + c] + across[(r + 1) * columns + c]);
            const QVector3D na = -across[r * columns + c];
            const QVector3D nb = -across[(r + 1) * columns + c];
            const Corner edge[4] = {
                { outer(r, c), na, 11, v(r) },
                { at(r, c), na, 12, v(r) },
                { at(r + 1, c), nb, 12, v(r + 1) },
                { outer(r + 1, c), nb, 11, v(r + 1) },
            };
            addQuad(out, edge, facing, rightEdge);
        }
        {
            const int c = columns - 1;
            const QVector3D facing = across[r * columns + c] + across[(r + 1) * columns + c];
            const QVector3D na = across[r * columns + c];
            const QVector3D nb = across[(r + 1) * columns + c];
            const Corner edge[4] = {
                { at(r, c), na, 0, v(r) },
                { outer(r, c), na, 1, v(r) },
                { outer(r + 1, c), nb, 1, v(r + 1) },
                { at(r + 1, c), nb, 0, v(r + 1) },
            };
            addQuad(out, edge, facing, leftEdge);
        }
    }

    for (int c = 0; c + 1 < columns; c++) {
        {
            const QVector3D up = -(along[c] + along[c + 1]);
            const QVector3D na = -along[c];
            const QVector3D nb = -along[c + 1];
            const Corner lid[4] = {
                { at(0, c), na, uOut(c), 0 },
                { at(0, c + 1), nb, uOut(c + 1), 0 },
                { outer(0, c + 1), nb, uOut(c + 1), 1 },
                { outer(0, c), na, uOut(c), 1 },
            };
            addQuad(out, lid, up, top);
        }
        {
            const int r = rows - 1;
            const QVector3D down = along[r * columns + c] + along[r * columns + c + 1];
            const QVector3D na = along[r * columns + c];
            const QVector3D nb = along[r * columns + c + 1];
            const Corner hem[4] = {
                { at(r, c), na, uOut(c) + 10, 0 },
                { at(r, c + 1), nb, uOut(c + 1) + 10, 0 },
                { outer(r, c + 1), nb, uOut(c + 1) + 10, 1 },
                { outer(r, c), na, uOut(c) + 10, 1 },
            };
            addQuad(out, hem, down, bottom);
        }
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
