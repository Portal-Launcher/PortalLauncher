// SPDX-License-Identifier: GPL-3.0-only
#include "MakeWay.h"

#include <algorithm>

namespace Net {

namespace {
// A measurement covers this long. A longer silence in it means there was nothing to fetch, which says nothing about the line.
constexpr qint64 MEASURE_MS = 2000;
constexpr qint64 SILENCE_MS = 500;
// After a change, long enough for the line to show what it made of it.
constexpr qint64 SLOWER_EVERY_MS = 4000;
constexpr qint64 FASTER_EVERY_MS = 10000;
}  // namespace

void MakeWay::setPlay(Play play, qint64 nowMs)
{
    if (play == m_play)
        return;
    m_play = play;
    if (play == Play::None)
        m_full = false;
    if (play == Play::Together) {
        m_shared = half() > 0 ? std::min(SHARED, half()) : SHARED;
        m_changedAt = nowMs;
    }
}

void MakeWay::passed(qint64 bytes, qint64 nowMs)
{
    if (bytes <= 0)
        return;
    if (m_since < 0 || nowMs - m_last > SILENCE_MS) {
        m_since = nowMs;
        m_bytes = 0;
    }
    m_last = nowMs;
    m_bytes += bytes;
    const qint64 span = nowMs - m_since;
    if (span < MEASURE_MS)
        return;
    const qint64 speed = m_bytes * 1000 / span;
    // A slow server or a row of small files says little, so a lower number only counts for a part.
    m_best = speed >= m_best ? speed : (m_best * 9 + speed) / 10;
    m_since = nowMs;
    m_bytes = 0;
}

void MakeWay::felt(bool busy, qint64 nowMs)
{
    if (m_play != Play::Together || nowMs - m_changedAt < (busy ? SLOWER_EVERY_MS : FASTER_EVERY_MS))
        return;
    m_changedAt = nowMs;
    const qint64 most = std::max(FLOOR, half() > 0 ? half() : UNKNOWN / 2);
    m_shared = busy ? std::max(FLOOR, m_shared / 2) : std::min(most, m_shared + m_shared / 4);
}

qint64 MakeWay::half() const
{
    return m_best > 0 ? std::max(FLOOR, m_best / 2) : 0;
}

qint64 MakeWay::rate() const
{
    if (m_full)
        return 0;
    switch (m_play) {
        case Play::None:
            return 0;
        case Play::Alone:
            return half() > 0 ? half() : UNKNOWN;
        case Play::Together:
            return m_shared;
    }
    return 0;
}

}  // namespace Net
