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
    const auto toward = [](const QColor& from, const QColor& to, qreal much) {
        return QColor::fromRgbF(from.redF() + (to.redF() - from.redF()) * much, from.greenF() + (to.greenF() - from.greenF()) * much,
                                from.blueF() + (to.blueF() - from.blueF()) * much);
    };
    const QColor pale = toward(tone, Qt::white, 0.62);
    // The whole unwrapped wing box: 10 wide, 20 tall, 2 deep, at 22, 0. Its edges are the rim's.
    p.fillRect(QRect(22, 0, 24, 22), toward(tone, Qt::white, 0.4));
    for (const int left : { 24, 36 }) {
        for (int y = 0; y < 20; y++) {
            for (int x = 0; x < 10; x++) {
                // Feathers of three across, each row of them hanging a little lower than the one before it.
                const int feather = x / 3;
                const int along = (y + feather * 2) % 6;
                // Pixels of one colour are never quite one colour.
                const int grain = (x * 7 + y * 13 + x * y * 3) % 5 - 2;
                QColor cell = tone.darker(100 + 2 * (y / 3) + (along == 5 ? 26 : along == 4 ? 10 : 0) + (x % 3 == 2 ? 9 : 0) + grain * 2);
                // The pale rim: along the shoulder, down both sides, and at the tips of the feathers.
                if (y < 2 || x == 0 || x == 9 || y >= 19 - feather % 2)
                    cell = y < 2 || x == 0 ? pale : toward(pale, tone, 0.22);
                p.fillRect(QRect(left + x, 2 + y, 1, 1), cell);
            }
        }
    }
    p.end();
    return out;
}

}  // namespace SkinKit