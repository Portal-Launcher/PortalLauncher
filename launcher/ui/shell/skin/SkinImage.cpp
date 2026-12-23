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

#include "SkinImage.h"

#include "ForeignPicture.h"

#include <QBuffer>

#include <algorithm>
#include <QCoreApplication>
#include <QFile>
#include <QImageReader>
#include <QPainter>
#include <QQmlFile>

namespace SkinKit {

namespace {

// The parts of the sheet the game draws without transparency.
const QRect opaqueParts[] = {
    { 0, 0, 32, 16 },
    { 0, 16, 64, 16 },
    { 16, 48, 32, 16 },
};

void setAlpha(QImage& image, const QRect& region, int alpha)
{
    for (int y = region.top(); y <= region.bottom(); y++) {
        QRgb* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = region.left(); x <= region.right(); x++)
            line[x] = qRgba(qRed(line[x]), qGreen(line[x]), qBlue(line[x]), alpha);
    }
}

// Very old skins filled the hat area with a solid color and relied on the
// game ignoring it. If nothing in there is see-through, none of it was meant
// to be seen.
void dropSolidHat(QImage& image)
{
    for (int y = 0; y < 32; y++) {
        const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 32; x < 64; x++) {
            if (qAlpha(line[x]) < 128)
                return;
        }
    }
    setAlpha(image, { 32, 0, 32, 32 }, 0);
}

// Pre-1.8 skins are 64x32 and share one arm and one leg between both sides.
// The game builds the missing left limbs by mirroring the right ones.
QImage upgradeLegacy(const QImage& old)
{
    QImage skin(64, 64, QImage::Format_ARGB32);
    skin.fill(Qt::transparent);
    {
        QPainter p(&skin);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(0, 0, old);

        static const struct {
            int x;
            int y;
            int dx;
            int dy;
            int w;
            int h;
        } moves[] = {
            { 4, 16, 16, 32, 4, 4 },  { 8, 16, 16, 32, 4, 4 },   { 0, 20, 24, 32, 4, 12 },   { 4, 20, 16, 32, 4, 12 },
            { 8, 20, 8, 32, 4, 12 },  { 12, 20, 16, 32, 4, 12 }, { 44, 16, -8, 32, 4, 4 },   { 48, 16, -8, 32, 4, 4 },
            { 40, 20, 0, 32, 4, 12 }, { 44, 20, -8, 32, 4, 12 }, { 48, 20, -16, 32, 4, 12 }, { 52, 20, -8, 32, 4, 12 },
        };
        for (const auto& m : moves) {
            for (int x = 0; x < m.w; x++)
                p.drawImage(m.x + m.dx + m.w - 1 - x, m.y + m.dy, old, m.x + x, m.y, 1, m.h);
        }
    }
    dropSolidHat(skin);
    return skin;
}

Verdict judge(QImageReader& reader, bool exists)
{
    Verdict verdict;
    if (!exists) {
        verdict.code = QStringLiteral("missing");
        verdict.message = QCoreApplication::translate("Skin", "That file could not be opened.");
        return verdict;
    }
    reader.setDecideFormatFromContent(true);
    if (!reader.canRead() || reader.format() != "png") {
        verdict.code = QStringLiteral("format");
        verdict.message = QCoreApplication::translate("Skin", "That is not a PNG image. Skins are PNG files.");
        return verdict;
    }
    verdict.size = reader.size();
    const bool modern = verdict.size == QSize(64, 64);
    verdict.legacy = verdict.size == QSize(64, 32);
    if (!modern && !verdict.legacy) {
        verdict.code = QStringLiteral("size");
        verdict.message = QCoreApplication::translate("Skin", "Skins are 64 by 64 pixels. This image is %1 by %2.")
                              .arg(verdict.size.width())
                              .arg(verdict.size.height());
        return verdict;
    }
    verdict.ok = true;
    return verdict;
}

QImage finish(QImageReader& reader, const Verdict& verdict)
{
    if (!verdict.ok)
        return {};
    QImage image = reader.read().convertToFormat(QImage::Format_ARGB32);
    if (image.isNull())
        return {};
    return verdict.legacy ? upgradeLegacy(image) : image;
}

// Copies `from` over `to` wherever `to` has nothing painted, turned left to right when asked.
void fillEmpty(QImage& image, const QRect& to, const QRect& from, bool turned)
{
    for (int y = 0; y < to.height(); y++) {
        QRgb* line = reinterpret_cast<QRgb*>(image.scanLine(to.top() + y));
        for (int x = 0; x < to.width(); x++) {
            if (qAlpha(line[to.left() + x]) > 8)
                continue;
            const int sx = from.left() + std::min(from.width() - 1, (turned ? to.width() - 1 - x : x) * from.width() / to.width());
            const int sy = from.top() + std::min(from.height() - 1, y * from.height() / to.height());
            line[to.left() + x] = image.pixel(sx, sy);
        }
    }
}

bool anyPaint(const QImage& image, const QRect& area)
{
    for (int y = area.top(); y <= area.bottom(); y++) {
        const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = area.left(); x <= area.right(); x++) {
            if (qAlpha(line[x]) > 8)
                return true;
        }
    }
    return false;
}

QImage normalizeCape(QImage cape)
{
    if (cape.isNull() || cape.width() < 64 || cape.height() < cape.width() / 2)
        return {};
    // An animated cape is its frames stacked one under the other. The first one is shown.
    const int frame = cape.width() / 2;
    if (cape.height() != frame) {
        if (cape.height() % frame != 0)
            return {};
        cape = cape.copy(0, 0, cape.width(), frame);
    }
    cape = cape.convertToFormat(QImage::Format_ARGB32);

    // Many capes are only painted on the outside. A cape and a wing still have an inside and edges,
    // so whatever was left empty takes its paint from the outside: no face of either is ever nothing.
    const int s = cape.width() / 64;
    auto area = [s](int x, int y, int w, int h) { return QRect(x * s, y * s, w * s, h * s); };
    const QRect outside = area(1, 1, 10, 16);
    if (anyPaint(cape, outside)) {
        fillEmpty(cape, area(12, 1, 10, 16), outside, true);
        fillEmpty(cape, area(0, 1, 1, 16), area(1, 1, 1, 16), false);
        fillEmpty(cape, area(11, 1, 1, 16), area(10, 1, 1, 16), false);
        fillEmpty(cape, area(1, 0, 10, 1), area(1, 1, 10, 1), false);
        fillEmpty(cape, area(11, 0, 10, 1), area(1, 16, 10, 1), false);
    }
    const QRect wing = area(24, 2, 10, 20);
    if (anyPaint(cape, wing) || anyPaint(cape, area(36, 2, 10, 20))) {
        fillEmpty(cape, wing, area(36, 2, 10, 20), true);
        fillEmpty(cape, area(36, 2, 10, 20), wing, true);
        fillEmpty(cape, area(22, 2, 2, 20), area(24, 2, 1, 20), false);
        fillEmpty(cape, area(34, 2, 2, 20), area(33, 2, 1, 20), false);
        fillEmpty(cape, area(24, 0, 10, 2), area(24, 2, 10, 1), false);
        fillEmpty(cape, area(34, 0, 10, 2), area(24, 21, 10, 1), false);
    }
    return cape;
}

QImage capeFace(const QImage& cape)
{
    const QImage whole = normalizeCape(cape);
    if (whole.isNull())
        return {};
    const int s = whole.width() / 64;
    return whole.copy(1 * s, 1 * s, 10 * s, 16 * s);
}

}  // namespace

QString localPath(const QUrl& url)
{
    if (url.isEmpty())
        return {};
    if (url.scheme().isEmpty())
        return url.toString();
    return QQmlFile::urlToLocalFileOrQrc(url);
}

Verdict inspect(const QString& path)
{
    QImageReader reader(path);
    return judge(reader, QFile::exists(path));
}

QImage read(const QString& path, Verdict* verdict)
{
    QImageReader reader(path);
    const Verdict v = judge(reader, QFile::exists(path));
    if (verdict)
        *verdict = v;
    return finish(reader, v);
}

QImage decode(const QByteArray& data, Verdict* verdict)
{
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const Verdict v = judge(reader, !data.isEmpty());
    if (verdict)
        *verdict = v;
    return finish(reader, v);
}

bool hasElytraArt(const QImage& cape)
{
    if (cape.isNull() || cape.depth() != 32 || cape.width() < 64)
        return false;
    const int s = cape.width() / 64;
    auto share = [&cape, s](int x, int y, int w, int h) {
        const QRect area = QRect(x * s, y * s, w * s, h * s).intersected(cape.rect());
        int painted = 0;
        for (int py = area.top(); py <= area.bottom(); py++) {
            const uchar* line = cape.constScanLine(py);
            for (int px = area.left(); px <= area.right(); px++)
                painted += line[px * 4 + 3] > 8;
        }
        return area.isEmpty() ? 0.0 : double(painted) / (double(area.width()) * area.height());
    };
    // Both broad faces of the wing have paint, and the part of the sheet nothing uses was left alone.
    const bool wings = share(24, 2, 10, 20) > 0.4 || share(36, 2, 10, 20) > 0.4;
    const bool spare = share(48, 0, 16, 32) < 0.25;
    return wings && spare;
}

QImage capeFront(const QString& path)
{
    return capeFace(ForeignPicture::read(path));
}

QImage readCape(const QString& path)
{
    return normalizeCape(ForeignPicture::read(path));
}

QImage decodeCape(const QByteArray& data)
{
    return normalizeCape(ForeignPicture::read(data));
}

QImage forDisplay(const QImage& skin)
{
    if (skin.isNull())
        return {};
    QImage out = skin.convertToFormat(QImage::Format_ARGB32);
    for (const QRect& part : opaqueParts)
        setAlpha(out, part, 255);
    return out.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
}

QImage capeForDisplay(const QImage& cape)
{
    if (cape.isNull())
        return {};
    return cape.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
}

QImage mannequin(const QColor& color)
{
    QImage out(64, 64, QImage::Format_ARGB32);
    out.fill(Qt::transparent);
    if (color.alpha() > 0) {
        QPainter p(&out);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        for (const QRect& part : opaqueParts)
            p.fillRect(part, color);
        // Where each limb sits on the sheet.
        const QRect head(0, 0, 32, 16);
        const QRect legs[] = { { 0, 16, 16, 16 }, { 16, 48, 16, 16 } };
        const QRect arms[] = { { 40, 16, 16, 16 }, { 32, 48, 16, 16 } };
        p.fillRect(head, color.lighter(124));
        for (const QRect& arm : arms)
            p.fillRect(arm, color.lighter(110));
        for (const QRect& leg : legs)
            p.fillRect(leg, color.darker(122));
        // The face is the 8 by 8 square at 8,8. Eyes where the game's own figure has them.
        const QColor eye = color.darker(240);
        p.fillRect(QRect(9, 12, 2, 1), eye);
        p.fillRect(QRect(13, 12, 2, 1), eye);
    }
    return out.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
}

}  // namespace SkinKit
