// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

class QTcpServer;
class QTcpSocket;

// The launcher's end of World.java: knows whether a singleplayer world is being played in one running
// game, and can open it for friends. The game connects to a port on 127.0.0.1 with a token made for
// this start, so no other program can pose as it.
class AgentWorld : public QObject {
    Q_OBJECT

   public:
    explicit AgentWorld(QObject* parent = nullptr);

    bool listen();
    // What the agent is told on the command line.
    QString agentOptions() const;

    bool playing() const { return m_playing; }
    // Where the world listens on this PC, 0 while it is closed.
    quint16 port() const { return m_port; }
    // Answers with opened() or failed(). At once when it is open already.
    void open();

   signals:
    // A world was entered or left.
    void playingChanged();
    // The world listens at this port, on 127.0.0.1 and nowhere else: the game looked before it said so.
    void opened(quint16 port);
    // The word the game gave for it, or "no-game" and "bad-port" from here. Two of them say that the world
    // came to listen on the whole network: "not-local" when the game closed it again, "exposed" when it
    // could not, and then it stays open to the network until the world is left.
    void failed(const QString& reason);

   private:
    void connection();
    void line(const QString& text);
    void left();

    QTcpServer* m_server;
    QTcpSocket* m_socket = nullptr;
    QByteArray m_buffer;
    QString m_token;
    bool m_known = false;
    bool m_playing = false;
    quint16 m_port = 0;
};
