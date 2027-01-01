// SPDX-License-Identifier: GPL-3.0-only
#include "PeerLink.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QSemaphore>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#include "Leaving.h"
#include "VoiceWay.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#ifdef PORTAL_PEER_LINK
#include <rtc/rtc.hpp>

#include <chrono>
#include <future>
#include <memory>
#endif

Q_LOGGING_CATEGORY(linkLog, "portal.link")

namespace PortalAccount {

QList<MeetingPoint> readMeetingPoints(const QJsonArray& servers)
{
    // stun:host:port, turn:host:port?transport=udp. The encrypted and TCP kinds of relay are not supported.
    static const QRegularExpression shape(QStringLiteral("^(stun|turn):([A-Za-z0-9.-]+)(?::(\\d{1,5}))?(?:\\?transport=(\\w+))?$"));
    QList<MeetingPoint> out;
    for (const auto& value : servers) {
        const QJsonObject server = value.toObject();
        const QJsonValue urls = server.value(QStringLiteral("urls"));
        const QJsonArray list = urls.isArray() ? urls.toArray() : QJsonArray{ urls };
        for (const auto& url : list) {
            const auto match = shape.match(url.toString());
            if (!match.hasMatch())
                continue;
            const QString transport = match.captured(4);
            if (!transport.isEmpty() && transport != QLatin1String("udp"))
                continue;
            const int port = match.captured(3).isEmpty() ? 3478 : match.captured(3).toInt();
            // Cloudflare also answers on port 53, which routers like to keep for themselves.
            if (port <= 0 || port > 65535 || port == 53)
                continue;
            out.append({ match.captured(2), static_cast<quint16>(port), match.captured(1) == QLatin1String("turn"),
                         server.value(QStringLiteral("username")).toString(), server.value(QStringLiteral("credential")).toString() });
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Who is logging in

namespace {

// No part of the start of a Minecraft connection is longer than this.
constexpr int kMostPacket = 1024;

// Minecraft's VarInt at `at`, which moves past it. 1: read. 0: not all of it is there yet. -1: it is not one.
int readVarInt(const QByteArray& data, qsizetype& at, int& value)
{
    quint32 out = 0;
    for (int i = 0; i < 5; i++) {
        if (at + i >= data.size())
            return 0;
        const auto seven = static_cast<quint8>(data.at(at + i));
        out |= static_cast<quint32>(seven & 0x7F) << (7 * i);
        if ((seven & 0x80) == 0) {
            at += i + 1;
            value = static_cast<int>(out);
            return 1;
        }
    }
    return -1;
}

// A VarInt length and that many bytes of UTF-8, all of it inside one packet.
bool readString(const QByteArray& packet, qsizetype& at, QByteArray& text)
{
    int length = 0;
    if (readVarInt(packet, at, length) != 1 || length < 0 || length > packet.size() - at)
        return false;
    text = packet.mid(at, length);
    at += length;
    return true;
}

// The next packet: a VarInt length, then that many bytes. Yes when all of it is there.
LoginCheck readPacket(const QByteArray& data, qsizetype& at, QByteArray& packet)
{
    int length = 0;
    const int got = readVarInt(data, at, length);
    if (got == 0)
        return LoginCheck::More;
    if (got < 0 || length < 1 || length > kMostPacket)
        return LoginCheck::No;
    if (data.size() - at < length)
        return LoginCheck::More;
    packet = data.mid(at, length);
    at += length;
    return LoginCheck::Yes;
}

// Minecraft names are plain letters, digits and '_', so only those letters are the same in either
// case. Anything else has to be the same byte for byte: no letter of another alphabet passes for one.
bool sameName(const QByteArray& said, const QString& name)
{
    const QByteArray wanted = name.toUtf8();
    if (wanted.isEmpty() || said.size() != wanted.size())
        return false;
    const auto lower = [](char letter) { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter; };
    for (qsizetype i = 0; i < said.size(); i++) {
        if (lower(said.at(i)) != lower(wanted.at(i)))
            return false;
    }
    return true;
}

// 1.7 and later. Handshake: id 0, protocol version, the address the game was given (Forge adds to it),
// port, what comes next. Then, for a login, Login Start: id 0 and the name; what follows it differs
// between versions and does not matter here.
LoginCheck modernLogin(const QByteArray& first, const QString& name)
{
    qsizetype at = 0;
    QByteArray packet;
    LoginCheck whole = readPacket(first, at, packet);
    if (whole != LoginCheck::Yes)
        return whole;
    qsizetype inside = 0;
    int id = 0;
    int version = 0;
    int next = 0;
    QByteArray address;
    if (readVarInt(packet, inside, id) != 1 || id != 0 || readVarInt(packet, inside, version) != 1 || !readString(packet, inside, address) || packet.size() - inside < 2)
        return LoginCheck::No;
    inside += 2;
    if (readVarInt(packet, inside, next) != 1 || inside != packet.size())
        return LoginCheck::No;
    // A look at the server list. The world answers once and closes; a login cannot follow on the same connection.
    if (next == 1)
        return LoginCheck::Look;
    // 2 is a login, 3 the same after being sent on from another server (1.20.5).
    if (next != 2 && next != 3)
        return LoginCheck::No;

    whole = readPacket(first, at, packet);
    if (whole != LoginCheck::Yes)
        return whole;
    inside = 0;
    QByteArray said;
    if (readVarInt(packet, inside, id) != 1 || id != 0 || !readString(packet, inside, said))
        return LoginCheck::No;
    return sameName(said, name) ? LoginCheck::Yes : LoginCheck::No;
}

// Before 1.7 the handshake is 0x02 and the name follows as UTF-16: after one byte of protocol version
// in 1.3 to 1.6, at once and as "name;host:port" before that. A version is never 0 and the high byte
// of the length of a name always is, which tells the two apart.
LoginCheck oldLogin(const QByteArray& first, const QString& name)
{
    if (first.size() < 2)
        return LoginCheck::More;
    const qsizetype at = first.at(1) == 0 ? 1 : 2;
    if (first.size() < at + 2)
        return LoginCheck::More;
    const int units = (static_cast<quint8>(first.at(at)) << 8) | static_cast<quint8>(first.at(at + 1));
    if (units < 1 || units > kMostPacket)
        return LoginCheck::No;
    if (first.size() < at + 2 + 2 * units)
        return LoginCheck::More;
    QString said;
    said.reserve(units);
    for (int i = 0; i < units; i++) {
        const qsizetype pair = at + 2 + 2 * i;
        said.append(QChar(static_cast<char16_t>((static_cast<quint8>(first.at(pair)) << 8) | static_cast<quint8>(first.at(pair + 1)))));
    }
    return sameName(said.section(QLatin1Char(';'), 0, 0).toUtf8(), name) ? LoginCheck::Yes : LoginCheck::No;
}

}  // namespace

LoginCheck loginNamed(const QByteArray& first, const QString& name)
{
    if (name.isEmpty())
        return LoginCheck::No;
    if (first.isEmpty())
        return LoginCheck::More;
    const auto lead = static_cast<quint8>(first.at(0));
    // No packet of 1.7 and later is two bytes long, so this one byte says it is the old handshake.
    if (lead == 0x02)
        return oldLogin(first, name);
    if (lead == 0xFE) {
        // Up to 1.6 the server list asks with 0xFE, from 1.6 on followed by 0x01 0xFA. A handshake of 254
        // bytes starts with 0xFE 0x01 as well, and a world from 1.7 on reads it as one whenever what follows
        // is not that question. So it takes the third byte: 0xFA there is a login in neither reading, and
        // anything else is read as a handshake like any other. The lone 0xFE of 1.5 and older gets no answer.
        if (first.size() < 3)
            return LoginCheck::More;
        if (static_cast<quint8>(first.at(1)) == 0x01 && static_cast<quint8>(first.at(2)) == 0xFA)
            return LoginCheck::Look;
    }
    return modernLogin(first, name);
}

QStringList candidateNotes(const QJsonArray& candidates)
{
    // A note travels as text inside another message, where each of its quotes takes two characters. With
    // 3000 here it stays far below the 8192 the service allows.
    constexpr qsizetype kMostNote = 3000;
    QStringList notes;
    QJsonArray part;
    qsizetype size = 0;
    const auto finishNote = [&] {
        if (part.isEmpty())
            return;
        const QJsonObject note{ { QStringLiteral("candidates"), part } };
        notes.append(QString::fromUtf8(QJsonDocument(note).toJson(QJsonDocument::Compact)));
        part = QJsonArray();
        size = 0;
    };
    for (const auto& value : candidates) {
        const QJsonObject one = value.toObject();
        const qsizetype length = QJsonDocument(one).toJson(QJsonDocument::Compact).size() + 1;
        // no address is that long
        if (length > kMostNote - 20)
            continue;
        if (size + length > kMostNote - 20)
            finishNote();
        part.append(one);
        size += length;
    }
    finishNote();
    return notes;
}

Line measured(Line line, int delay, int& best, int& slow)
{
    if (delay < 0)
        return line;
    if (best < 0 || delay < best)
        best = delay;
    // Three in a row, so one hiccup is not news. Coming back to normal is taken at once.
    slow = delay > best + 80 && delay > 2 * best ? slow + 1 : 0;
    line.busy = slow >= 3;
    // Within a tenth, or five milliseconds, it is the same line to a player.
    if (line.delay < 0 || std::abs(delay - line.delay) > std::max(5, line.delay / 10))
        line.delay = delay;
    return line;
}

Stuck whyStuck(bool heard, bool ownOutside, bool theirOutside)
{
    if (!heard)
        return Stuck::Silent;
    if (!ownOutside)
        return Stuck::OwnNetwork;
    return theirOutside ? Stuck::BothWays : Stuck::TheirNetwork;
}

QString stuckWords(Stuck why, const QString& host)
{
    switch (why) {
        case Stuck::Silent:
            return PeerLink::tr("%1's launcher did not answer. They may have just closed it or lost their connection.").arg(host);
        case Stuck::OwnNetwork:
            return PeerLink::tr("Your network blocks direct connections. School, work and hotel networks often do, and some VPNs. Turning the VPN off "
                                "or using your phone's hotspot usually works.");
        case Stuck::TheirNetwork:
            return PeerLink::tr("%1's network blocks direct connections. It usually works when they turn off their VPN or use a phone's hotspot.").arg(host);
        case Stuck::BothWays:
            return PeerLink::tr("Your router and %1's are blocking the connection. It usually works if one of you uses a phone's hotspot or another network.")
                .arg(host);
        case Stuck::No:
            break;
    }
    return PeerLink::tr("Your PCs could not reach each other. A phone's hotspot or another network often works.");
}

#ifndef PORTAL_PEER_LINK

bool PeerLink::supported()
{
    return false;
}
void PeerLink::endAll() {}
void PeerLink::beforeEnd(std::function<void()>) {}
PeerLink* PeerLink::make(Side side, const QList<MeetingPoint>& points)
{
    return new PeerLink(side, points);
}
PeerLink::PeerLink(Side side, const QList<MeetingPoint>& points) : m_side(side), m_points(points) {}
PeerLink::~PeerLink() = default;
void PeerLink::admit(const QString&) {}
void PeerLink::prefer(quint16) {}
void PeerLink::start()
{
    end(QStringLiteral("unreachable"));
}
void PeerLink::hear(const QString&) {}
void PeerLink::worldAt(quint16) {}
void PeerLink::doorOpen(quint16) {}
void PeerLink::doorShut(quint16) {}
void PeerLink::tell(const QList<QByteArray>&) {}
void PeerLink::voiceAt(const QList<quint16>&) {}
void PeerLink::hangUp()
{
    end({});
}
void PeerLink::end(const QString& reason)
{
    if (!std::exchange(m_ended, true))
        emit ended(reason);
}

#else

namespace {

constexpr size_t kChunk = 32 * 1024;
// How much may wait to be sent before the game is made to wait, and when it may go on. Every step
// somebody takes waits behind what is already there, so it is kept short.
constexpr size_t kHigh = 256 * 1024;
constexpr size_t kLow = 64 * 1024;
constexpr qint64 kSocketBuffer = 256 * 1024;
// A game that stopped reading altogether is not kept in memory for ever.
constexpr qint64 kMostWaiting = 16 * 1024 * 1024;
// Nor is what the other side sends while there is no game to give it to.
constexpr qsizetype kMostInbox = 8 * 1024 * 1024;
// A login says who it is well within this.
constexpr qsizetype kMostLogin = 4096;
constexpr int kPatience = 30 * 1000;
constexpr int kMeasureEvery = 3 * 1000;
// How long a connection waits for the world's door. The world answers within five seconds or not at all.
constexpr int kDoorPatience = 10 * 1000;
// A game has one connection, and one more for a moment when it looks at the server list.
constexpr qsizetype kMostPipes = 8;
// Voice that cannot go out at once is left out, and so is what nobody came to fetch: a second of it at most.
constexpr size_t kVoiceBehind = 32 * 1024;
constexpr qsizetype kVoiceWaiting = 200;
// A mod that moves from port to port is not one that can be talked through, and words are few.
constexpr int kVoiceWords = 16;

// What the library says, for the log. It names the addresses of both PCs, and those belong in nobody's log: every word
// with a digit or two colons in it goes, which leaves what kind of trouble it was.
QString kindOf(const char* said)
{
    static const QRegularExpression numbers(QStringLiteral("\\S*(?:\\d|:[0-9A-Fa-f]*:)\\S*"));
    return QString::fromUtf8(said).left(400).replace(numbers, QStringLiteral("~"));
}

// Whether a server outside told this PC how it looks from there, or carries its traffic. Without either, nobody
// outside its own network can find it.
bool seenFromOutside(const rtc::Candidate& candidate)
{
    return candidate.type() == rtc::Candidate::Type::ServerReflexive || candidate.type() == rtc::Candidate::Type::Relayed;
}

bool atHome(const QHostAddress& address)
{
    return address.isLoopback() || address.isLinkLocal() || address.isUniqueLocalUnicast() || address.isPrivateUse();
}

// Every link there is, so that none is left when their thread stops.
struct Live {
    QMutex lock;
    QList<PeerLink*> links;
};
Live& live()
{
    static Live all;
    return all;
}

// The thread the links live on. It goes with the application object, whether the program ends
// through its event loop or, as a test does, without one.
class LinkThread : public QObject {
   public:
    explicit LinkThread(QObject* parent) : QObject(parent), hand(new QObject) { hand->moveToThread(thread.get()); }
    ~LinkThread() override { stop(); }

    // In this order, whoever asks first: the links go on their thread, the thread stops, the library ends.
    void stop()
    {
        if (std::exchange(stopped, true))
            return;
        if (thread.get()) {
            // A link that is still up hangs up and is destroyed where it lives, so the other side hears it
            // now and the library has nothing left to wait for. Not for ever: a thread that is stuck must
            // not keep the program from ending.
            const auto done = std::make_shared<QSemaphore>();
            QMetaObject::invokeMethod(
                hand,
                [done] {
                    QList<PeerLink*> left;
                    {
                        const QMutexLocker locker(&live().lock);
                        left = live().links;
                    }
                    for (PeerLink* link : std::as_const(left))
                        delete link;
                    done->release();
                },
                Qt::QueuedConnection);
            if (!done->tryAcquire(1, 3000))
                qCWarning(linkLog) << "the links did not end in time";
            // A thread that is stuck keeps what lives on it.
            if (thread.stop())
                delete hand;
            hand = nullptr;
        }
        for (const auto& other : std::exchange(others, {}))
            other();
        // The library's own threads end here too, before the program's statics are taken down.
        rtc::Cleanup().wait_for(std::chrono::seconds(2));
    }

    Leaving::Thread thread{ QStringLiteral("portal-link"), QThread::HighPriority };
    // Lives on the thread; what has to run there is sent to it.
    QObject* hand;
    QList<std::function<void()>> others;
    bool stopped = false;
};

QPointer<LinkThread>& holder()
{
    static QPointer<LinkThread> made;
    return made;
}

QThread* linkThread()
{
    QPointer<LinkThread>& made = holder();
    if (made.isNull()) {
        rtc::InitLogger(rtc::LogLevel::Warning, [](rtc::LogLevel, const std::string& text) { qCDebug(linkLog) << kindOf(text.c_str()); });
        made = new LinkThread(qApp);
        // Worlds says goodbye first and then calls endAll() itself. This is for a program that ends without it.
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, made.data(), [] { PeerLink::endAll(); });
    }
    return made->thread.get();
}

}  // namespace

// ---------------------------------------------------------------------------
// One connection

Pipe::Pipe(std::shared_ptr<rtc::DataChannel> channel, QObject* parent) : QObject(parent), m_channel(std::move(channel))
{
    m_channel->setBufferedAmountLowThreshold(kLow);
    m_channel->onBufferedAmountLow([this] { QMetaObject::invokeMethod(this, &Pipe::toFriend, Qt::QueuedConnection); });
    m_channel->onOpen([this] { QMetaObject::invokeMethod(this, &Pipe::toFriend, Qt::QueuedConnection); });
    m_channel->onClosed([this] {
        const QMutexLocker locker(&m_lock);
        m_friendDone = true;
        if (!std::exchange(m_posted, true))
            QMetaObject::invokeMethod(this, &Pipe::toGame, Qt::QueuedConnection);
    });
    m_channel->onMessage([this](rtc::message_variant data) {
        const auto* bytes = std::get_if<rtc::binary>(&data);
        if (!bytes)
            return;
        // Many small messages arrive together when chunks load; they become one write.
        const QMutexLocker locker(&m_lock);
        const auto size = static_cast<qsizetype>(bytes->size());
        if (m_inbox.size() + size > kMostInbox)
            m_flooded = true;  // nobody takes it; the pipe ends on the link's thread
        else
            m_inbox.append(reinterpret_cast<const char*>(bytes->data()), size);
        if (!std::exchange(m_posted, true))
            QMetaObject::invokeMethod(this, &Pipe::toGame, Qt::QueuedConnection);
    });
    // A connection the world never took does not wait for ever: the world was never opened, or nobody
    // said who they are.
    QTimer::singleShot(kPatience, this, [this] {
        if (!m_socket)
            finish();
    });
}

Pipe::~Pipe()
{
    // Waits for a callback that is running, so none can touch this afterwards.
    m_channel->resetCallbacks();
    m_channel->close();
}

void Pipe::guard(const QString& name)
{
    m_guarded = true;
    m_name = name;
}

void Pipe::attach(QTcpSocket* socket)
{
    m_socket = socket;
    socket->setParent(this);
    socket->setReadBufferSize(kSocketBuffer);
    // every step somebody takes is a small packet; none may wait for the next
    socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    connect(socket, &QTcpSocket::connected, this, [this] {
        m_socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        toGame();
        toFriend();
    });
    connect(socket, &QTcpSocket::readyRead, this, &Pipe::toFriend);
    const auto done = [this] {
        m_gameDone = true;
        toFriend();
    };
    connect(socket, &QTcpSocket::disconnected, this, done);
    connect(socket, &QTcpSocket::errorOccurred, this, done);
    if (socket->state() == QAbstractSocket::ConnectedState) {
        toGame();
        toFriend();
    }
}

void Pipe::connectTo(quint16 port)
{
    if (!m_finished && m_socket && m_socket->state() == QAbstractSocket::BoundState)
        m_socket->connectToHost(QHostAddress(QHostAddress::LocalHost), port);
}

void Pipe::toFriend()
{
    if (m_finished || !m_socket)
        return;
    if (m_channel->isClosed()) {
        toGame();
        return;
    }
    if (!m_channel->isOpen())
        return;
    const auto chunk = static_cast<qsizetype>(std::min(kChunk, std::max<size_t>(m_channel->maxMessageSize(), 1024)));
    if (m_chunk.size() != chunk)
        m_chunk.resize(chunk);
    try {
        while (m_socket->bytesAvailable() > 0) {
            if (m_channel->bufferedAmount() >= kHigh)
                return;  // goes on when the library says there is room
            // the library copies what it is given, so the same bytes serve every read
            const qint64 got = m_socket->read(m_chunk.data(), chunk);
            if (got <= 0)
                break;
            m_channel->send(reinterpret_cast<const rtc::byte*>(m_chunk.constData()), static_cast<size_t>(got));
        }
    } catch (const std::exception& error) {
        qCDebug(linkLog) << "send:" << kindOf(error.what());
        finish();
        return;
    }
    // everything the game said is on its way; closing a channel waits for that
    if (m_gameDone && m_socket->bytesAvailable() == 0)
        finish();
}

// Host: whether what came so far is the friend who was let in. Until it is, nothing goes to the world.
bool Pipe::check()
{
    QByteArray first;
    bool tooMuch = false;
    bool done = false;
    {
        const QMutexLocker locker(&m_lock);
        first = m_inbox.left(kMostLogin);
        tooMuch = m_inbox.size() > kMostLogin || m_flooded;
        done = m_friendDone;
        m_posted = false;
    }
    LoginCheck answer = loginNamed(first, m_name);
    if (answer == LoginCheck::More) {
        if (!tooMuch) {
            // asked again when more came; somebody who left before saying anything is just gone
            if (done)
                finish();
            return false;
        }
        answer = LoginCheck::No;
    }
    if (answer == LoginCheck::No) {
        emit refused();
        finish();
        return false;
    }
    m_guarded = false;
    m_login = answer == LoginCheck::Yes;
    emit passed();
    return !m_finished;
}

void Pipe::toGame()
{
    if (!m_finished && m_guarded && !check())
        return;
    // a socket that is bound waits for the world's door, and what came meanwhile waits with it
    const QAbstractSocket::SocketState state = m_socket ? m_socket->state() : QAbstractSocket::UnconnectedState;
    if (m_finished || !m_socket || state == QAbstractSocket::ConnectingState || state == QAbstractSocket::HostLookupState
        || state == QAbstractSocket::BoundState) {
        // asked again once the socket is there, unless there is nobody left to carry it for
        bool over = false;
        {
            const QMutexLocker locker(&m_lock);
            m_posted = false;
            over = m_flooded || (m_friendDone && !m_socket);
        }
        if (over)
            finish();
        return;
    }
    QByteArray data;
    bool done = false;
    {
        const QMutexLocker locker(&m_lock);
        data.swap(m_inbox);
        done = m_friendDone || m_flooded;
        m_posted = false;
    }
    if (!data.isEmpty() && m_socket->state() == QAbstractSocket::ConnectedState) {
        m_socket->write(data);
        m_socket->flush();
    }
    if (done || m_socket->bytesToWrite() > kMostWaiting)
        finish();
}

void Pipe::close()
{
    finish();
}

void Pipe::finish()
{
    if (std::exchange(m_finished, true))
        return;
    m_channel->close();
    if (m_socket && m_socket->state() != QAbstractSocket::UnconnectedState) {
        // The last words are often why somebody was sent away; they get a moment to arrive.
        const bool more = m_socket->bytesToWrite() > 0;
        if (more) {
            connect(m_socket, &QTcpSocket::disconnected, this, &Pipe::finished);
            QTimer::singleShot(2000, this, &Pipe::finished);
        }
        m_socket->disconnectFromHost();
        if (more)
            return;
    }
    emit finished();
}

// ---------------------------------------------------------------------------
// The link

bool PeerLink::supported()
{
    return true;
}

PeerLink* PeerLink::make(Side side, const QList<MeetingPoint>& points)
{
    auto* link = new PeerLink(side, points);
    link->moveToThread(linkThread());
    return link;
}

struct PeerLink::Ear {
    QMutex lock;
    PeerLink* link = nullptr;
    int heard = 0;
    bool shut = false;
    // Voice that came and is not on the link's thread yet.
    QList<QByteArray> voice;
    bool voicePosted = false;
};

PeerLink::PeerLink(Side side, const QList<MeetingPoint>& points)
    : m_side(side), m_points(points), m_noteTimer(this), m_patience(this), m_measure(this), m_ear(std::make_shared<Ear>())
{
    m_ear->link = this;
    {
        const QMutexLocker locker(&live().lock);
        live().links.append(this);
    }
    // The addresses a PC can be reached at come in quick succession and travel together.
    m_noteTimer.setSingleShot(true);
    m_noteTimer.setInterval(120);
    connect(&m_noteTimer, &QTimer::timeout, this, &PeerLink::flushNotes);
    m_patience.setSingleShot(true);
    m_patience.setInterval(kPatience);
    connect(&m_patience, &QTimer::timeout, this, [this] { end(QStringLiteral("unreachable")); });
    m_measure.setInterval(kMeasureEvery);
    connect(&m_measure, &QTimer::timeout, this, &PeerLink::measure);
}

PeerLink::~PeerLink()
{
    {
        const QMutexLocker locker(&live().lock);
        live().links.removeAll(this);
    }
    {
        const QMutexLocker locker(&m_ear->lock);
        m_ear->link = nullptr;
    }
    if (m_control)
        m_control->resetCallbacks();
    if (m_voice)
        m_voice->resetCallbacks();
    if (m_peer)
        m_peer->resetCallbacks();
    qDeleteAll(m_pipes);
    m_pipes.clear();
    if (m_peer)
        m_peer->close();
}

void PeerLink::endAll()
{
    if (LinkThread* made = holder().data())
        made->stop();
}

void PeerLink::beforeEnd(std::function<void()> stop)
{
    linkThread();
    if (LinkThread* made = holder().data())
        made->others.append(std::move(stop));
}

void PeerLink::admit(const QString& minecraftName)
{
    m_admitted = minecraftName;
}

void PeerLink::prefer(quint16 port)
{
    m_preferred = port;
}

void PeerLink::start()
{
    if (m_peer || m_ended)
        return;
    rtc::Configuration config;
    for (const MeetingPoint& point : std::as_const(m_points)) {
        if (point.relay)
            config.iceServers.emplace_back(point.host.toStdString(), point.port, point.username.toStdString(), point.credential.toStdString());
        else
            config.iceServers.emplace_back(point.host.toStdString(), point.port);
    }
    try {
        m_peer = std::make_shared<rtc::PeerConnection>(config);
    } catch (const std::exception& error) {
        qCWarning(linkLog) << "connection:" << kindOf(error.what());
        end(QStringLiteral("unreachable"));
        return;
    }
    m_peer->onLocalDescription([this](const rtc::Description& description) {
        const QJsonObject note{ { QStringLiteral("type"), QString::fromStdString(description.typeString()) },
                                { QStringLiteral("sdp"), QString::fromStdString(std::string(description)) } };
        const QString text = QString::fromUtf8(QJsonDocument(note).toJson(QJsonDocument::Compact));
        QMetaObject::invokeMethod(this, [this, text] { emit say(text); }, Qt::QueuedConnection);
    });
    m_peer->onLocalCandidate([this](const rtc::Candidate& candidate) {
        const QJsonObject one{ { QStringLiteral("at"), QString::fromStdString(candidate.candidate()) },
                               { QStringLiteral("mid"), QString::fromStdString(candidate.mid()) } };
        const bool outside = seenFromOutside(candidate);
        QMetaObject::invokeMethod(
            this,
            [this, one, outside] {
                m_ownOutside = m_ownOutside || outside;
                m_candidates.append(one);
                if (!m_noteTimer.isActive())
                    m_noteTimer.start();
            },
            Qt::QueuedConnection);
    });
    m_peer->onStateChange([this](rtc::PeerConnection::State state) {
        // Not over yet: a router that restarts or a Wi-Fi that changes can come back within the library's patience.
        if (state == rtc::PeerConnection::State::Disconnected || state == rtc::PeerConnection::State::Connected) {
            QMetaObject::invokeMethod(
                this,
                [this, quiet = state == rtc::PeerConnection::State::Disconnected] {
                    Line line = m_line;
                    line.quiet = quiet;
                    if (m_up)
                        setLine(line);
                },
                Qt::QueuedConnection);
        }
        if (state != rtc::PeerConnection::State::Failed && state != rtc::PeerConnection::State::Closed)
            return;
        QMetaObject::invokeMethod(this, [this] { end(m_up ? QStringLiteral("lost") : QStringLiteral("unreachable")); }, Qt::QueuedConnection);
    });
    m_patience.start();

    if (m_side == Side::Host) {
        m_peer->onDataChannel([this](const std::shared_ptr<rtc::DataChannel>& channel) {
            QMetaObject::invokeMethod(this, [this, channel] { opened(channel); }, Qt::QueuedConnection);
            // Now and not in opened(): whatever comes without somebody listening is kept by the library, unread.
            if (channel->label() == "portal")
                listen(channel);
        });
        return;
    }
    // A host opens none. One that comes all the same is somebody else's program, and what it sends would be kept by the
    // library unread: it is closed right here, on the library's thread, and the link is over.
    m_peer->onDataChannel([this](const std::shared_ptr<rtc::DataChannel>& channel) {
        channel->onMessage([](const rtc::message_variant&) {});
        channel->close();
        QMetaObject::invokeMethod(
            this,
            [this] {
                qCWarning(linkLog) << "the host opened a channel, which no launcher does";
                end(QStringLiteral("lost"));
            },
            Qt::QueuedConnection);
    });
    // The first channel carries nothing. Having one starts the connection, and it opening is how both sides know it works.
    m_control = m_peer->createDataChannel("portal");
    listen(m_control);
    m_control->onOpen([this] { QMetaObject::invokeMethod(this, &PeerLink::up, Qt::QueuedConnection); });
}

// The channel beside the game. It is short and small by nature, so anything long or endless is not a launcher.
void PeerLink::listen(const std::shared_ptr<rtc::DataChannel>& channel)
{
    channel->onMessage([ear = m_ear](rtc::message_variant data) {
        const QMutexLocker locker(&ear->lock);
        if (!ear->link || ear->shut)
            return;
        QByteArray words;
        if (const auto* text = std::get_if<std::string>(&data); text && text->size() <= static_cast<size_t>(kLongestWord))
            words = QByteArray(text->data(), static_cast<qsizetype>(text->size()));
        // Counted here, so what is too much is never even queued on the link's thread.
        ear->shut = words.isEmpty() || ++ear->heard > kMostWords;
        QMetaObject::invokeMethod(
            ear->link,
            [link = ear->link, words, shut = ear->shut] {
                if (shut) {
                    qCWarning(linkLog) << "the other side said something no launcher says";
                    link->end(QStringLiteral("lost"));
                } else if (QList<quint16> ports; link->m_side == Side::Friend && readVoice(words, ports)) {
                    link->friendVoice(ports);
                } else if (!link->m_ended) {
                    emit link->told(words);
                }
            },
            Qt::QueuedConnection);
    });
}

void PeerLink::tell(const QList<QByteArray>& words)
{
    if (!m_up || m_ended || !m_control || m_said + words.size() > kMostWords)
        return;
    try {
        for (const QByteArray& one : words) {
            if (one.isEmpty() || one.size() > kLongestWord)
                return;
            ++m_said;
            m_control->send(one.toStdString());
        }
    } catch (const std::exception& error) {
        // The channel closing under it is the link ending, which is said elsewhere.
        qCDebug(linkLog) << "tell:" << kindOf(error.what());
    }
}

// ---- voice chat

bool PeerLink::friendIsIn() const
{
    return std::any_of(m_pipes.begin(), m_pipes.end(), [](const Pipe* pipe) { return pipe->isLogin() && pipe->attached(); });
}

void PeerLink::voiceAt(const QList<quint16>& ports)
{
    if (m_side != Side::Host || !m_up || m_ended || ports == m_voicePorts || m_voiceTold >= kVoiceWords)
        return;
    ++m_voiceTold;
    m_voicePorts = ports;
    if (m_voiceWay)
        m_voiceWay->setPorts(ports);
    tell({ tellVoice(ports) });
}

// Friend: the host's launcher knows about voice, or it would not have said so. An older one would take the channel for
// a game.
void PeerLink::friendVoice(const QList<quint16>& ports)
{
    if (m_ended || !m_up || !m_peer)
        return;
    if (!m_voice && !ports.isEmpty()) {
        rtc::DataChannelInit how;
        how.reliability.unordered = true;
        how.reliability.maxRetransmits = 0;
        try {
            carryVoice(m_peer->createDataChannel("voice", how));
        } catch (const std::exception& error) {
            qCWarning(linkLog) << "voice:" << kindOf(error.what());
            return;
        }
    }
    if (!m_voiceWay)
        return;
    const QList<quint16> taken = m_voiceWay->setPorts(ports);
    if (!taken.isEmpty())
        qCWarning(linkLog) << "voice chat: another program on this PC has the port" << taken;
    else if (!ports.isEmpty())
        qCInfo(linkLog) << "voice chat goes through this link";
}

void PeerLink::carryVoice(const std::shared_ptr<rtc::DataChannel>& channel)
{
    m_voice = channel;
    m_voiceWay = new VoiceWay(
        m_side == Side::Host ? VoiceWay::End::Host : VoiceWay::End::Friend,
        [channel](const QByteArray& packet) {
            try {
                if (channel->isOpen() && channel->bufferedAmount() < kVoiceBehind && static_cast<size_t>(packet.size()) <= channel->maxMessageSize())
                    channel->send(reinterpret_cast<const rtc::byte*>(packet.constData()), static_cast<size_t>(packet.size()));
            } catch (const std::exception& error) {
                qCDebug(linkLog) << "voice:" << kindOf(error.what());
            }
        },
        this);
    channel->onMessage([ear = m_ear](rtc::message_variant data) {
        const auto* bytes = std::get_if<rtc::binary>(&data);
        if (!bytes)
            return;
        const QMutexLocker locker(&ear->lock);
        if (!ear->link || ear->voice.size() >= kVoiceWaiting || bytes->size() > static_cast<size_t>(VoiceWay::kLongest) + 4)
            return;
        ear->voice.append(QByteArray(reinterpret_cast<const char*>(bytes->data()), static_cast<qsizetype>(bytes->size())));
        if (!std::exchange(ear->voicePosted, true))
            QMetaObject::invokeMethod(ear->link, &PeerLink::voiceCame, Qt::QueuedConnection);
    });
}

void PeerLink::voiceCame()
{
    QList<QByteArray> came;
    {
        const QMutexLocker locker(&m_ear->lock);
        came.swap(m_ear->voice);
        m_ear->voicePosted = false;
    }
    // The port on the friend's PC takes anybody there, so nothing goes to the mod while their game is not in the world.
    if (m_ended || !m_voiceWay || (m_side == Side::Host && !friendIsIn()))
        return;
    for (const QByteArray& packet : std::as_const(came))
        m_voiceWay->take(packet);
}

void PeerLink::flushNotes()
{
    if (m_candidates.isEmpty() || m_ended)
        return;
    const QStringList notes = candidateNotes(std::exchange(m_candidates, {}));
    for (const QString& note : notes)
        emit say(note);
}

void PeerLink::hear(const QString& text)
{
    if (!m_peer || m_ended)
        return;
    const QJsonObject note = QJsonDocument::fromJson(text.toUtf8()).object();
    try {
        const std::string sdp = note.value(QStringLiteral("sdp")).toString().toStdString();
        if (!sdp.empty()) {
            const QString type = note.value(QStringLiteral("type")).toString();
            // only the friend offers and only the host answers
            if (type != (m_side == Side::Host ? QLatin1String("offer") : QLatin1String("answer")))
                return;
            m_peer->setRemoteDescription(rtc::Description(sdp, type.toStdString()));
            m_heard = true;
            // Addresses that were known early travel inside it.
            m_theirOutside = m_theirOutside || sdp.find(" typ srflx") != std::string::npos || sdp.find(" typ relay") != std::string::npos;
        }
        for (const auto& value : note.value(QStringLiteral("candidates")).toArray()) {
            const QJsonObject one = value.toObject();
            const rtc::Candidate theirs(one.value(QStringLiteral("at")).toString().toStdString(), one.value(QStringLiteral("mid")).toString().toStdString());
            m_theirOutside = m_theirOutside || seenFromOutside(theirs);
            m_peer->addRemoteCandidate(theirs);
        }
    } catch (const std::exception& error) {
        // one bad note is not the end; the patience timer is
        qCDebug(linkLog) << "note:" << kindOf(error.what());
    }
}

void PeerLink::up()
{
    if (m_up || m_ended)
        return;
    m_up = true;
    m_patience.stop();
    rtc::Candidate local;
    rtc::Candidate remote;
    Line line;
    if (m_peer->getSelectedCandidatePair(&local, &remote)) {
        const bool relayed = local.type() == rtc::Candidate::Type::Relayed || remote.type() == rtc::Candidate::Type::Relayed;
        const QHostAddress there(QString::fromStdString(remote.address().value_or(std::string())));
        line.way = relayed ? Line::Way::Relayed : atHome(there) ? Line::Way::SameNetwork : Line::Way::Direct;
        qCInfo(linkLog) << "connected" << (relayed ? "through the relay" : "directly");
    }
    emit connected();
    m_line = line;
    emit lineIs(line);
    m_measure.start();
    if (m_side == Side::Host)
        return;

    m_door = new QTcpServer(this);
    connect(m_door, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket* socket = m_door->nextPendingConnection()) {
            if (m_ended || m_pipes.size() >= kMostPipes) {
                socket->abort();
                socket->deleteLater();
                continue;
            }
            try {
                auto* pipe = new Pipe(m_peer->createDataChannel("game"), this);
                addPipe(pipe);
                pipe->attach(socket);
            } catch (const std::exception& error) {
                qCWarning(linkLog) << "channel:" << kindOf(error.what());
                socket->abort();
                socket->deleteLater();
            }
        }
    });
    const bool again = m_preferred != 0 && m_door->listen(QHostAddress::LocalHost, m_preferred);
    if (!again && !m_door->listen(QHostAddress::LocalHost, 0)) {
        qCWarning(linkLog) << "port:" << m_door->errorString();
        end(QStringLiteral("unreachable"));
        return;
    }
    emit ready(m_door->serverPort());
}

// Host: the friend's launcher opened a channel.
void PeerLink::opened(const std::shared_ptr<rtc::DataChannel>& channel)
{
    if (m_ended) {
        channel->close();
        return;
    }
    if (channel->label() == "portal") {
        // A launcher opens one of these.
        if (m_control) {
            channel->resetCallbacks();
            channel->close();
            end(QStringLiteral("lost"));
            return;
        }
        m_control = channel;
        up();
        return;
    }
    if (channel->label() == "voice") {
        // Asked for by naming a port, and one of them.
        if (m_voice || m_voicePorts.isEmpty()) {
            channel->close();
            return;
        }
        carryVoice(channel);
        m_voiceWay->setPorts(m_voicePorts);
        return;
    }
    if (m_pipes.size() >= kMostPipes) {
        channel->close();
        return;
    }
    // The port on the friend's PC takes any connection from that PC, so each one has to show that it is the
    // friend's own game before the world hears of it.
    auto* pipe = new Pipe(channel, this);
    pipe->guard(m_admitted);
    connect(pipe, &Pipe::passed, this, [this, pipe] {
        if (m_world > 0 && !pipe->attached())
            connectToWorld(pipe);
    });
    connect(pipe, &Pipe::refused, this, [this] {
        qCWarning(linkLog) << "closed a connection that did not log in as the friend who was let in";
        if (!std::exchange(m_turnedAway, true))
            emit turnedAway();
    });
    addPipe(pipe);
}

void PeerLink::addPipe(Pipe* pipe)
{
    m_pipes.append(pipe);
    connect(pipe, &Pipe::finished, this, [this, pipe] {
        m_pipes.removeAll(pipe);
        for (auto it = m_knocking.begin(); it != m_knocking.end();) {
            if (it.value() == pipe)
                it = m_knocking.erase(it);
            else
                ++it;
        }
        pipe->deleteLater();
        emit carrying(static_cast<int>(m_pipes.size()));
    });
    emit carrying(static_cast<int>(m_pipes.size()));
}

void PeerLink::connectToWorld(Pipe* pipe)
{
    // The world lets in only a connection it was told of beforehand, by the port it comes from, so the
    // port is taken first and the world told of it.
    auto* socket = new QTcpSocket;
    if (!socket->bind(QHostAddress(QHostAddress::LocalHost), 0, QAbstractSocket::DontShareAddress) || socket->localPort() == 0) {
        qCWarning(linkLog) << "port:" << socket->errorString();
        delete socket;
        pipe->close();
        return;
    }
    const quint16 from = socket->localPort();
    pipe->attach(socket);
    m_knocking.insert(from, pipe);
    QTimer::singleShot(kDoorPatience, pipe, [this, from] {
        if (m_knocking.contains(from)) {
            qCWarning(linkLog) << "the world did not open its door in time";
            doorShut(from);
        }
    });
    emit wantsDoor(from, pipe->isLogin());
}

void PeerLink::doorOpen(quint16 from)
{
    Pipe* pipe = m_knocking.take(from);
    if (!pipe)
        return;
    if (m_ended || m_world == 0) {
        pipe->close();
        return;
    }
    pipe->connectTo(m_world);
}

void PeerLink::doorShut(quint16 from)
{
    if (Pipe* pipe = m_knocking.take(from))
        pipe->close();
}

void PeerLink::worldAt(quint16 port)
{
    m_world = port;
    if (port == 0)
        return;
    // A copy: one that finds no port to come from closes at once, and leaves the list.
    const QList<Pipe*> pipes = m_pipes;
    for (Pipe* pipe : pipes) {
        if (!pipe->attached() && pipe->mayPass())
            connectToWorld(pipe);
    }
}

void PeerLink::hangUp()
{
    end({});
}

void PeerLink::measure()
{
    if (!m_up || m_ended)
        return;
    const auto delay = m_peer->rtt();
    // While nothing comes through, the last number is an old one.
    if (delay && !m_line.quiet)
        setLine(measured(m_line, static_cast<int>(std::min<long long>(delay->count(), 9999)), m_best, m_slow));
}

void PeerLink::setLine(const Line& line)
{
    if (m_ended || line == m_line)
        return;
    m_line = line;
    emit lineIs(line);
}

void PeerLink::end(const QString& reason)
{
    if (std::exchange(m_ended, true))
        return;
    m_patience.stop();
    m_noteTimer.stop();
    m_measure.stop();
    if (reason == QLatin1String("unreachable"))
        emit stuck(whyStuck(m_heard, m_ownOutside, m_theirOutside));
    if (m_door)
        m_door->close();
    if (m_voiceWay)
        m_voiceWay->setPorts({});
    const QList<Pipe*> pipes = m_pipes;
    for (Pipe* pipe : pipes)
        pipe->close();
    if (m_peer)
        m_peer->close();
    emit ended(reason);
}

#endif

}  // namespace PortalAccount
