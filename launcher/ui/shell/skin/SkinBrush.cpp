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

#include "SkinBrush.h"

#include "SkinGeometry.h"

#include <QElapsedTimer>

#include <algorithm>

SkinBrush::SkinBrush(QObject* parent) : QObject(parent) {}

void SkinBrush::setDocument(SkinDocument* document)
{
    if (m_document == document)
        return;
    if (m_document)
        disconnect(m_document, nullptr, this, nullptr);
    m_document = document;
    if (m_document) {
        connect(m_document, &SkinDocument::mirrorChanged, this, &SkinBrush::refreshCursor);
        connect(m_document, &SkinDocument::slimChanged, this, &SkinBrush::refreshCursor);
    }
    emit documentChanged();
    refreshCursor();
}

void SkinBrush::setTool(const QString& tool)
{
    static const struct {
        const char* name;
        Tool tool;
    } known[] = {
        { "pencil", Pencil }, { "eraser", Eraser }, { "fill", Fill },       { "pick", Pick },   { "line", Line },
        { "box", Box },       { "shade", Shade },   { "lighten", Lighten }, { "noise", Noise },
    };
    if (m_toolName == tool)
        return;
    for (const auto& entry : known) {
        if (tool == QLatin1String(entry.name)) {
            m_tool = entry.tool;
            m_toolName = tool;
            emit toolChanged();
            refreshCursor();
            return;
        }
    }
}

void SkinBrush::setSize(int size)
{
    size = std::clamp(size, 1, 8);
    if (m_size == size)
        return;
    m_size = size;
    emit toolChanged();
    refreshCursor();
}

void SkinBrush::setColor(const QColor& color)
{
    if (m_color == color)
        return;
    m_color = color;
    emit colorChanged();
}

void SkinBrush::setOnOverlay(bool on)
{
    if (m_onOverlay == on)
        return;
    m_onOverlay = on;
    emit toolChanged();
}

QString SkinBrush::hoverText() const
{
    if (m_hover.x() < 0)
        return {};
    const SkinKit::Region region = SkinKit::regionAt(m_hover, m_document && m_document->slim());
    const QString at = QStringLiteral("%1, %2").arg(m_hover.x()).arg(m_hover.y());
    if (region.box < 0)
        return tr("unused") + QStringLiteral("  /  ") + at;
    const SkinKit::Box& box = SkinKit::boxes()[region.box];
    return SkinKit::partName(box.part) + QStringLiteral("  /  ") + SkinKit::faceName(region.face) + QStringLiteral("  /  ") +
           (box.overlay ? tr("overlay") : tr("base")) + QStringLiteral("  /  ") + at;
}

void SkinBrush::hover(int x, int y)
{
    const QPoint next = x >= 0 && y >= 0 && x < 64 && y < 64 ? QPoint(x, y) : QPoint(-1, -1);
    if (next == m_hover)
        return;
    m_hover = next;
    emit hoverChanged();
    refreshCursor();
}

// What the brush would touch at the hovered texel, its twin when mirroring, and the face it is on.
void SkinBrush::refreshCursor()
{
    QRectF cursor;
    QRectF mirror;
    QRectF region;
    if (m_document && m_hover.x() >= 0) {
        const bool sized = m_tool == Pencil || m_tool == Eraser || m_tool == Line || touches();
        const QRect brush = m_document->brushRect(m_hover.x(), m_hover.y(), sized ? m_size : 1);
        cursor = brush;
        if (m_document->mirror() && m_tool != Pick) {
            const QPoint a = m_document->mirrorOf(brush.left(), brush.top());
            const QPoint b = m_document->mirrorOf(brush.right(), brush.bottom());
            const QRect twin(QPoint(std::min(a.x(), b.x()), std::min(a.y(), b.y())), QPoint(std::max(a.x(), b.x()), std::max(a.y(), b.y())));
            if (twin.topLeft() != brush.topLeft())
                mirror = twin;
        }
        const SkinKit::Region face = SkinKit::regionAt(m_hover, m_document->slim());
        if (face.box >= 0)
            region = face.rect;
    }
    if (cursor == m_cursor && mirror == m_mirror && region == m_region)
        return;
    m_cursor = cursor;
    m_mirror = mirror;
    m_region = region;
    emit cursorChanged();
}

QVariantMap SkinBrush::cost() const
{
    return { { QStringLiteral("steps"), m_steps },
             { QStringLiteral("worstMs"), double(m_worstNs) / 1e6 },
             { QStringLiteral("averageMs"), m_steps > 0 ? double(m_totalNs) / 1e6 / m_steps : 0.0 } };
}

void SkinBrush::resetCost()
{
    m_steps = 0;
    m_worstNs = m_totalNs = 0;
}

void SkinBrush::timed(qint64 ns)
{
    m_steps++;
    m_totalNs += ns;
    m_worstNs = std::max(m_worstNs, ns);
}

void SkinBrush::press(int x, int y, int face, bool pickOnly)
{
    if (!m_document || x < 0 || y < 0 || x >= 64 || y >= 64)
        return;
    QElapsedTimer clock;
    clock.start();
    const auto done = qScopeGuard([this, &clock] { timed(clock.nsecsElapsed()); });
    if (m_tool == Pick || pickOnly) {
        const QColor there = m_document->pixel(x, y);
        if (there.alpha() > 0)
            emit picked(there);
        return;
    }
    if (m_tool != Eraser && !touches())
        emit inked(m_color);
    if (m_tool == Fill) {
        m_document->fill(x, y, ink());
        emit finished();
        return;
    }
    m_document->beginStroke();
    m_stroking = true;
    emit strokingChanged();
    if (touches())
        m_document->adjust(x, y, m_toolName, m_size);
    else
        m_document->paint(x, y, ink(), m_tool == Box ? 1 : m_size);
    m_last = m_anchor = QPoint(x, y);
    m_lastFace = face;
}

void SkinBrush::drag(int x, int y, int face)
{
    if (!m_stroking || !m_document || x < 0 || y < 0 || x >= 64 || y >= 64 || QPoint(x, y) == m_last)
        return;
    QElapsedTimer clock;
    clock.start();
    const auto done = qScopeGuard([this, &clock] { timed(clock.nsecsElapsed()); });
    if (shapes()) {
        // Drawn again from where the stroke began on every move, so it follows the pointer like a rubber band.
        if (face != m_lastFace)
            return;
        m_document->rewindStroke();
        if (m_tool == Line)
            m_document->line(m_anchor.x(), m_anchor.y(), x, y, ink(), m_size);
        else
            m_document->rectangle(m_anchor.x(), m_anchor.y(), x, y, ink());
        m_last = QPoint(x, y);
        return;
    }
    if (touches()) {
        if (face == m_lastFace)
            m_document->adjustLine(m_last.x(), m_last.y(), x, y, m_toolName, m_size);
        else
            m_document->adjust(x, y, m_toolName, m_size);
    } else if (face == m_lastFace) {
        m_document->line(m_last.x(), m_last.y(), x, y, ink(), m_size);
    } else {
        m_document->paint(x, y, ink(), m_size);
    }
    m_last = QPoint(x, y);
    m_lastFace = face;
}

void SkinBrush::release()
{
    if (!m_stroking)
        return;
    m_stroking = false;
    if (m_document)
        m_document->endStroke();
    emit strokingChanged();
    emit finished();
}