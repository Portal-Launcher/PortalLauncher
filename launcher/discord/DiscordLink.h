// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "DiscordFrames.h"

class QLocalSocket;

namespace PortalDiscord {

// The connection to the Discord app on this PC. It is told what to show, and sees to the rest:
// finding Discord, finding it again after it restarts, keeping updates far enough apart, and
// sending a simpler card when Discord refuses the full one.
//
// With nothing to show it holds no socket and runs no timer. It never asks Discord for anything
// but the status: no sign-in, no events, nothing that could appear over a game.
class Link : public QObject {
    Q_OBJECT

   public:
    enum class Status {
        // Nothing to show, so nobody is being talked to.
        Idle,
        // Discord is not running, or has not answered yet. It is tried again by itself.
        Waiting,
        Live,
        // Discord does not know the application ID. Not tried again with the same one.
        Refused
    };

    explicit Link(QObject* parent = nullptr);
    ~Link() override;

    // The same activity twice: as it should look, and the plain one to fall back on.
    void show(const QString& applicationId, const QJsonObject& full, const QJsonObject& plain);
    // Takes the status down at once and hangs up. With `wait` the words are out before this returns, for the
    // moment before the launcher closes; a fraction of a second at most.
    void clear(bool wait = false);
    // Something happened that makes Discord being there more likely: look now instead of after the pause.
    void nudge();

    Status status() const { return m_status; }

   signals:
    void statusChanged();

   private:
    enum class Phase { Idle, Connecting, Greeting, Live, Pausing };

    void look();
    void tryNext();
    void greet();
    void read();
    void handle(const Frame& frame);
    void answered(const QJsonObject& message);
    void closedByDiscord(const QJsonObject& reason);
    void lost(int attempt);
    void pause();
    void drop();
    void sendNow();
    void write(Op op, const QByteArray& body);
    void setStatus(Status status);

    QLocalSocket* m_socket = nullptr;
    FrameReader m_reader;
    Phase m_phase = Phase::Idle;
    Status m_status = Status::Idle;
    // Counts sockets, so a late word from one that was given up on is told apart.
    int m_attempt = 0;
    QStringList m_places;
    int m_failures = 0;

    QString m_applicationId;
    QString m_refusedId;
    QJsonObject m_full;
    QJsonObject m_plain;
    // What Discord was last told over this connection, and under which number.
    QJsonObject m_sent;
    QString m_sentNonce;
    qint64 m_nonce = 0;
    // The card that is up was refused in full, or too many were.
    bool m_sendPlain = false;
    int m_refusals = 0;

    Pacer m_pacer;
    QElapsedTimer m_clock;
    // Runs while a look is due, while Discord owes an answer to the greeting, or never.
    QTimer m_wake;
    // Runs while an update waits for its turn.
    QTimer m_turn;
};

}  // namespace PortalDiscord
