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

#include <QColor>
#include <QImage>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QRect>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <bitset>

// A skin being edited: a 64x64 image, the arm style it is laid out for, and
// the history of what was done to it. Views show it straight from memory.
class SkinDocument : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool slim READ slim WRITE setSlim NOTIFY slimChanged)
    Q_PROPERTY(bool mirror READ mirror WRITE setMirror NOTIFY mirrorChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(int width READ width CONSTANT)
    Q_PROPERTY(int height READ height CONSTANT)

   public:
    explicit SkinDocument(QObject* parent = nullptr);

    QImage image() const { return m_image; }
    bool slim() const { return m_slim; }
    void setSlim(bool slim);
    bool mirror() const { return m_mirror; }
    void setMirror(bool mirror);
    bool modified() const { return m_modified; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    int revision() const { return m_revision; }
    QString error() const { return m_error; }
    int width() const { return 64; }
    int height() const { return 64; }

    // Says whether a file is a usable skin without loading it: { ok, code, message, width, height, legacy }.
    Q_INVOKABLE QVariantMap inspect(const QUrl& file) const;

    // Starts over from a file. The history is dropped.
    Q_INVOKABLE bool load(const QUrl& file);
    // Swaps the whole texture as one undoable edit.
    Q_INVOKABLE bool replace(const QUrl& file);
    // The same with a 64x64 picture that is at hand, arm style included.
    void become(const QImage& image, bool slim);
    // Back to how it was saved last, as one undoable edit.
    Q_INVOKABLE void revert();
    Q_INVOKABLE bool save(const QUrl& file);
    Q_INVOKABLE void reset();

    // Everything between begin and end is one step in the history.
    Q_INVOKABLE void beginStroke();
    Q_INVOKABLE void endStroke();

    Q_INVOKABLE void setPixel(int x, int y, const QColor& color);
    Q_INVOKABLE void paint(int x, int y, const QColor& color, int size = 1);
    Q_INVOKABLE void line(int x0, int y0, int x1, int y1, const QColor& color, int size = 1);
    Q_INVOKABLE void fill(int x, int y, const QColor& color);
    // The outline of a box between two corners, one texel thick.
    Q_INVOKABLE void rectangle(int x0, int y0, int x1, int y1, const QColor& color);
    // Changes what is already there instead of replacing it: "shade" darkens, "lighten" lightens,
    // "noise" nudges each texel a little lighter or darker. A texel is touched once per stroke,
    // however often the brush passes over it.
    Q_INVOKABLE void adjust(int x, int y, const QString& how, int size = 1);
    Q_INVOKABLE void adjustLine(int x0, int y0, int x1, int y1, const QString& how, int size = 1);
    // Inside a stroke: puts the picture back to how the stroke found it. A line or a box being
    // dragged out is drawn again from scratch on every move.
    Q_INVOKABLE void rewindStroke();
    // Writes the picture somewhere else and leaves the document as it is.
    Q_INVOKABLE bool saveCopy(const QUrl& file);
    // Takes the picture as it is now as the saved one, once a copy of it is in place.
    void markSaved();
    Q_INVOKABLE QColor pixel(int x, int y) const;
    Q_INVOKABLE void clearLayer(bool overlay);
    // Moves the arm pixels between the 4 wide and 3 wide layouts and switches the arm style.
    Q_INVOKABLE void convertArms(bool slim);

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    // The texels a brush of this size covers, kept inside the face under its centre.
    Q_INVOKABLE QRect brushRect(int x, int y, int size) const;
    Q_INVOKABLE QPoint mirrorOf(int x, int y) const;
    // { part, name, face, overlay, x, y, width, height } for the texel, empty when it is unused.
    Q_INVOKABLE QVariantMap regionAt(int x, int y) const;
    // Every face of every part in the current arm style, same keys as regionAt.
    Q_INVOKABLE QVariantList regions() const;
    // The colors used most, most common first.
    Q_INVOKABLE QVariantList palette(int limit = 16) const;

   signals:
    void changed();
    void slimChanged();
    void mirrorChanged();
    void modifiedChanged();
    void historyChanged();
    void errorChanged();

   private:
    struct State {
        QImage image;
        bool slim = false;
        bool operator==(const State& other) const { return slim == other.slim && image == other.image; }
    };

    State state() const { return { m_image, m_slim }; }
    void apply(const State& state);
    void touched();
    void daub(int x, int y, QRgb color, int size);
    void flood(int x, int y, QRgb color);
    void nudge(int x, int y, int how, int size);
    void setError(const QString& error);

    QImage m_image;
    bool m_slim = false;
    bool m_mirror = false;
    bool m_modified = false;
    int m_revision = 0;
    QString m_error;

    State m_saved;
    State m_before;
    int m_strokeDepth = 0;
    bool m_strokeDirty = false;
    std::bitset<64 * 64> m_strokeTouched;
    QList<State> m_undo;
    QList<State> m_redo;
};
