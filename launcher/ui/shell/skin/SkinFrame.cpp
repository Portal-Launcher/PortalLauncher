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

#include <QPainter>

#include <algorithm>
#include <cmath>

namespace SkinKit {

float placeCamera(SkinFrame& frame, const Camera& camera, const QSizeF& size)
{
    const float w = std::max(1.0f, float(size.width()));
    const float h = std::max(1.0f, float(size.height()));
    const float aspect = w / h;
    const float tanHalf = std::tan(qDegreesToRadians(FieldOfView / 2));

    // The figure is fitted into what the insets leave, and centred there.
    const float open = std::max(h * 0.25f, h - camera.top - camera.bottom);
    const float across = std::max(w * 0.25f, w - camera.left - camera.right);
    const float distance = std::max(camera.tall / 2 / tanHalf * (h / open), camera.wide / 2 / (tanHalf * aspect) * (w / across)) / camera.zoom;
    const float unitsPerPixel = 2.0f * distance * tanHalf / h;
    const float lower = (camera.top - camera.bottom) / 2 * unitsPerPixel;

    frame.projection.setToIdentity();
    // To the side the picture is shifted and not turned, so a figure off the middle is seen as straight as one in it.
    frame.projection.translate((camera.left - camera.right) / w, 0, 0);
    frame.projection.perspective(FieldOfView, aspect, std::max(1.0f, distance - 64.0f), distance + 128.0f);

    frame.view.setToIdentity();
    frame.view.translate(-float(camera.pan.x()), -float(camera.pan.y()) - lower, -distance);
    frame.view.rotate(camera.pitch, 1, 0, 0);
    frame.view.translate(0, -camera.mid, 0);
    frame.view.rotate(camera.yaw, 0, 1, 0);
    frame.turn = camera.yaw;
    return distance;
}

namespace {

struct Stand {
    float distance;
    float lower;
};

Stand standOf(const Camera& camera, const QSizeF& size)
{
    const float w = std::max(1.0f, float(size.width()));
    const float h = std::max(1.0f, float(size.height()));
    const float tanHalf = std::tan(qDegreesToRadians(FieldOfView / 2));
    const float open = std::max(h * 0.25f, h - camera.top - camera.bottom);
    const float across = std::max(w * 0.25f, w - camera.left - camera.right);
    const float distance = std::max(camera.tall / 2 / tanHalf * (h / open), camera.wide / 2 / (tanHalf * (w / h)) * (w / across)) / camera.zoom;
    return { distance, (camera.top - camera.bottom) / 2 * (2.0f * distance * tanHalf / h) };
}

}  // namespace

float eyeHeight(const Camera& camera, const QSizeF& size)
{
    // Undo the view: the eye sits back along the line of sight, shifted by the pan, tilted by the pitch.
    const Stand stand = standOf(camera, size);
    const float pitch = qDegreesToRadians(camera.pitch);
    return camera.mid + (float(camera.pan.y()) + stand.lower) * std::cos(pitch) + stand.distance * std::sin(pitch);
}

float lowestPitch(Camera camera, const QSizeF& size, float above, float least)
{
    const float floor = FloorY + above;
    camera.pitch = least;
    if (eyeHeight(camera, size) >= floor)
        return least;
    // The eye rises steadily as the camera tips down between here and level, so halving finds the angle.
    float low = least;
    float high = 30.0f;
    for (int i = 0; i < 24; i++) {
        camera.pitch = (low + high) / 2;
        if (eyeHeight(camera, size) >= floor)
            high = camera.pitch;
        else
            low = camera.pitch;
    }
    return high;
}

QImage plainWings(const QColor& tone)
{
    QImage out(64, 32, QImage::Format_ARGB32);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    // The whole unwrapped wing box: 10 wide, 20 tall, 2 deep, at 22, 0.
    p.fillRect(QRect(22, 0, 24, 22), tone.darker(118));
    // Its two broad faces, lighter toward the leading edge the way a real pair is banded.
    for (const int left : { 24, 36 }) {
        p.fillRect(QRect(left, 2, 10, 20), tone);
        // A pale leading edge and shoulder, the way the plain pair in the game is banded.
        p.fillRect(QRect(left, 2, 10, 2), tone.lighter(122));
        p.fillRect(QRect(left, 4, 1, 14), tone.lighter(112));
        // Ribs running down toward the trailing edge, and a dark hem cut into feather tips.
        for (int rib = 0; rib < 3; rib++)
            p.fillRect(QRect(left + 2 + rib * 3, 7 + rib, 1, 11 - rib), tone.darker(112));
        for (int x = 0; x < 10; x++) {
            const int tip = 2 + (x % 3 == 1 ? 1 : 0) + (x > 6 ? 1 : 0);
            p.fillRect(QRect(left + x, 22 - tip, 1, tip), tone.darker(132));
        }
    }
    p.end();
    return out;
}

}  // namespace SkinKit