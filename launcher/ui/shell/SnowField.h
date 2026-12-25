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
#include <QElapsedTimer>
#include <QImage>
#include <QPointF>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGGeometry>
#include <QTimer>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

// The snow in winter: what falls, what lies along the bottom of a page, and what the pointer does to it.
namespace Portal::Snow {

// The page's own pixels to one of the snow's, give or take what makes it whole pixels of the screen. Everything in Pile
// is counted in snow pixels.
constexpr int kPixel = 3;
// How high the snow can be pushed up, and how high the picture of it is.
constexpr int kMostHigh = 17;
constexpr int kRows = 24;
// In the air at most: what falls, and what the pointer has thrown up.
constexpr int kMostFlakes = 1200;
constexpr int kMostPowder = 900;

struct Flake {
    float x = 0, y = 0, vx = 0, vy = 0;
    float size = 1;    // how much snow it is
    float radius = 1;  // how large it looks, in the page's pixels
    float sway = 0, turn = 0, alpha = 1;
    float depth = 0;       // from far behind to close by: the colour goes by it
    bool crystal = false;  // drawn with its six arms
    bool loose = false;    // thrown up by the pointer
};

// The snow itself, without a window: a height for every column, and the flakes in the air.
class Pile {
   public:
    // Keeps what lies there when the size changes. New places get a first thin layer.
    void resize(float width, float height);
    // Moves everything on by so many seconds. `pointer` is where the pointer is, in snow pixels, when it is over the page.
    // Without `lies` it only falls, and what lies there stays as it is.
    void step(float dt, std::optional<QPointF> pointer, bool lies = true);
    // What falls while nobody looks.
    void away(float seconds);
    // The same, but it comes in over a moment, for a page that is seen the whole time.
    void later(float seconds) { m_due = std::clamp(m_due + seconds, 0.0F, 270.0F); }

    int columns() const { return int(m_top.size()); }
    float width() const { return m_width; }
    float height() const { return m_height; }
    float top(int column) const { return m_top[size_t(column)]; }
    float full(int column) const { return m_full[size_t(column)]; }
    const std::vector<float>& tops() const { return m_top; }
    const std::vector<Flake>& flakes() const { return m_flakes; }

   private:
    float random();
    float ground(float x) const;
    void drop(const Flake& flake);
    float often() const;
    void fall(float dt);
    void add(float y);
    void sweep(float dt, QPointF to);
    void settle(float dt);

    float m_width = 0, m_height = 0, m_time = 0, m_owed = 0, m_dust = 0, m_due = 0;
    int m_powder = 0;
    uint32_t m_seed = 0x2f6e2b1;
    std::vector<float> m_top, m_full;
    std::vector<Flake> m_flakes;
    std::optional<QPointF> m_last;
};

// The picture of what lies there, in the pixels of the screen: a drift with the light on it, and one behind it in the
// shade. Only the columns that changed are drawn again.
class Drift {
   public:
    // `cell`: the screen's pixels to one of the snow's; `ratio`: to one of the page's. The bottom row is the last one.
    // False when it looks as it did.
    bool paint(const Pile& pile, int width, float cell, float ratio, bool dark);
    const QImage& picture() const { return m_picture; }

   private:
    void prepare(int width, int rows, float ratio);
    void column(int x, float height, float behind, float lit);

    QImage m_picture;
    std::vector<int> m_drawn;              // of each column: its height, that of the drift behind it, and its light
    std::vector<float> m_bumps, m_clouds;  // what makes it powder and not plastic
    std::vector<float> m_near, m_wide, m_heights;
    float m_cell = 0, m_ratio = 0;
    bool m_dark = false;
};

}  // namespace Portal::Snow

// Draws it. One of these holds what lies on the page and lies before it; a second one with `of` set to the first draws
// what falls, behind everything on the page. All pages have the same snow: it is there still when somebody goes from one
// to another.
class SnowField : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(bool running READ running WRITE setRunning NOTIFY runningChanged)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY darkChanged)
    // Off: it only falls on this page.
    Q_PROPERTY(bool lies READ lies WRITE setLies NOTIFY liesChanged)
    Q_PROPERTY(SnowField* of READ of WRITE setOf NOTIFY ofChanged)

   public:
    explicit SnowField(QQuickItem* parent = nullptr);
    ~SnowField() override;

    bool running() const { return m_running; }
    void setRunning(bool on);
    bool dark() const { return m_dark; }
    void setDark(bool on);
    bool lies() const { return m_lies; }
    void setLies(bool on);
    SnowField* of() const { return m_of; }
    void setOf(SnowField* field);

    // For scripted runs: how high the snow lies, how many flakes are in the air and what one step takes.
    Q_INVOKABLE QVariantMap probe() const;
    // For scripted runs: as if it had been snowing for so long.
    Q_INVOKABLE void pass(double seconds);

   signals:
    void runningChanged();
    void darkChanged();
    void liesChanged();
    void ofChanged();

   protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;
    void updatePolish() override;
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    bool mine() const;
    void fit();
    void draw();
    void wake();
    void rest();

    Portal::Snow::Drift m_drift;
    QTimer m_clock;
    QElapsedTimer m_since, m_drew, m_moved;
    QPointer<SnowField> m_of;
    QPointer<SnowField> m_behind;
    QPointer<QQuickWindow> m_window;
    std::optional<QPointF> m_pointer;
    float m_shown = 0;  // the flakes fade in and out as it starts and stops
    float m_cell = Portal::Snow::kPixel;
    double m_cost = 0;
    std::vector<QSGGeometry::ColoredPoint2D> m_points;
    bool m_running = false, m_dark = true, m_lies = true, m_stale = true, m_going = false, m_unseen = false;
};
