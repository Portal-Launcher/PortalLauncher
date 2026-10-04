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

#include <QBuffer>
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

QImage normalizeCape(QImage cape)
{
    if (cape.isNull() || cape.width() < 64 || cape.width() != cape.height() * 2)
        return {};
    return cape.convertToFormat(QImage::Format_ARGB32);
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

QImage readCape(const QString& path)
{
    return normalizeCape(QImage(path));
}

QImage decodeCape(const QByteArray& data)
{
    return normalizeCape(QImage::fromData(data));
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
    }
    return out.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
}

}  // namespace SkinKit
