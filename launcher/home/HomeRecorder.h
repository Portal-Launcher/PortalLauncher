// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>

#include "HomeSessions.h"

namespace Portal::Home {

// Writes down every game session that ends, whichever window is open. It lives as
// long as the program does, not as long as the window: the game keeps running
// when the window is closed, and its end still has to be recorded.
class SessionRecorder : public QObject {
    Q_OBJECT

   public:
    // The one recorder, made on first use. `path` only matters for that first call.
    static SessionRecorder* ensure(const QString& path);

    const SessionLog& log() const { return m_log; }

   signals:
    void recorded();

   private:
    explicit SessionRecorder(const QString& path, QObject* parent);

    void attach();
    void gameChanged(bool up);

    SessionLog m_log;
    SessionTracker m_tracker;
    static QPointer<SessionRecorder> s_instance;
};

}  // namespace Portal::Home
