// SPDX-License-Identifier: GPL-3.0-only
#include "DiscordLink.h"

#include <QCoreApplication>
#include <QDebug>
#include <QJsonDocument>
#include <QLocalSocket>

#include "PresenceCard.h"

namespace PortalDiscord {

namespace {

// Discord answers a greeting within a moment. One that says nothing for this long is not going to.
constexpr int kGreetingMs = 10'000;
// After being told it sent too much. Longer than any other pause, which is how nudge() knows it.
constexpr int kTooMuchMs = 180'000;
// Looking again because something happened is free, but not on every click between two windows.
constexpr int kNudgeGapMs = 5'000;
constexpr int kGoodbyeMs = 200;
// This many cards refused in full over one connection, and the rest go out plain from the start.
constexpr int kMaxRefusals = 2;

// What Discord says when it hangs up, and when it refuses a command.
constexpr int kCloseInvalidId = 4000;
constexpr int kCloseRateLimited = 4002;
constexpr int kErrorInvalidId = 4007;

}  // namespace

Link::Link(QObject* parent) : QObject(parent)
{
    m_clock.start();
    m_wake.setSingleShot(true);
    m_wake.setTimerType(Qt::VeryCoarseTimer);
    connect(&m_wake, &QTimer::timeout, this, [this] {
        if (m_phase == Phase::Greeting) {
            drop();
            pause();
        } else {
            look();
        }
    });
    m_turn.setSingleShot(true);
    connect(&m_turn, &QTimer::timeout, this, &Link::sendNow);
}

Link::~Link()
{
    drop();
}

void Link::show(const QString& applicationId, const QJsonObject& full, const QJsonObject& plain)
{
    if (full.isEmpty() || !isApplicationId(applicationId)) {
        clear();
        return;
    }
    if (applicationId != m_applicationId) {
        // The application is named in the greeting, so another one needs another connection.
        clear();
        m_applicationId = applicationId;
        m_failures = 0;
    }
    if (m_full != full) {
        m_full = full;
        m_sendPlain = m_refusals >= kMaxRefusals;
    }
    m_plain = plain;

    if (m_refusedId == applicationId)
        return;
    if (m_phase == Phase::Live)
        sendNow();
    else if (m_phase == Phase::Idle)
        look();
    // Otherwise a look is under way or due, and what it finds is told the newest card.
}

void Link::clear(bool wait)
{
    m_full = {};
    m_plain = {};
    m_turn.stop();
    m_wake.stop();
    QLocalSocket* socket = m_socket;
    if (m_phase == Phase::Live && socket) {
        // Not held back for the limit: taking a status down is the one update that must not be late.
        if (!m_sent.isEmpty()) {
            const QJsonObject nothing = setActivityCommand({}, QCoreApplication::applicationPid(), QString::number(++m_nonce));
            write(Op::Frame, QJsonDocument(nothing).toJson(QJsonDocument::Compact));
            m_pacer.sent(m_clock.elapsed());
        }
        write(Op::Close, QByteArrayLiteral("{}"));

        // The socket says goodbye by itself, after the last words are out.
        m_attempt++;
        m_socket = nullptr;
        socket->disconnect(this);
        if (wait) {
            while (socket->bytesToWrite() > 0 && socket->waitForBytesWritten(kGoodbyeMs)) {
            }
        }
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        socket->disconnectFromServer();
        QTimer::singleShot(kGreetingMs, socket, &QObject::deleteLater);
    }
    drop();
    m_phase = Phase::Idle;
    // Switched off and on again counts as asking for another try.
    m_refusedId.clear();
    setStatus(Status::Idle);
}

void Link::nudge()
{
    if (m_phase != Phase::Pausing || m_wake.interval() == kTooMuchMs || m_wake.interval() - m_wake.remainingTime() < kNudgeGapMs)
        return;
    m_wake.stop();
    look();
}

void Link::look()
{
    if (m_full.isEmpty())
        return;
    setStatus(Status::Waiting);
    m_places = endpointsHere();
    tryNext();
}

void Link::tryNext()
{
    drop();
    if (m_places.isEmpty()) {
        pause();
        return;
    }
    m_phase = Phase::Connecting;
    // A new socket for every place. The answers are taken from the event loop, never from inside
    // connectToServer, which on Windows fails before it returns.
    m_socket = new QLocalSocket(this);
    const int attempt = m_attempt;
    connect(
        m_socket, &QLocalSocket::connected, this,
        [this, attempt] {
            if (attempt == m_attempt)
                greet();
        },
        Qt::QueuedConnection);
    connect(m_socket, &QLocalSocket::errorOccurred, this, [this, attempt] { lost(attempt); }, Qt::QueuedConnection);
    connect(m_socket, &QLocalSocket::disconnected, this, [this, attempt] { lost(attempt); }, Qt::QueuedConnection);
    connect(
        m_socket, &QLocalSocket::readyRead, this,
        [this, attempt] {
            if (attempt == m_attempt)
                read();
        },
        Qt::QueuedConnection);
    m_socket->connectToServer(m_places.takeFirst());
}

void Link::greet()
{
    m_phase = Phase::Greeting;
    m_wake.start(kGreetingMs);
    const QJsonObject hello{ { QStringLiteral("v"), 1 }, { QStringLiteral("client_id"), m_applicationId } };
    write(Op::Handshake, QJsonDocument(hello).toJson(QJsonDocument::Compact));
}

void Link::read()
{
    m_reader.feed(m_socket->readAll());
    // Any of these may end the connection, which empties the reader too.
    while (const std::optional<Frame> frame = m_reader.next())
        handle(*frame);
    if (m_reader.isBroken()) {
        qWarning() << "Discord sent something that is not a frame; connecting again later";
        drop();
        pause();
    }
}

void Link::handle(const Frame& frame)
{
    switch (frame.op) {
        case Op::Frame:
            answered(frame.json());
            break;
        case Op::Close:
            closedByDiscord(frame.json());
            break;
        case Op::Ping:
            write(Op::Pong, frame.body);
            break;
        default:
            break;
    }
}

void Link::answered(const QJsonObject& message)
{
    const QString event = message.value(QStringLiteral("evt")).toString();
    if (event == QLatin1String("READY")) {
        if (m_phase != Phase::Greeting)
            return;
        m_wake.stop();
        m_phase = Phase::Live;
        m_failures = 0;
        m_refusals = 0;
        m_sendPlain = false;
        m_sent = {};
        setStatus(Status::Live);
        sendNow();
        return;
    }
    if (event != QLatin1String("ERROR"))
        return;

    const QJsonObject data = message.value(QStringLiteral("data")).toObject();
    const int code = data.value(QStringLiteral("code")).toInt();
    qWarning().noquote() << "Discord refused a status:" << code << data.value(QStringLiteral("message")).toString();
    if (code == kErrorInvalidId) {
        closedByDiscord(QJsonObject{ { QStringLiteral("code"), kCloseInvalidId } });
        return;
    }
    // Only an answer to the card that is meant to be up says anything about it.
    if (message.value(QStringLiteral("nonce")).toString() != m_sentNonce || m_sendPlain)
        return;
    m_refusals++;
    m_sendPlain = true;
    sendNow();
}

void Link::closedByDiscord(const QJsonObject& reason)
{
    const int code = reason.value(QStringLiteral("code")).toInt();
    qInfo().noquote() << "Discord closed the connection:" << code << reason.value(QStringLiteral("message")).toString();
    drop();
    if (code == kCloseInvalidId) {
        m_refusedId = m_applicationId;
        m_phase = Phase::Idle;
        setStatus(Status::Refused);
        return;
    }
    pause();
    if (code == kCloseRateLimited)
        m_wake.start(kTooMuchMs);
}

void Link::lost(int attempt)
{
    if (attempt != m_attempt)
        return;
    // Nobody there, or somebody who is not Discord: on to the next place.
    if (m_phase == Phase::Connecting || m_phase == Phase::Greeting) {
        tryNext();
        return;
    }
    drop();
    pause();
}

// Nobody found, or the connection ended. Tried again after a while, for as long as there is something to show.
void Link::pause()
{
    m_phase = Phase::Pausing;
    m_failures++;
    m_wake.start(static_cast<int>(retryDelayMs(m_failures)));
    setStatus(Status::Waiting);
}

void Link::drop()
{
    m_attempt++;
    m_wake.stop();
    m_turn.stop();
    m_reader.clear();
    m_sent = {};
    m_sentNonce.clear();
    if (!m_socket)
        return;
    QLocalSocket* socket = m_socket;
    m_socket = nullptr;
    socket->disconnect(this);
    socket->abort();
    socket->deleteLater();
}

void Link::sendNow()
{
    if (m_phase != Phase::Live || m_full.isEmpty())
        return;
    const QJsonObject& card = m_sendPlain ? m_plain : m_full;
    if (card == m_sent) {
        // Changed and changed back while it waited.
        m_turn.stop();
        return;
    }
    const qint64 wait = m_pacer.waitMs(m_clock.elapsed());
    if (wait > 0) {
        // What goes out then is whatever is newest by then.
        if (!m_turn.isActive())
            m_turn.start(static_cast<int>(wait));
        return;
    }
    m_turn.stop();
    m_sent = card;
    m_sentNonce = QString::number(++m_nonce);
    m_pacer.sent(m_clock.elapsed());
    const QJsonObject command = setActivityCommand(card, QCoreApplication::applicationPid(), m_sentNonce);
    write(Op::Frame, QJsonDocument(command).toJson(QJsonDocument::Compact));
}

void Link::write(Op op, const QByteArray& body)
{
    if (m_socket)
        m_socket->write(encodeFrame(op, body));
}

void Link::setStatus(Status status)
{
    if (status == m_status)
        return;
    m_status = status;
    emit statusChanged();
}

}  // namespace PortalDiscord
