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

#include "SkinDocument.h"

#include "KeptFile.h"
#include "SkinGeometry.h"
#include "SkinImage.h"

#include <QBuffer>
#include <QDir>
#include <QHash>

#include <algorithm>
#include <cstdlib>

namespace {

// 16 KB a step: a long evening of painting fits in a few megabytes.
constexpr int HistoryLimit = 1000;

enum { Shade, Lighten, Noise };

int adjustment(const QString& how)
{
    return how == QLatin1String("lighten") ? Lighten : how == QLatin1String("noise") ? Noise : Shade;
}

// The same texel gets the same grain every time, so noise does not crawl when a stroke is redone.
int grain(int x, int y)
{
    uint h = uint(x) * 374761393u + uint(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return int((h ^ (h >> 16)) % 21u) - 10;
}

QRgb nudged(QRgb pixel, int how, int x, int y)
{
    if (qAlpha(pixel) == 0)
        return pixel;
    QColor color = QColor::fromRgba(pixel);
    float h;
    float s;
    float l;
    float a;
    color.getHslF(&h, &s, &l, &a);
    const float step = how == Shade ? -0.07f : how == Lighten ? 0.07f : float(grain(x, y)) * 0.006f;
    color.setHslF(h, s, std::clamp(l + step, 0.0f, 1.0f), a);
    return color.rgba();
}

const QRect baseAreas[] = { { 0, 0, 32, 16 }, { 0, 16, 56, 16 }, { 16, 48, 32, 16 } };
const QRect overlayAreas[] = { { 32, 0, 32, 16 }, { 0, 32, 56, 16 }, { 0, 48, 16, 16 }, { 48, 48, 16, 16 } };

QVariantMap describe(const SkinKit::Region& region)
{
    if (region.box < 0)
        return {};
    const SkinKit::Box& box = SkinKit::boxes()[region.box];
    return {
        { QStringLiteral("part"), SkinKit::partKey(box.part) },
        { QStringLiteral("name"), SkinKit::partName(box.part) },
        { QStringLiteral("face"), SkinKit::faceName(region.face) },
        { QStringLiteral("front"), region.face == SkinKit::Front },
        { QStringLiteral("overlay"), box.overlay },
        { QStringLiteral("x"), region.rect.x() },
        { QStringLiteral("y"), region.rect.y() },
        { QStringLiteral("width"), region.rect.width() },
        { QStringLiteral("height"), region.rect.height() },
    };
}

// Copies one arm between the two layouts. Faces that span the arm's width
// lose or gain their second column in from the body, which keeps the shading
// on both edges of the arm intact.
void reflowArm(QImage& image, int u, int v, bool rightArm, bool toSlim)
{
    const int from = toSlim ? 4 : 3;
    const int to = toSlim ? 3 : 4;
    const QImage old = image.copy(u, v, 16, 16);
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++)
            image.setPixel(u + x, v + y, 0);
    }

    // Columns are counted from the outside of the arm inward.
    auto sourceColumn = [toSlim](int column) {
        static const int narrow[3] = { 0, 1, 3 };
        static const int widen[4] = { 0, 1, 1, 2 };
        return toSlim ? narrow[column] : widen[column];
    };
    auto copyWide = [&](int srcX, int dstX, int y, int rows, bool outerFirst) {
        for (int column = 0; column < to; column++) {
            const int outer = outerFirst ? column : to - 1 - column;
            const int source = sourceColumn(outer);
            const int sx = outerFirst ? source : from - 1 - source;
            for (int row = 0; row < rows; row++)
                image.setPixel(u + dstX + column, v + y + row, old.pixel(srcX + sx, y + row));
        }
    };
    auto copySide = [&](int srcX, int dstX) {
        for (int row = 0; row < 12; row++) {
            for (int column = 0; column < 4; column++)
                image.setPixel(u + dstX + column, v + 4 + row, old.pixel(srcX + column, 4 + row));
        }
    };

    // Texture columns run outside-in on the front of the right arm and on the back of the left one.
    copyWide(4, 4, 0, 4, rightArm);                 // top
    copyWide(4 + from, 4 + to, 0, 4, rightArm);     // bottom
    copySide(0, 0);                                 // outer or inner side
    copyWide(4, 4, 4, 12, rightArm);                // front
    copySide(4 + from, 4 + to);                     // the other side
    copyWide(8 + from, 8 + to, 4, 12, !rightArm);   // back
}

}  // namespace

SkinDocument::SkinDocument(QObject* parent) : QObject(parent)
{
    m_image = QImage(64, 64, QImage::Format_ARGB32);
    m_image.fill(Qt::transparent);
    m_saved = state();
}

void SkinDocument::setSlim(bool slim)
{
    if (m_slim == slim)
        return;
    m_slim = slim;
    emit slimChanged();
    touched();
}

void SkinDocument::setMirror(bool mirror)
{
    if (m_mirror == mirror)
        return;
    m_mirror = mirror;
    emit mirrorChanged();
}

QVariantMap SkinDocument::inspect(const QUrl& file) const
{
    const SkinKit::Verdict verdict = SkinKit::inspect(SkinKit::localPath(file));
    return {
        { QStringLiteral("ok"), verdict.ok },
        { QStringLiteral("code"), verdict.code },
        { QStringLiteral("message"), verdict.message },
        { QStringLiteral("width"), verdict.size.width() },
        { QStringLiteral("height"), verdict.size.height() },
        { QStringLiteral("legacy"), verdict.legacy },
    };
}

bool SkinDocument::load(const QUrl& file)
{
    SkinKit::Verdict verdict;
    const QImage image = SkinKit::read(SkinKit::localPath(file), &verdict);
    if (image.isNull()) {
        setError(verdict.message.isEmpty() ? tr("That file could not be read.") : verdict.message);
        return false;
    }
    setError({});
    m_image = image;
    m_undo.clear();
    m_redo.clear();
    m_strokeDepth = 0;
    m_saved = state();
    emit historyChanged();
    touched();
    return true;
}

bool SkinDocument::replace(const QUrl& file)
{
    SkinKit::Verdict verdict;
    const QImage image = SkinKit::read(SkinKit::localPath(file), &verdict);
    if (image.isNull()) {
        setError(verdict.message.isEmpty() ? tr("That file could not be read.") : verdict.message);
        return false;
    }
    setError({});
    become(image, m_slim);
    return true;
}

void SkinDocument::become(const QImage& image, bool slim)
{
    beginStroke();
    m_image = image;
    m_strokeDirty = true;
    if (m_slim != slim) {
        m_slim = slim;
        emit slimChanged();
    }
    touched();
    endStroke();
}

void SkinDocument::revert()
{
    const State saved = m_saved;
    become(saved.image, saved.slim);
}

bool SkinDocument::save(const QUrl& file)
{
    if (!saveCopy(file))
        return false;
    markSaved();
    return true;
}

void SkinDocument::reset()
{
    m_image.fill(Qt::transparent);
    m_undo.clear();
    m_redo.clear();
    m_strokeDepth = 0;
    m_saved = state();
    emit historyChanged();
    touched();
}

void SkinDocument::beginStroke()
{
    if (m_strokeDepth++ == 0) {
        m_before = state();
        m_strokeDirty = false;
        m_strokeTouched.reset();
    }
}

void SkinDocument::endStroke()
{
    if (m_strokeDepth == 0 || --m_strokeDepth > 0)
        return;
    if (!m_strokeDirty || m_before == state())
        return;
    m_undo.append(m_before);
    if (m_undo.size() > HistoryLimit)
        m_undo.removeFirst();
    m_redo.clear();
    m_before = {};
    emit historyChanged();
}

void SkinDocument::setPixel(int x, int y, const QColor& color)
{
    paint(x, y, color, 1);
}

void SkinDocument::paint(int x, int y, const QColor& color, int size)
{
    if (!m_image.rect().contains(x, y))
        return;
    beginStroke();
    daub(x, y, color.rgba(), size);
    touched();
    endStroke();
}

void SkinDocument::line(int x0, int y0, int x1, int y1, const QColor& color, int size)
{
    if (!m_image.rect().contains(x0, y0) || !m_image.rect().contains(x1, y1))
        return;
    beginStroke();
    const QRgb rgba = color.rgba();
    const int dx = std::abs(x1 - x0);
    const int dy = -std::abs(y1 - y0);
    const int sx = x0 < x1 ? 1 : -1;
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        daub(x0, y0, rgba, size);
        if (x0 == x1 && y0 == y1)
            break;
        const int twice = 2 * err;
        if (twice >= dy) {
            err += dy;
            x0 += sx;
        }
        if (twice <= dx) {
            err += dx;
            y0 += sy;
        }
    }
    touched();
    endStroke();
}

void SkinDocument::fill(int x, int y, const QColor& color)
{
    if (!m_image.rect().contains(x, y))
        return;
    beginStroke();
    flood(x, y, color.rgba());
    if (m_mirror) {
        const QPoint other = SkinKit::mirrored({ x, y }, m_slim);
        if (other != QPoint(x, y))
            flood(other.x(), other.y(), color.rgba());
    }
    m_strokeDirty = true;
    touched();
    endStroke();
}

void SkinDocument::rectangle(int x0, int y0, int x1, int y1, const QColor& color)
{
    if (!m_image.rect().contains(x0, y0) || !m_image.rect().contains(x1, y1))
        return;
    beginStroke();
    line(x0, y0, x1, y0, color, 1);
    line(x1, y0, x1, y1, color, 1);
    line(x1, y1, x0, y1, color, 1);
    line(x0, y1, x0, y0, color, 1);
    endStroke();
}

void SkinDocument::adjust(int x, int y, const QString& how, int size)
{
    if (!m_image.rect().contains(x, y))
        return;
    beginStroke();
    nudge(x, y, adjustment(how), size);
    touched();
    endStroke();
}

void SkinDocument::adjustLine(int x0, int y0, int x1, int y1, const QString& how, int size)
{
    if (!m_image.rect().contains(x0, y0) || !m_image.rect().contains(x1, y1))
        return;
    beginStroke();
    const int mode = adjustment(how);
    const int dx = std::abs(x1 - x0);
    const int dy = -std::abs(y1 - y0);
    const int sx = x0 < x1 ? 1 : -1;
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        nudge(x0, y0, mode, size);
        if (x0 == x1 && y0 == y1)
            break;
        const int twice = 2 * err;
        if (twice >= dy) {
            err += dy;
            x0 += sx;
        }
        if (twice <= dx) {
            err += dx;
            y0 += sy;
        }
    }
    touched();
    endStroke();
}

void SkinDocument::rewindStroke()
{
    if (m_strokeDepth == 0)
        return;
    m_image = m_before.image;
    m_strokeTouched.reset();
    touched();
}

bool SkinDocument::saveCopy(const QUrl& file)
{
    const QString path = SkinKit::localPath(file);
    QBuffer png;
    png.open(QIODevice::WriteOnly);
    // A file that is there already keeps the old picture until the new one is written in full.
    if (!m_image.save(&png, "PNG") || !KeptFile::save(path, png.data()).isEmpty()) {
        setError(tr("The skin could not be saved to %1.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    setError({});
    return true;
}

void SkinDocument::markSaved()
{
    m_saved = state();
    touched();
}

QColor SkinDocument::pixel(int x, int y) const
{
    if (!m_image.rect().contains(x, y))
        return QColor(Qt::transparent);
    return QColor::fromRgba(m_image.pixel(x, y));
}

void SkinDocument::clearLayer(bool overlay)
{
    beginStroke();
    auto wipe = [this](const QRect& area) {
        for (int y = area.top(); y <= area.bottom(); y++) {
            for (int x = area.left(); x <= area.right(); x++)
                m_image.setPixel(x, y, 0);
        }
    };
    if (overlay) {
        for (const QRect& area : overlayAreas)
            wipe(area);
    } else {
        for (const QRect& area : baseAreas)
            wipe(area);
    }
    m_strokeDirty = true;
    touched();
    endStroke();
}

void SkinDocument::convertArms(bool slim)
{
    if (m_slim == slim)
        return;
    beginStroke();
    reflowArm(m_image, 40, 16, true, slim);
    reflowArm(m_image, 40, 32, true, slim);
    reflowArm(m_image, 32, 48, false, slim);
    reflowArm(m_image, 48, 48, false, slim);
    m_slim = slim;
    m_strokeDirty = true;
    emit slimChanged();
    touched();
    endStroke();
}

void SkinDocument::undo()
{
    if (m_undo.isEmpty() || m_strokeDepth > 0)
        return;
    m_redo.append(state());
    apply(m_undo.takeLast());
}

void SkinDocument::redo()
{
    if (m_redo.isEmpty() || m_strokeDepth > 0)
        return;
    m_undo.append(state());
    apply(m_redo.takeLast());
}

QRect SkinDocument::brushRect(int x, int y, int size) const
{
    size = std::clamp(size, 1, 8);
    const int lead = (size - 1) / 2;
    const QRect brush(x - lead, y - lead, size, size);
    const SkinKit::Region region = SkinKit::regionAt({ x, y }, m_slim);
    return brush.intersected(region.box >= 0 ? region.rect : m_image.rect());
}

QPoint SkinDocument::mirrorOf(int x, int y) const
{
    return SkinKit::mirrored({ x, y }, m_slim);
}

QVariantMap SkinDocument::regionAt(int x, int y) const
{
    return describe(SkinKit::regionAt({ x, y }, m_slim));
}

QVariantList SkinDocument::regions() const
{
    QVariantList out;
    const auto& table = SkinKit::boxes();
    for (int i = 0; i < int(table.size()); i++) {
        const SkinKit::Box& box = table[i];
        if (box.sheet != SkinKit::SkinSheet || !box.usedWith(m_slim))
            continue;
        for (int f = 0; f < SkinKit::FaceCount; f++) {
            const auto face = static_cast<SkinKit::Face>(f);
            out.append(describe({ i, face, box.faceRect(face) }));
        }
    }
    return out;
}

QVariantList SkinDocument::palette(int limit) const
{
    QHash<QRgb, int> counts;
    for (int y = 0; y < m_image.height(); y++) {
        const QRgb* row = reinterpret_cast<const QRgb*>(m_image.constScanLine(y));
        for (int x = 0; x < m_image.width(); x++) {
            if (qAlpha(row[x]) == 255)
                counts[row[x]]++;
        }
    }
    QList<QRgb> colors = counts.keys();
    std::sort(colors.begin(), colors.end(), [&counts](QRgb a, QRgb b) {
        const int ca = counts.value(a);
        const int cb = counts.value(b);
        return ca != cb ? ca > cb : a < b;
    });

    // Hand-shaded skins hold dozens of near-identical tones. Keep one of each.
    QVariantList out;
    QList<QRgb> kept;
    for (QRgb color : std::as_const(colors)) {
        const bool close = std::any_of(kept.cbegin(), kept.cend(), [color](QRgb other) {
            return std::abs(qRed(color) - qRed(other)) + std::abs(qGreen(color) - qGreen(other)) + std::abs(qBlue(color) - qBlue(other)) < 40;
        });
        if (close)
            continue;
        kept.append(color);
        out.append(QColor::fromRgba(color));
        if (out.size() >= limit)
            break;
    }
    return out;
}

void SkinDocument::apply(const State& state)
{
    m_image = state.image;
    if (m_slim != state.slim) {
        m_slim = state.slim;
        emit slimChanged();
    }
    emit historyChanged();
    touched();
}

void SkinDocument::touched()
{
    m_revision++;
    const bool modified = !(m_saved == state());
    if (modified != m_modified) {
        m_modified = modified;
        emit modifiedChanged();
    }
    emit changed();
}

void SkinDocument::daub(int x, int y, QRgb color, int size)
{
    const QRect bounds = brushRect(x, y, size);
    for (int py = bounds.top(); py <= bounds.bottom(); py++) {
        for (int px = bounds.left(); px <= bounds.right(); px++) {
            m_image.setPixel(px, py, color);
            if (m_mirror)
                m_image.setPixel(SkinKit::mirrored({ px, py }, m_slim), color);
        }
    }
    m_strokeDirty = true;
}

void SkinDocument::nudge(int x, int y, int how, int size)
{
    const QRect bounds = brushRect(x, y, size);
    auto once = [this, how](const QPoint& p) {
        const size_t at = size_t(p.y() * 64 + p.x());
        if (!m_image.rect().contains(p) || m_strokeTouched.test(at))
            return;
        m_strokeTouched.set(at);
        const QRgb was = m_image.pixel(p);
        const QRgb now = nudged(was, how, p.x(), p.y());
        if (now != was) {
            m_image.setPixel(p, now);
            m_strokeDirty = true;
        }
    };
    for (int py = bounds.top(); py <= bounds.bottom(); py++) {
        for (int px = bounds.left(); px <= bounds.right(); px++) {
            once({ px, py });
            if (m_mirror)
                once(SkinKit::mirrored({ px, py }, m_slim));
        }
    }
}

void SkinDocument::flood(int x, int y, QRgb color)
{
    const SkinKit::Region region = SkinKit::regionAt({ x, y }, m_slim);
    const QRect bounds = region.box >= 0 ? region.rect : m_image.rect();
    const QRgb target = m_image.pixel(x, y);
    if (target == color)
        return;

    QList<QPoint> open{ { x, y } };
    while (!open.isEmpty()) {
        const QPoint p = open.takeLast();
        if (!bounds.contains(p) || m_image.pixel(p) != target)
            continue;
        m_image.setPixel(p, color);
        open.append({ p.x() + 1, p.y() });
        open.append({ p.x() - 1, p.y() });
        open.append({ p.x(), p.y() + 1 });
        open.append({ p.x(), p.y() - 1 });
    }
}

void SkinDocument::setError(const QString& error)
{
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}
