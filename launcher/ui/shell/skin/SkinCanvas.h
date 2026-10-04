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

#pragma once

#include "SkinDocument.h"

#include <QColor>
#include <QPointer>
#include <QQuickItem>

// The flat view of a skin being edited: the document's texture stretched over
// the item with hard pixels, redrawn the moment the document changes. It can
// rule a line between texels once they are large enough to aim at.
class SkinCanvas : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(SkinDocument* document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(bool grid READ grid WRITE setGrid NOTIFY gridChanged)
    Q_PROPERTY(QColor gridColor READ gridColor WRITE setGridColor NOTIFY gridChanged)

   public:
    explicit SkinCanvas(QQuickItem* parent = nullptr);

    SkinDocument* document() const { return m_document; }
    void setDocument(SkinDocument* document);
    bool grid() const { return m_grid; }
    void setGrid(bool grid);
    QColor gridColor() const { return m_gridColor; }
    void setGridColor(const QColor& color);

   signals:
    void documentChanged();
    void gridChanged();

   protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;

   private:
    void refresh();

    QPointer<SkinDocument> m_document;
    bool m_stale = true;
    bool m_grid = false;
    QColor m_gridColor = QColor(255, 255, 255, 40);
};
