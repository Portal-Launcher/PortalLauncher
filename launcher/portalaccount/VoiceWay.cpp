// SPDX-License-Identifier: GPL-3.0-only
#include "VoiceWay.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUdpSocket>
#include <QtEndian>

#include <algorithm>
#include <utility>

#include "sandbox/BoxWay.h"

#if defined(Q_OS_WIN)
// Before the others: they need it.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#elif defined(Q_OS_MACOS)
#include <arpa/inet.h>
#include <libproc.h>
#include <netinet/in.h>
#include <sys/proc_info.h>
#include <vector>
#endif

namespace PortalAccount {

namespace {

// Two ports in front of what the mod said: where it goes, and who of the friend's PC said it.
constexpr qsizetype kHead = 4;
// Minecraft listens here for worlds on the same network, whenever its list of servers is open.
constexpr quint16 kLanWorlds = 4445;
constexpr quint16 kUsualVoice = 24454;

void keep(QList<quint16>& ports, quint16 port)
{
    if (port != 0 && !ports.contains(port))
        ports.append(port);
}

#if defined(Q_OS_WIN)
// Java listens at both kinds of address with one socket, which only the table of the newer kind shows.
template <typename Table, typename Row>
void readTable(ULONG family, qint64 pid, const std::function<bool(const Row&)>& counts, QList<quint16>& ports)
{
    QByteArray room;
    DWORD size = 0;
    DWORD answer = GetExtendedUdpTable(nullptr, &size, FALSE, family, UDP_TABLE_OWNER_PID, 0);
    // It can grow between being asked for its size and being read.
    for (int i = 0; i < 4 && answer == ERROR_INSUFFICIENT_BUFFER; i++) {
        room.resize(static_cast<qsizetype>(size) + 1024);
        size = static_cast<DWORD>(room.size());
        answer = GetExtendedUdpTable(room.data(), &size, FALSE, family, UDP_TABLE_OWNER_PID, 0);
    }
    if (answer != NO_ERROR || room.isEmpty())
        return;
    const auto* table = reinterpret_cast<const Table*>(room.constData());
    for (DWORD i = 0; i < table->dwNumEntries; i++) {
        const Row& row = table->table[i];
        if (static_cast<qint64>(row.dwOwningPid) == pid && counts(row))
            keep(ports, ntohs(static_cast<u_short>(row.dwLocalPort)));
    }
}
#elif defined(Q_OS_LINUX)
void readTable(const QString& path, const QSet<QByteArray>& sockets, QList<quint16>& ports)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QList<QByteArray> lines = file.readAll().split('\n');
    for (qsizetype i = 1; i < lines.size(); i++) {
        // sl, local address, remote address, state, queues, timer, retries, user, timeout, inode
        const QList<QByteArray> words = lines.at(i).simplified().split(' ');
        if (words.size() < 10 || !sockets.contains(words.at(9)))
            continue;
        const qsizetype colon = words.at(1).lastIndexOf(':');
        const QByteArray address = words.at(1).left(colon);
        const bool everywhere = std::all_of(address.begin(), address.end(), [](char c) { return c == '0'; });
        if (everywhere || address == "0100007F")
            keep(ports, words.at(1).mid(colon + 1).toUShort(nullptr, 16));
    }
}
#endif

}  // namespace

QList<quint16> voicePorts(const QList<quint16>& open, quint16 world)
{
    QList<quint16> out;
    for (const quint16 port : open) {
        if (port >= 1024 && port != kLanWorlds)
            keep(out, port);
    }
    const auto rank = [world](quint16 port) { return port == world ? 0 : port == kUsualVoice ? 1 : 2; };
    std::sort(out.begin(), out.end(), [&](quint16 a, quint16 b) { return rank(a) != rank(b) ? rank(a) < rank(b) : a < b; });
    return out.mid(0, VoiceWay::kMostPorts);
}

QList<quint16> udpPortsOf(qint64 pid)
{
    QList<quint16> ports;
    if (pid <= 0)
        return ports;
#if defined(Q_OS_WIN)
    readTable<MIB_UDPTABLE_OWNER_PID, MIB_UDPROW_OWNER_PID>(
        AF_INET, pid, [](const MIB_UDPROW_OWNER_PID& row) { return row.dwLocalAddr == INADDR_ANY || row.dwLocalAddr == htonl(INADDR_LOOPBACK); }, ports);
    readTable<MIB_UDP6TABLE_OWNER_PID, MIB_UDP6ROW_OWNER_PID>(
        AF_INET6, pid,
        [](const MIB_UDP6ROW_OWNER_PID& row) { return std::all_of(std::begin(row.ucLocalAddr), std::end(row.ucLocalAddr), [](UCHAR one) { return one == 0; }); },
        ports);
#elif defined(Q_OS_LINUX)
    const QString home = QStringLiteral("/proc/%1/").arg(pid);
    QSet<QByteArray> sockets;
    const QFileInfoList files = QDir(home + QStringLiteral("fd")).entryInfoList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot);
    for (const QFileInfo& file : files) {
        // "socket:[12345]"
        const QString target = QFile::symLinkTarget(file.absoluteFilePath());
        const qsizetype from = target.lastIndexOf(QLatin1String("socket:["));
        if (from >= 0 && target.endsWith(QLatin1Char(']')))
            sockets.insert(target.mid(from + 8).chopped(1).toLatin1());
    }
    readTable(home + QStringLiteral("net/udp"), sockets, ports);
    readTable(home + QStringLiteral("net/udp6"), sockets, ports);
#elif defined(Q_OS_MACOS)
    const int size = proc_pidinfo(static_cast<int>(pid), PROC_PIDLISTFDS, 0, nullptr, 0);
    if (size <= 0)
        return ports;
    std::vector<proc_fdinfo> files(static_cast<size_t>(size) / sizeof(proc_fdinfo) + 32);
    const int got = proc_pidinfo(static_cast<int>(pid), PROC_PIDLISTFDS, 0, files.data(), static_cast<int>(files.size() * sizeof(proc_fdinfo)));
    files.resize(got > 0 ? static_cast<size_t>(got) / sizeof(proc_fdinfo) : 0);
    for (const proc_fdinfo& file : files) {
        if (file.proc_fdtype != PROX_FDTYPE_SOCKET)
            continue;
        socket_fdinfo info{};
        if (proc_pidfdinfo(static_cast<int>(pid), file.proc_fd, PROC_PIDFDSOCKETINFO, &info, sizeof info) != static_cast<int>(sizeof info))
            continue;
        if (info.psi.soi_kind != SOCKINFO_IN || info.psi.soi_protocol != IPPROTO_UDP)
            continue;
        keep(ports, ntohs(static_cast<uint16_t>(info.psi.soi_proto.pri_in.insi_lport)));
    }
#endif
    return ports;
}

bool hasVoiceMod(const QString& modsFolder)
{
    const QStringList jars = QDir(modsFolder).entryList({ QStringLiteral("*.jar") }, QDir::Files);
    return std::any_of(jars.begin(), jars.end(), [](const QString& jar) { return jar.contains(QLatin1String("voice"), Qt::CaseInsensitive); });
}

QByteArray tellVoice(const QList<quint16>& ports)
{
    QJsonArray list;
    for (const quint16 port : ports)
        list.append(port);
    return QJsonDocument(QJsonObject{ { QStringLiteral("t"), QStringLiteral("voice") }, { QStringLiteral("ports"), list } }).toJson(QJsonDocument::Compact);
}

bool readVoice(const QByteArray& words, QList<quint16>& ports)
{
    if (words.size() > 1024)
        return false;
    const QJsonObject said = QJsonDocument::fromJson(words).object();
    if (said.value(QStringLiteral("t")).toString() != QLatin1String("voice"))
        return false;
    ports.clear();
    const QJsonArray list = said.value(QStringLiteral("ports")).toArray();
    for (const QJsonValue& one : list) {
        const int port = one.toInt(0);
        if (port >= 1024 && port <= 65535 && ports.size() < VoiceWay::kMostPorts)
            keep(ports, static_cast<quint16>(port));
    }
    return true;
}

VoiceWay::VoiceWay(End end, std::function<void(const QByteArray&)> send, QObject* parent) : QObject(parent), m_end(end), m_send(std::move(send))
{
    m_clock.start();
}

QList<quint16> VoiceWay::setPorts(const QList<quint16>& ports)
{
    m_ports = ports;
    for (auto it = m_talkers.begin(); it != m_talkers.end();) {
        if (ports.contains(static_cast<quint16>(it.key() >> 16))) {
            ++it;
            continue;
        }
        it->socket->deleteLater();
        it = m_talkers.erase(it);
    }
    QList<quint16> taken;
    if (m_end == End::Host)
        return taken;
    for (auto it = m_ears.begin(); it != m_ears.end();) {
        if (ports.contains(it.key())) {
            ++it;
            continue;
        }
        m_heard.remove(it.key());
        // Closed now: its port may be wanted again before the event loop gets to it.
        it.value()->close();
        it.value()->deleteLater();
        it = m_ears.erase(it);
    }
    for (const quint16 port : ports) {
        if (m_ears.contains(port))
            continue;
        auto* ear = new QUdpSocket(this);
        // A game in the sandbox cannot get here: it has an ear of its own at that port, which passes on what it hears.
        const bool boxed = Sandbox::BoxWay::visiting();
        if (!ear->bind(QHostAddress(QHostAddress::LocalHost), boxed ? quint16(0) : port, QAbstractSocket::DontShareAddress)) {
            delete ear;
            taken.append(port);
            continue;
        }
        if (boxed)
            Sandbox::BoxWay::hearFor(port, ear->localPort());
        m_ears.insert(port, ear);
        connect(ear, &QUdpSocket::readyRead, this, [this, port] { fromGame(port); });
    }
    return taken;
}

void VoiceWay::fromGame(quint16 port)
{
    QUdpSocket* ear = m_ears.value(port);
    while (ear && ear->hasPendingDatagrams()) {
        m_packet.resize(kHead + kLongest);
        QHostAddress from;
        quint16 who = 0;
        const qint64 size = ear->readDatagram(m_packet.data() + kHead, kLongest, &from, &who);
        if (size < 0)
            return;
        QSet<quint16>& heard = m_heard[port];
        if (size == 0 || who == 0 || (!heard.contains(who) && heard.size() >= kMostTalkers * 4))
            continue;
        heard.insert(who);
        m_packet.resize(kHead + size);
        qToBigEndian(port, m_packet.data());
        qToBigEndian(who, m_packet.data() + 2);
        m_send(m_packet);
    }
}

QUdpSocket* VoiceWay::talker(quint16 port, quint16 who)
{
    const quint32 key = quint32(port) << 16 | who;
    if (const auto it = m_talkers.find(key); it != m_talkers.end()) {
        it->last = m_clock.elapsed();
        return it->socket;
    }
    if (m_talkers.size() >= kMostTalkers) {
        // The game was started again, or the mod connected again: whoever said nothing for longest is gone.
        const auto oldest = std::min_element(m_talkers.begin(), m_talkers.end(), [](const Talker& a, const Talker& b) { return a.last < b.last; });
        oldest->socket->deleteLater();
        m_talkers.erase(oldest);
    }
    auto* socket = new QUdpSocket(this);
    if (!socket->bind(QHostAddress(QHostAddress::LocalHost), 0, QAbstractSocket::DontShareAddress)) {
        delete socket;
        return nullptr;
    }
    connect(socket, &QUdpSocket::readyRead, this, [this, key] { fromWorld(key); });
    m_talkers.insert(key, { socket, m_clock.elapsed() });
    return socket;
}

void VoiceWay::fromWorld(quint32 key)
{
    QUdpSocket* socket = m_talkers.value(key).socket;
    const auto port = static_cast<quint16>(key >> 16);
    while (socket && socket->hasPendingDatagrams()) {
        m_packet.resize(kHead + kLongest);
        QHostAddress from;
        quint16 at = 0;
        const qint64 size = socket->readDatagram(m_packet.data() + kHead, kLongest, &from, &at);
        if (size < 0)
            return;
        // Anybody on this PC can write to it; only the mod is listened to.
        if (size == 0 || (at != port && at != Sandbox::BoxWay::voiceDoor(port)))
            continue;
        m_packet.resize(kHead + size);
        qToBigEndian(key, m_packet.data());
        m_send(m_packet);
    }
}

void VoiceWay::take(const QByteArray& packet)
{
    if (packet.size() <= kHead || packet.size() > kHead + kLongest)
        return;
    const auto port = qFromBigEndian<quint16>(packet.constData());
    const auto who = qFromBigEndian<quint16>(packet.constData() + 2);
    if (who == 0 || !m_ports.contains(port))
        return;
    const QHostAddress here(QHostAddress::LocalHost);
    if (m_end == End::Host) {
        const quint16 door = Sandbox::BoxWay::voiceDoor(port);
        if (QUdpSocket* socket = talker(port, who))
            socket->writeDatagram(packet.constData() + kHead, packet.size() - kHead, here, door != 0 ? door : port);
        return;
    }
    // Only to a program that spoke first.
    QUdpSocket* ear = m_ears.value(port);
    if (ear && m_heard.value(port).contains(who))
        ear->writeDatagram(packet.constData() + kHead, packet.size() - kHead, here, who);
}

}  // namespace PortalAccount
