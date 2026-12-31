// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

#include "MakeWay.h"

namespace Net {

// How much may be read by when: a bucket that fills at the limit's speed. What had to be taken at once (a
// small file arrives whole) is owed, and paid back before anything else is read or asked for.
class Bucket {
   public:
    // Bytes a second; 0 is no limit.
    void setRate(qint64 perSecond, qint64 nowMs);
    qint64 rate() const { return m_rate; }
    // How much may be read now. Never negative.
    qint64 allowed(qint64 nowMs);
    void spend(qint64 bytes, qint64 nowMs);
    // How long until what is owed has been paid back, 0 when nothing is.
    int owedMs(qint64 nowMs);

   private:
    void fill(qint64 nowMs);

    qint64 m_rate = 0;
    double m_held = 0;
    qint64 m_at = 0;
};

// The speed limit for downloads: the one from Settings, or without one the room a game leaves them (MakeWay). One for
// the whole launcher: every file being fetched shares it, in turns, whichever job it belongs to. Lives on the interface's thread, where downloads are read.
class SpeedLimit : public QObject {
    Q_OBJECT

   public:
    using Reader = std::function<qint64(qint64)>;

    static SpeedLimit* get();

    // A limit is chosen in Settings, whether or not it holds right now ("while a game runs"), or a game is up. Files
    // are then asked for in the way that can be slowed down part way.
    bool chosen() const { return m_chosen > 0 || m_way.play() != MakeWay::Play::None; }
    // Bytes a second that hold right now; 0 for none.
    qint64 inForce() const { return m_bucket.rate(); }

    // What GameWay finds out about the games that are up. A limit set by hand is left as it is.
    void setPlay(MakeWay::Play play);
    void felt(bool busy);
    // Somebody waits for a game to start, or for the mods they need to join: that goes first, and at full speed.
    void setStarting(bool starting);
    void setWaited(bool waited);
    // Downloads make way for a game by themselves right now, or would if they had not been let go.
    bool makingWay() const { return m_chosen == 0 && m_way.play() != MakeWay::Play::None; }
    // Not this time: until the last game closes.
    void setFull(bool full);
    bool full() const { return m_way.full(); }
    // Something was read that nothing held back.
    void passed(qint64 bytes);

    // `reader` is called when it is its turn, with how many bytes it may read, and says how many it read.
    void queue(QObject* owner, Reader reader);
    void spend(qint64 bytes);
    int owedMs();
    // Something was read within that time, so a file still waiting for its turn is only waiting.
    bool movedWithin(int ms) const;
    void moved();

   signals:
    void changed();
    // makingWay or full.
    void wayChanged();

   private:
    explicit SpeedLimit(QObject* parent);
    void read();
    void apply();
    void turn();
    static qint64 now();

    struct Waiting {
        QPointer<QObject> owner;
        Reader reader;
    };
    QList<Waiting> m_waiting;
    QTimer m_turns;
    Bucket m_bucket;
    MakeWay m_way;
    bool m_starting = false;
    bool m_waited = false;
    qint64 m_chosen = 0;
    qint64 m_movedAt = 0;
};

}  // namespace Net
