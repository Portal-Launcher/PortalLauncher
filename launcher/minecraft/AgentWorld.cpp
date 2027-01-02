// SPDX-License-Identifier: GPL-3.0-only
#include "AgentWorld.h"

#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUuid>

#include <memory>
#include <utility>

#include "FileSystem.h"
#include "sandbox/BoxWay.h"

namespace {
// what may come before the hello, and how long it may take: the game says it at once
constexpr int helloMs = 3000;
constexpr qsizetype helloBytes = 256;
// connections that have not said hello yet; more are turned away at once
constexpr int waitingAtMost = 4;
constexpr qsizetype lineBytes = 4096;
constexpr qsizetype allowingAtMost = 32;

// the same time whatever the text, so nobody learns the key a letter at a time
bool sameKey(const QByteArray& a, const QByteArray& b)
{
    if (a.size() != b.size())
        return false;
    unsigned char difference = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        difference |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    return difference == 0;
}
}  // namespace

AgentWorld::AgentWorld(QObject* parent)
    : QObject(parent)
    , m_server(new QTcpServer(this))
    , m_token(QUuid::createUuid().toString(QUuid::Id128))
    , m_asking(new QTimer(this))
    , m_opening(new QTimer(this))
    , m_closing(new QTimer(this))
{
    connect(m_server, &QTcpServer::newConnection, this, &AgentWorld::connection);
    m_asking->setSingleShot(true);
    m_opening->setSingleShot(true);
    m_closing->setSingleShot(true);
    connect(m_asking, &QTimer::timeout, this, [this] { setCan(Can::Yes); });
    connect(m_opening, &QTimer::timeout, this, [this] {
        // An opening that comes later is called off, so nothing the launcher does not know of stays open.
        if (m_socket)
            m_socket->write("close\n");
        emit failed(QStringLiteral("no-answer"));
    });
    connect(m_closing, &QTimer::timeout, this, [this] { emit failed(QStringLiteral("not-closed")); });
}

AgentWorld::~AgentWorld()
{
    removeKey();
}

bool AgentWorld::listen(const QString& keyFolder, QString* error)
{
    auto fail = [this, error](const QString& why) {
        if (error)
            *error = why;
        m_server->close();
        return false;
    };
    if (!m_server->listen(QHostAddress::LocalHost, 0))
        return fail(QStringLiteral("no port on 127.0.0.1 could be opened for it (%1)").arg(m_server->errorString()));

    const QString path = QDir(keyFolder).absoluteFilePath(QStringLiteral("world-%1.key").arg(QUuid::createUuid().toString(QUuid::Id128)));
    QFile file(path);
    const QByteArray key = m_token.toLatin1();
    // a new file, never one that is there already, readable by this user only (on Windows by its access list)
    const bool made = file.open(QIODevice::WriteOnly | QIODevice::NewOnly, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const bool written = made && file.write(key) == key.size() && file.flush();
    const QString why = file.errorString();
    file.close();
    if (!written) {
        if (made)
            QFile::remove(path);
        return fail(QStringLiteral("its key could not be written to %1 (%2)").arg(QDir::toNativeSeparators(path), why));
    }
    m_keyFile = path;

    // the JVM reads its command line in the local code page, so a folder that does not fit gets its short name
#ifdef Q_OS_WIN
    const QString passed = QDir::toNativeSeparators(FS::getPathNameInLocal8bit(path));
#else
    const QString passed = path;
#endif
    // the agent's options are split at commas
    if (passed.contains(QLatin1Char(','))) {
        removeKey();
        return fail(QStringLiteral("the folder of its key has a comma in its path and cannot be given to the game: %1")
                        .arg(QDir::toNativeSeparators(keyFolder)));
    }
    m_options = QStringLiteral("worldKey=%1,worldPort=%2").arg(passed).arg(m_server->serverPort());
    return true;
}

void AgentWorld::setWay(Sandbox::BoxWay* way)
{
    m_way = way;
    if (way)
        way->lend(m_server->serverPort());
}

void AgentWorld::removeKey()
{
    // the game deletes it once it has read it; this is for a game that never got that far
    if (!m_keyFile.isEmpty()) {
        QFile::remove(m_keyFile);
        m_keyFile.clear();
    }
}

void AgentWorld::connection()
{
    while (QTcpSocket* socket = m_server->nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        int waiting = 0;
        for (const QTcpSocket* other : m_server->findChildren<QTcpSocket*>(Qt::FindDirectChildrenOnly)) {
            if (other != m_socket && other->state() == QAbstractSocket::ConnectedState)
                ++waiting;
        }
        // one game, one connection, and the key was for that one
        if (m_spent || waiting > waitingAtMost) {
            socket->abort();
            continue;
        }
        // Nothing is taken from a connection before it said hello with the key: one that only connects
        // takes no place the game needs, and is gone after a moment.
        QTimer::singleShot(helloMs, socket, [this, socket] {
            if (socket != m_socket)
                socket->abort();
        });
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
            *buffer += socket->readAll();
            // the lines are short; anything else is not the game
            if (buffer->size() > (socket == m_socket ? lineBytes : helloBytes)) {
                socket->abort();
                return;
            }
            qsizetype end = 0;
            while ((end = buffer->indexOf('\n')) >= 0) {
                const QString text = QString::fromLatin1(buffer->left(end)).trimmed();
                buffer->remove(0, end + 1);
                if (!heard(socket, text))
                    return;
            }
        });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            if (m_socket != socket)
                return;
            m_socket = nullptr;
            m_cut = m_playing;
            left();
        });
    }
}

bool AgentWorld::heard(QTcpSocket* socket, const QString& text)
{
    if (socket == m_socket) {
        line(text);
        return m_socket == socket;
    }
    if (!m_socket && !m_spent && sameKey(text.toLatin1(), QByteArray("hello ") + m_token.toLatin1())) {
        m_socket = socket;
        m_spent = true;
        removeKey();
        return true;
    }
    socket->abort();
    return false;
}

void AgentWorld::line(const QString& text)
{
    if (text == QLatin1String("world open")) {
        // Entered while the one before is still being saved: that one is over all the same, and with it who was let in.
        if (m_playing)
            left();
        m_port = 0;
        m_playing = true;
        m_cut = false;
        m_can = Can::Asking;
        m_cannot.clear();
        m_socket->write("could\n");
        m_asking->start(canMs);
        emit playingChanged();
    } else if (text == QLatin1String("can") || text.startsWith(QLatin1String("cannot "))) {
        // an answer that comes when it is known better is not one any more
        if (!m_playing || !m_asking->isActive())
            return;
        m_asking->stop();
        const QString why = text.mid(7).left(40);
        setCan(why.isEmpty() ? Can::Yes : Can::No, why);
    } else if (text == QLatin1String("world closed")) {
        left();
    } else if (text.startsWith(QLatin1String("port "))) {
        if (!m_opening->isActive()) {
            // too late, or never asked for: whatever it is, it is closed again and not used
            m_socket->write("close\n");
            return;
        }
        m_opening->stop();
        const uint port = text.mid(5).toUInt();
        if (port == 0 || port > 65535) {
            m_socket->write("close\n");
            emit failed(QStringLiteral("bad-port"));
            return;
        }
        m_inside = static_cast<quint16>(port);
        m_port = m_way ? m_way->doorTo(m_inside) : m_inside;
        if (m_port == 0) {
            m_socket->write("close\n");
            emit failed(QStringLiteral("bad-port"));
            return;
        }
        emit opened(m_port);
    } else if (text.startsWith(QLatin1String("failed "))) {
        // the answer to an opening that was called off is not news
        if (!m_opening->isActive())
            return;
        m_opening->stop();
        m_port = 0;
        const QString reason = text.mid(7);
        // These hold until the world is left, so nobody is offered it again.
        static const QStringList lasting{ QStringLiteral("not-local"), QStringLiteral("exposed"), QStringLiteral("no-door"), QStringLiteral("announced"), QStringLiteral("lan-open") };
        const bool lasts = lasting.contains(reason);
        emit failed(reason);
        if (lasts && m_playing)
            setCan(Can::No, reason);
    } else if (text.startsWith(QLatin1String("allowed ")) || text.startsWith(QLatin1String("refused "))) {
        const uint from = text.mid(8).toUInt();
        if (from > 0 && from <= 65535)
            allowed(static_cast<quint16>(from), text.startsWith(QLatin1String("allowed ")));
    } else if (text == QLatin1String("closed")) {
        if (m_closing->isActive()) {
            m_closing->stop();
            emit closed();
        }
    }
}

void AgentWorld::setCan(Can can, const QString& why)
{
    m_asking->stop();
    if (m_can == can && m_cannot == why)
        return;
    m_can = can;
    m_cannot = why;
    emit canChanged();
}

void AgentWorld::left()
{
    m_asking->stop();
    m_can = Can::Asking;
    m_cannot.clear();
    m_port = 0;
    refuseAll();
    if (m_opening->isActive()) {
        m_opening->stop();
        emit failed(QStringLiteral("no-game"));
    }
    // a world that is gone is closed
    if (m_closing->isActive()) {
        m_closing->stop();
        emit closed();
    }
    if (std::exchange(m_playing, false))
        emit playingChanged();
}

void AgentWorld::open()
{
    if (!m_socket || !m_playing) {
        emit failed(QStringLiteral("no-game"));
        return;
    }
    if (m_port > 0) {
        emit opened(m_port);
        return;
    }
    // the answer to the question that is out answers this one too
    if (m_opening->isActive())
        return;
    m_socket->write("open\n");
    m_opening->start(openMs);
}

void AgentWorld::allow(quint16 from, QObject* context, std::function<void(bool)> done)
{
    if (!context || !done)
        return;
    if (from == 0 || !m_socket || !m_playing || m_port == 0 || m_closing->isActive() || m_allowing.size() >= allowingAtMost) {
        QTimer::singleShot(0, context, [done] { done(false); });
        return;
    }
    if (m_way) {
        // The agent lets it in when it gets there.
        m_way->letIn(from);
        QTimer::singleShot(0, context, [done] { done(true); });
        return;
    }
    // the same port twice: the first one is over
    allowed(from, false);
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this, from] { allowed(from, false); });
    m_allowing.insert(from, Allowing{ context, std::move(done), timer });
    timer->start(answerMs);
    m_socket->write(QByteArray("allow ") + QByteArray::number(from) + '\n');
}

void AgentWorld::allowed(quint16 from, bool yes)
{
    const auto it = m_allowing.find(from);
    if (it == m_allowing.end())
        return;
    const Allowing one = it.value();
    m_allowing.erase(it);
    one.timer->stop();
    one.timer->deleteLater();
    if (one.context) {
        const std::function<void(bool)> done = one.done;
        QTimer::singleShot(0, one.context.data(), [done, yes] { done(yes); });
    }
}

void AgentWorld::refuseAll()
{
    const QList<quint16> ports = m_allowing.keys();
    for (const quint16 from : ports)
        allowed(from, false);
}

void AgentWorld::close()
{
    // Only what is open, or about to be, is closed: the game closes whatever it could not use by itself.
    const bool busy = m_port > 0 || m_opening->isActive();
    m_port = 0;
    refuseAll();
    if (!m_socket || !busy)
        return;
    // an opening that is under way is called off with it
    m_opening->stop();
    m_socket->write("close\n");
    m_closing->start(answerMs);
}
