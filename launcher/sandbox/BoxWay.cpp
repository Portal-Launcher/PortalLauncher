// SPDX-License-Identifier: GPL-3.0-only
#include "BoxWay.h"

#include <QDateTime>
#include <QHostAddress>
#include <QMutex>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QtEndian>

#include <algorithm>
#include <utility>

#include "ui/pages/instance/ServerPingTask.h"

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2ipdef.h>

#include <windows.h>

#include <iphlpapi.h>
#endif

namespace Sandbox {

namespace {

constexpr qsizetype kHead = 9;
constexpr qsizetype kLongestFrame = 128 * 1024;
constexpr qsizetype kPiece = 32 * 1024;
constexpr int kMostVoices = 32;
// A server on this PC answers at once.
constexpr int kPingMs = 2000;

// What the threads of the friends' links ask about.
QMutex s_lock;
QSet<quint16> s_worlds;
QHash<quint16, quint16> s_voiceDoors;
BoxWay* s_visitor = nullptr;

QByteArray ofPort(quint16 port)
{
    QByteArray out(2, Qt::Uninitialized);
    qToBigEndian(port, out.data());
    return out;
}

const QHostAddress& here()
{
    static const QHostAddress address(QHostAddress::LocalHost);
    return address;
}

}  // namespace

BoxWay::BoxWay(QObject* parent) : QObject(parent) {}

BoxWay::~BoxWay()
{
    // First, so nothing more comes in.
    m_pipe.reset();
    const QMutexLocker lock(&s_lock);
    if (s_visitor == this)
        s_visitor = nullptr;
    for (auto it = m_voiceDoors.cbegin(); it != m_voiceDoors.cend(); ++it)
        s_voiceDoors.remove(it.key());
}

bool BoxWay::open(const QString& box, QString* why)
{
    m_pipe = std::make_unique<WayPipe>([this](const QByteArray& bytes) { QMetaObject::invokeMethod(this, [this, bytes] { heard(bytes); }, Qt::QueuedConnection); });
    if (m_pipe->open(box, why))
        return true;
    m_pipe.reset();
    return false;
}

QString BoxWay::agentOption() const
{
    return m_pipe ? QStringLiteral("way=") + m_pipe->name() : QString();
}

void BoxWay::lendWorld(quint16 port)
{
    const QMutexLocker lock(&s_lock);
    s_worlds.insert(port);
}

quint16 BoxWay::voiceDoor(quint16 port)
{
    const QMutexLocker lock(&s_lock);
    return s_voiceDoors.value(port);
}

bool BoxWay::visiting()
{
    const QMutexLocker lock(&s_lock);
    return s_visitor != nullptr;
}

void BoxWay::hearFor(quint16 port, quint16 to)
{
    const QMutexLocker lock(&s_lock);
    BoxWay* way = s_visitor;
    if (!way)
        return;
    QMetaObject::invokeMethod(way, [way, port, to] {
        way->m_ears.insert(port, to);
        way->send('E', 0, ofPort(port));
    }, Qt::QueuedConnection);
}

void BoxWay::ask(const QStringList& words)
{
    send('T', 0, words.join(QChar(u'\0')).toUtf8());
}

void BoxWay::send(char kind, quint32 line, const QByteArray& rest)
{
    if (!m_pipe)
        return;
    QByteArray out(kHead, Qt::Uninitialized);
    out[0] = kind;
    qToBigEndian(line, out.data() + 1);
    qToBigEndian(static_cast<quint32>(rest.size()), out.data() + 5);
    m_pipe->send(out + rest);
}

void BoxWay::heard(const QByteArray& bytes)
{
    if (bytes.isEmpty()) {
        m_pipe.reset();
        const QList<quint32> lines = m_lines.keys();
        for (const quint32 line : lines)
            drop(line, false);
        {
            const QMutexLocker lock(&s_lock);
            if (s_visitor == this)
                s_visitor = nullptr;
        }
        emit gone();
        return;
    }
    m_buffer += bytes;
    qsizetype at = 0;
    while (m_pipe && m_buffer.size() - at >= kHead) {
        const char* head = m_buffer.constData() + at;
        const auto size = static_cast<qsizetype>(qFromBigEndian<quint32>(head + 5));
        if (size > kLongestFrame) {
            // Not the agent's words any more.
            heard({});
            return;
        }
        if (m_buffer.size() - at < kHead + size)
            break;
        const char kind = *head;
        const auto line = qFromBigEndian<quint32>(head + 1);
        const QByteArray rest = m_buffer.mid(at + kHead, size);
        at += kHead + size;
        frame(kind, line, rest);
    }
    m_buffer.remove(0, at);
}

void BoxWay::frame(char kind, quint32 line, const QByteArray& rest)
{
    const quint16 port = rest.size() >= 2 ? qFromBigEndian<quint16>(rest.constData()) : quint16(0);
    switch (kind) {
        case 'H':
            m_hello = true;
            break;
        case 'T': {
            const QStringList words = QString::fromUtf8(rest).split(QChar(u'\0'));
            emit said(words);
            break;
        }
        case 'O':
            // Its own numbers are the odd ones.
            if ((line & 1) == 0 || m_lines.contains(line) || m_lines.size() >= kMostChannels || port == 0)
                send('N', line);
            else
                wanted(line, port);
            break;
        case 'Y': {
            const auto it = m_lines.find(line);
            if (it == m_lines.end())
                break;
            it->open = true;
            pump(line);
            break;
        }
        case 'D': {
            const auto it = m_lines.find(line);
            if (it != m_lines.end() && it->socket) {
                // More than it was told there is room for.
                if (it->socket->bytesToWrite() > kWindow + kLongestFrame)
                    drop(line, true);
                else
                    it->socket->write(rest);
            }
            break;
        }
        case 'A': {
            const auto it = m_lines.find(line);
            if (it != m_lines.end() && rest.size() == 4) {
                it->out = std::max<qint64>(0, it->out - qFromBigEndian<quint32>(rest.constData()));
                pump(line);
            }
            break;
        }
        case 'N':
        case 'X':
            if (m_lines.contains(line))
                drop(line, false);
            break;
        case 'P':
            packetIn(line, rest);
            break;
        default:
            break;
    }
}

bool BoxWay::listensItself([[maybe_unused]] quint16 port) const
{
#ifdef Q_OS_WIN
    if (m_pid <= 0)
        return false;
    for (const ULONG family : { ULONG(AF_INET), ULONG(AF_INET6) }) {
        DWORD size = 0;
        GetExtendedTcpTable(nullptr, &size, FALSE, family, TCP_TABLE_OWNER_PID_LISTENER, 0);
        QByteArray room(static_cast<qsizetype>(size) + 2048, Qt::Uninitialized);
        size = static_cast<DWORD>(room.size());
        if (GetExtendedTcpTable(room.data(), &size, FALSE, family, TCP_TABLE_OWNER_PID_LISTENER, 0) != NO_ERROR)
            continue;
        const auto mine = [&](const auto* table) {
            for (DWORD i = 0; i < table->dwNumEntries; i++) {
                if (static_cast<qint64>(table->table[i].dwOwningPid) == m_pid && ntohs(static_cast<u_short>(table->table[i].dwLocalPort)) == port)
                    return true;
            }
            return false;
        };
        if (family == AF_INET ? mine(reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(room.constData())) : mine(reinterpret_cast<const MIB_TCP6TABLE_OWNER_PID*>(room.constData())))
            return true;
    }
#endif
    return false;
}

// The game wants to go to a port of this PC.
void BoxWay::wanted(quint32 line, quint16 port)
{
    if (listensItself(port)) {
        // It is in there with it, and needs nobody in between.
        send('L', line);
        return;
    }
    {
        const QMutexLocker lock(&s_lock);
        if (s_worlds.contains(port)) {
            s_visitor = this;
            m_lent.insert(port);
        }
    }
    if (m_lent.contains(port) || m_servers.contains(port)) {
        reach(line, port);
        return;
    }
    // Held, so the number is not used twice meanwhile.
    m_lines.insert(line, {});
    auto* ping = new ServerPingTask(QStringLiteral("127.0.0.1"), port, kPingMs);
    ping->setParent(this);
    connect(ping, &Task::finished, this, [this, ping, line, port] {
        const bool server = ping->wasSuccessful();
        ping->deleteLater();
        if (!m_lines.contains(line))
            return;
        m_lines.remove(line);
        if (server) {
            m_servers.insert(port);
            reach(line, port);
            return;
        }
        send('N', line);
        emit refused(port);
    });
    ping->start();
}

void BoxWay::reach(quint32 line, quint16 port)
{
    auto* socket = new QTcpSocket(this);
    adopt(line, socket);
    connect(socket, &QTcpSocket::connected, this, [this, line] {
        const auto it = m_lines.find(line);
        if (it == m_lines.end())
            return;
        it->open = true;
        send('Y', line);
        pump(line);
    });
    socket->connectToHost(here(), port);
}

void BoxWay::adopt(quint32 line, QTcpSocket* socket)
{
    socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    socket->setReadBufferSize(kWindow);
    m_lines.insert(line, Line{ socket });
    connect(socket, &QTcpSocket::readyRead, this, [this, line] { pump(line); });
    connect(socket, &QTcpSocket::bytesWritten, this, [this, line](qint64 size) {
        QByteArray taken(4, Qt::Uninitialized);
        qToBigEndian(static_cast<quint32>(size), taken.data());
        if (m_lines.contains(line))
            send('A', line, taken);
    });
    connect(socket, &QTcpSocket::disconnected, this, [this, line] {
        pump(line);
        drop(line, true);
    });
    connect(socket, &QTcpSocket::errorOccurred, this, [this, line, socket] {
        if (socket->state() != QAbstractSocket::ConnectedState)
            drop(line, true);
    });
}

void BoxWay::pump(quint32 line)
{
    const auto it = m_lines.find(line);
    if (it == m_lines.end() || !it->open || !it->socket)
        return;
    while (it->out < kWindow && it->socket->bytesAvailable() > 0) {
        const QByteArray piece = it->socket->read(kPiece);
        if (piece.isEmpty())
            return;
        it->out += piece.size();
        send('D', line, piece);
    }
}

void BoxWay::drop(quint32 line, bool tell)
{
    const auto it = m_lines.find(line);
    if (it == m_lines.end())
        return;
    const QPointer<QTcpSocket> socket = it->socket;
    m_lines.erase(it);
    if (tell)
        send('X', line);
    if (!socket)
        return;
    disconnect(socket, nullptr, this, nullptr);
    // What is on its way still gets there.
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    if (socket->state() == QAbstractSocket::UnconnectedState)
        socket->deleteLater();
    else
        socket->disconnectFromHost();
}

quint16 BoxWay::doorTo(quint16 port)
{
    if (QTcpServer* there = m_doors.value(port))
        return there->serverPort();
    auto* server = new QTcpServer(this);
    if (!m_pipe || !server->listen(here(), 0)) {
        delete server;
        return 0;
    }
    connect(server, &QTcpServer::newConnection, this, [this, server, port] { knocked(server, port); });
    m_doors.insert(port, server);
    return server->serverPort();
}

void BoxWay::knocked(QTcpServer* server, quint16 port)
{
    while (QTcpSocket* socket = server->nextPendingConnection()) {
        // Only who Portal announced. Any program on this PC can find the port.
        if (!m_expected.remove(socket->peerPort()) || m_lines.size() >= kMostChannels) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        const quint32 line = m_next;
        m_next += 2;
        adopt(line, socket);
        send('O', line, ofPort(port));
    }
}

void BoxWay::openVoice(const QList<quint16>& ports)
{
    for (const quint16 port : ports) {
        if (m_voiceDoors.contains(port))
            continue;
        auto* door = new QUdpSocket(this);
        if (!door->bind(here(), 0, QAbstractSocket::DontShareAddress)) {
            delete door;
            continue;
        }
        m_voiceDoors.insert(port, door);
        {
            const QMutexLocker lock(&s_lock);
            s_voiceDoors.insert(port, door->localPort());
        }
        connect(door, &QUdpSocket::readyRead, this, [this, door, port] {
            while (door->hasPendingDatagrams()) {
                QByteArray packet(door->pendingDatagramSize(), Qt::Uninitialized);
                quint16 from = 0;
                const qint64 size = door->readDatagram(packet.data(), packet.size(), nullptr, &from);
                if (size < 0)
                    return;
                packet.resize(size);
                const quint32 who = quint32(port) << 16 | from;
                quint32 line = m_talkers.value(who);
                if (line == 0) {
                    if (m_voices.size() >= kMostVoices) {
                        const auto oldest = std::min_element(m_voices.begin(), m_voices.end(), [](const Voice& a, const Voice& b) { return a.last < b.last; });
                        const quint32 gone = oldest.key();
                        m_voices.erase(oldest);
                        m_talkers.removeIf([gone](const auto& one) { return one.value() == gone; });
                        send('X', gone);
                    }
                    line = m_next;
                    m_next += 2;
                    m_talkers.insert(who, line);
                    m_voices.insert(line, { door, from, 0 });
                    send('U', line, ofPort(port));
                }
                m_voices[line].last = QDateTime::currentMSecsSinceEpoch();
                send('P', line, packet);
            }
        });
    }
}

// From the game: an answer for somebody who spoke through a door, or the game speaking to a friend's world. The first of those
// says with its first two bytes which port it was sent to.
void BoxWay::packetIn(quint32 line, const QByteArray& packet)
{
    auto it = m_voices.find(line);
    if (it == m_voices.end()) {
        if ((line & 1) == 0 || packet.size() < 2 || m_voices.size() >= kMostVoices)
            return;
        const quint16 to = m_ears.value(qFromBigEndian<quint16>(packet.constData()));
        auto* socket = to != 0 ? new QUdpSocket(this) : nullptr;
        if (!socket || !socket->bind(here(), 0, QAbstractSocket::DontShareAddress)) {
            delete socket;
            return;
        }
        connect(socket, &QUdpSocket::readyRead, this, [this, socket, line, to] {
            while (socket->hasPendingDatagrams()) {
                QByteArray back(socket->pendingDatagramSize(), Qt::Uninitialized);
                quint16 from = 0;
                const qint64 size = socket->readDatagram(back.data(), back.size(), nullptr, &from);
                if (size < 0)
                    return;
                back.resize(size);
                if (from == to)
                    send('P', line, back);
            }
        });
        it = m_voices.insert(line, { socket, to, 0 });
    }
    it->last = QDateTime::currentMSecsSinceEpoch();
    const qsizetype skip = (line & 1) != 0 ? 2 : 0;
    if (packet.size() > skip)
        it->socket->writeDatagram(packet.constData() + skip, packet.size() - skip, here(), it->to);
}

}  // namespace Sandbox
