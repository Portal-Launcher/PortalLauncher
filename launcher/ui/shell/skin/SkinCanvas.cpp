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

#include "SkinCanvas.h"

#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGSimpleTextureNode>

#include <algorithm>
#include <cmath>

namespace {

// The texture first, the ruled lines over it.
class CanvasNode : public QSGNode {
   public:
    CanvasNode()
    {
        texture.setOwnsTexture(true);
        texture.setFiltering(QSGTexture::Nearest);
        appendChildNode(&texture);

        lines.setGeometry(&geometry);
        lines.setMaterial(&material);
        geometry.setDrawingMode(QSGGeometry::DrawLines);
        geometry.setLineWidth(1);
    }

    QSGSimpleTextureNode texture;
    QSGGeometryNode lines;
    QSGGeometry geometry{ QSGGeometry::defaultAttributes_Point2D(), 0 };
    QSGFlatColorMaterial material;
    bool ruled = false;
};

}  // namespace

SkinCanvas::SkinCanvas(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
}

void SkinCanvas::setDocument(SkinDocument* document)
{
    if (m_document == document)
        return;
    if (m_document)
        disconnect(m_document, nullptr, this, nullptr);
    m_document = document;
    if (m_document)
        connect(m_document, &SkinDocument::changed, this, &SkinCanvas::refresh);
    emit documentChanged();
    refresh();
}

void SkinCanvas::setGrid(bool grid)
{
    if (m_grid == grid)
        return;
    m_grid = grid;
    emit gridChanged();
    update();
}

void SkinCanvas::setGridColor(const QColor& color)
{
    if (m_gridColor == color)
        return;
    m_gridColor = color;
    emit gridChanged();
    update();
}

void SkinCanvas::refresh()
{
    m_stale = true;
    update();
}

QSGNode* SkinCanvas::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    auto* node = static_cast<CanvasNode*>(old);
    if (!m_document || width() <= 0 || height() <= 0) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = new CanvasNode;
        m_stale = true;
    }
    if (m_stale) {
        // 64x64 texels: making a fresh texture per edit costs nothing worth saving.
        node->texture.setTexture(window()->createTextureFromImage(m_document->image(), QQuickWindow::TextureHasAlphaChannel));
        node->texture.setFiltering(QSGTexture::Nearest);
        m_stale = false;
    }
    node->texture.setRect(boundingRect());

    if (m_grid != node->ruled) {
        if (m_grid)
            node->appendChildNode(&node->lines);
        else
            node->removeChildNode(&node->lines);
        node->ruled = m_grid;
    }
    if (m_grid) {
        const int columns = m_document->width();
        const int rows = m_document->height();
        node->geometry.allocate((columns + rows + 2) * 2);
        QSGGeometry::Point2D* v = node->geometry.vertexDataAsPoint2D();
        const float w = float(width());
        const float h = float(height());
        // Half a pixel in, so every line covers exactly one row or column of the screen.
        for (int i = 0; i <= columns; i++) {
            const float x = std::min(std::round(w * float(i) / float(columns)) + 0.5f, w - 0.5f);
            *v++ = { x, 0 };
            *v++ = { x, h };
        }
        for (int i = 0; i <= rows; i++) {
            const float y = std::min(std::round(h * float(i) / float(rows)) + 0.5f, h - 0.5f);
            *v++ = { 0, y };
            *v++ = { w, y };
        }
        node->material.setColor(m_gridColor);
        node->lines.markDirty(QSGNode::DirtyGeometry | QSGNode::DirtyMaterial);
    }
    return node;
}
