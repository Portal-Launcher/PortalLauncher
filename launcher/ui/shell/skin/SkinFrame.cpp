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

#include "SkinFrame.h"

#include <algorithm>
#include <cmath>

namespace SkinKit {

float placeCamera(SkinFrame& frame, const Camera& camera, const QSizeF& size)
{
    const float w = std::max(1.0f, float(size.width()));
    const float h = std::max(1.0f, float(size.height()));
    const float aspect = w / h;
    const float tanHalf = std::tan(qDegreesToRadians(FieldOfView / 2));

    const float tall = camera.floor ? 41.0f : 36.5f;
    const float wide = camera.floor ? 31.0f : camera.spread ? 29.0f : 19.5f;
    const float distance = std::max(tall / 2 / tanHalf, wide / 2 / (tanHalf * aspect)) / camera.zoom;

    frame.projection.setToIdentity();
    frame.projection.perspective(FieldOfView, aspect, std::max(1.0f, distance - 48.0f), distance + 96.0f);

    frame.view.setToIdentity();
    frame.view.translate(-float(camera.pan.x()), -float(camera.pan.y()), -distance);
    frame.view.rotate(camera.pitch, 1, 0, 0);
    frame.view.translate(0, camera.floor ? -15.3f : -16.1f, 0);
    frame.view.rotate(camera.yaw, 0, 1, 0);
    return distance;
}

}  // namespace SkinKit
