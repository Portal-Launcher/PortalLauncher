// SPDX-License-Identifier: GPL-3.0-only
#include "ModrinthSignInTask.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHostAddress>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <algorithm>
#include <memory>

#include "Application.h"
#include "DesktopServices.h"
#include "ModrinthSharedApi.h"
#include "ModrinthSignInAnswer.h"

namespace {

// The sign-ins waiting for an answer: one from Friends, one from Settings, one from a pack being joined.
QList<ModrinthSignInTask*> s_waiting;
// The last one that went through. The page keeps its button, and pressing it again is not a sign-in that ran out.
QString s_done;

constexpr int kMostTried = 5;

}  // namespace

ModrinthSignInTask::ModrinthSignInTask(QObject* parent) : Task()
{
    Q_UNUSED(parent);
}

ModrinthSignInTask::~ModrinthSignInTask()
{
    s_waiting.removeOne(this);
}

void ModrinthSignInTask::executeTask()
{
    setAbortable(true);
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &ModrinthSignInTask::onNewConnection);
    const bool listening = m_server->listen(QHostAddress::LocalHost, 0);
    // The answer can come as a link too, but only to a sign-in with a key of its own.
    if (!listening && !m_seal.ready()) {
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
        stopWaiting();
        emitFailed(tr("The Modrinth sign-in timed out. Please try again."));
    });
    timeout->start();

    QUrl url(ModrinthShared::siteUrl() + "/auth/sign-in");
    QUrlQuery query;
    query.addQueryItem("launcher", "true");
    if (m_seal.ready()) {
        query.addQueryItem("protocol", "2");
        query.addQueryItem("key", m_seal.publicKey());
        query.addQueryItem("nonce", m_seal.nonce());
        s_waiting.append(this);
        borrowLinks();
    }
    if (listening) {
        query.addQueryItem("ipver", "4");
        query.addQueryItem("port", QString::number(m_server->serverPort()));
    }
    url.setQuery(query);

    m_link = url.toString(QUrl::FullyEncoded);
    setStatus(tr("Waiting for you to sign in to Modrinth in your browser."));
    if (!DesktopServices::openUrl(url))
        setStatus(tr("Copy the sign-in link and paste it into your browser."));
}

bool ModrinthSignInTask::copyLink() const
{
    if (m_done || m_link.isEmpty())
        return false;
    auto* clipboard = QGuiApplication::clipboard();
    if (!clipboard)
        return false;
    clipboard->setText(m_link);
    return clipboard->text() == m_link;
}

void ModrinthSignInTask::borrowLinks()
{
    // Browsers ask before they let a page reach this PC, and a no there leaves only the button on the page. It makes a
    // modrinth:// link, which has to come here and not to the Modrinth App while this sign-in is the one waiting.
    if (!APPLICATION_DYN || QFileInfo::exists(QDir(APPLICATION->dataRoot()).filePath(QStringLiteral(".portal-fixture"))))
        return;
    m_links = std::make_unique<PlayFlow::ProtocolKey::Loan>(QStringLiteral("Software\\Classes"), QStringLiteral("modrinth"),
                                                            QStringLiteral("URL:Modrinth link"), QCoreApplication::applicationFilePath());
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { m_links.reset(); });
}

void ModrinthSignInTask::stopWaiting()
{
    m_done = true;
    s_waiting.removeOne(this);
    if (m_server)
        m_server->close();
    m_links.reset();
}

ModrinthSignInTask::LinkOutcome ModrinthSignInTask::takeLink(const QUrl& url)
{
    const auto link = ModrinthSignIn::readLink(url);
    if (!link.is)
        return LinkOutcome::NotOne;
    const auto task = std::find_if(s_waiting.cbegin(), s_waiting.cend(), [&link](const auto* one) { return one->m_seal.nonce() == link.nonce; });
    if (task == s_waiting.cend())
        return !link.nonce.isEmpty() && link.nonce == s_done ? LinkOutcome::Taken : LinkOutcome::TooLate;
    // The page sends it to the port as well, and one of the two is enough.
    if (!(*task)->m_checking && (*task)->m_tried < kMostTried) {
        (*task)->m_tried++;
        (*task)->handleCode(link.code, nullptr);
    }
    return LinkOutcome::Taken;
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
            const auto asked = ModrinthSignIn::read(*buffer, m_seal.ready() ? m_seal.nonce() : QString());
            if (asked.kind == ModrinthSignIn::Asked::Kind::Unfinished)
                return;
            socket->setProperty("asked", true);
            if (asked.kind == ModrinthSignIn::Asked::Kind::TooLong) {
                socket->abort();
                return;
            }
            // One session is looked at at a time, and only a few of them
            if (asked.kind == ModrinthSignIn::Asked::Kind::Session && !m_done && !m_checking && m_tried < kMostTried) {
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

void ModrinthSignInTask::handleCode(const QString& answer, QTcpSocket* socket)
{
    const QString code = m_seal.ready() ? m_seal.open(answer) : answer;
    if (code.isEmpty()) {
        reply(socket, ModrinthSignIn::answer(ModrinthSignIn::Page::NotSignedIn));
        return;
    }
    setStatus(tr("Checking the Modrinth session…"));
    m_checking = true;
    check(code, socket, 0);
}

void ModrinthSignInTask::check(const QString& code, QTcpSocket* socket, int again)
{
    // The tab hears how it went once Modrinth has said whose session this is.
    ModrinthShared::validateToken(this, code, [this, code, again, tab = QPointer<QTcpSocket>(socket)](const ModrinthShared::Response& res) {
        if (m_aborted || m_done)
            return;
        const auto user = res.json.object();
        const QString name = user.value("username").toString();
        if (!res.ok || name.isEmpty()) {
            // The page hands a session over once, so a connection that drops for a moment must not cost it.
            const bool refused = res.status == 401 || res.status == 403;
            if (!refused && again < 3) {
                QTimer::singleShot(1000 << again, this, [this, code, tab, again] {
                    if (!m_aborted && !m_done)
                        check(code, tab, again + 1);
                });
                return;
            }
            m_checking = false;
            reply(tab, ModrinthSignIn::answer(ModrinthSignIn::Page::NotSignedIn));
            // Something Modrinth does not know is not the end of it: its page can still come with the real one.
            if (refused && m_tried < kMostTried) {
                setStatus(tr("Waiting for you to sign in to Modrinth in your browser."));
                return;
            }
            stopWaiting();
            emitFailed(refused ? tr("Modrinth returned an invalid session. Please try signing in again.")
                               : tr("Portal could not reach Modrinth to finish the sign-in. Check your connection and sign in again."));
            return;
        }
        m_checking = false;
        reply(tab, ModrinthSignIn::answer(ModrinthSignIn::Page::SignedIn, name));
        s_done = m_seal.nonce();
        stopWaiting();
        ModrinthShared::storeSession(code, user.value("id").toString(), name, true);
        emitSucceeded();
    });
}

bool ModrinthSignInTask::abort()
{
    m_aborted = true;
    stopWaiting();
    emitAborted();
    return true;
}
