// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QThreadPool>
#include <QTimer>

#include <functional>
#include <utility>

#include "HomeSessions.h"

class BaseInstance;

namespace Portal::Home {

// Counts the time played, for the play history and for each instance's own total. It is made when Portal starts and
// lives as long as the program does, with or without a window, so no game is up without it.
//
// While a game is up it looks once a minute and writes down how far the session is, in a small file next to the
// history. When Portal or the PC goes down with the game, the next start keeps the session up to that mark. A PC that
// sleeps with the game open ends one session and begins another when it wakes up.
class SessionRecorder : public QObject {
    Q_OBJECT

   public:
    // The one recorder of the launcher, made on first use.
    static SessionRecorder* ensure();
    // For the launcher there is the one ensure() gives. A test makes its own.
    explicit SessionRecorder(const QString& path, QObject* parent = nullptr);

    using Finder = std::function<BaseInstance*(const QString& id)>;

    // Hears of this instance's games from now on. Again for the same one does nothing.
    void watch(BaseInstance* instance);
    // The instances are there: sessions the last run left open are kept, and what could not be is tried again later.
    void recover(const Finder& find);
    // Portal is closing: a game that stays up is written down as far as it is.
    void closing();
    // Once a minute while a game is up.
    void look();

    const SessionLog& log() const { return m_log; }

    void setClock(std::function<SessionTracker::Moment()> clock) { m_clock = std::move(clock); }

   signals:
    void recorded();

   private:
    void gameChanged(bool up);
    void asideChanged(bool aside);
    void begin(BaseInstance* instance);
    // Hands a stretch that is over to the history and to the instance's total. `instance` is null when it is gone.
    void settle(Stretch stretch, BaseInstance* instance);
    void settleWaiting();
    // Tells the instance what is under way, for the total it shows meanwhile.
    void show(const QString& id);
    bool takeMarks(const QByteArray& data);
    void mark();
    // Looks go on for as long as there is something to look at.
    void rest();

    SessionLog m_log;
    SessionTracker m_tracker;
    QHash<QString, QPointer<BaseInstance>> m_playing;
    // Over, but not in the history file or not in the instance's total yet.
    QList<Stretch> m_waiting;
    Finder m_find;

    KeptFile m_marks;
    // What the marks file says; null while that is not known.
    QByteArray m_marked;
    // One at a time, so an older mark never lands on a newer one.
    QThreadPool m_writer;

    QElapsedTimer m_steady;
    std::function<SessionTracker::Moment()> m_clock;
    QTimer m_looks;
    static QPointer<SessionRecorder> s_instance;
};

}  // namespace Portal::Home
