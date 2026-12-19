// SPDX-License-Identifier: GPL-3.0-only
#include "CliTalk.h"

#include <QDeadlineTimer>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QThread>
#include <QUuid>
#include <memory>

namespace Cli {

namespace {
// An answer is a list of instances at most.
constexpr qint64 kLongestAnswer = 32 * 1024 * 1024;
}  // namespace

QString newReplyName()
{
    return QStringLiteral("portal-cli-") + QUuid::createUuid().toString(QUuid::Id128);
}

bool isReplyName(const QString& name)
{
    static const QRegularExpression shape(QStringLiteral("^portal-cli-[0-9a-f]{32}$"));
    return shape.match(name).hasMatch();
}

Answer ask(const std::function<bool(const QString& replyName)>& send, int patienceMs)
{
    const QDeadlineTimer patience(patienceMs);
    while (true) {
        const QString name = newReplyName();
        QLocalServer server;
        // Only this user's launcher may call back.
        server.setSocketOptions(QLocalServer::UserAccessOption);
        if (!server.listen(name))
            return Answer::failed(Failed, QStringLiteral("Could not wait for the running launcher: %1").arg(server.errorString()));
        if (!send(name))
            return Answer::failed(NoAnswer, QStringLiteral("A launcher is running but could not be reached."));
        if (!server.waitForNewConnection(15000))
            return Answer::failed(NoAnswer, QStringLiteral("The running launcher did not answer."));
        const std::unique_ptr<QLocalSocket> socket(server.nextPendingConnection());
        QByteArray bytes;
        while (socket && bytes.size() < kLongestAnswer) {
            bytes += socket->readAll();
            if (socket->state() != QLocalSocket::ConnectedState)
                break;
            socket->waitForReadyRead(1000);
        }
        if (socket)
            bytes += socket->readAll();
        const Answer answer = Answer::fromWire(bytes);
        if (!answer.busy || patience.hasExpired())
            return answer;
        QThread::msleep(500);
    }
}

Reply::Reply(const QString& name, QObject* parent) : QObject(parent)
{
    if (!isReplyName(name))
        return;
    m_socket = new QLocalSocket(this);
    m_socket->connectToServer(name);
    // The other side is a process waiting for exactly this; it is there or it is gone.
    m_socket->waitForConnected(1000);
}

Reply::~Reply() = default;

void Reply::send(const Answer& answer)
{
    if (m_socket && m_socket->state() == QLocalSocket::ConnectedState) {
        m_socket->write(answer.toWire());
        m_socket->flush();
        m_socket->waitForBytesWritten(2000);
        m_socket->disconnectFromServer();
    }
    deleteLater();
}

void Reply::send(const QString& name, const Answer& answer, QObject* parent)
{
    (new Reply(name, parent))->send(answer);
}

}  // namespace Cli
