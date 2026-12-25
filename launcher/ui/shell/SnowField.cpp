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

#include "SnowField.h"

#include <QDateTime>
#include <QEvent>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QScreen>
#include <QSGGeometryNode>
#include <QSGRendererInterface>
#include <QSGSimpleTextureNode>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <array>
#include <cmath>

namespace Portal::Snow {

namespace {

// A window that was held up goes on from there, and does not catch up in one leap.
constexpr float kLongestStep = 0.05F;
// How far the pointer's broom reaches.
constexpr float kBroom = 9;
// Of a full pile, what lies there when Portal has just started.
constexpr float kFirst = 0.34F;
// Seconds in which most of what is missing falls while nobody looks.
constexpr float kFill = 90;
// Flakes that come down in a second, for every column of the page, and how fast they do on average.
constexpr float kFalling = 0.045F;
constexpr float kPace = 14.5F;
// What fell while nobody looked comes in at so many seconds of it in one.
constexpr float kCatchUp = 150;

// The pale stone and the violet of Portal's pictures, from the lit edge to deep inside.
constexpr std::array<QRgb, 7> kDark = { 0xfffbf9ff, 0xffe6defa, 0xffcabcee, 0xffa797d9, 0xff8272bd, 0xff61529b, 0xff483b7a };
constexpr std::array<QRgb, 7> kLight = { 0xffffffff, 0xfff1ecfc, 0xffdfd5f4, 0xffcabdea, 0xffb5a5dd, 0xffa090cf, 0xff8d7cc1 };

constexpr std::array<int, 16> kBayer = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

float ordered(int x, int y)
{
    return (float(kBayer[size_t((x & 3) + (y & 3) * 4)]) + 0.5F) / 16.0F;
}

float hashed(int x, int y)
{
    uint32_t h = uint32_t(x) * 374761393U + uint32_t(y) * 668265263U;
    h = (h ^ (h >> 13)) * 1274126177U;
    return float(h ^ (h >> 16)) / 4294967296.0F;
}

float smooth(float from, float to, float v)
{
    const float t = std::clamp((v - from) / (to - from), 0.0F, 1.0F);
    return t * t * (3 - 2 * t);
}

QRgb shade(const std::array<QRgb, 7>& look, float v)
{
    return look[size_t(std::clamp(int(std::floor(v + 0.5F)), 0, int(look.size()) - 1))];
}

}  // namespace

float Pile::random()
{
    m_seed ^= m_seed << 13;
    m_seed ^= m_seed >> 17;
    m_seed ^= m_seed << 5;
    return float(m_seed >> 8) / 16777216.0F;
}

void Pile::resize(float width, float height)
{
    m_width = width;
    m_height = height;
    const size_t before = m_top.size();
    // A page that gets wider has as much snow in the new part as at its edge.
    float share = kFirst;
    if (before > 0) {
        float lies = 0, fits = 0;
        for (size_t i = before - std::min<size_t>(before, 12); i < before; i++) {
            lies += m_top[i];
            fits += m_full[i];
        }
        share = std::clamp(lies / std::max(fits, 0.1F), 0.0F, 1.0F);
    }
    const size_t columns = size_t(std::max(0.0F, std::ceil(width))) + 1;
    m_top.resize(columns);
    m_full.resize(columns);
    for (size_t i = 0; i < columns; i++) {
        // Where it drifts: long soft banks, a little higher towards the sides, and low enough for the words above them.
        const float x = float(i) / 100.0F;
        const float side = std::abs(float(i) / float(columns) - 0.5F) * 2;
        m_full[i] = 8 + 2.4F * std::sin(x * 2.1F + 0.8F) + 1.6F * std::sin(x * 4.7F + 2.2F) + 0.8F * std::sin(x * 11.3F) + smooth(0.55F, 1, side);
        if (i >= before)
            m_top[i] = m_full[i] * share;
    }
    m_last.reset();
    m_drawn.clear();
    // It is snowing already when the page opens: as many as would be on their way down by now.
    if (before == 0)
        for (int n = int(often() * height / kPace); n > 0; n--)
            add(random() * height);
}

// Flakes a second. On a very large page they stand a little further apart, and as evenly from top to bottom.
float Pile::often() const
{
    return std::min(m_width * kFalling, float(kMostFlakes) * 0.9F * kPace / std::max(1.0F, m_height));
}

float Pile::ground(float x) const
{
    return m_height - m_top[size_t(std::clamp(int(std::lround(x)), 0, columns() - 1))];
}

// It comes down on a few columns, and less of it stays the fuller the place is.
void Pile::drop(const Flake& flake)
{
    const int wide = flake.loose ? 2 : 3;
    const float amount = flake.size * (flake.loose ? 0.9F : 1.9F);
    for (int k = -wide; k <= wide; k++) {
        const int i = int(std::lround(flake.x)) + k;
        if (i < 0 || i >= columns())
            continue;
        const float room = 1 - smooth(flake.loose ? 1.3F : 0.7F, flake.loose ? 1.8F : 1.05F, m_top[size_t(i)] / m_full[size_t(i)]);
        m_top[size_t(i)] += amount * room * (1 - float(std::abs(k)) / float(wide + 1)) / float(wide + 1);
    }
}

void Pile::fall(float dt)
{
    m_owed = std::min(m_owed + dt * often(), 40.0F);
    while (m_owed > 1 && int(m_flakes.size()) - m_powder < kMostFlakes) {
        m_owed--;
        add(-2);
    }
}

void Pile::add(float y)
{
    const float close = random();
    Flake flake;
    flake.x = random() * (m_width + 60) - 30;
    flake.y = y;
    flake.vy = (7 + 15 * close) * (0.85F + 0.3F * random());
    flake.size = close > 0.93F ? 1.67F : close > 0.5F ? 1.0F : 0.67F;
    flake.sway = random() * 6.28F;
    flake.alpha = 0.32F + 0.62F * close;
    flake.depth = close;
    flake.front = close > 0.93F;
    m_flakes.push_back(flake);
}

void Pile::step(float dt, std::optional<QPointF> pointer)
{
    if (m_top.size() < 2 || dt <= 0)
        return;
    dt = std::min(dt, kLongestStep);
    m_time += dt;
    if (m_due > 0) {
        const float now = std::min(m_due, dt * kCatchUp);
        m_due -= now;
        away(now);
    }
    fall(dt);
    if (pointer)
        sweep(dt, *pointer);
    else
        m_last.reset();
    const float wind = 3.2F * std::sin(m_time * 0.11F) + 2.2F * std::sin(m_time * 0.37F + 1.3F);
    size_t kept = 0;
    m_powder = 0;
    for (size_t n = 0; n < m_flakes.size(); n++) {
        Flake flake = m_flakes[n];
        if (flake.loose) {
            flake.vy += 95 * dt;
            flake.vx *= 1 - 1.6F * dt;
            flake.x += flake.vx * dt;
            flake.alpha -= 0.85F * dt;
        } else {
            flake.x += (wind * (0.5F + 0.5F * flake.alpha) + 4.5F * std::sin(m_time * 1.15F + flake.sway)) * dt;
        }
        flake.y += flake.vy * dt;
        if (flake.x < -40 || flake.x > m_width + 40 || flake.alpha < 0.06F)
            continue;
        if (flake.vy > 0 && flake.y >= ground(flake.x)) {
            drop(flake);
            continue;
        }
        m_powder += flake.loose ? 1 : 0;
        m_flakes[kept++] = flake;
    }
    m_flakes.resize(kept);
    settle(dt);
}

// A slope steeper than snow holds runs down, and every edge softens a little.
void Pile::settle(float dt)
{
    constexpr float hold = 0.85F;
    const float share = std::min(0.45F, dt * 14);
    const int last = columns() - 1;
    const auto run = [this, share](int i) {
        const float between = m_top[size_t(i)] - m_top[size_t(i) + 1];
        const float over = std::abs(between) - hold;
        if (over <= 0)
            return;
        const float moved = std::copysign(over * share, between);
        m_top[size_t(i)] -= moved;
        m_top[size_t(i) + 1] += moved;
    };
    // Once from each side, so that it leans to neither.
    for (int i = 0; i < last; i++)
        run(i);
    for (int i = last - 1; i >= 0; i--)
        run(i);
    const float soft = std::min(0.2F, dt * 0.5F);
    float before = m_top[0];
    for (int i = 1; i < last; i++) {
        const float now = m_top[size_t(i)];
        m_top[size_t(i)] += soft * ((before + m_top[size_t(i) + 1]) / 2 - now);
        before = now;
    }
}

// The pointer goes through it like a broom with a round end. Some of what was there is pushed along in front, some is
// thrown up and lies down where it lands, and the rest is gone.
void Pile::sweep(float dt, QPointF to)
{
    const QPointF from = m_last.value_or(to);
    m_last = to;
    const float dx = float(to.x() - from.x()), dy = float(to.y() - from.y());
    const float speed = std::clamp(dx / std::max(dt, 0.001F), -260.0F, 260.0F);
    const bool moving = std::hypot(dx, dy) > 0.2F;
    const int steps = std::clamp(int(std::ceil(std::abs(dx) / 3)), 1, 400);
    for (int q = 1; q <= steps; q++) {
        const float part = float(q) / float(steps);
        const float cx = float(from.x()) + dx * part, cy = float(from.y()) + dy * part;
        float taken = 0;
        for (int i = std::max(0, int(std::ceil(cx - kBroom))); i <= std::min(columns() - 1, int(std::floor(cx + kBroom))); i++) {
            const float u = (float(i) - cx) / kBroom;
            const float under = m_height - cy - std::sqrt(std::max(0.0F, 1 - u * u)) * kBroom;
            float& top = m_top[size_t(i)];
            if (top <= under)
                continue;
            const float cut = (top - std::max(0.0F, under)) * std::min(1.0F, moving ? 0.55F : dt * 7);
            top -= cut;
            taken += cut;
        }
        if (taken < 0.02F)
            continue;
        if (std::abs(speed) >= 6) {
            const int way = speed > 0 ? 1 : -1;
            for (int k = 0; k < 7; k++) {
                const int i = int(std::lround(cx + float(way) * (kBroom + float(k))));
                if (i >= 0 && i < columns())
                    m_top[size_t(i)] = std::min(m_top[size_t(i)] + taken * 0.34F * float(7 - k) / 28, float(kRows - 4));
            }
        }
        // The more is in the air, the less is added: it thins out over a long sweep and never stops halfway.
        m_dust = std::min(m_dust + taken * 0.2F * (1 - float(m_powder) / float(kMostPowder)), 8.0F);
        while (m_dust > 0.6F && m_powder < kMostPowder) {
            m_dust -= 0.6F;
            m_powder++;
            Flake flake;
            flake.x = cx + (random() - 0.5F) * kBroom * 1.4F;
            flake.y = std::min(ground(flake.x), cy + 3) - 1 - 5 * random();
            flake.vx = speed * (0.25F + 0.4F * random()) + (random() - 0.5F) * 34;
            flake.vy = -(7 + 22 * random() + std::abs(speed) * 0.04F);
            flake.size = random() > 0.6F ? 1.0F : 0.67F;
            flake.alpha = 0.9F;
            flake.depth = 0.8F;
            flake.front = flake.loose = true;
            m_flakes.push_back(flake);
        }
    }
}

void Pile::away(float seconds)
{
    const float share = 1 - std::exp(-std::max(0.0F, seconds) / kFill);
    for (size_t i = 0; i < m_top.size(); i++)
        m_top[i] += std::max(0.0F, m_full[i] - m_top[i]) * share;
}

bool Pile::paint(QImage& image, bool dark)
{
    const int count = columns();
    if (count < 2)
        return false;
    // What is drawn goes by whole pixels: the pile's height in each column, and that of the bank behind it.
    constexpr int around = 16;
    std::vector<int> now(size_t(count) * 2);
    float sum = 0;
    const auto at = [this, count](int i) { return m_top[size_t(std::clamp(i, 0, count - 1))]; };
    for (int i = -around; i <= around; i++)
        sum += at(i);
    for (int i = 0; i < count; i++) {
        const float mean = sum / (2 * around + 1);
        const float over = std::min(mean * 0.4F, 1.3F + 0.9F * std::sin(float(i) * 0.043F + 1.1F) + 0.4F * std::sin(float(i) * 0.117F));
        now[size_t(i)] = std::clamp(int(std::lround(at(i))), 0, kRows);
        now[size_t(count + i)] = std::clamp(int(std::lround(mean + over)), 0, kRows);
        sum += at(i + around + 1) - at(i - around);
    }
    if (now == m_drawn && dark == m_drawnDark && image.width() == count)
        return false;
    m_drawn = std::move(now);
    m_drawnDark = dark;
    if (image.width() != count || image.height() != kRows)
        image = QImage(count, kRows, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    const auto& look = dark ? kDark : kLight;
    std::array<QRgb*, size_t(kRows)> rows{};
    for (int y = 0; y < kRows; y++)
        rows[size_t(y)] = reinterpret_cast<QRgb*>(image.scanLine(kRows - 1 - y));
    for (int i = 0; i < count; i++) {
        const int top = m_drawn[size_t(i)], behind = m_drawn[size_t(count + i)];
        for (int y = top; y < behind; y++)
            rows[size_t(y)][i] = shade(look, behind - y <= 1 ? 3 : 4 + float(behind - y) * 0.16F + (ordered(i, y) - 0.5F) * 0.8F);
        // The light stands to the upper left.
        const float lit = std::clamp((at(i + 3) - at(i - 3)) * 0.16F, -0.55F, 0.5F);
        for (int y = 0; y < top; y++) {
            const float deep = float(top - y);
            float v = (deep <= 1 ? 0.1F : 0.62F + (deep - 2) * 0.165F) - lit * (deep < 5 ? 1.5F : 0.6F) + (hashed(i >> 2, y >> 1) - 0.5F) * 0.34F + (ordered(i, y) - 0.5F) * 0.85F;
            if (deep > 1.5F && hashed(i, y + 7) > 0.985F)
                v -= 1.3F;
            rows[size_t(y)][i] = shade(look, v);
        }
    }
    return true;
}

}  // namespace Portal::Snow

namespace {

using namespace Portal::Snow;

// What lay there when Home was left, so it is still there when somebody comes back.
struct Kept {
    Pile pile;
    qint64 at = 0;
};
Kept& kept()
{
    static Kept one;
    return one;
}

class SnowNode : public QSGNode {
   public:
    SnowNode()
    {
        pile.setOwnsTexture(true);
        pile.setFiltering(QSGTexture::Nearest);
        flakes.setGeometry(&geometry);
        flakes.setMaterial(&material);
        geometry.setDrawingMode(QSGGeometry::DrawTriangles);
        geometry.setVertexDataPattern(QSGGeometry::StreamPattern);
        appendChildNode(&flakes);
    }

    QSGSimpleTextureNode pile;
    QSGGeometryNode flakes;
    QSGGeometry geometry{ QSGGeometry::defaultAttributes_ColoredPoint2D(), 0 };
    QSGVertexColorMaterial material;
    bool piled = false;
};

}  // namespace

SnowField::SnowField(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    m_clock.setTimerType(Qt::PreciseTimer);
    m_clock.setSingleShot(true);
    // It moves on right before a picture of the window is made (updatePolish), so it is never between two of them.
    connect(&m_clock, &QTimer::timeout, this, [this] {
        polish();
        update();
    });
}

SnowField::~SnowField()
{
    if (m_window)
        m_window->removeEventFilter(this);
    if (m_ready)
        kept() = { m_pile, QDateTime::currentMSecsSinceEpoch() };
}

void SnowField::setRunning(bool on)
{
    if (m_running == on)
        return;
    m_running = on;
    emit runningChanged();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!on) {
        m_rested = now;
        m_unseen = !isVisible();
    } else if (m_ready && m_rested > 0) {
        // On a page that was not to be seen it simply lies there. On one that was, it comes in over a moment.
        const float seconds = float(double(now - m_rested) / 1000.0);
        if (m_unseen)
            m_pile.away(seconds);
        else
            m_pile.later(seconds);
    }
    wake();
}

void SnowField::setDark(bool on)
{
    if (m_dark == on)
        return;
    m_dark = on;
    emit darkChanged();
    if (m_ready && m_pile.paint(m_picture, m_dark))
        m_stale = true;
    update();
}

void SnowField::setOf(SnowField* field)
{
    if (m_of == field)
        return;
    m_of = field;
    if (field) {
        field->m_behind = this;
        // From here on it has no snow of its own.
        rest();
        m_ready = false;
        m_picture = QImage();
    }
    emit ofChanged();
    update();
}

void SnowField::wake()
{
    if (m_of || !m_ready || (!m_running && m_shown <= 0) || m_going)
        return;
    m_going = true;
    m_since.start();
    polish();
    update();
}

void SnowField::rest()
{
    m_going = false;
    m_clock.stop();
}

void SnowField::updatePolish()
{
    if (!m_going || m_clock.isActive())
        return;
    // Without a graphics card everything is drawn by the processor, which has better things to do.
    if (window() && window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        rest();
        setOpacity(0);
        return;
    }
    // One step for every picture up to about 100 a second, and for every second, third... on a faster screen: what falls
    // slowly looks no better there.
    const qreal shows = window() && window()->screen() ? window()->screen()->refreshRate() : 60;
    const float rate = float(std::clamp(shows, 24.0, 1000.0));
    const float every = std::max(1.0F, std::floor(rate / 60 + 0.2F));
    float dt = float(m_since.nsecsElapsed()) / 1e9F;
    // As long as the pictures before it are shown, not as long as it happened to take to get here.
    if (const float pictures = std::round(dt * rate); pictures >= 1)
        dt = pictures / rate;
    dt = std::min(dt, 0.05F);
    m_since.restart();
    m_shown = std::clamp(m_shown + (m_running ? dt : -dt) / 0.7F, 0.0F, 1.0F);
    QElapsedTimer work;
    work.start();
    m_pile.step(dt, m_running ? m_pointer : std::nullopt);
    if (m_pile.paint(m_picture, m_dark))
        m_stale = true;
    m_cost += (double(work.nsecsElapsed()) / 1e6 - m_cost) * 0.05;
    update();
    if (m_behind)
        m_behind->update();
    if (!m_running && (m_shown <= 0 || !isVisible())) {
        m_shown = 0;
        rest();
        return;
    }
    // The next picture is asked for at once: the window makes one each time the screen shows one. Of those in between, none.
    m_clock.start(every < 2 ? 0 : int((every - 1) * 1000 / rate) + 1);
}

// So many of the page's pixels that one of the snow's is a whole number of the screen's.
void SnowField::measure()
{
    const double ratio = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    m_cell = float(std::max(1.0, std::round(kPixel * ratio)) / ratio);
}

void SnowField::geometryChange(const QRectF& now, const QRectF& before)
{
    QQuickItem::geometryChange(now, before);
    if (m_of || now.width() < 60 || now.height() < 60 || now.size() == before.size())
        return;
    if (!m_ready) {
        m_ready = true;
        Kept& was = kept();
        if (was.at > 0) {
            m_pile = was.pile;
            m_pile.away(float(double(QDateTime::currentMSecsSinceEpoch() - was.at) / 1000.0));
        }
    }
    measure();
    m_pile.resize(float(now.width()) / m_cell, float(now.height()) / m_cell);
    m_pile.paint(m_picture, m_dark);
    m_stale = true;
    wake();
    update();
}

void SnowField::itemChange(ItemChange change, const ItemChangeData& data)
{
    if (change == ItemSceneChange) {
        if (m_window)
            m_window->removeEventFilter(this);
        m_window = data.window;
        m_pointer.reset();
        if (m_window)
            m_window->installEventFilter(this);
    } else if (change == ItemDevicePixelRatioHasChanged && m_ready) {
        measure();
        m_pile.resize(float(width()) / m_cell, float(height()) / m_cell);
        m_stale = m_pile.paint(m_picture, m_dark) || m_stale;
        update();
    }
    QQuickItem::itemChange(change, data);
}

// The pointer is only watched on its way to the page: what lies under the snow is pressed and hovered as ever.
bool SnowField::eventFilter(QObject* watched, QEvent* event)
{
    if (m_of)
        return QQuickItem::eventFilter(watched, event);
    if (event->type() == QEvent::MouseMove) {
        const QPointF at = mapFromScene(static_cast<QMouseEvent*>(event)->position());
        if (contains(at))
            m_pointer = at / m_cell;
        else
            m_pointer.reset();
    } else if (event->type() == QEvent::Leave) {
        m_pointer.reset();
    }
    return QQuickItem::eventFilter(watched, event);
}

QSGNode* SnowField::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    auto* node = static_cast<SnowNode*>(old);
    const SnowField* snow = m_of ? m_of.data() : this;
    if (!snow->m_ready || snow->m_picture.isNull()) {
        delete node;
        return nullptr;
    }
    if (node && node->piled && m_of) {
        delete node;
        node = nullptr;
    }
    if (!node) {
        node = new SnowNode;
        m_stale = true;
    }
    const float w = float(width()), h = float(height()), cell = snow->m_cell;
    // On whole pixels of the screen, wherever the page begins.
    const float ratio = float(window()->effectiveDevicePixelRatio());
    const QPointF corner = mapToScene(QPointF(0, h)) * ratio;
    const float left = float(std::round(corner.x()) - corner.x()) / ratio, low = float(std::round(corner.y()) - corner.y()) / ratio;
    if (!m_of) {
        if (m_stale) {
            node->pile.setTexture(window()->createTextureFromImage(m_picture, QQuickWindow::TextureHasAlphaChannel));
            node->pile.setFiltering(QSGTexture::Nearest);
            m_stale = false;
            if (!node->piled) {
                node->prependChildNode(&node->pile);
                node->piled = true;
            }
        }
        node->pile.setRect(left, h + low - float(kRows) * cell, w, float(kRows) * cell);
        node->pile.setSourceRect(0, 0, w / cell, kRows);
    }
    const bool front = !m_of;
    const auto& flakes = snow->m_pile.flakes();
    const int count = snow->m_shown <= 0 ? 0 : int(std::count_if(flakes.begin(), flakes.end(), [front](const Flake& f) { return f.front == front; }));
    if (node->geometry.vertexCount() != count * 6)
        node->geometry.allocate(count * 6);
    QSGGeometry::ColoredPoint2D* v = node->geometry.vertexDataAsColoredPoint2D();
    // Small and violet far behind, larger and white close by.
    const QColor behind = snow->m_dark ? QColor(0x96, 0x87, 0xce) : QColor(0xcc, 0xc2, 0xe9);
    const QColor before = snow->m_dark ? QColor(0xf7, 0xf3, 0xff) : QColor(0x94, 0x83, 0xc7);
    const auto snap = [ratio](float at, float by) { return std::round((at - by) * ratio) / ratio + by; };
    for (const Flake& f : flakes) {
        if (count == 0 || f.front != front)
            continue;
        const float side = std::max(1.0F, std::round(f.size * cell * ratio)) / ratio;
        const float x = snap(f.x * cell - side / 2, left), y = snap(f.y * cell - side / 2 - h, low) + h;
        const float x0 = std::clamp(x, 0.0F, w), x1 = std::clamp(x + side, 0.0F, w);
        const float y0 = std::clamp(y, 0.0F, h), y1 = std::clamp(y + side, 0.0F, h);
        const float a = f.alpha * snow->m_shown;
        const float close = std::min(1.0F, f.depth * 1.25F);
        const auto mix = [close, a](int from, int to) { return uchar((float(from) + float(to - from) * close) * a); };
        const auto r = mix(behind.red(), before.red()), g = mix(behind.green(), before.green()), b = mix(behind.blue(), before.blue()), o = uchar(255 * a);
        v[0].set(x0, y0, r, g, b, o);
        v[1].set(x1, y0, r, g, b, o);
        v[2].set(x0, y1, r, g, b, o);
        v[3] = v[1];
        v[4].set(x1, y1, r, g, b, o);
        v[5] = v[2];
        v += 6;
    }
    node->flakes.markDirty(QSGNode::DirtyGeometry);
    return node;
}

QVariantMap SnowField::probe() const
{
    float most = 0, sum = 0;
    for (int i = 0; i < m_pile.columns(); i++) {
        most = std::max(most, m_pile.top(i));
        sum += m_pile.top(i);
    }
    return { { "running", m_running },
             { "ticking", m_going },
             { "flakes", int(m_pile.flakes().size()) },
             { "highest", most * m_cell },
             { "average", m_pile.columns() > 0 ? sum * m_cell / float(m_pile.columns()) : 0 },
             { "stepMs", m_cost } };
}

void SnowField::pass(double seconds)
{
    m_pile.away(float(seconds));
    if (m_pile.paint(m_picture, m_dark))
        m_stale = true;
    update();
}
