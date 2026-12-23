// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QtGlobal>

#include <memory>

// How much of a session somebody had their hands on the game. Only lengths of time are ever kept: not a key, not where
// a pointer was, not when.
namespace Portal::Lifetime {

// Seconds without a key, a click, a movement or a stick after which the hands are off, counted from the last one. A
// quest book and a slow fishing rod are well inside it.
constexpr qint64 kHandsOffAfter = 5 * 60;

// Turns looks, every few seconds, into time with hands on and off.
class Hands {
   public:
    struct Piece {
        qint64 at = 0;  // ms since 1970, when it ended
        qint64 on = 0;  // ms
        qint64 off = 0;
    };

    // One look: when it is, how long since the look before, whether the game is in front, and how long nothing has been
    // touched (all in ms). A gap much longer than looks are apart is not judged: the PC slept. `blind`: a controller is
    // there whose sticks nobody can ask for, so a long quiet says nothing, and is neither hands on nor off.
    void look(qint64 now, qint64 since, bool front, qint64 untouched, bool blind = false);
    // The game is over, or went to the back.
    void settle(qint64 now);
    // What lies between two times, taken out.
    Piece take(qint64 from, qint64 to);

    static constexpr qint64 kLookEvery = 15 * 1000;

   private:
    void judge(qint64 now, qint64 quiet);

    QList<Piece> m_pieces;
    // In front and untouched for this long; not judged yet.
    qint64 m_quiet = 0;
    bool m_blind = false;
};

// The last thing touched on this PC, and which program is in front, asked of the system. Null where the system does not
// say: then nothing is measured, and nothing is guessed.
class HandsSource {
   public:
    virtual ~HandsSource() = default;
    // ms since anything was touched; -1 when it cannot be told just now.
    virtual qint64 untouched() = 0;
    virtual bool inFront(qint64 pid) = 0;
    // A controller is connected that `untouched` knows nothing of.
    virtual bool blind() = 0;

    static std::unique_ptr<HandsSource> make();
};

}  // namespace Portal::Lifetime
