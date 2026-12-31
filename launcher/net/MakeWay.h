// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QtGlobal>

namespace Net {

// How fast downloads go while somebody plays, when no limit is set by hand. What fills a line up is felt in a game on it
// long before the download is done, so they keep to a part of what the line can do, and to a small one when the game
// needs the line itself. Knows nothing of games or files: SpeedLimit asks, GameWay tells.
class MakeWay {
   public:
    // Alone: a game is up that does not need the line. Together: one on a server, or in a world with friends.
    enum class Play { None, Alone, Together };

    // Less than this only makes a download last without helping the game any more.
    static constexpr qint64 FLOOR = 256 * 1024;
    // With others, to begin with.
    static constexpr qint64 SHARED = 1024 * 1024;
    // Alone, while nothing was downloaded yet that would say how fast the line is.
    static constexpr qint64 UNKNOWN = 4 * 1024 * 1024;

    void setPlay(Play play, qint64 nowMs);
    Play play() const { return m_play; }
    // "Full speed this time": until the last game closes.
    void setFull(bool full) { m_full = full && m_play != Play::None; }
    bool full() const { return m_full; }

    // Something came in while nothing held it back: that is what the line can do.
    void passed(qint64 bytes, qint64 nowMs);
    // How the line to the others is right now, where Portal can tell. Slower at once, faster in small steps.
    void felt(bool busy, qint64 nowMs);

    // Bytes a second, 0 for no limit.
    qint64 rate() const;

   private:
    // Half of what the line can do, 0 while that is not known.
    qint64 half() const;

    Play m_play = Play::None;
    bool m_full = false;
    qint64 m_shared = 0;
    qint64 m_changedAt = 0;

    qint64 m_best = 0;
    qint64 m_bytes = 0;
    qint64 m_since = -1;
    qint64 m_last = 0;
};

}  // namespace Net
