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
#include <QString>
#include <QStringList>
#include <QVector2D>
#include <QVector3D>

#include <array>

// How the figure stands and moves. A pose is a function of time that returns
// joint angles; the rig turns those into one matrix per body part.
namespace SkinKit {

enum class Pose { Stand, Idle, Walk, Run, Wave, Look, Crouch, Sit, Swim, Fly, Spread, Jump };

Pose poseFromName(const QString& name);
QString poseName(Pose pose);
QStringList poseNames();
// False for poses that hold still, which lets the view stop drawing.
bool poseMoves(Pose pose);

struct Joints {
    // Degrees, applied z then y then x.
    QVector3D head;
    QVector3D body;
    QVector3D rightArm;
    QVector3D leftArm;
    QVector3D rightLeg;
    QVector3D leftLeg;
    float rise = 0;      // whole figure, up
    float sway = 0;      // whole figure, to its left
    float breath = 0;    // chest and everything above the hips, up
    float lean = 0;      // forward from the hips
    float tip = 0;       // the whole figure tipped forward about its middle, for swimming and flying
    float stoop = 0;     // the torso bent forward from the neck, the way the game crouches
    float drop = 0;      // and lowered by this much
    float legsBack = 0;  // the legs moved back under a stooped torso
    float handsOn = 0;   // 0 to 1: each hand rests on the leg under it, however long or thick the arm is
    // What the cape needs to know of a pose that plays on the spot: how fast it would carry the figure
    // forward in blocks a second, where in its stride it is (the sine and cosine of twice the legs' phase,
    // one bob a step), and how far it crouches, 0 to 1.
    float speed = 0;
    QVector2D bob;
    float crouch = 0;
    float wings = 0;     // elytra, 0 folded to 1 spread
    // What the camera has to fit: height, width, and the height it looks at.
    float tall = 36.5f;
    float wide = 19.5f;
    float mid = 16.1f;

    static Joints mix(const Joints& a, const Joints& b, float t);
};

Joints evaluate(Pose pose, float seconds);
// The pose as it plays at `pace`, 1 its full speed down to 0 stopped. A pose that goes somewhere (a walk, a run, a
// jump) comes to a stop standing on both feet with its arms hanging, not caught mid-stride or in the air; the rest
// stop wherever they were, which reads as holding still.
Joints atPace(Pose pose, float seconds, float pace);

struct RigInput {
    Joints joints;
    float lookYaw = 0;
    float lookPitch = 0;
    float wings = 0;  // spread asked for from outside the pose, 0 to 1
    bool slim = false;
};

struct Rig {
    std::array<QMatrix4x4, PartCount> parts;
    // Where the cape hangs from: the body's joint space, whatever the pose did to the torso.
    QMatrix4x4 shoulders;
    // Degrees the torso is bent forward from the upright figure, by a lean or a crouch's stoop.
    float hunch = 0;
};

Rig buildRig(const RigInput& input);

}  // namespace SkinKit
