// SPDX-License-Identifier: GPL-3.0-only
#include "ModrinthSignInTask.h"

#include <QHostAddress>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <memory>

#include "DesktopServices.h"
#include "ModrinthSharedApi.h"
#include "ModrinthSignInAnswer.h"

ModrinthSignInTask::ModrinthSignInTask(QObject* parent) : Task()
{
    Q_UNUSED(parent);
}

void ModrinthSignInTask::executeTask()
{
    setAbortable(true);
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &ModrinthSignInTask::onNewConnection);
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        emitFailed(tr("Could not open a local port for the Modrinth sign-in: %1").arg(m_server->errorString()));
        return;
    }

    // The port only stays open while the dialog is up; give up after a while
    // so a forgotten dialog does not leave a listener running forever.
    auto* timeout = new QTimer(this);
    timeout->setSingleShot(true);
    timeout->setInterval(10 * 60 * 1000);
    connect(timeout, &QTimer::timeout, this, [this]() {
        if (m_done)
            return;
        m_done = true;
        m_server->close();
        emitFailed(tr("The Modrinth sign-in timed out. Please try again."));
    });
    timeout->start();

    QUrl url(ModrinthShared::siteUrl() + "/auth/sign-in");
    QUrlQuery query;
    query.addQueryItem("launcher", "true");
    query.addQueryItem("ipver", "4");
    query.addQueryItem("port", QString::number(m_server->serverPort()));
    url.setQuery(query);

    setStatus(tr("Waiting for you to sign in to Modrinth in your browser…"));
    if (!DesktopServices::openUrl(url)) {
        m_done = true;
        m_server->close();
        emitFailed(tr("Could not open your browser. Visit this URL manually:\n%1").arg(url.toString()));
    }
}

void ModrinthSignInTask::onNewConnection()
{
    // More than a browser opens. Those that ask nothing are closed again, so they cannot keep the sign-in out for good.
    constexpr int kMostOpen = 64;
    while (auto* socket = m_server->nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
        if (m_open >= kMostOpen) {
            socket->abort();
            continue;
        }
        m_open++;
        connect(socket, &QObject::destroyed, this, [this] { m_open--; });
        QTimer::singleShot(10 * 1000, socket, [socket] {
            if (!socket->property("asked").toBool())
                socket->abort();
        });
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer]() {
            if (socket->property("asked").toBool()) {
                socket->readAll();
                return;
            }
            buffer->append(socket->readAll());
            const auto asked = ModrinthSignIn::read(*buffer);
            if (asked.kind == ModrinthSignIn::Asked::Kind::Unfinished)
                return;
            socket->setProperty("asked", true);
            if (asked.kind == ModrinthSignIn::Asked::Kind::TooLong) {
                socket->abort();
                return;
            }
            // One session is looked at at a time, and only a few of them
            if (asked.kind == ModrinthSignIn::Asked::Kind::Session && !m_done && !m_checking && m_tried < 5) {
                m_tried++;
                handleCode(asked.code, socket);
                return;
            }
            reply(socket, ModrinthSignIn::answer(ModrinthSignIn::Page::Nothing));
        });
    }
}

void ModrinthSignInTask::reply(QTcpSocket* socket, const QByteArray& answer)
{
    if (!socket)
        return;
    socket->write(answer);
    socket->flush();
    socket->disconnectFromHost();
}

void ModrinthSignInTask::handleCode(const QString& code, QTcpSocket* socket)
{
    setStatus(tr("Checking the Modrinth session…"));
    m_checking = true;

    // The tab hears how it went once Modrinth has said whose session this is.
    ModrinthShared::validateToken(this, code, [this, code, tab = QPointer<QTcpSocket>(socket)](const ModrinthShared::Response& res) {
        m_checking = false;
        if (m_aborted || m_done)
            return;
        const auto user = res.json.object();
        const QString name = user.value("username").toString();
        if (!res.ok || name.isEmpty()) {
            reply(tab, ModrinthSignIn::answer(ModrinthSignIn::Page::NotSignedIn));
            // Something Modrinth does not know is not the end of it: its page can still come with the real one.
            if (res.status == 401 && m_tried < 5) {
                setStatus(tr("Waiting for you to sign in to Modrinth in your browser…"));
                return;
            }
            m_done = true;
            m_server->close();
            emitFailed(tr("Modrinth returned an invalid session. Please try signing in again."));
            return;
        }
        reply(tab, ModrinthSignIn::answer(ModrinthSignIn::Page::SignedIn, name));
        m_done = true;
        m_server->close();
        ModrinthShared::storeSession(code, user.value("id").toString(), name, true);
        emitSucceeded();
    });
}

bool ModrinthSignInTask::abort()
{
    m_aborted = true;
    m_done = true;
    if (m_server)
        m_server->close();
    emitAborted();
    return true;
}
