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
#include <QVector3D>
#include <QVector4D>

#include <array>

// How the figure stands and moves. A pose is a function of time that returns
// joint angles; the rig turns those into one matrix per body part.
namespace SkinKit {

enum class Pose { Stand, Idle, Walk, Run, Wave, Spread };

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
    float breath = 0;    // chest and everything above the hips, up
    float lean = 0;      // forward from the hips
    float capeLift = 0;  // how far the pose alone throws the cape back

    static Joints mix(const Joints& a, const Joints& b, float t);
};

Joints evaluate(Pose pose, float seconds);

struct RigInput {
    Joints joints;
    float lookYaw = 0;
    float lookPitch = 0;
    float capeLift = 6;
    float capeSide = 0;
    bool slim = false;
};

struct Rig {
    std::array<QMatrix4x4, PartCount> parts;
    QVector4D feet;       // right x, right z, left x, left z
    float planted[2]{};   // how firmly each foot is on the ground, 0 to 1
};

Rig buildRig(const RigInput& input);

}  // namespace SkinKit
