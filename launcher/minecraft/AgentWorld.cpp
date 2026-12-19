// SPDX-License-Identifier: GPL-3.0-only
#include "AgentWorld.h"

#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUuid>

#include <utility>

AgentWorld::AgentWorld(QObject* parent) : QObject(parent), m_server(new QTcpServer(this)), m_token(QUuid::createUuid().toString(QUuid::Id128))
{
    connect(m_server, &QTcpServer::newConnection, this, &AgentWorld::connection);
}

bool AgentWorld::listen()
{
    return m_server->listen(QHostAddress::LocalHost, 0);
}

QString AgentWorld::agentOptions() const
{
    return QStringLiteral("world=%1,worldPort=%2").arg(m_token).arg(m_server->serverPort());
}

void AgentWorld::connection()
{
    while (QTcpSocket* socket = m_server->nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        if (m_socket) {
            // one game, one connection
            socket->abort();
            continue;
        }
        m_socket = socket;
        m_buffer.clear();
        m_known = false;
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
            m_buffer += socket->readAll();
            // the lines are short; anything else is not the game
            if (m_buffer.size() > 4096) {
                socket->abort();
                return;
            }
            qsizetype end = 0;
            while (m_socket == socket && (end = m_buffer.indexOf('\n')) >= 0) {
                const QString text = QString::fromLatin1(m_buffer.left(end)).trimmed();
                m_buffer.remove(0, end + 1);
                line(text);
            }
        });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            if (m_socket != socket)
                return;
            m_socket = nullptr;
            left();
        });
    }
}

void AgentWorld::line(const QString& text)
{
    if (!m_known) {
        m_known = text == QStringLiteral("hello ") + m_token;
        if (!m_known)
            m_socket->abort();
        return;
    }
    if (text == QLatin1String("world open")) {
        m_port = 0;
        if (!std::exchange(m_playing, true))
            emit playingChanged();
    } else if (text == QLatin1String("world closed")) {
        left();
    } else if (text.startsWith(QLatin1String("port "))) {
        const uint port = text.mid(5).toUInt();
        if (port == 0 || port > 65535) {
            emit failed(QStringLiteral("bad-port"));
            return;
        }
        m_port = static_cast<quint16>(port);
        emit opened(m_port);
    } else if (text.startsWith(QLatin1String("failed "))) {
        // whatever was open before is not to be used any more
        m_port = 0;
        emit failed(text.mid(7));
    }
}

void AgentWorld::left()
{
    m_port = 0;
    if (std::exchange(m_playing, false))
        emit playingChanged();
}

void AgentWorld::open()
{
    if (!m_socket || !m_known || !m_playing) {
        emit failed(QStringLiteral("no-game"));
        return;
    }
    if (m_port > 0) {
        emit opened(m_port);
        return;
    }
    m_socket->write("open\n");
    m_socket->flush();
}
