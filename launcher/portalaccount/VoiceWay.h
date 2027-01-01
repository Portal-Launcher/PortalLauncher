// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

#include <functional>

class QUdpSocket;

namespace PortalAccount {

// Voice chat mods talk beside the game, over UDP, at a port of their own: the mod in the host's game tells the one in
// the friend's game which port that is, and the friend's game then speaks to that port at the address it plays on. On a
// friend's way that address is 127.0.0.1, where nobody listens. These carry it.

// The voice ports worth telling a friend, out of all the UDP ports the game has open. The one with the world's own
// number comes first: Simple Voice Chat moves there when a world is opened.
QList<quint16> voicePorts(const QList<quint16>& open, quint16 world);
// All UDP ports a program on this PC listens at for more than itself. Empty when the system does not say.
QList<quint16> udpPortsOf(qint64 pid);
// Whether a voice chat mod is in this mods folder, going by the names of the files. Without one nothing is carried.
bool hasVoiceMod(const QString& modsFolder);

// What the host's launcher tells the friend's about it. An older Portal reads past it.
QByteArray tellVoice(const QList<quint16>& ports);
// Nothing when the words are about something else.
bool readVoice(const QByteArray& words, QList<quint16>& ports);

// One end of it. `send` puts a packet on the line, which may lose it: a word that comes late is worse than one that
// does not come. Lives on the link's thread.
class VoiceWay : public QObject {
    Q_OBJECT
   public:
    enum class End { Host, Friend };
    static constexpr int kMostPorts = 4;
    // One for each socket of the friend's game. It has one or two.
    static constexpr int kMostTalkers = 8;
    static constexpr qsizetype kLongest = 8 * 1024;

    VoiceWay(End end, std::function<void(const QByteArray&)> send, QObject* parent);

    // Host: where packets may go, and nowhere else. Friend: where the game will speak to. Returns what could not be taken.
    QList<quint16> setPorts(const QList<quint16>& ports);
    QList<quint16> ports() const { return m_ports; }
    // A packet from the other launcher.
    void take(const QByteArray& packet);

   private:
    void fromGame(quint16 port);
    void fromWorld(quint32 key);
    QUdpSocket* talker(quint16 port, quint16 who);

    struct Talker {
        QUdpSocket* socket = nullptr;
        qint64 last = 0;
    };

    End m_end;
    std::function<void(const QByteArray&)> m_send;
    QList<quint16> m_ports;
    // Friend: one socket for each port, and who of this PC spoke to it.
    QHash<quint16, QUdpSocket*> m_ears;
    QHash<quint16, QSet<quint16>> m_heard;
    // Host: port << 16 | the friend's own port. Each has a socket of its own, so the mod can tell them apart.
    QHash<quint32, Talker> m_talkers;
    QElapsedTimer m_clock;
    QByteArray m_packet;
};

}  // namespace PortalAccount
