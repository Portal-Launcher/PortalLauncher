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
#include <numeric>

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

// A gust comes that often, the first one so long after the start.
constexpr float kGusts = 37, kFirstGust = 24;
// So much snow within nine columns of one place makes a snowman, when less than this share of a full bank is left beside it.
constexpr float kHeap = 120, kCleared = 0.6F;

// The snowman, from its foot up: w is lit, m is between and s in the shade.
constexpr std::array<const char*, 4> kBody = { "wwwmmsss", "wwwwwmss", "wwwwwwms", " mmmmms " };
constexpr std::array<const char*, 3> kHead = { " wwwwms ", " wwwwws ", " mmmmss " };
constexpr int kTall = 11;
constexpr QRgb kHatDark = 0xff4d4083, kHatLight = 0xff352b61, kShine = 0xff6252a0, kScarf = 0xff9146eb, kFold = 0xff6a2cbe, kEye = 0xff20183c;
constexpr QRgb kCarrot = 0xfff08c3c, kTip = 0xffd66c2c, kStick = 0xff8a685c, kCheek = 0xfff0bee8;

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

void Pile::shape(int day)
{
    for (size_t i = 0; i < m_hills.size(); i++)
        m_hills[i] = hashed(day, int(i) + 11) * 6.28F;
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
        m_full[i] = 6.0F + 2.0F * std::sin(x * 1.25F + m_hills[0]) + 1.1F * std::sin(x * 2.9F + m_hills[1]) + 0.5F * std::sin(x * 6.7F + m_hills[2]) + 1.2F * smooth(0.6F, 1, side);
        if (i >= before)
            m_top[i] = m_full[i] * share;
    }
    m_last.reset();
    if (m_man && m_man->x + 25 >= int(columns))
        m_man.reset();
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
    // It comes in calmer and in thicker spells, a minute or so each.
    m_owed = std::min(m_owed + dt * often() * (1 + 0.3F * std::sin(m_time * 0.045F)), 40.0F);
    while (m_owed > 1 && int(m_flakes.size()) - m_powder < kMostFlakes) {
        m_owed--;
        add(-3);
    }
}

void Pile::add(float y)
{
    const float close = random();
    Flake flake;
    // Three sizes and three strengths: the smaller, the further away, and all of them weaker than the words before them.
    flake.side = close > 0.93F ? 5.0F : close > 0.45F ? 3.0F : 2.0F;
    flake.x = random() * (m_width + 60) - 30;
    flake.y = y;
    flake.vy = (5 + 12 * close) * (0.85F + 0.3F * random());
    flake.size = 0.67F + close * 0.8F;
    flake.sway = random() * 6.28F;
    flake.alpha = close > 0.74F ? 0.40F : close > 0.45F ? 0.34F : 0.26F;
    flake.depth = close;
    m_flakes.push_back(flake);
}

// From -1 to 1: now and then the wind picks up for a few seconds, once from here and once from there.
float Pile::gust() const
{
    const float at = m_time - kFirstGust;
    if (at < 0)
        return 0;
    const int which = int(at / kGusts);
    const float since = at - float(which) * kGusts;
    return (hashed(which, 9) > 0.5F ? 1.0F : -1.0F) * smooth(0, 2.5F, since) * (1 - smooth(4, 8, since));
}

// How much higher the next column to the right is.
float Pile::slope(int column) const
{
    const auto top = [this](int i) { return m_top[size_t(std::clamp(i, 0, columns() - 1))]; };
    return (top(column + 2) - top(column - 2)) / 4;
}

// A piece of what lay there: a lump, which flies, falls and lies down again, or dust, which is gone in the air.
void Pile::toss(float x, float y, float vx, float vy, bool lump)
{
    if (m_powder >= kMostPowder)
        return;
    m_powder++;
    Flake flake;
    flake.x = x;
    flake.y = y;
    flake.vx = vx;
    flake.vy = vy;
    flake.size = lump ? 0.8F : 0.15F;
    flake.side = !lump ? 2.0F : random() > 0.75F ? 5.0F : 3.0F;
    flake.alpha = lump ? 1.0F : 0.85F;
    flake.depth = 0.8F;
    flake.loose = true;
    flake.lump = lump;
    m_flakes.push_back(flake);
}

void Pile::step(float dt, std::optional<QPointF> pointer, bool lies)
{
    if (m_top.size() < 2 || dt <= 0)
        return;
    dt = std::min(dt, kLongestStep);
    m_time += dt;
    m_still += dt;
    if (m_due > 0) {
        const float now = std::min(m_due, dt * kCatchUp);
        m_due -= now;
        away(now);
    }
    fall(dt);
    // What is near the pointer is taken along by the air when it goes past.
    const float draught = pointer && m_last ? std::clamp(float(pointer->x() - m_last->x()) / dt, -300.0F, 300.0F) : 0.0F;
    if (pointer && lies)
        sweep(dt, *pointer);
    else
        m_last = pointer;
    const float gusty = gust();
    const float wind = 2.6F * std::sin(m_time * 0.11F) + 1.8F * std::sin(m_time * 0.37F + 1.3F) + 15 * gusty;
    if (lies)
        blow(dt, gusty);
    size_t kept = 0;
    m_powder = 0;
    for (size_t n = 0; n < m_flakes.size(); n++) {
        Flake flake = m_flakes[n];
        if (flake.hat && flake.vy == 0) {
            // It lies there for a moment.
            flake.alpha -= 0.35F * dt;
            flake.y = ground(flake.x);
            if (flake.alpha < 0.06F)
                continue;
            m_powder++;
            m_flakes[kept++] = flake;
            continue;
        }
        if (flake.lump) {
            flake.vy += 120 * dt;
            flake.vx *= 1 - 0.7F * dt;
        } else if (flake.loose) {
            flake.vy += 62 * dt;
            flake.vx *= 1 - 2.2F * dt;
            flake.alpha -= 0.95F * dt;
        } else {
            if (draught != 0) {
                const float dx = flake.x - float(pointer->x()), dy = flake.y - float(pointer->y());
                const float away = (dx * dx + dy * dy) / 256;
                if (away < 1)
                    flake.vx += draught * 1.6F * (1 - away) * (0.4F + 0.6F * flake.depth) * dt;
            }
            flake.vx *= 1 - 1.3F * dt;
            flake.x += (wind * (0.5F + 0.5F * flake.depth) + 3.6F * std::sin(m_time * 0.95F + flake.sway)) * dt;
        }
        flake.x += flake.vx * dt;
        flake.y += flake.vy * dt;
        if (flake.x < -40 || flake.x > m_width + 40 || flake.alpha < 0.06F || flake.y > m_height + 4)
            continue;
        if (lies && flake.vy > 0 && flake.y >= ground(flake.x)) {
            // On a slope a lump rolls on down before it lies still.
            const float steep = flake.lump && flake.hops < 5 ? slope(int(std::lround(flake.x))) : 0;
            if (flake.hat) {
                flake.vx = flake.vy = 0;
                m_powder++;
                m_flakes[kept++] = flake;
                continue;
            }
            if (std::abs(steep) <= 0.45F) {
                drop(flake);
                continue;
            }
            flake.hops++;
            flake.vx = -std::copysign(9 + 9 * random(), steep);
            flake.vy = -(5 + 6 * random());
            flake.y = ground(flake.x) - 0.5F;
        }
        m_powder += flake.loose ? 1 : 0;
        m_flakes[kept++] = flake;
    }
    m_flakes.resize(kept);
    if (lies) {
        slide(dt);
        settle(dt);
        build(dt);
        live(dt, pointer, draught, gusty);
    }
}

// In a gust a little comes off the tops of the banks.
void Pile::blow(float dt, float gusty)
{
    if (columns() < 60 || std::abs(gusty) < 0.3F || random() > dt * 26 * std::abs(gusty))
        return;
    const int i = 17 + int(random() * float(columns() - 34));
    float& top = m_top[size_t(i)];
    if (top < 3 || top < (m_top[size_t(i - 16)] + m_top[size_t(i + 16)]) / 2 + 0.1F)
        return;
    const float y = m_height - top - 1;
    top -= 0.25F;
    for (int k = 0; k < 2; k++)
        toss(float(i) + 2 * random(), y, gusty * (28 + 26 * random()), -(3 + 7 * random()), false);
}

// Where it stands too steep a piece breaks off and tumbles down.
void Pile::slide(float dt)
{
    if (columns() < 20)
        return;
    for (int k = 0; k < 40; k++) {
        const int i = 3 + int(random() * float(columns() - 6));
        const float steep = slope(i);
        float& top = m_top[size_t(i)];
        if (std::abs(steep) < 0.72F || top < 4 || random() > dt * 9)
            continue;
        top -= 0.5F;
        toss(float(i), m_height - top - 1.5F, -std::copysign(8 + 8 * random(), steep), -(6 + 6 * random()), true);
    }
}

// Who pushes enough snow together from both sides, and leaves it alone for a moment, gets a snowman.
void Pile::build(float dt)
{
    if (m_man || m_still < 0.7F || m_still > 3)
        return;
    const auto cleared = [this](int i) { return m_top[size_t(i)] < m_full[size_t(i)] * kCleared; };
    float most = kHeap;
    int at = 0;
    for (int i = 30; i < columns() - 30; i++) {
        if (m_top[size_t(i)] < 6 || !cleared(i - 24) || !cleared(i - 28) || !cleared(i + 24) || !cleared(i + 28))
            continue;
        const float heap = std::accumulate(m_top.begin() + i - 9, m_top.begin() + i + 10, 0.0F);
        if (heap > most) {
            most = heap;
            at = i;
        }
    }
    if (at == 0)
        return;
    m_man = Snowman{ at, -kTall };
    m_age = m_fright = m_calm = 0;
    m_greets = 2.2F;
    for (int k = -11; k <= 11; k++) {
        float& top = m_top[size_t(at + k)];
        top = std::min(top, 4 - 0.15F * float(std::max(0, std::abs(k) - 4)));
    }
    for (int k = 0; k < 26; k++)
        toss(float(at) + (random() - 0.5F) * 18, m_height - 6 - 9 * random(), (random() - 0.5F) * 60, -(10 + 26 * random()), false);
}

// It comes up with a bounce and waves, waves again when the pointer comes by, looks after it, and jumps when it rushes past.
void Pile::live(float dt, std::optional<QPointF> pointer, float draught, float gusty)
{
    if (!m_man)
        return;
    Snowman& man = *m_man;
    m_age += dt;
    m_calm += dt;
    m_fright = std::max(0.0F, m_fright - dt);
    // It is not snowed in.
    for (int i = man.x - 4; i <= man.x + 4; i++)
        m_top[size_t(i)] = std::min(m_top[size_t(i)], 4.0F);
    const float to = pointer ? float(pointer->x()) - float(man.x) : 0;
    const bool by = pointer && std::abs(to) < 40 && float(pointer->y()) > m_height - 46;
    if (by && m_age > 1) {
        if (std::abs(draught) > 170 && m_fright <= 0)
            m_fright = 0.3F;
        else if (m_calm > 8)
            m_greets = 1.5F;
        m_calm = 0;
    }
    const bool waves = m_greets > 0 && m_age > 0.6F && m_fright <= 0;
    m_greets = std::max(0.0F, m_greets - dt);
    // A little too far, and back.
    const float still = std::min(1.0F, m_age / 0.45F) - 1;
    man.lift = m_fright > 0.12F ? 1 : int(std::lround(float(kTall) * (2.7F * still * still * still + 1.7F * still * still)));
    man.hat = m_fright > 0 ? 2 : m_age > 0.3F && m_age < 0.6F ? 1 : 0;
    man.startled = m_fright > 0;
    // It faces you while it waves, and looks after a pointer close to it. Otherwise it looks around now and then.
    const float turn = hashed(int(m_time / 2.9F), 5);
    if (waves)
        man.looks = 0;
    else if (pointer && std::abs(to) < 62)
        man.looks = std::abs(to) < 12 ? 0 : to < 0 ? -1 : 1;
    else
        man.looks = turn < 0.14F ? -1 : turn > 0.86F ? 1 : 0;
    man.leans = by ? man.looks : 0;
    man.arm = waves ? std::array{ 1, 2, 3, 2 }[size_t(m_time * 5.5F) % 4] : 0;
    man.scarf = std::abs(gusty) > 0.3F ? int(std::copysign(1.0F + float(int(m_time * 5) % 2), gusty)) : 0;
    man.blinks = m_fright <= 0 && std::fmod(m_time, 5.3F) < 0.14F;
}

// It flies apart, and nearly all of it is snow again. The hat comes down last.
void Pile::burst(float speed)
{
    const float x = float(m_man->x), foot = ground(x);
    m_man.reset();
    for (int k = 0; k < 46; k++) {
        toss(x + (random() - 0.5F) * 8, foot - 9 * random(), speed * (0.25F + 0.35F * random()) + (random() - 0.5F) * 60, -(12 + 34 * random()), k > 8);
        if (k < 7 && !m_flakes.empty())
            m_flakes.back().ink = k < 2 ? kCarrot : kScarf;
    }
    Flake hat;
    hat.x = x;
    hat.y = foot - 9;
    hat.vx = speed * 0.22F;
    hat.vy = -48;
    hat.hat = hat.loose = hat.lump = true;
    m_flakes.push_back(hat);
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
    // Slowly, it is a plough. Fast, the snow flies.
    const float brisk = std::min(1.0F, std::abs(speed) / 160);
    const int steps = std::clamp(int(std::ceil(std::abs(dx) / 3)), 1, 400);
    for (int q = 1; q <= steps; q++) {
        const float part = float(q) / float(steps);
        const float cx = float(from.x()) + dx * part, cy = float(from.y()) + dy * part;
        float taken = 0;
        if (m_man && moving && std::abs(cx - float(m_man->x)) < 9 && cy > ground(float(m_man->x)) - float(kTall) - 3)
            burst(speed);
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
        m_still = 0;
        if (std::abs(speed) >= 6) {
            const int way = speed > 0 ? 1 : -1;
            for (int k = 0; k < 7; k++) {
                const int i = int(std::lround(cx + float(way) * (kBroom + float(k))));
                if (i >= 0 && i < columns())
                    m_top[size_t(i)] = std::max(m_top[size_t(i)], std::min(m_top[size_t(i)] + taken * (0.48F - 0.08F * brisk) * float(7 - k) / 28, float(kMostHigh)));
            }
        }
        // The more is in the air, the less is added: it thins out over a long sweep and never stops halfway.
        m_dust = std::min(m_dust + taken * 0.24F * (0.45F + 0.55F * brisk) * (1 - float(m_powder) / float(kMostPowder)), 8.0F);
        while (m_dust > 0.8F && m_powder < kMostPowder) {
            m_dust -= 0.8F;
            const bool lump = random() < 0.35F;
            const float x = cx + (random() - 0.5F) * kBroom * 1.4F, y = std::min(ground(x), cy + 3) - 1 - 4 * random();
            const float along = speed * (lump ? 0.3F + 0.35F * random() : 0.2F + 0.4F * random()) + (random() - 0.5F) * 30;
            toss(x, y, along, -(lump ? 18 + 26 * random() + std::abs(speed) * 0.06F : 6 + 20 * random()), lump);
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
    // The bank behind shows in long stretches, not as crumbs on a floor that was just cleared.
    const auto hidden = [this, count](int i) { return m_now[size_t(count + i)] <= m_now[size_t(i)] + (m_now[size_t(i)] < 3 ? 1 : 0); };
    for (int from = 0; from < count;) {
        int to = from + 1;
        const bool none = hidden(from);
        while (to < count && hidden(to) == none)
            to++;
        if (none || (to - from < 8 && from > 0 && to < count))
            std::copy(m_now.begin() + from, m_now.begin() + to, m_now.begin() + count + from);
        from = to;
    }
    if (m_now == m_drawn && dark == m_dark && m_picture.width() == count && pile.snowman() == m_man)
        return false;
    std::swap(m_now, m_drawn);
    m_man = pile.snowman();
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
            // On a light page white alone has no edge: there a violet line runs along the top.
            const int deep = height - y - (dark ? 0 : 1);
            if (deep == 0) {
                rows[size_t(y)][i] = look[away > 0.25F ? 4 : 3];
                continue;
            }
            if (deep == 1) {
                rows[size_t(y)][i] = look[away > 0.25F ? 1 : 0];
                continue;
            }
            const float under = float(deep);
            const float v = 0.75F + (under - 2) * 0.36F + wave * smooth(1, 4, under) + away * 1.1F * (1 - smooth(1, 7, under));
            // Here and there it glitters, where the light still reaches.
            const bool glint = deep > 2 && deep < 6 && hashed(i, deep * 31 + 5) > 0.994F;
            rows[size_t(y)][i] = glint ? look[0] : shade(v + ordered(i, y) * 0.55F, 0, 5);
        }
    }
    if (m_man)
        stand(*m_man, rows);
    return true;
}

void Drift::stand(const Snowman& man, const std::array<QRgb*, size_t(kRows)>& rows) const
{
    const auto& look = m_dark ? kDark : kLight;
    const int left = man.x - 4, foot = std::max(0, m_drawn[size_t(man.x)] - 1);
    // Counted from its lower left. What is under the snow, or over the picture, is not to be seen.
    const auto dot = [&](int column, int row, QRgb ink) {
        const int x = left + column, y = foot + row + man.lift;
        if (row + man.lift >= 0 && y < kRows && x >= 0 && x < int(m_drawn.size() / 2))
            rows[size_t(y)][x] = ink;
    };
    // On a light page its sides have a line, as the banks have.
    const auto line = [&](const char* tones, int row, int aside) {
        for (int k = 0; k < 8; k++) {
            if (tones[k] == ' ')
                continue;
            const bool side = k == 0 || tones[k - 1] == ' ' || k == 7 || tones[k + 1] == ' ';
            const int tone = tones[k] == 'w' ? 0 : tones[k] == 'm' ? 1 : 2;
            dot(k + aside, row, look[size_t(m_dark || !side ? tone : tone == 2 ? 4 : 3)]);
        }
    };
    // What is under it has its shadow.
    if (foot > 0 && man.lift >= 0) {
        for (int x = std::max(0, left); x < std::min(left + 8, int(m_drawn.size() / 2)); x++)
            rows[size_t(foot - 1)][x] = look[m_dark ? 2 : 4];
    }
    // Its arms. The one on the side the scarf blows to hangs down, and it waves with the other.
    const int wind = man.scarf > 0 ? 1 : man.scarf < 0 ? -1 : 0, waving = wind > 0 ? -1 : 1;
    for (const int side : { -1, 1 }) {
        const auto arm = [&](int out, int row) { dot(side > 0 ? 7 + out : -out, row, kStick); };
        arm(1, 3);
        arm(2, side == wind ? 2 : 4);
        if (side == waving && man.arm > 0) {
            arm(man.arm == 1 ? 2 : 3, 5);
            arm(1 + man.arm, 6);
        }
    }
    for (int row = 0; row < int(kBody.size()); row++)
        line(kBody[size_t(row)], row, 0);
    // The scarf's end hangs right of the buttons.
    dot(3 + std::min(man.looks, 0), 1, kEye);
    dot(3 + std::min(man.looks, 0), 3, kEye);
    for (int row = 0; row < int(kHead.size()); row++)
        line(kHead[size_t(row)], row + 5, man.leans);
    for (int k = 1; k < 7; k++)
        dot(k, 4, k > 4 ? kFold : kScarf);
    if (man.scarf == 0) {
        dot(5, 3, kScarf);
        dot(5, 2, kFold);
    } else {
        const auto tail = [&](int out, int row, QRgb ink) { dot(wind > 0 ? 7 + out : -out, row, ink); };
        tail(0, 4, kScarf);
        tail(1, 4, kScarf);
        tail(2, std::abs(man.scarf) == 1 ? 4 : 5, kScarf);
        tail(3, 5, kFold);
    }
    const int face = man.leans + man.looks;
    // Looking aside, the eye further off is closer to the other one.
    for (const int k : { man.looks < 0 ? 3 : 2, man.looks > 0 ? 4 : 5 }) {
        dot(k + face, 6, man.blinks ? look[m_dark ? 3 : 5] : kEye);
        if (man.startled)
            dot(k + face, 7, kEye);
    }
    if (man.looks == 0) {
        dot(3 + face, 5, kCarrot);
        dot(4 + face, 5, kTip);
        dot(1 + face, 5, kCheek);
        dot(6 + face, 5, kCheek);
    } else {
        const int from = man.looks > 0 ? 4 : 3;
        dot(from + face, 5, kCarrot);
        dot(from + face + man.looks, 5, kCarrot);
        dot(from + face + 2 * man.looks, 5, kTip);
    }
    const int brim = 8 + man.hat;
    const QRgb hat = m_dark ? kHatDark : kHatLight;
    for (int k = 2; k < 6 && man.startled; k++)
        dot(k + man.leans, 8, look[1]);
    for (int k = 0; k < 8; k++)
        dot(k + man.leans, brim, hat);
    for (int k = 2; k < 6; k++) {
        dot(k + man.leans, brim + 1, k > 3 ? kFold : kScarf);
        dot(k + man.leans, brim + 2, k == 2 ? kShine : hat);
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
    // From that corner.
    void block(float x, float y, float wide, float high) { box(whole(x), whole(y), wide, high, m_alpha); }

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
    const bool busy = (m_moved.isValid() && m_moved.elapsed() < 900) || scene().pile.powder() > 40;
    const float every = std::max(1.0F, std::floor(rate / (busy ? 60.0F : 30.0F) + 0.2F));
    float dt = float(m_since.nsecsElapsed()) / 1e9F;
    // How long it takes from asking for a picture to getting one differs from system to system and from screen to screen. So
    // it learns when to ask: a little earlier after one that came too late, a little later after one that came too early.
    if (every >= 2 && dt < 0.2F) {
        const float came = dt * rate;
        if (came > every + 0.5F)
            m_ask -= 0.12F;
        else if (came < every - 0.5F)
            m_ask += 0.2F;
        m_ask = std::clamp(m_ask, 0.0F, every - 0.3F);
    }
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
    m_clock.start(every < 2 ? 0 : int(m_ask * 1000 / rate));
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
    // Other hills every day.
    if (pile.columns() == 0)
        pile.shape(int(QDate::currentDate().toJulianDay() % 100000));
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
        // The colours of what lies there: violet far behind, paler close by. What the pointer throws up is as white as the edge.
        const QColor behind = snow->m_dark ? QColor(0x96, 0x87, 0xce) : QColor(0xc0, 0xb4, 0xe4);
        const QColor before = snow->m_dark ? (m_of ? QColor(0xd3, 0xc8, 0xf3) : QColor(0xf4, 0xf0, 0xfe)) : QColor(0x94, 0x83, 0xcc);
        Brush brush(m_points, w, h, ratio);
        for (const Flake& f : scene().pile.flakes()) {
            if (f.loose == (m_of != nullptr))
                continue;
            float alpha = f.alpha * snow->m_shown * (snow->m_dark || f.loose ? 1.0F : 1.35F);
            // Where nothing lies it is gone before it reaches the edge.
            if (!snow->m_lies)
                alpha *= std::clamp((h - f.y * cell) / 90, 0.0F, 1.0F);
            if (alpha < 0.02F)
                continue;
            const float close = std::min(1.0F, f.depth * 1.2F);
            const auto tone = [close](int from, int to) { return int(float(from) + float(to - from) * close); };
            brush.colour(QColor(tone(behind.red(), before.red()), tone(behind.green(), before.green()), tone(behind.blue(), before.blue())), alpha);
            if (f.hat) {
                const float x = f.x * cell, y = f.y * cell;
                brush.colour(QColor::fromRgb(snow->m_dark ? kHatDark : kHatLight), alpha);
                brush.block(x - 4 * cell, y - cell, 8 * cell, cell);
                brush.block(x - 2 * cell, y - 3 * cell, 4 * cell, cell);
                brush.colour(QColor::fromRgb(kScarf), alpha);
                brush.block(x - 2 * cell, y - 2 * cell, 4 * cell, cell);
                continue;
            }
            if (f.ink != 0)
                brush.colour(QColor::fromRgb(f.ink), alpha);
            brush.square(f.x * cell, f.y * cell, f.side);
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
