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

#include "SkinPhoto.h"

#include <algorithm>
#include <cmath>

namespace SkinKit {

QSize photoSize(int height, const QString& shape)
{
    int h = std::clamp(height, 64, LargestPhoto);
    double across = 1.0;
    if (shape == QLatin1String("portrait"))
        across = 3.0 / 4.0;
    else if (shape == QLatin1String("wide"))
        across = 16.0 / 9.0;
    int w = int(std::lround(h * across));
    if (w > LargestPhoto) {
        w = LargestPhoto;
        h = int(std::lround(w / across));
    }
    return { w, h };
}

QImage finishPhoto(const QImage& drawn)
{
    if (drawn.isNull())
        return {};
    QImage out = drawn.convertToFormat(QImage::Format_ARGB32);
    out.setDevicePixelRatio(1);
    return out;
}

QString photoFileName(const QString& skin, const QString& pose, int number)
{
    QString name;
    for (const QChar c : skin) {
        static const QString unwelcome = QStringLiteral("\\/:*?\"<>|");
        name.append(unwelcome.contains(c) || c.unicode() < 32 ? QLatin1Char(' ') : c);
    }
    name = name.simplified();
    if (name.isEmpty())
        name = QStringLiteral("Skin");
    if (!pose.isEmpty())
        name += QLatin1Char(' ') + pose;
    if (number > 0)
        name += QLatin1Char(' ') + QString::number(number);
    return name + QStringLiteral(".png");
}

}  // namespace SkinKit