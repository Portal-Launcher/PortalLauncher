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
constexpr float kFirst = 0.3F;
// Seconds in which most of what is missing falls while nobody looks.
constexpr float kFill = 90;
// Flakes that come down in a second, for every column of the page, and how fast they do on average.
constexpr float kFalling = 0.034F;
constexpr float kPace = 11.0F;
// What fell while nobody looked comes in at so many seconds of it in one.
constexpr float kCatchUp = 150;

struct Colour {
    float r, g, b;
};
constexpr Colour mix(const Colour& a, const Colour& b, float t)
{
    return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
}

// Snow at night with the moon on it, and by day: its edge, just under it, and further down.
struct Look {
    Colour rim, top, middle, deep;
    Colour behindRim, behind, behindDeep;
    float glow;
};
constexpr Look kNight = { { 255, 255, 255 }, { 236, 231, 250 }, { 176, 164, 218 }, { 92, 80, 146 }, { 172, 161, 214 }, { 112, 100, 162 }, { 56, 47, 95 }, 0.08F };
constexpr Look kDay = { { 255, 255, 255 }, { 255, 255, 255 }, { 230, 222, 245 }, { 195, 183, 227 }, { 230, 223, 246 }, { 208, 198, 234 }, { 185, 172, 222 }, 0 };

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

float between(float a, float b, float t)
{
    return a + (b - a) * t;
}

// Soft ups and downs around nothing, `wide` apart.
float bump(float x, float wide, int row)
{
    const float at = x / wide;
    const int i = int(std::floor(at));
    return between(hashed(i, row), hashed(i + 1, row), smooth(0, 1, at - float(i))) - 0.5F;
}

float cloud(float x, float y, float wide, int seed)
{
    const float u = x / (wide * 2.4F), v = y / wide;
    const int i = int(std::floor(u)), j = int(std::floor(v));
    const float a = smooth(0, 1, u - float(i)), b = smooth(0, 1, v - float(j));
    const auto at = [seed](int col, int row) { return hashed(col, row * 7 + seed); };
    return between(between(at(i, j), at(i + 1, j), a), between(at(i, j + 1), at(i + 1, j + 1), a), b);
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
        m_full[i] = 5.4F + 1.8F * std::sin(x * 1.25F + 0.6F) + 1.0F * std::sin(x * 2.9F + 2.2F) + 0.4F * std::sin(x * 6.7F) + 1.2F * smooth(0.6F, 1, side);
        if (i >= before)
            m_top[i] = m_full[i] * share;
    }
    m_last.reset();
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
    const float amount = flake.size * (flake.loose ? 0.9F : 2.1F);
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
        add(-3);
    }
}

void Pile::add(float y)
{
    const float close = random();
    Flake flake;
    flake.crystal = close > 0.9F;
    flake.x = random() * (m_width + 60) - 30;
    flake.y = y;
    flake.vy = (5 + 12 * close) * (0.85F + 0.3F * random());
    flake.size = 0.67F + close * 0.8F;
    flake.radius = flake.crystal ? 4.4F + 2.4F * random() : 0.8F + 1.9F * close * close;
    flake.sway = random() * 6.28F;
    flake.turn = random() * 6.28F;
    flake.alpha = flake.crystal ? 0.5F + 0.2F * random() : 0.22F + 0.6F * close;
    flake.depth = close;
    m_flakes.push_back(flake);
}

void Pile::step(float dt, std::optional<QPointF> pointer, bool lies)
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
    if (pointer && lies)
        sweep(dt, *pointer);
    else
        m_last.reset();
    const float wind = 2.6F * std::sin(m_time * 0.11F) + 1.8F * std::sin(m_time * 0.37F + 1.3F);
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
            flake.x += (wind * (0.5F + 0.5F * flake.depth) + 3.6F * std::sin(m_time * 0.95F + flake.sway)) * dt;
            flake.turn += (flake.sway > 3.14F ? 0.35F : -0.35F) * dt;
        }
        flake.y += flake.vy * dt;
        if (flake.x < -40 || flake.x > m_width + 40 || flake.alpha < 0.06F || flake.y > m_height + 4)
            continue;
        if (lies && flake.vy > 0 && flake.y >= ground(flake.x)) {
            drop(flake);
            continue;
        }
        m_powder += flake.loose ? 1 : 0;
        m_flakes[kept++] = flake;
    }
    m_flakes.resize(kept);
    if (lies)
        settle(dt);
}

// A slope steeper than snow holds runs down, and every edge softens a little.
void Pile::settle(float dt)
{
    constexpr float hold = 0.85F;
    const float share = std::min(0.45F, dt * 14);
    const int last = columns() - 1;
    const auto run = [this, share](int i) {
        const float apart = m_top[size_t(i)] - m_top[size_t(i) + 1];
        const float over = std::abs(apart) - hold;
        if (over <= 0)
            return;
        const float moved = std::copysign(over * share, apart);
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
                    m_top[size_t(i)] = std::max(m_top[size_t(i)], std::min(m_top[size_t(i)] + taken * 0.34F * float(7 - k) / 28, float(kMostHigh)));
            }
        }
        // The more is in the air, the less is added: it thins out over a long sweep and never stops halfway.
        m_dust = std::min(m_dust + taken * 0.26F * (1 - float(m_powder) / float(kMostPowder)), 8.0F);
        while (m_dust > 0.6F && m_powder < kMostPowder) {
            m_dust -= 0.6F;
            m_powder++;
            Flake flake;
            flake.x = cx + (random() - 0.5F) * kBroom * 1.4F;
            flake.y = std::min(ground(flake.x), cy + 3) - 1 - 5 * random();
            flake.vx = speed * (0.25F + 0.4F * random()) + (random() - 0.5F) * 34;
            flake.vy = -(7 + 22 * random() + std::abs(speed) * 0.04F);
            flake.size = 0.8F;
            flake.radius = 0.9F + 1.5F * random() * random();
            flake.alpha = 0.55F + 0.35F * random();
            flake.depth = 0.8F;
            flake.loose = true;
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

void Drift::prepare(int width, int rows, float ratio)
{
    m_picture = QImage(width, rows, QImage::Format_ARGB32_Premultiplied);
    m_picture.fill(Qt::transparent);
    m_ratio = ratio;
    m_drawn.clear();
    m_bumps.resize(size_t(width));
    m_clouds.resize(size_t(width) * size_t(rows));
    for (int x = 0; x < width; x++) {
        const float at = float(x) / ratio;
        m_bumps[size_t(x)] = (bump(at, 13, 1) * 1.6F + bump(at, 5, 2) * 0.8F) * ratio;
        for (int y = 0; y < rows; y++)
            m_clouds[size_t(x) * size_t(rows) + size_t(y)] = (cloud(at, float(y) / ratio, 11, 3) * 0.65F + cloud(at, float(y) / ratio, 4, 5) * 0.35F - 0.5F) * 0.2F;
    }
}

bool Drift::paint(const Pile& pile, int width, float cell, float ratio, bool dark)
{
    const int count = pile.columns();
    if (count < 2 || width < 2)
        return false;
    const int rows = int(std::ceil(float(kRows) * cell));
    if (m_picture.width() != width || m_picture.height() != rows || m_ratio != ratio)
        prepare(width, rows, ratio);
    if (dark != m_dark || cell != m_cell || m_drawn.size() != size_t(width) * 3)
        m_drawn.assign(size_t(width) * 3, -100000);
    m_dark = dark;
    m_cell = cell;

    const auto top = [&pile, count](int i) { return pile.top(std::clamp(i, 0, count - 1)); };
    m_near.resize(size_t(count));
    m_wide.resize(size_t(count));
    constexpr int around = 22;
    float sum = 0;
    for (int i = -around; i <= around; i++)
        sum += top(i);
    for (int i = 0; i < count; i++) {
        m_near[size_t(i)] = (top(i - 2) + 3 * top(i - 1) + 4 * top(i) + 3 * top(i + 1) + top(i + 2)) / 12;
        const float mean = sum / float(2 * around + 1), at = float(i);
        m_wide[size_t(i)] = mean * 0.82F + std::min(mean * 0.6F, 2.0F + 1.7F * std::sin(at * 0.017F + 2.1F) + 0.8F * std::sin(at * 0.041F + 0.4F));
        sum += top(i + around + 1) - top(i - around);
    }
    // The curve through the columns, at one of the screen's own.
    const auto curve = [count, cell](const std::vector<float>& line, int x) {
        const float at = (float(x) + 0.5F) / cell - 0.5F;
        const int i = int(std::floor(at));
        const float t = at - float(i);
        const auto p = [&line, count](int n) { return line[size_t(std::clamp(n, 0, count - 1))]; };
        const float a = p(i - 1), b = p(i), c = p(i + 1), d = p(i + 2);
        return std::max(0.0F, b + 0.5F * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)))) * cell;
    };
    m_heights.resize(size_t(width));
    for (int x = 0; x < width; x++) {
        const float height = curve(m_near, x);
        m_heights[size_t(x)] = std::max(0.0F, height + m_bumps[size_t(x)] * smooth(0, 6 * ratio, height));
    }
    bool changed = false;
    const int reach = std::max(1, int(std::lround(5 * ratio)));
    for (int x = 0; x < width; x++) {
        const float height = m_heights[size_t(x)], behind = curve(m_wide, x);
        // The light stands to the upper left.
        const float slope = (m_heights[size_t(std::min(width - 1, x + reach))] - m_heights[size_t(std::max(0, x - reach))]) / float(2 * reach);
        const float lit = std::clamp(-slope * 1.5F, -0.6F, 0.6F);
        int* drawn = &m_drawn[size_t(x) * 3];
        const std::array<int, 3> now = { int(std::lround(height * 8)), int(std::lround(behind * 8)), int(std::lround(lit * 24)) };
        if (std::equal(now.begin(), now.end(), drawn))
            continue;
        std::copy(now.begin(), now.end(), drawn);
        column(x, height, behind, lit);
        changed = true;
    }
    return changed;
}

void Drift::column(int x, float height, float behind, float lit)
{
    const Look& look = m_dark ? kNight : kDay;
    const int rows = m_picture.height();
    const auto line = m_picture.bytesPerLine() / qsizetype(sizeof(QRgb));
    QRgb* point = reinterpret_cast<QRgb*>(m_picture.bits()) + line * (rows - 1) + x;
    const float* clouds = &m_clouds[size_t(x) * size_t(rows)];
    const float over = std::max(height, behind);
    const float shine = look.glow * smooth(0, 5 * m_ratio, height);
    for (int y = 0; y < rows; y++, point -= line) {
        const float at = float(y);
        if (at >= over) {
            // A little of the light it throws back.
            const float glow = shine * std::exp(-(at - over) / m_ratio / 7);
            *point = glow < 0.004F ? 0 : qPremultiply(qRgba(178, 165, 236, int(glow * 255)));
            continue;
        }
        Colour colour = look.behindDeep;
        float cover = std::clamp(behind - at, 0.0F, 1.0F);
        if (cover > 0 && at > height - 1) {
            const float deep = (behind - at) / m_ratio;
            colour = mix(mix(look.behind, look.behindDeep, 1 - std::exp(-deep / 10)), look.behindRim, 0.8F * std::exp(-deep / 1.6F));
        }
        const float front = std::clamp(height - at, 0.0F, 1.0F);
        if (front > 0) {
            const float deep = (height - at) / m_ratio;
            const float t = std::clamp(deep / 30 + clouds[y] * smooth(1, 6, deep), 0.0F, 1.0F);
            const float shallow = std::exp(-deep / 9);
            Colour snow = t < 0.5F ? mix(look.top, look.middle, t * 2) : mix(look.middle, look.deep, t * 2 - 1);
            snow = lit < 0 ? mix(snow, look.middle, std::min(1.0F, -lit * 1.5F) * shallow) : mix(snow, look.rim, lit * shallow);
            snow = mix(snow, look.rim, std::exp(-deep / 1.6F) * std::clamp(0.8F + lit * 1.4F, 0.0F, 1.0F));
            // What glitters in it.
            if (deep > 2 && deep < 20 && hashed(x, int(std::lround(height - at)) + 900) > 0.9965F)
                snow = mix(snow, { 255, 255, 255 }, 0.8F);
            colour = cover > 0 ? mix(colour, snow, front) : snow;
            cover = front + cover * (1 - front);
        }
        const float grain = (hashed(x, y) - 0.5F) * 6;
        const auto part = [grain](float v) { return int(std::clamp(v + grain, 0.0F, 255.0F)); };
        *point = qPremultiply(qRgba(part(colour.r), part(colour.g), part(colour.b), int(std::lround(cover * 255))));
    }
}

}  // namespace Portal::Snow

namespace {

using namespace Portal::Snow;

// The one snow of all pages. Whichever page is looked at moves it on.
struct Scene {
    Pile pile;
    QPointer<SnowField> by;
    qint64 lay = 0;  // when something could last come to lie
};
Scene& scene()
{
    static Scene one;
    return one;
}

class SnowNode : public QSGNode {
   public:
    SnowNode()
    {
        pile.setOwnsTexture(true);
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

// Makes the flakes out of triangles that fade out towards their edge, so they are soft and move smoothly.
class Brush {
   public:
    Brush(std::vector<QSGGeometry::ColoredPoint2D>& to, float width, float height) : m_to(to), m_width(width), m_height(height) {}

    void colour(const QColor& colour, float alpha)
    {
        const auto part = [alpha](int v) { return uchar(float(v) * alpha); };
        m_full = { part(colour.red()), part(colour.green()), part(colour.blue()), uchar(255 * alpha) };
    }
    void dot(float x, float y, float radius, float soft)
    {
        const float outer = radius * 1.2F + soft;
        const float inner = radius * 0.45F;
        const bool tiny = radius < 1.3F;
        const int sides = tiny ? 6 : 10;
        QPointF from(1, 0);
        for (int k = 1; k <= sides; k++) {
            const float angle = 6.2831853F * float(k) / float(sides);
            const QPointF to(std::cos(angle), std::sin(angle));
            const auto at = [x, y](const QPointF& way, float out) { return QPointF(x + way.x() * out, y + way.y() * out); };
            if (tiny) {
                put({ x, y }, true), put(at(from, outer), false), put(at(to, outer), false);
            } else {
                put({ x, y }, true), put(at(from, inner), true), put(at(to, inner), true);
                put(at(from, inner), true), put(at(from, outer), false), put(at(to, outer), false);
                put(at(from, inner), true), put(at(to, outer), false), put(at(to, inner), true);
            }
            from = to;
        }
    }
    void crystal(float x, float y, float radius, float turn, float thick)
    {
        for (int k = 0; k < 6; k++) {
            const float angle = turn + 1.0471976F * float(k);
            const QPointF way(std::cos(angle), std::sin(angle));
            line({ x, y }, QPointF(x, y) + way * radius, thick);
            for (const float side : { 0.95F, -0.95F }) {
                const QPointF off(std::cos(angle + side), std::sin(angle + side));
                line(QPointF(x, y) + way * radius * 0.52F, QPointF(x, y) + way * radius * 0.52F + off * radius * 0.36F, thick * 0.85F);
            }
        }
    }

   private:
    struct Tone {
        uchar r = 0, g = 0, b = 0, a = 0;
    };
    void line(const QPointF& from, const QPointF& to, float thick)
    {
        const QPointF along = to - from;
        const QPointF side = QPointF(-along.y(), along.x()) / std::max(0.01, std::hypot(along.x(), along.y())) * thick;
        for (const int way : { 1, -1 }) {
            put(from, true), put(to, true), put(from + side * way, false);
            put(to, true), put(to + side * way, false), put(from + side * way, false);
        }
    }
    // Nothing reaches over the page's edge.
    void put(const QPointF& at, bool full)
    {
        const Tone tone = full ? m_full : Tone{};
        QSGGeometry::ColoredPoint2D point;
        point.set(std::clamp(float(at.x()), 0.0F, m_width), std::clamp(float(at.y()), 0.0F, m_height), tone.r, tone.g, tone.b, tone.a);
        m_to.push_back(point);
    }

    std::vector<QSGGeometry::ColoredPoint2D>& m_to;
    float m_width, m_height;
    Tone m_full;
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
}

// Whether this is the page the snow is on now.
bool SnowField::mine() const
{
    return !m_of && scene().by == this;
}

void SnowField::setRunning(bool on)
{
    if (m_running == on)
        return;
    m_running = on;
    emit runningChanged();
    if (on && !m_of) {
        Scene& all = scene();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const float seconds = all.lay > 0 ? float(double(now - all.lay) / 1000.0) : 0;
        const bool stayed = all.by == this && m_going;
        // On a page that was not to be seen it simply lies there. On one that was, it comes in over a moment.
        const bool seen = all.by == this && m_shown <= 0 && isVisible() && m_drew.isValid() && !m_unseen;
        all.by = this;
        if (m_lies) {
            all.lay = now;
            if (seen)
                all.pile.later(seconds);
            else if (!stayed)
                all.pile.away(seconds);
        }
        m_unseen = false;
        fit();
    } else if (!on) {
        m_unseen = !isVisible();
    }
    wake();
}

void SnowField::setDark(bool on)
{
    if (m_dark == on)
        return;
    m_dark = on;
    emit darkChanged();
    draw();
}

void SnowField::setLies(bool on)
{
    if (m_lies == on)
        return;
    m_lies = on;
    emit liesChanged();
    draw();
}

void SnowField::setOf(SnowField* field)
{
    if (m_of == field)
        return;
    m_of = field;
    if (field) {
        field->m_behind = this;
        rest();
    }
    emit ofChanged();
    update();
}

void SnowField::wake()
{
    if (!mine() || (!m_running && m_shown <= 0) || m_going || width() < 60 || height() < 60)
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
    // Another page has it now.
    if (!mine()) {
        m_shown = 0;
        rest();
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
    scene().pile.step(dt, m_running ? m_pointer : std::nullopt, m_lies);
    if (m_lies)
        scene().lay = QDateTime::currentMSecsSinceEpoch();
    // It grows slowly: a new picture of it twenty times a second is enough, unless somebody is in it.
    if (!m_drew.isValid() || m_drew.elapsed() >= 48 || (m_moved.isValid() && m_moved.elapsed() < 900))
        draw();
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

// Gives the snow this page's size. One of its pixels is a whole number of the screen's.
void SnowField::fit()
{
    if (!mine() || width() < 60 || height() < 60)
        return;
    const double ratio = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    m_cell = float(std::max(1.0, std::round(kPixel * ratio)) / ratio);
    Pile& pile = scene().pile;
    const float wide = float(width()) / m_cell, high = float(height()) / m_cell;
    if (pile.width() != wide || pile.height() != high)
        pile.resize(wide, high);
    draw();
}

void SnowField::draw()
{
    if (!mine() || !m_lies || width() < 60) {
        update();
        return;
    }
    m_drew.start();
    const float ratio = window() ? float(window()->effectiveDevicePixelRatio()) : 1.0F;
    if (m_drift.paint(scene().pile, int(std::ceil(float(width()) * ratio)), std::round(m_cell * ratio), ratio, m_dark))
        m_stale = true;
    update();
}

void SnowField::geometryChange(const QRectF& now, const QRectF& before)
{
    QQuickItem::geometryChange(now, before);
    if (m_of || now.size() == before.size())
        return;
    fit();
    wake();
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
    } else if (change == ItemDevicePixelRatioHasChanged) {
        fit();
    }
    QQuickItem::itemChange(change, data);
}

// The pointer is only watched on its way to the page: what lies under the snow is pressed and hovered as ever.
bool SnowField::eventFilter(QObject* watched, QEvent* event)
{
    if (m_of || !m_running)
        return QQuickItem::eventFilter(watched, event);
    if (event->type() == QEvent::MouseMove) {
        const QPointF at = mapFromScene(static_cast<QMouseEvent*>(event)->position());
        if (contains(at)) {
            m_pointer = at / m_cell;
            if (at.y() > height() - (kMostHigh + 12) * m_cell)
                m_moved.start();
        } else {
            m_pointer.reset();
        }
    } else if (event->type() == QEvent::Leave) {
        m_pointer.reset();
    }
    return QQuickItem::eventFilter(watched, event);
}

QSGNode* SnowField::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    auto* node = static_cast<SnowNode*>(old);
    const SnowField* snow = m_of ? m_of.data() : this;
    if (!m_of && !m_lies && node && node->piled) {
        delete node;
        node = nullptr;
    }
    if (!node) {
        node = new SnowNode;
        m_stale = true;
    }
    const float w = float(width()), h = float(height()), cell = snow->m_cell;
    const float ratio = float(window()->effectiveDevicePixelRatio());
    const QImage& picture = m_drift.picture();
    if (!m_of && m_lies && !picture.isNull()) {
        if (m_stale) {
            node->pile.setTexture(window()->createTextureFromImage(picture, QQuickWindow::TextureHasAlphaChannel));
            node->pile.setFiltering(QSGTexture::Nearest);
            m_stale = false;
            if (!node->piled) {
                node->prependChildNode(&node->pile);
                node->piled = true;
            }
        }
        // On whole pixels of the screen, wherever the page begins.
        const QPointF corner = mapToScene(QPointF(0, h)) * ratio;
        const float left = float(std::round(corner.x()) - corner.x()) / ratio, low = float(std::round(corner.y()) - corner.y()) / ratio;
        node->pile.setRect(left, h + low - float(picture.height()) / ratio, float(picture.width()) / ratio, float(picture.height()) / ratio);
        node->pile.setSourceRect(0, 0, picture.width(), picture.height());
    }
    m_points.clear();
    // While another page has the snow, this one keeps what lies on it and nothing in the air.
    if (snow->m_shown > 0 && snow->mine()) {
        // Pale violet far behind, white close by.
        const QColor behind = snow->m_dark ? QColor(0x8c, 0x80, 0xc8) : QColor(0xbe, 0xb2, 0xe2);
        const QColor before = snow->m_dark ? QColor(0xfa, 0xf7, 0xff) : QColor(0x96, 0x86, 0xce);
        Brush brush(m_points, w, h);
        for (const Flake& f : scene().pile.flakes()) {
            if (f.loose == (m_of != nullptr))
                continue;
            float alpha = f.alpha * snow->m_shown;
            // Where nothing lies it is gone before it reaches the edge.
            if (!snow->m_lies)
                alpha *= std::clamp((h - f.y * cell) / 90, 0.0F, 1.0F);
            if (alpha < 0.02F)
                continue;
            const float close = std::min(1.0F, f.depth * 1.2F);
            const auto tone = [close](int from, int to) { return int(float(from) + float(to - from) * close); };
            brush.colour(QColor(tone(behind.red(), before.red()), tone(behind.green(), before.green()), tone(behind.blue(), before.blue())), alpha);
            if (f.crystal)
                brush.crystal(f.x * cell, f.y * cell, f.radius, f.turn, std::max(0.95F, 1.1F / ratio));
            else
                brush.dot(f.x * cell, f.y * cell, f.radius, 0.3F);
        }
    }
    if (node->geometry.vertexCount() != int(m_points.size()))
        node->geometry.allocate(int(m_points.size()));
    std::copy(m_points.begin(), m_points.end(), node->geometry.vertexDataAsColoredPoint2D());
    node->flakes.markDirty(QSGNode::DirtyGeometry);
    return node;
}

QVariantMap SnowField::probe() const
{
    const Pile& pile = scene().pile;
    float most = 0, sum = 0;
    for (int i = 0; i < pile.columns(); i++) {
        most = std::max(most, pile.top(i));
        sum += pile.top(i);
    }
    return { { "running", m_running },
             { "ticking", m_going },
             { "flakes", int(pile.flakes().size()) },
             { "highest", most * m_cell },
             { "average", pile.columns() > 0 ? sum * m_cell / float(pile.columns()) : 0 },
             { "stepMs", m_cost } };
}

void SnowField::pass(double seconds)
{
    scene().pile.away(float(seconds));
    draw();
}
