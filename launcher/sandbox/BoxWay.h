// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

#include "WayPipe.h"

class QTcpServer;
class QTcpSocket;
class QUdpSocket;

namespace Sandbox {

// What goes between a game in its box and programs outside of it on this PC: Windows lets nothing through on 127.0.0.1. The agent in
// the game (Way.java) has the other end.
//
//  - The game connects to something on this PC: a friend's world that Portal brings here, the launcher's own ports, or a Minecraft
//    server the player runs. Nothing else: other programs listen here too, and think everybody who can is the player.
//  - A friend comes into the game's world: doorTo() is a port out here that leads to the one in there.
//  - Voice, the same two ways.
//  - What the agent tells and asks (said()).
//
// Main thread, except the static ones.
class BoxWay : public QObject {
    Q_OBJECT
   public:
    explicit BoxWay(QObject* parent = nullptr);
    ~BoxWay() override;

    bool open(const QString& box, QString* why = nullptr);
    QString agentOption() const;
    // Whose ports are its own.
    void setPid(qint64 pid) { m_pid = pid; }
    bool connected() const { return m_hello; }

    // A port of the launcher's that this game may reach.
    void lend(quint16 port) { m_lent.insert(port); }
    // The same for a friend's world: whichever game goes there is the one visiting.
    static void lendWorld(quint16 port);

    // Out here for the world at this port in there. 0 when none could be had. Only letIn() connections get through.
    quint16 doorTo(quint16 port);
    void letIn(quint16 from) { m_expected.insert(from); }

    // Voice, for the game that hosts: packets sent to the door arrive at the port in there.
    void openVoice(const QList<quint16>& ports);
    // That door, 0 when the port is no boxed game's. Any thread.
    static quint16 voiceDoor(quint16 port);
    // Voice, for the game that visits: whether one in a box is at a friend's, and what it sends to `port` in there coming out
    // to `to` here. Any thread.
    static bool visiting();
    static void hearFor(quint16 port, quint16 to);

    // A question for the agent; the answer is said() with the same first word.
    void ask(const QStringList& words);

    static constexpr int kMostChannels = 64;
    static constexpr qint64 kWindow = 512 * 1024;

   signals:
    void said(const QStringList& words);
    // The game wanted this port and did not get it.
    void refused(quint16 port);
    void gone();

   private:
    struct Line {
        QPointer<QTcpSocket> socket;
        // Sent and not yet taken by the other end.
        qint64 out = 0;
        bool open = false;
    };
    struct Voice {
        QUdpSocket* socket = nullptr;
        // Where its packets go out here, and for a door who sent them.
        quint16 to = 0;
        qint64 last = 0;
    };

    void heard(const QByteArray& bytes);
    void frame(char kind, quint32 line, const QByteArray& rest);
    void send(char kind, quint32 line, const QByteArray& rest = {});
    void wanted(quint32 line, quint16 port);
    void reach(quint32 line, quint16 port);
    void adopt(quint32 line, QTcpSocket* socket);
    void pump(quint32 line);
    void drop(quint32 line, bool tell);
    void packetIn(quint32 line, const QByteArray& packet);
    void knocked(QTcpServer* server, quint16 port);
    bool listensItself(quint16 port) const;

    std::unique_ptr<WayPipe> m_pipe;
    QByteArray m_buffer;
    bool m_hello = false;
    qint64 m_pid = 0;
    quint32 m_next = 2;
    QHash<quint32, Line> m_lines;
    QSet<quint16> m_lent;
    QSet<quint16> m_servers;
    QSet<quint16> m_expected;
    QHash<quint16, QTcpServer*> m_doors;
    // By the port in the game.
    QHash<quint16, QUdpSocket*> m_voiceDoors;
    // Who sends through a door (port in the game << 16 | sender), and the line that is theirs.
    QHash<quint32, quint32> m_talkers;
    QHash<quint32, Voice> m_voices;
    // By the port in the game: where it goes out here.
    QHash<quint16, quint16> m_ears;
};

}  // namespace Sandbox
