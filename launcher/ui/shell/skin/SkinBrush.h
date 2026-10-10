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
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <QVariantMap>

// The hand that paints. The model and the flat sheet both report the texel
// under the pointer to one of these, and it decides what that means for the
// tool in use. All of it happens here rather than in script, so a stroke costs
// the same on its thousandth pointer move as on its first.
class SkinBrush : public QObject {
    Q_OBJECT
    Q_PROPERTY(SkinDocument* document READ document WRITE setDocument NOTIFY documentChanged)
    // pencil, eraser, fill, pick, line, box, shade, lighten, noise
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged)
    Q_PROPERTY(int size READ size WRITE setSize NOTIFY toolChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    // Where a press on the model lands: false for the body, true for the outer layer.
    Q_PROPERTY(bool onOverlay READ onOverlay WRITE setOnOverlay NOTIFY toolChanged)
    Q_PROPERTY(bool stroking READ stroking NOTIFY strokingChanged)
    Q_PROPERTY(bool hovering READ hovering NOTIFY hoverChanged)
    Q_PROPERTY(QString hoverText READ hoverText NOTIFY hoverChanged)
    Q_PROPERTY(QRectF cursorRect READ cursorRect NOTIFY cursorChanged)
    Q_PROPERTY(QRectF mirrorRect READ mirrorRect NOTIFY cursorChanged)
    Q_PROPERTY(QRectF regionRect READ regionRect NOTIFY cursorChanged)

   public:
    // A press on the flat sheet belongs to no face of the model.
    static constexpr int Sheet = -1;

    explicit SkinBrush(QObject* parent = nullptr);

    SkinDocument* document() const { return m_document; }
    void setDocument(SkinDocument* document);
    QString tool() const { return m_toolName; }
    void setTool(const QString& tool);
    int size() const { return m_size; }
    void setSize(int size);
    QColor color() const { return m_color; }
    void setColor(const QColor& color);
    bool onOverlay() const { return m_onOverlay; }
    void setOnOverlay(bool on);
    bool stroking() const { return m_stroking; }
    bool hovering() const { return m_hover.x() >= 0; }
    QString hoverText() const;
    QRectF cursorRect() const { return m_cursor; }
    QRectF mirrorRect() const { return m_mirror; }
    QRectF regionRect() const { return m_region; }
    bool picks() const { return m_tool == Pick; }

    // The pointer went down on, moved over, or let go of a texel. `face` tells the faces of the
    // model apart: a stroke only draws a joined line while it stays on one.
    Q_INVOKABLE void press(int x, int y, int face = Sheet, bool pickOnly = false);
    Q_INVOKABLE void drag(int x, int y, int face = Sheet);
    Q_INVOKABLE void release();
    // The texel under a pointer that is not down, or -1, -1 for none.
    Q_INVOKABLE void hover(int x, int y);
    // What painting has cost on the GUI thread since the last reset: every press and drag is timed
    // from the pointer event to the moment both views have been told. { steps, worstMs, averageMs }.
    Q_INVOKABLE QVariantMap cost() const;
    Q_INVOKABLE void resetCost();

   signals:
    void documentChanged();
    void toolChanged();
    void colorChanged();
    void strokingChanged();
    void hoverChanged();
    void cursorChanged();
    // A color was taken from the skin.
    void picked(const QColor& color);
    // Paint went down in this color.
    void inked(const QColor& color);
    // A stroke, a fill or a shape is finished.
    void finished();

   private:
    enum Tool { Pencil, Eraser, Fill, Pick, Line, Box, Shade, Lighten, Noise };

    bool touches() const { return m_tool == Shade || m_tool == Lighten || m_tool == Noise; }
    bool shapes() const { return m_tool == Line || m_tool == Box; }
    QColor ink() const { return m_tool == Eraser ? QColor(0, 0, 0, 0) : m_color; }
    void refreshCursor();
    void timed(qint64 ns);

    QPointer<SkinDocument> m_document;
    QString m_toolName = QStringLiteral("pencil");
    Tool m_tool = Pencil;
    int m_size = 1;
    QColor m_color = QColor(Qt::white);
    bool m_onOverlay = false;
    bool m_stroking = false;
    QPoint m_hover = QPoint(-1, -1);
    QPoint m_last;
    QPoint m_anchor;
    int m_lastFace = Sheet;
    QRectF m_cursor;
    QRectF m_mirror;
    QRectF m_region;
    int m_steps = 0;
    qint64 m_worstNs = 0;
    qint64 m_totalNs = 0;
};