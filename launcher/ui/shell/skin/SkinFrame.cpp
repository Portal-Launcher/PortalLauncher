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
#include <array>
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
    // Between the feathers: the same colour, fuller, darker and a little bluer, as on the wings among a player's firsts.
    const QColor deep = QColor::fromHsvF(std::fmod(std::max(0.0F, tone.hsvHueF()) + 0.96F, 1.0F), std::min(1.0F, tone.hsvSaturationF() * 2.1F), tone.valueF() * 0.79F);
    // How far each line of pixels reaches, from the leading edge to the trailing one: three feathers, each a step shorter.
    constexpr std::array<int, 10> reach{ 20, 20, 19, 17, 18, 17, 15, 16, 15, 13 };
    // One pixel of a wing: u from the leading edge, y from the shoulder to the tip.
    const auto cell = [&](int u, int y) {
        const int end = reach[static_cast<size_t>(u)];
        if (y >= end)
            return QColor(Qt::transparent);
        // Pale along the leading edge, and nowhere else.
        if (u == 0)
            return toward(tone, Qt::white, 0.72);
        if (y >= 7 && (u == 3 || u == 6))
            return toward(tone, deep, 0.62);
        const int feather = (u - 1) / 3;
        QColor out = toward(tone, Qt::white, 0.34 - 0.09 * feather);
        if (u == 1)
            out = toward(out, Qt::white, 0.22);
        // Two rows of short feathers on the arm.
        if (y == (u % 3 ? 3 : 2) || y == (u % 3 == 2 ? 6 : 5))
            out = toward(out, deep, 0.2);
        if (y >= end - 2)
            out = toward(out, deep, 0.14);
        // Pixels of one colour are never quite one colour.
        const int grain = (u * 7 + y * 13 + u * y * 3) % 5 - 2;
        return toward(out, grain > 0 ? QColor(Qt::white) : QColor(Qt::black), std::abs(grain) * 0.012);
    };
    // The unwrapped wing box: 10 wide, 20 tall, 2 deep, at 22, 0. Its front, its back turned round, the leading edge
    // between them, the trailing one before them, and the shoulder on top. Nothing at the tip, which is cut in steps.
    p.fillRect(QRect(24, 0, 10, 2), toward(tone, Qt::white, 0.4));
    p.fillRect(QRect(22, 2, 2, reach.back()), toward(tone, deep, 0.3));
    p.fillRect(QRect(34, 2, 2, 20), toward(tone, Qt::white, 0.6));
    for (int y = 0; y < 20; y++) {
        for (int u = 0; u < 10; u++) {
            p.fillRect(QRect(24 + 9 - u, 2 + y, 1, 1), cell(u, y));
            p.fillRect(QRect(36 + u, 2 + y, 1, 1), cell(u, y));
        }
    }
    p.end();
    return out;
}

}  // namespace SkinKit