// SPDX-License-Identifier: GPL-3.0-only
#include "PeerLink.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#include <algorithm>
#include <utility>

#ifdef PORTAL_PEER_LINK
#include <rtc/rtc.hpp>

#include <chrono>
#include <future>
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

#ifndef PORTAL_PEER_LINK

bool PeerLink::supported()
{
    return false;
}
PeerLink* PeerLink::make(Side side, const QList<MeetingPoint>& points)
{
    return new PeerLink(side, points);
}
PeerLink::PeerLink(Side side, const QList<MeetingPoint>& points) : m_side(side), m_points(points) {}
PeerLink::~PeerLink() = default;
void PeerLink::start()
{
    end(QStringLiteral("unreachable"));
}
void PeerLink::hear(const QString&) {}
void PeerLink::worldAt(quint16) {}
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
// How much may wait to be sent before the game is made to wait, and when it may go on.
constexpr size_t kHigh = 1024 * 1024;
constexpr size_t kLow = 256 * 1024;
constexpr qint64 kSocketBuffer = 256 * 1024;
// A game that stopped reading altogether is not kept in memory for ever.
constexpr qint64 kMostWaiting = 64 * 1024 * 1024;
constexpr int kPatience = 30 * 1000;
// A game has one connection, and one more for a moment when it looks at the server list.
constexpr qsizetype kMostPipes = 8;

// The thread the links live on. It goes with the application object, whether the program ends
// through its event loop or, as a test does, without one: a thread still running when its
// object is destroyed ends the whole program on the spot.
class LinkThread : public QObject {
   public:
    explicit LinkThread(QObject* parent) : QObject(parent)
    {
        thread.setObjectName(QStringLiteral("portal-link"));
        thread.start(QThread::HighPriority);
    }
    ~LinkThread() override { stop(); }

    void stop()
    {
        if (thread.isRunning()) {
            thread.quit();
            thread.wait(3000);
        }
        // The library's own threads end here too, before the program's statics are taken down.
        rtc::Cleanup().wait_for(std::chrono::seconds(2));
    }

    QThread thread;
};

QThread* linkThread()
{
    static LinkThread* holder = [] {
        rtc::InitLogger(rtc::LogLevel::Warning, [](rtc::LogLevel, const std::string& text) { qCDebug(linkLog) << QString::fromStdString(text); });
        auto* made = new LinkThread(qApp);
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, made, [made] { made->stop(); });
        return made;
    }();
    return &holder->thread;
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
        m_inbox.append(reinterpret_cast<const char*>(bytes->data()), static_cast<qsizetype>(bytes->size()));
        if (!std::exchange(m_posted, true))
            QMetaObject::invokeMethod(this, &Pipe::toGame, Qt::QueuedConnection);
    });
}

Pipe::~Pipe()
{
    // Waits for a callback that is running, so none can touch this afterwards.
    m_channel->resetCallbacks();
    m_channel->close();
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
    const auto chunk = static_cast<qint64>(std::min(kChunk, std::max<size_t>(m_channel->maxMessageSize(), 1024)));
    try {
        while (m_socket->bytesAvailable() > 0) {
            if (m_channel->bufferedAmount() >= kHigh)
                return;  // goes on when the library says there is room
            const QByteArray part = m_socket->read(chunk);
            if (part.isEmpty())
                break;
            m_channel->send(reinterpret_cast<const rtc::byte*>(part.constData()), static_cast<size_t>(part.size()));
        }
    } catch (const std::exception& error) {
        qCDebug(linkLog) << "send:" << error.what();
        finish();
        return;
    }
    // everything the game said is on its way; closing a channel waits for that
    if (m_gameDone && m_socket->bytesAvailable() == 0)
        finish();
}

void Pipe::toGame()
{
    if (m_finished || !m_socket || m_socket->state() == QAbstractSocket::ConnectingState || m_socket->state() == QAbstractSocket::HostLookupState) {
        // asked again once the socket is there
        const QMutexLocker locker(&m_lock);
        m_posted = false;
        return;
    }
    QByteArray data;
    bool done = false;
    {
        const QMutexLocker locker(&m_lock);
        data.swap(m_inbox);
        done = m_friendDone;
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

PeerLink::PeerLink(Side side, const QList<MeetingPoint>& points) : m_side(side), m_points(points), m_noteTimer(this), m_patience(this)
{
    // The addresses a PC can be reached at come in quick succession and travel together.
    m_noteTimer.setSingleShot(true);
    m_noteTimer.setInterval(120);
    connect(&m_noteTimer, &QTimer::timeout, this, &PeerLink::flushNotes);
    m_patience.setSingleShot(true);
    m_patience.setInterval(kPatience);
    connect(&m_patience, &QTimer::timeout, this, [this] { end(QStringLiteral("unreachable")); });
}

PeerLink::~PeerLink()
{
    if (m_control)
        m_control->resetCallbacks();
    if (m_peer)
        m_peer->resetCallbacks();
    qDeleteAll(m_pipes);
    m_pipes.clear();
    if (m_peer)
        m_peer->close();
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
        qCWarning(linkLog) << "connection:" << error.what();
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
        QMetaObject::invokeMethod(
            this,
            [this, one] {
                m_candidates.append(one);
                if (!m_noteTimer.isActive())
                    m_noteTimer.start();
            },
            Qt::QueuedConnection);
    });
    m_peer->onStateChange([this](rtc::PeerConnection::State state) {
        if (state != rtc::PeerConnection::State::Failed && state != rtc::PeerConnection::State::Closed)
            return;
        QMetaObject::invokeMethod(this, [this] { end(m_up ? QStringLiteral("lost") : QStringLiteral("unreachable")); }, Qt::QueuedConnection);
    });
    m_patience.start();

    if (m_side == Side::Host) {
        m_peer->onDataChannel([this](const std::shared_ptr<rtc::DataChannel>& channel) {
            QMetaObject::invokeMethod(this, [this, channel] { opened(channel); }, Qt::QueuedConnection);
        });
        return;
    }
    // The first channel carries nothing. Having one starts the connection, and it opening is how both sides know it works.
    m_control = m_peer->createDataChannel("portal");
    m_control->onOpen([this] { QMetaObject::invokeMethod(this, &PeerLink::up, Qt::QueuedConnection); });
}

void PeerLink::flushNotes()
{
    if (m_candidates.isEmpty() || m_ended)
        return;
    const QJsonObject note{ { QStringLiteral("candidates"), std::exchange(m_candidates, {}) } };
    emit say(QString::fromUtf8(QJsonDocument(note).toJson(QJsonDocument::Compact)));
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
        }
        for (const auto& value : note.value(QStringLiteral("candidates")).toArray()) {
            const QJsonObject one = value.toObject();
            m_peer->addRemoteCandidate(
                rtc::Candidate(one.value(QStringLiteral("at")).toString().toStdString(), one.value(QStringLiteral("mid")).toString().toStdString()));
        }
    } catch (const std::exception& error) {
        // one bad note is not the end; the patience timer is
        qCDebug(linkLog) << "note:" << error.what();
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
    if (m_peer->getSelectedCandidatePair(&local, &remote))
        qCInfo(linkLog) << "connected" << (local.type() == rtc::Candidate::Type::Relayed || remote.type() == rtc::Candidate::Type::Relayed ? "through the relay" : "directly");
    emit connected();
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
                qCWarning(linkLog) << "channel:" << error.what();
                socket->abort();
                socket->deleteLater();
            }
        }
    });
    if (!m_door->listen(QHostAddress::LocalHost, 0)) {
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
        m_control = channel;
        up();
        return;
    }
    if (m_pipes.size() >= kMostPipes) {
        channel->close();
        return;
    }
    auto* pipe = new Pipe(channel, this);
    addPipe(pipe);
    if (m_world > 0)
        connectToWorld(pipe);
}

void PeerLink::addPipe(Pipe* pipe)
{
    m_pipes.append(pipe);
    connect(pipe, &Pipe::finished, this, [this, pipe] {
        m_pipes.removeAll(pipe);
        pipe->deleteLater();
        emit carrying(static_cast<int>(m_pipes.size()));
    });
    emit carrying(static_cast<int>(m_pipes.size()));
}

void PeerLink::connectToWorld(Pipe* pipe)
{
    auto* socket = new QTcpSocket;
    pipe->attach(socket);
    socket->connectToHost(QHostAddress(QHostAddress::LocalHost), m_world);
}

void PeerLink::worldAt(quint16 port)
{
    m_world = port;
    if (port == 0)
        return;
    for (Pipe* pipe : std::as_const(m_pipes)) {
        if (!pipe->attached())
            connectToWorld(pipe);
    }
}

void PeerLink::hangUp()
{
    end({});
}

void PeerLink::end(const QString& reason)
{
    if (std::exchange(m_ended, true))
        return;
    m_patience.stop();
    m_noteTimer.stop();
    if (m_door)
        m_door->close();
    const QList<Pipe*> pipes = m_pipes;
    for (Pipe* pipe : pipes)
        pipe->close();
    if (m_peer)
        m_peer->close();
    emit ended(reason);
}

#endif

}  // namespace PortalAccount
