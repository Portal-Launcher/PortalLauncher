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

#include "SkinPose.h"

#include <algorithm>
#include <cmath>

namespace SkinKit {

namespace {

struct Named {
    Pose pose;
    const char* name;
};

const Named names[] = {
    { Pose::Stand, "stand" }, { Pose::Idle, "idle" },     { Pose::Walk, "walk" }, { Pose::Run, "run" },
    { Pose::Wave, "wave" },   { Pose::Look, "look" },     { Pose::Crouch, "crouch" }, { Pose::Sit, "sit" },
    { Pose::Swim, "swim" },   { Pose::Fly, "fly" },       { Pose::Spread, "spread" }, { Pose::Jump, "jump" },
};

float lerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

QVector3D lerp(const QVector3D& a, const QVector3D& b, float t)
{
    return a + (b - a) * t;
}

QMatrix4x4 hinge(const QMatrix4x4& parent, const QVector3D& at, const QVector3D& degrees)
{
    QMatrix4x4 m = parent;
    m.translate(at);
    m.rotate(degrees.z(), 0, 0, 1);
    m.rotate(degrees.y(), 0, 1, 0);
    m.rotate(degrees.x(), 1, 0, 0);
    return m;
}

// Breathing and loose arms, shared by every pose that is alive.
void breathe(Joints& j, float t)
{
    j.breath = std::sin(t * 1.9f) * 0.13f;
    const float hang = 2.6f + 2.0f * std::cos(t * 1.9f - 0.9f);
    j.rightArm.setZ(-hang);
    j.leftArm.setZ(hang);
    // Straight down to a little in front, never behind: swung back they would go through the cape. Both
    // drift together with the breath, and not far: side on, a hand that drifts forward opens a gap
    // between the arm's back and the cape, and the body behind it shows there as a sliver.
    const float drift = -0.8f + std::sin(t * 1.27f) * 0.8f;
    j.rightArm.setX(drift);
    j.leftArm.setX(drift);
}

// The weight moving from one foot to the other. The hips go across and the legs
// lean the other way by just enough to leave both feet where they are.
void shiftWeight(Joints& j, float t)
{
    const float across = std::sin(t * 0.57f) * 0.42f + std::sin(t * 0.23f + 1.3f) * 0.18f;
    const float keep = -qRadiansToDegrees(std::atan2(across, 12.0f));
    j.sway = across;
    j.rightLeg.setZ(keep);
    j.leftLeg.setZ(keep);
    j.body.setZ(-across * 1.6f);
}

// The arms swing about a point orward of hanging straight, so they reach further in front than behind: a hand
// swung back as far as the legs go would come out through the cape.
void stride(Joints& j, float phase, float legs, float arms, float forward)
{
    const float swing = std::cos(phase);
    j.rightLeg.setX(swing * legs);
    j.leftLeg.setX(-swing * legs);
    j.rightArm.setX(-swing * arms - forward);
    j.leftArm.setX(swing * arms - forward);
}

// A sine that lingers at its ends, for a look that holds before it comes back.
float linger(float phase)
{
    const float s = std::sin(phase);
    return s * (1.5f - 0.5f * s * s);
}

// How far forward an arm has to reach for the lowest corner of its hand to lie on a leg stretched out on the floor.
// `hang` is how far it swings out to the side, in degrees.
float armOnLeg(float shoulder, float hang)
{
    constexpr float LegTop = 12.0f + 2.0f;  // the hip, and half a leg over it
    constexpr float Air = 0.05f;            // two surfaces in one place would fight over depth
    const float corner = std::hypot(10.0f, 2.0f);  // from the shoulder down to the back edge of the hand
    const float corners = std::atan2(2.0f, 10.0f);
    const float side = qDegreesToRadians(std::abs(hang));
    const float down = (shoulder - LegTop - Air - std::sin(side)) / (corner * std::cos(side));
    return -qRadiansToDegrees(corners + std::acos(std::clamp(down, -1.0f, 1.0f)));
}

}  // namespace

Pose poseFromName(const QString& name)
{
    for (const Named& known : names) {
        if (name == QLatin1String(known.name))
            return known.pose;
    }
    return Pose::Stand;
}

QString poseName(Pose pose)
{
    for (const Named& known : names) {
        if (known.pose == pose)
            return QString::fromLatin1(known.name);
    }
    return QStringLiteral("stand");
}

QStringList poseNames()
{
    QStringList out;
    for (const Named& known : names)
        out.append(QString::fromLatin1(known.name));
    return out;
}

bool poseMoves(Pose pose)
{
    return pose != Pose::Stand && pose != Pose::Spread;
}

Joints Joints::mix(const Joints& a, const Joints& b, float t)
{
    Joints out;
    out.head = lerp(a.head, b.head, t);
    out.body = lerp(a.body, b.body, t);
    out.rightArm = lerp(a.rightArm, b.rightArm, t);
    out.leftArm = lerp(a.leftArm, b.leftArm, t);
    out.rightLeg = lerp(a.rightLeg, b.rightLeg, t);
    out.leftLeg = lerp(a.leftLeg, b.leftLeg, t);
    out.rise = lerp(a.rise, b.rise, t);
    out.sway = lerp(a.sway, b.sway, t);
    out.breath = lerp(a.breath, b.breath, t);
    out.lean = lerp(a.lean, b.lean, t);
    out.tip = lerp(a.tip, b.tip, t);
    out.stoop = lerp(a.stoop, b.stoop, t);
    out.drop = lerp(a.drop, b.drop, t);
    out.legsBack = lerp(a.legsBack, b.legsBack, t);
    out.handsOn = lerp(a.handsOn, b.handsOn, t);
    out.speed = lerp(a.speed, b.speed, t);
    out.bob = a.bob + (b.bob - a.bob) * t;
    out.crouch = lerp(a.crouch, b.crouch, t);
    out.wings = lerp(a.wings, b.wings, t);
    out.tall = lerp(a.tall, b.tall, t);
    out.wide = lerp(a.wide, b.wide, t);
    out.mid = lerp(a.mid, b.mid, t);
    return out;
}

Joints evaluate(Pose pose, float t)
{
    Joints j;
    switch (pose) {
        case Pose::Stand:
            break;

        case Pose::Spread:
            // Arms and legs held apart so every face can be reached with a brush.
            j.rightArm.setZ(-26);
            j.leftArm.setZ(26);
            j.rightLeg.setZ(-7);
            j.leftLeg.setZ(7);
            j.wide = 29.0f;
            break;

        case Pose::Idle:
            breathe(j, t);
            shiftWeight(j, t);
            j.head = { std::sin(t * 0.83f) * 1.5f, std::sin(t * 0.41f) * 3.0f, 0 };
            j.body.setY(std::sin(t * 0.41f - 0.7f) * 1.8f);
            break;

        case Pose::Walk: {
            const float phase = t * 7.2f;
            breathe(j, t);
            stride(j, phase, 34, 25, 5);
            j.rise = std::abs(std::sin(phase)) * 0.32f;
            j.body.setY(std::sin(phase) * 3.5f);
            j.head.setY(-std::sin(phase) * 2.0f);
            j.lean = 2.0f;
            // The game's walking speed, 4.317 blocks a second.
            j.speed = 4.317f;
            j.bob = { std::sin(phase * 2), std::cos(phase * 2) };
            break;
        }

        case Pose::Run: {
            const float phase = t * 11.4f;
            stride(j, phase, 58, 42, 12);
            j.rightArm.setZ(-5);
            j.leftArm.setZ(5);
            j.rise = std::abs(std::sin(phase)) * 0.9f;
            j.body.setY(std::sin(phase) * 6.0f);
            j.head = { -5.0f, -std::sin(phase) * 3.5f, 0 };
            j.lean = 9.0f;
            // And its sprint, 5.612.
            j.speed = 5.612f;
            j.bob = { std::sin(phase * 2), std::cos(phase * 2) };
            j.wide = 22.0f;
            break;
        }

        case Pose::Wave:
            breathe(j, t);
            shiftWeight(j, t);
            j.rightArm = { -8.0f, 0, -(148.0f + std::sin(t * 8.5f) * 17.0f) };
            j.head = { -2.0f, std::sin(t * 0.5f) * 2.0f, 5.0f };
            j.body.setZ(1.4f);
            j.wide = 23.0f;
            break;

        case Pose::Look: {
            // A slow look over one shoulder, then the other. The head leads and the chest follows late.
            const float phase = t * 0.95f;
            breathe(j, t);
            j.head = { -5.0f + 4.0f * std::sin(phase * 2.0f + 0.4f), linger(phase) * 46.0f, linger(phase) * 3.0f };
            j.body.setY(linger(phase - 0.55f) * 15.0f);
            j.rightArm.setX(-3.0f + linger(phase - 0.55f) * 2.5f);
            j.leftArm.setX(-3.0f - linger(phase - 0.55f) * 2.5f);
            break;
        }

        case Pose::Crouch:
            breathe(j, t);
            j.stoop = 28.6f;
            j.drop = 3.2f;
            j.legsBack = 4.0f;
            // The arms hang straight down from a bent back.
            j.rightArm.setX(j.rightArm.x() - 23.0f);
            j.leftArm.setX(j.leftArm.x() - 23.0f);
            j.head = { 4.0f + std::sin(t * 0.7f) * 2.0f, std::sin(t * 0.45f) * 14.0f, 0 };
            j.crouch = 1.0f;
            j.tall = 35.0f;
            j.mid = 15.0f;
            break;

        case Pose::Sit:
            breathe(j, t);
            j.rise = -10.0f;
            // Flat on the floor and a little apart, with the hips under the body and a hand resting on each leg.
            j.rightLeg = { -90.0f, -14.0f, 0 };
            j.leftLeg = { -90.0f, 14.0f, 0 };
            j.legsBack = 1.5f;
            j.rightArm.setX(-50.0f);
            j.leftArm.setX(-50.0f);
            j.handsOn = 1.0f;
            j.head = { -4.0f + std::sin(t * 0.6f) * 2.5f, std::sin(t * 0.37f) * 12.0f, 0 };
            j.tall = 31.0f;
            j.wide = 24.0f;
            j.mid = 10.5f;
            break;

        case Pose::Swim: {
            const float phase = t * 4.6f;
            j.tip = 74.0f;
            j.rise = 1.5f + std::sin(t * 1.7f) * 0.7f;
            j.rightArm = { -172.0f + 46.0f * std::sin(phase), 0, -(10.0f + 12.0f * std::cos(phase)) };
            j.leftArm = { -172.0f + 46.0f * std::sin(phase + 3.14159f), 0, 10.0f + 12.0f * std::cos(phase + 3.14159f) };
            j.rightLeg.setX(17.0f * std::sin(phase * 1.5f));
            j.leftLeg.setX(-17.0f * std::sin(phase * 1.5f));
            j.body.setZ(std::sin(phase) * 5.0f);
            j.head = { -58.0f, 0, -std::sin(phase) * 4.0f };
            j.tall = 30.0f;
            j.wide = 30.0f;
            j.mid = 16.5f;
            break;
        }

        case Pose::Fly:
            j.tip = 68.0f;
            j.rise = 3.0f + std::sin(t * 1.6f) * 0.9f;
            j.wings = 1.0f;
            j.body.setZ(std::sin(t * 0.8f) * 5.0f);
            j.rightArm = { 14.0f, 0, -7.0f };
            j.leftArm = { 14.0f, 0, 7.0f };
            j.rightLeg.setX(std::sin(t * 2.1f) * 3.0f + 4.0f);
            j.leftLeg.setX(-std::sin(t * 2.1f) * 3.0f + 4.0f);
            j.head = { -52.0f, std::sin(t * 0.5f) * 8.0f, 0 };
            j.tall = 34.0f;
            j.wide = 62.0f;
            j.mid = 18.0f;
            break;

        case Pose::Jump: {
            // A hop on the spot, again and again: down into it, a spring up, half a second in the air, down onto
            // both feet with a little give, and a breath before the next.
            const float s = std::fmod(t, 1.5f);
            auto ease = [](float from, float to, float x) {
                const float k = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
                return k * k * (3 - 2 * k);
            };
            breathe(j, t);
            const float load = s < 0.3f ? ease(0.0f, 0.3f, s) : s < 0.36f ? 1.0f - ease(0.3f, 0.36f, s) : 0.0f;
            const float land = s < 0.86f ? 0.0f : s < 0.95f ? 0.7f * ease(0.86f, 0.95f, s) : 0.7f * (1.0f - ease(0.95f, 1.25f, s));
            const float bend = std::max(load, land);
            const float p = std::clamp((s - 0.36f) / 0.5f, 0.0f, 1.0f);
            const float up = s > 0.36f && s < 0.86f ? 1.0f : 0.0f;
            j.rise = 6.0f * 4.0f * p * (1.0f - p) * up;
            j.lean = 14.0f * bend;
            j.drop = 0.8f * bend;
            // Knees up a little in the air, arms forward to reach for it.
            const float reach = up * std::sin(p * 3.14159f);
            j.rightLeg.setX(-18.0f * reach);
            j.leftLeg.setX(-10.0f * reach);
            j.rightArm.setX(j.rightArm.x() - 10.0f * bend - 45.0f * reach);
            j.leftArm.setX(j.leftArm.x() - 10.0f * bend - 40.0f * reach);
            j.head.setX(6.0f * bend - 4.0f * reach);
            j.tall = 42.5f;
            j.wide = 22.0f;
            j.mid = 19.0f;
            break;
        }
    }
    return j;
}

Joints atPace(Pose pose, float seconds, float pace)
{
    const Joints live = evaluate(pose, seconds);
    const bool travels = pose == Pose::Walk || pose == Pose::Run || pose == Pose::Jump;
    if (!travels || pace >= 1)
        return live;
    // Feet together and arms hanging straight down, so the cape lies flat behind them. What
    // the cape reads of the stride and what the camera frames stay the pose's own: the view already slows those.
    Joints still;
    still.rightArm = { 0, 0, -2.6f };
    still.leftArm = { 0, 0, 2.6f };
    still.speed = live.speed;
    still.bob = live.bob;
    still.tall = live.tall;
    still.wide = live.wide;
    still.mid = live.mid;
    const float k = std::clamp(pace, 0.0f, 1.0f);
    return Joints::mix(still, live, k * k * (3 - 2 * k));
}

Rig buildRig(const RigInput& in)
{
    const Joints& j = in.joints;
    Rig rig;

    QMatrix4x4 root;
    root.translate(j.sway, j.rise, 0);
    if (j.tip != 0) {
        root.translate(0, 16, 0);
        root.rotate(j.tip, 1, 0, 0);
        root.translate(0, -16, 0);
    }

    // Everything above the hips leans and twists together.
    QMatrix4x4 upper = root;
    upper.translate(0, 12, 0);
    upper.rotate(j.lean, 1, 0, 0);
    upper.rotate(j.body.z(), 0, 0, 1);
    upper.rotate(j.body.y(), 0, 1, 0);
    upper.translate(0, -12 + j.breath - j.drop, 0);

    // A crouch bends the torso from the neck and leaves the head level.
    QMatrix4x4 torso = upper;
    if (j.stoop != 0) {
        torso.translate(0, 24, 0);
        torso.rotate(j.stoop, 1, 0, 0);
        torso.translate(0, -24, 0);
    }
    QMatrix4x4 neck = upper;
    neck.translate(0, -j.drop * 0.3f, 0);

    QVector3D rightArm = j.rightArm;
    QVector3D leftArm = j.leftArm;
    if (j.handsOn > 0) {
        const float shoulder = joint(RightArm, in.slim).y() + j.breath - j.drop;
        rightArm.setX(lerp(rightArm.x(), armOnLeg(shoulder, rightArm.z()), j.handsOn));
        leftArm.setX(lerp(leftArm.x(), armOnLeg(shoulder, leftArm.z()), j.handsOn));
    }
    const QVector3D back(0, 0, -j.legsBack);
    rig.parts[Head] = hinge(neck, joint(Head, in.slim), j.head + QVector3D(in.lookPitch, in.lookYaw, 0));
    rig.parts[Body] = hinge(torso, joint(Body, in.slim), {});
    rig.parts[RightArm] = hinge(torso, joint(RightArm, in.slim), rightArm);
    rig.parts[LeftArm] = hinge(torso, joint(LeftArm, in.slim), leftArm);
    rig.parts[RightLeg] = hinge(root, joint(RightLeg, in.slim) + back, j.rightLeg);
    rig.parts[LeftLeg] = hinge(root, joint(LeftLeg, in.slim) + back, j.leftLeg);
    rig.shoulders = rig.parts[Body];
    rig.hunch = j.lean + j.stoop;

    // The cape is laid out in the figure's own space, so its matrix does nothing.
    rig.parts[Cape] = QMatrix4x4();

    // Folded, the wings hang down the back in a narrow V, the way the game holds them. Spread, they reach out level.
    const float spread = std::clamp(std::max(j.wings, in.wings), 0.0f, 1.0f);
    const float open = lerp(15.0f, 88.0f, spread);
    const float tilt = lerp(15.0f, 20.0f, spread);
    QMatrix4x4 left = torso;
    left.translate(joint(LeftWing, in.slim));
    left.rotate(open, 0, 0, 1);
    left.rotate(tilt, 1, 0, 0);
    rig.parts[LeftWing] = left;
    QMatrix4x4 right = torso;
    right.translate(joint(RightWing, in.slim));
    right.rotate(-open, 0, 0, 1);
    right.rotate(tilt, 1, 0, 0);
    rig.parts[RightWing] = right;
    return rig;
}

}  // namespace SkinKit
