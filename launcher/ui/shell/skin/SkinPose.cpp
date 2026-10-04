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
    j.rightArm.setX(std::sin(t * 1.27f) * 2.2f);
    j.leftArm.setX(-std::sin(t * 1.27f) * 2.2f);
}

void stride(Joints& j, float phase, float legs, float arms)
{
    const float swing = std::cos(phase);
    j.rightLeg.setX(swing * legs);
    j.leftLeg.setX(-swing * legs);
    j.rightArm.setX(-swing * arms);
    j.leftArm.setX(swing * arms);
}

}  // namespace

Pose poseFromName(const QString& name)
{
    if (name == QLatin1String("idle"))
        return Pose::Idle;
    if (name == QLatin1String("walk"))
        return Pose::Walk;
    if (name == QLatin1String("run"))
        return Pose::Run;
    if (name == QLatin1String("wave"))
        return Pose::Wave;
    if (name == QLatin1String("spread"))
        return Pose::Spread;
    return Pose::Stand;
}

QString poseName(Pose pose)
{
    switch (pose) {
        case Pose::Idle:
            return QStringLiteral("idle");
        case Pose::Walk:
            return QStringLiteral("walk");
        case Pose::Run:
            return QStringLiteral("run");
        case Pose::Wave:
            return QStringLiteral("wave");
        case Pose::Spread:
            return QStringLiteral("spread");
        default:
            return QStringLiteral("stand");
    }
}

QStringList poseNames()
{
    return { QStringLiteral("stand"), QStringLiteral("idle"), QStringLiteral("walk"),
             QStringLiteral("run"),   QStringLiteral("wave"), QStringLiteral("spread") };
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
    out.breath = lerp(a.breath, b.breath, t);
    out.lean = lerp(a.lean, b.lean, t);
    out.capeLift = lerp(a.capeLift, b.capeLift, t);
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
            break;

        case Pose::Idle:
            breathe(j, t);
            j.head = { std::sin(t * 0.83f) * 1.5f, std::sin(t * 0.41f) * 3.0f, 0 };
            j.body.setY(std::sin(t * 0.41f - 0.7f) * 1.8f);
            j.capeLift = 1.5f * std::sin(t * 1.9f - 1.4f);
            break;

        case Pose::Walk: {
            const float phase = t * 7.2f;
            breathe(j, t);
            stride(j, phase, 34, 28);
            j.rise = std::abs(std::sin(phase)) * 0.32f;
            j.body.setY(std::sin(phase) * 3.5f);
            j.head.setY(-std::sin(phase) * 2.0f);
            j.lean = 2.0f;
            j.capeLift = 13.0f + std::cos(phase * 2) * 2.5f;
            break;
        }

        case Pose::Run: {
            const float phase = t * 11.4f;
            stride(j, phase, 58, 54);
            j.rightArm.setZ(-5);
            j.leftArm.setZ(5);
            j.rise = std::abs(std::sin(phase)) * 0.9f;
            j.body.setY(std::sin(phase) * 6.0f);
            j.head = { -5.0f, -std::sin(phase) * 3.5f, 0 };
            j.lean = 9.0f;
            j.capeLift = 40.0f + std::cos(phase * 2) * 5.0f;
            break;
        }

        case Pose::Wave:
            breathe(j, t);
            j.rightArm = { -8.0f, 0, -(148.0f + std::sin(t * 8.5f) * 17.0f) };
            j.head = { -2.0f, std::sin(t * 0.5f) * 2.0f, 5.0f };
            j.body.setZ(1.4f);
            j.capeLift = 1.5f * std::sin(t * 1.9f - 1.4f);
            break;
    }
    return j;
}

Rig buildRig(const RigInput& in)
{
    const Joints& j = in.joints;
    Rig rig;

    QMatrix4x4 root;
    root.translate(0, j.rise, 0);

    // Everything above the hips leans and twists together.
    QMatrix4x4 upper = root;
    upper.translate(0, 12, 0);
    upper.rotate(j.lean, 1, 0, 0);
    upper.rotate(j.body.z(), 0, 0, 1);
    upper.rotate(j.body.y(), 0, 1, 0);
    upper.translate(0, -12 + j.breath, 0);

    rig.parts[Head] = hinge(upper, joint(Head, in.slim), j.head + QVector3D(in.lookPitch, in.lookYaw, 0));
    rig.parts[Body] = hinge(upper, joint(Body, in.slim), {});
    rig.parts[RightArm] = hinge(upper, joint(RightArm, in.slim), j.rightArm);
    rig.parts[LeftArm] = hinge(upper, joint(LeftArm, in.slim), j.leftArm);
    rig.parts[RightLeg] = hinge(root, joint(RightLeg, in.slim), j.rightLeg);
    rig.parts[LeftLeg] = hinge(root, joint(LeftLeg, in.slim), j.leftLeg);

    // The cape hangs from the shoulders, turned around so its face looks backward.
    QMatrix4x4 cape = upper;
    cape.translate(joint(Cape, in.slim));
    cape.rotate(in.capeLift, 1, 0, 0);
    cape.rotate(in.capeSide, 0, 0, 1);
    cape.rotate(180, 0, 1, 0);
    rig.parts[Cape] = cape;

    const float open = 15.0f + std::max(0.0f, in.capeLift - 6.0f) * 0.5f;
    const float tilt = 15.0f + std::max(0.0f, in.capeLift - 6.0f) * 0.35f;
    QMatrix4x4 left = upper;
    left.translate(joint(LeftWing, in.slim));
    left.rotate(open, 0, 0, 1);
    left.rotate(tilt, 1, 0, 0);
    rig.parts[LeftWing] = left;
    QMatrix4x4 right = upper;
    right.translate(joint(RightWing, in.slim));
    right.rotate(-open, 0, 0, 1);
    right.rotate(tilt, 1, 0, 0);
    rig.parts[RightWing] = right;

    const QVector3D rightSole = rig.parts[RightLeg].map(QVector3D(0, -12, 0));
    const QVector3D leftSole = rig.parts[LeftLeg].map(QVector3D(0, -12, 0));
    rig.feet = { rightSole.x(), rightSole.z(), leftSole.x(), leftSole.z() };
    rig.planted[0] = std::clamp(1.0f - rightSole.y() / 3.0f, 0.0f, 1.0f);
    rig.planted[1] = std::clamp(1.0f - leftSole.y() / 3.0f, 0.0f, 1.0f);
    return rig;
}

}  // namespace SkinKit
