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
constexpr float kFalling = 0.026F;
constexpr float kPace = 11.0F;
// What fell while nobody looked comes in at so many seconds of it in one.
constexpr float kCatchUp = 150;

// The pale stone and the violet of Portal's pictures, from the lit edge to deep inside.
constexpr std::array<QRgb, 8> kDark = { 0xffffffff, 0xffece6fc, 0xffd3c8f3, 0xffb3a4e2, 0xff8f7fc9, 0xff6c5ca9, 0xff4d4083, 0xff352b61 };
constexpr std::array<QRgb, 8> kLight = { 0xffffffff, 0xfff8f5ff, 0xffebe4fa, 0xffdacff1, 0xffc6b8e6, 0xffb1a1d9, 0xff9f8ecc, 0xff8f7dbf };

constexpr std::array<int, 16> kBayer = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

// From -0.5 to 0.5, in the pattern that makes the edge between two colours look worked and not blurred.
float ordered(int x, int y)
{
    return (float(kBayer[size_t((x & 3) + (y & 3) * 4)]) + 0.5F) / 16.0F - 0.5F;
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

// Soft ups and downs around nothing, `wide` apart.
float bump(int x, float wide, int row)
{
    const float at = float(x) / wide;
    const int i = int(std::floor(at));
    const float a = hashed(i, row), b = hashed(i + 1, row);
    return a + (b - a) * smooth(0, 1, at - float(i)) - 0.5F;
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
        m_full[i] = 6.0F + 2.0F * std::sin(x * 1.25F + 0.6F) + 1.1F * std::sin(x * 2.9F + 2.2F) + 0.5F * std::sin(x * 6.7F) + 1.2F * smooth(0.6F, 1, side);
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
    const float amount = flake.size * (flake.loose ? 0.9F : 2.7F);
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
    flake.shape = close > 0.965F ? Shape::Star : close > 0.93F ? Shape::Crystal : close > 0.74F ? Shape::Cross : close > 0.4F ? Shape::Large : Shape::Small;
    flake.x = random() * (m_width + 60) - 30;
    flake.y = y;
    flake.vy = (5 + 12 * close) * (0.85F + 0.3F * random());
    flake.size = 0.67F + close * 0.8F;
    flake.sway = random() * 6.28F;
    flake.alpha = close > 0.74F ? 0.62F : close > 0.4F ? 0.48F : 0.36F;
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
            flake.shape = random() > 0.6F ? Shape::Large : Shape::Small;
            flake.alpha = 0.9F;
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

bool Drift::paint(const Pile& pile, bool dark)
{
    const int count = pile.columns();
    if (count < 2)
        return false;
    // What is drawn goes by whole pixels: the height in each column, and that of the bank behind it.
    constexpr int around = 18;
    m_now.resize(size_t(count) * 2);
    const auto top = [&pile, count](int i) { return pile.top(std::clamp(i, 0, count - 1)); };
    float sum = 0;
    for (int i = -around; i <= around; i++)
        sum += top(i);
    for (int i = 0; i < count; i++) {
        const float at = float(i), mean = sum / float(2 * around + 1);
        const float height = (top(i - 1) + 2 * top(i) + top(i + 1)) / 4;
        const float lumps = (bump(i, 11, 1) * 1.7F + bump(i, 4, 2) * 0.35F) * smooth(0, 2.5F, height);
        const float over = std::min(mean * 0.6F, 2.4F + 1.9F * std::sin(at * 0.019F + 2.1F) + 0.9F * std::sin(at * 0.047F + 0.4F));
        m_now[size_t(i)] = std::clamp(int(std::lround(height + lumps)), 0, kRows);
        m_now[size_t(count + i)] = std::clamp(int(std::lround(mean * 0.85F + over)), 0, kRows);
        sum += top(i + around + 1) - top(i - around);
    }
    // No single pixel, and no two, sticks out of a bank or is missing from it.
    const auto even = [count](int* line) {
        for (int wide = 1; wide <= 2; wide++) {
            for (int i = 1; i + wide < count; i++) {
                const int before = line[i - 1], after = line[i + wide];
                if (line[i] != line[i + wide - 1] || (line[i] > before) != (line[i] > after) || line[i] == before || line[i] == after)
                    continue;
                std::fill(line + i, line + i + wide, line[i] > before ? std::max(before, after) : std::min(before, after));
            }
        }
    };
    even(m_now.data());
    even(m_now.data() + count);
    if (m_now == m_drawn && dark == m_dark && m_picture.width() == count)
        return false;
    std::swap(m_now, m_drawn);
    m_dark = dark;
    if (m_picture.width() != count)
        m_picture = QImage(count, kRows, QImage::Format_ARGB32_Premultiplied);
    m_picture.fill(Qt::transparent);
    const auto& look = dark ? kDark : kLight;
    const auto shade = [&look](float v, int from, int to) { return look[size_t(std::clamp(int(std::floor(v + 0.5F)), from, to))]; };
    std::array<QRgb*, size_t(kRows)> rows{};
    for (int y = 0; y < kRows; y++)
        rows[size_t(y)] = reinterpret_cast<QRgb*>(m_picture.scanLine(kRows - 1 - y));
    const auto at = [this, count](int i) { return m_drawn[size_t(std::clamp(i, 0, count - 1))]; };
    for (int i = 0; i < count; i++) {
        const int height = at(i), behind = m_drawn[size_t(count + i)];
        for (int y = height; y < behind; y++) {
            const int deep = behind - y;
            rows[size_t(y)][i] = deep == 1 ? look[4] : shade(5 + float(deep - 2) * 0.3F + ordered(i, y) * 0.55F, 5, 7);
        }
        // The light stands to the upper left: more than nothing here is turned away from it.
        const float away = std::clamp(float(at(i - 1) + at(i - 2) + at(i - 3) - at(i + 1) - at(i + 2) - at(i + 3)) / 9, -1.0F, 1.0F);
        const float wave = bump(i, 26, 6) * 1.1F + bump(i, 9, 7) * 0.5F;
        for (int y = 0; y < height; y++) {
            const int deep = height - y;
            if (deep == 1) {
                rows[size_t(y)][i] = look[away > 0.25F ? 1 : 0];
                continue;
            }
            const float under = float(deep);
            const float v = 0.75F + (under - 2) * 0.36F + wave * smooth(1, 4, under) + away * 1.1F * (1 - smooth(1, 7, under));
            // Here and there it glitters.
            const bool glint = deep > 2 && hashed(i, deep * 31 + 5) > 0.988F;
            rows[size_t(y)][i] = glint ? look[0] : shade(v + ordered(i, y) * 0.55F, 0, 5);
        }
    }
    return true;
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

// A flake close by, as the pixels it is made of.
constexpr std::array<const char*, 3> kCross = { " o ", "o#o", " o " };
constexpr std::array<const char*, 5> kCrystal = { "# # #", " ### ", "## ##", " ### ", "# # #" };
constexpr std::array<const char*, 7> kStar = { "   #   ", " # # # ", "  ###  ", "#######", "  ###  ", " # # # ", "   #   " };

// Puts squares of one colour into the picture, on whole pixels of the screen and never over the page's edge.
class Brush {
   public:
    Brush(std::vector<QSGGeometry::ColoredPoint2D>& to, float width, float height, float ratio) : m_to(to), m_width(width), m_height(height), m_ratio(ratio) {}

    void colour(const QColor& colour, float alpha)
    {
        m_colour = colour;
        m_alpha = alpha;
    }
    // Around that point, that large.
    void square(float x, float y, float side)
    {
        side = std::max(1.0F, std::round(side * m_ratio)) / m_ratio;
        box(whole(x - side / 2), whole(y - side / 2), side, side, m_alpha);
    }
    template <size_t Rows>
    void shape(const std::array<const char*, Rows>& lines, float x, float y, float point)
    {
        point = std::max(1.0F, std::round(point * m_ratio)) / m_ratio;
        const float left = whole(x - point * float(Rows) / 2), top = whole(y - point * float(Rows) / 2);
        for (size_t row = 0; row < Rows; row++) {
            // Those beside each other are one.
            for (size_t from = 0; from < Rows;) {
                const char ink = lines[row][from];
                size_t to = from + 1;
                while (to < Rows && lines[row][to] == ink)
                    to++;
                if (ink != ' ')
                    box(left + point * float(from), top + point * float(row), point * float(to - from), point, ink == 'o' ? m_alpha * 0.6F : m_alpha);
                from = to;
            }
        }
    }

   private:
    float whole(float at) const { return std::round(at * m_ratio) / m_ratio; }
    void box(float x, float y, float wide, float high, float alpha)
    {
        const float x0 = std::clamp(x, 0.0F, m_width), x1 = std::clamp(x + wide, 0.0F, m_width);
        const float y0 = std::clamp(y, 0.0F, m_height), y1 = std::clamp(y + high, 0.0F, m_height);
        if (x1 <= x0 || y1 <= y0)
            return;
        const auto part = [alpha](int v) { return uchar(float(v) * alpha); };
        const uchar r = part(m_colour.red()), g = part(m_colour.green()), b = part(m_colour.blue()), a = part(255);
        const auto put = [&](float px, float py) {
            QSGGeometry::ColoredPoint2D corner;
            corner.set(px, py, r, g, b, a);
            m_to.push_back(corner);
        };
        put(x0, y0), put(x1, y0), put(x0, y1);
        put(x1, y0), put(x1, y1), put(x0, y1);
    }

    std::vector<QSGGeometry::ColoredPoint2D>& m_to;
    float m_width, m_height, m_ratio;
    QColor m_colour;
    float m_alpha = 1;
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
        const bool seen = all.by == this && m_shown <= 0 && isVisible() && m_stepped && !m_unseen;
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
    // While somebody is in it, one step for every picture up to about 100 a second. Otherwise some 30 a second: what falls
    // slowly looks no better with more, and the window has half as much to draw.
    const qreal shows = window() && window()->screen() ? window()->screen()->refreshRate() : 60;
    const float rate = float(std::clamp(shows, 24.0, 1000.0));
    const bool busy = (m_moved.isValid() && m_moved.elapsed() < 900) || scene().pile.powder() > 0;
    const float every = std::max(1.0F, std::floor(rate / (busy ? 60.0F : 30.0F) + 0.2F));
    float dt = float(m_since.nsecsElapsed()) / 1e9F;
    // As long as the pictures before it are shown, not as long as it happened to take to get here.
    if (const float pictures = std::round(dt * rate); pictures >= 1)
        dt = pictures / rate;
    dt = std::min(dt, 0.05F);
    m_since.restart();
    m_stepped = true;
    m_shown = std::clamp(m_shown + (m_running ? dt : -dt) / 0.7F, 0.0F, 1.0F);
    QElapsedTimer work;
    work.start();
    scene().pile.step(dt, m_running ? m_pointer : std::nullopt, m_lies);
    if (m_lies)
        scene().lay = QDateTime::currentMSecsSinceEpoch();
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
    // Asked for well after the one before it, so that it never comes a picture too early.
    m_clock.start(every < 2 ? 0 : int((every - 0.6F) * 1000 / rate));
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
    if (mine() && m_lies && m_drift.paint(scene().pile, m_dark))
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
        node->pile.setRect(left, h + low - float(kRows) * cell, w, float(kRows) * cell);
        node->pile.setSourceRect(0, 0, w / cell, kRows);
    }
    m_points.clear();
    // While another page has the snow, this one keeps what lies on it and nothing in the air.
    if (snow->m_shown > 0 && snow->mine()) {
        // Pale violet far behind, white close by.
        const QColor behind = snow->m_dark ? QColor(0x96, 0x87, 0xce) : QColor(0xc0, 0xb4, 0xe4);
        const QColor before = snow->m_dark ? QColor(0xfa, 0xf7, 0xff) : QColor(0x94, 0x83, 0xcc);
        Brush brush(m_points, w, h, ratio);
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
            const float x = f.x * cell, y = f.y * cell;
            switch (f.shape) {
                case Shape::Small:
                    brush.square(x, y, 2);
                    break;
                case Shape::Large:
                    brush.square(x, y, cell);
                    break;
                case Shape::Cross:
                    brush.shape(kCross, x, y, 1.6F);
                    break;
                case Shape::Crystal:
                    brush.shape(kCrystal, x, y, 1.6F);
                    break;
                case Shape::Star:
                    brush.shape(kStar, x, y, 1.6F);
                    break;
            }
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
