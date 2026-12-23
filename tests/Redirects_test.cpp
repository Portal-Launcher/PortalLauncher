// SPDX-License-Identifier: GPL-3.0-only
#include <QCoreApplication>
#include <QEventLoop>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "net/NetworkAccess.h"
#include "net/RawHeaderProxy.h"
#ifndef LAUNCHER_APPLICATION
#include "net/Request.h"
#endif

// Answers every request the same way, and keeps what it was asked.
class Server : public QTcpServer {
    Q_OBJECT
   public:
    QList<QByteArray> asked;
    QByteArray answer = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok";

    Server()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* socket = nextPendingConnection();
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                const QByteArray so = socket->property("asked").toByteArray() + socket->readAll();
                socket->setProperty("asked", so);
                if (!so.contains("\r\n\r\n") || socket->property("done").toBool())
                    return;
                socket->setProperty("done", true);
                asked.append(so);
                socket->write(so.startsWith("GET /here") ? QByteArray("HTTP/1.1 200 OK\r\nContent-Length: 4\r\nConnection: close\r\n\r\nhere") : answer);
                socket->disconnectFromHost();
            });
        });
    }
    QUrl url(const QString& path = "/file") const { return QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(serverPort()).arg(path)); }
    void sendTo(const QByteArray& where)
    {
        answer = "HTTP/1.1 302 Found\r\nLocation: " + where + "\r\nContent-Length: 9\r\nConnection: close\r\n\r\nelsewhere";
    }
};

class RedirectsTest : public QObject {
    Q_OBJECT

    static std::unique_ptr<QNetworkReply> get(QNetworkAccessManager& network, const QNetworkRequest& request)
    {
        std::unique_ptr<QNetworkReply> reply(network.get(request));
        QEventLoop loop;
        connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        return reply;
    }

#ifndef LAUNCHER_APPLICATION
    // A sign-in for one server only, like the launcher's own.
    class OnePort : public Net::HeaderProxy {
       public:
        explicit OnePort(int port) : m_port(port) {}
        QList<Net::HeaderPair> headers(const QNetworkRequest& request) const override
        {
            return request.url().port() == m_port ? QList<Net::HeaderPair>{ { "x-api-key", "for-one-server" } } : QList<Net::HeaderPair>{};
        }
        bool looksAtHost() const override { return true; }

       private:
        int m_port;
    };

    // Like the launcher's own, it outlives the requests, which go a moment after the last one lets go of them.
    QNetworkAccessManager m_network;
    Net::NetworkAccess m_access;

    static bool run(Net::Request& request)
    {
        QSignalSpy finished(&request, &Task::finished);
        request.start();
        return (finished.count() || finished.wait(10000)) && request.wasSuccessful();
    }
#endif

   private slots:
    // The settings' words for a proxy. By hand but without an address it is none, as the settings page says.
    void theProxyTheSettingsAskFor()
    {
        const auto type = [](const QString& kind, const QString& address) {
            return Net::proxyFor(kind, address, 8080, QStringLiteral("ann"), QStringLiteral("secret")).type();
        };
        QCOMPARE(type(QStringLiteral("None"), QStringLiteral("10.0.0.1")), QNetworkProxy::NoProxy);
        QCOMPARE(type(QStringLiteral("Default"), QStringLiteral("10.0.0.1")), QNetworkProxy::DefaultProxy);
        QCOMPARE(type(QStringLiteral("HTTP"), QStringLiteral("10.0.0.1")), QNetworkProxy::HttpProxy);
        QCOMPARE(type(QStringLiteral("SOCKS5"), QStringLiteral("10.0.0.1")), QNetworkProxy::Socks5Proxy);
        QCOMPARE(type(QStringLiteral("HTTP"), QStringLiteral(" ")), QNetworkProxy::NoProxy);
        QCOMPARE(type(QStringLiteral("SOCKS5"), QString()), QNetworkProxy::NoProxy);
        const QNetworkProxy proxy =
            Net::proxyFor(QStringLiteral("HTTP"), QStringLiteral(" 10.0.0.1 "), 40000, QStringLiteral("ann"), QStringLiteral("secret"));
        QCOMPARE(proxy.hostName(), QStringLiteral("10.0.0.1"));
        QCOMPARE(proxy.port(), quint16(40000));
        QCOMPARE(proxy.user(), QStringLiteral("ann"));
    }

    void cleanup() { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); }

    void aSignInStaysOnItsServer_data()
    {
        QTest::addColumn<QByteArray>("header");
        QTest::newRow("a sign-in") << QByteArray("Authorization");
        QTest::newRow("a key") << QByteArray("x-api-key");
        QTest::newRow("one nobody listed") << QByteArray("X-Something-New");
    }

    void aSignInStaysOnItsServer()
    {
        QFETCH(QByteArray, header);
        Server home, other;
        home.sendTo(other.url().toEncoded());
        Net::NetworkAccess network;
        QNetworkRequest request(home.url());
        request.setRawHeader(header, "secret");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        const auto reply = get(network, request);
        QCOMPARE(home.asked.size(), 1);
        QVERIFY(home.asked.first().contains("secret"));
        QCOMPARE(other.asked.size(), 0);
        QVERIFY(reply->error() != QNetworkReply::NoError);
    }

    void onItsServerItGoesAlong()
    {
        Server home;
        home.sendTo("/here");
        Net::NetworkAccess network;
        QNetworkRequest request(home.url());
        request.setRawHeader("Authorization", "secret");
        const auto reply = get(network, request);
        QCOMPARE(reply->readAll(), QByteArray("here"));
        QVERIFY(home.asked.last().contains("secret"));
    }

    void whereASignInMayGo_data()
    {
        QTest::addColumn<QString>("address");
        QTest::addColumn<bool>("safe");
        QTest::newRow("https") << "https://example.com/a" << true;
        QTest::newRow("wss") << "wss://example.com/a" << true;
        QTest::newRow("http") << "http://example.com/a" << false;
        QTest::newRow("ws") << "ws://example.com/a" << false;
        QTest::newRow("this computer") << "http://127.0.0.1:8787/a" << true;
        QTest::newRow("this computer, IPv6") << "http://[::1]:8787/a" << true;
        QTest::newRow("this computer by name") << "http://localhost:8787/a" << true;
        QTest::newRow("a name that starts like it") << "http://localhost.example.com/a" << false;
        QTest::newRow("a number that starts like it") << "http://127.0.0.1.example.com/a" << false;
        QTest::newRow("this computer as somebody's name") << "http://127.0.0.1@example.com/a" << false;
        QTest::newRow("another PC here") << "http://192.168.1.20/a" << false;
        QTest::newRow("a file") << "ftp://127.0.0.1/a" << false;
    }

    void whereASignInMayGo()
    {
        QFETCH(QString, address);
        QFETCH(bool, safe);
        QCOMPARE(Net::safeForSignIn(QUrl(address)), safe);
    }

    void aSignInIsNotSentInTheOpen_data()
    {
        QTest::addColumn<QByteArray>("header");
        QTest::newRow("a sign-in") << QByteArray("authorization");
        QTest::newRow("a key") << QByteArray("X-API-Key");
        QTest::newRow("a cookie") << QByteArray("Cookie");
    }

    // The server stands in for the way there: every plain request would come past it.
    void aSignInIsNotSentInTheOpen()
    {
        QFETCH(QByteArray, header);
        Server way;
        Net::NetworkAccess network;
        network.setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, "127.0.0.1", way.serverPort()));
        QNetworkRequest request(QUrl("http://portal.invalid/file"));
        QCOMPARE(get(network, request)->readAll(), QByteArray("ok"));
        QCOMPARE(way.asked.size(), 1);

        request.setRawHeader(header, "secret=1");
        QSignalSpy over(&network, &QNetworkAccessManager::finished);
        const auto reply = get(network, request);
        QCOMPARE(way.asked.size(), 1);
        QVERIFY(reply->isFinished());
        QVERIFY(reply->error() != QNetworkReply::NoError);
        QVERIFY(reply->errorString().contains("portal.invalid"));
        QVERIFY(!reply->errorString().contains("secret"));
        QCOMPARE(reply->readAll(), QByteArray());
        QCOMPARE(over.count(), 1);
    }

    void onlyTheWebIsAsked_data()
    {
        QTest::addColumn<QUrl>("url");
        QTest::newRow("a file here") << QUrl::fromLocalFile(QCoreApplication::applicationFilePath());
        QTest::newRow("a file on another computer") << QUrl("file://portal.invalid/share/mod.jar");
        QTest::newRow("one of the program's own") << QUrl("qrc:/x");
        QTest::newRow("data") << QUrl("data:text/plain,hello");
        QTest::newRow("nothing") << QUrl();
    }

    void onlyTheWebIsAsked()
    {
        QFETCH(QUrl, url);
        Net::NetworkAccess network;
        const auto reply = get(network, QNetworkRequest(url));
        QVERIFY(reply->isFinished());
        QVERIFY(reply->error() != QNetworkReply::NoError);
        QVERIFY(!reply->errorString().isEmpty());
        QCOMPARE(reply->readAll(), QByteArray());
    }

    void withoutOneItGoesAnywhere()
    {
        Server home, other;
        home.sendTo(other.url().toEncoded());
        Net::NetworkAccess network;
        QNetworkRequest request(home.url());
        request.setRawHeader("Accept", "application/json");
        QCOMPARE(get(network, request)->readAll(), QByteArray("ok"));
        QCOMPARE(other.asked.size(), 1);
    }

#ifndef LAUNCHER_APPLICATION
    // A download goes on to the other server, without what was meant for the first.
    void aDownloadGoesOnWithoutIt()
    {
        Server home, other;
        home.sendTo(other.url("/there").toEncoded());
        QTemporaryDir dir;
        const auto request = Net::Request::makeFile(home.url(), dir.filePath("a.jar"));
        request->setNetwork(&m_network);
        request->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(QList<Net::HeaderPair>{ { "Authorization", "secret" } }));
        request->addHeaderProxy(std::make_unique<OnePort>(home.serverPort()));
        QVERIFY(run(*request));
        QVERIFY(home.asked.first().contains("secret"));
        QVERIFY(home.asked.first().contains("for-one-server"));
        QCOMPARE(other.asked.size(), 1);
        QVERIFY(!other.asked.first().contains("secret"));
        QVERIFY(!other.asked.first().contains("for-one-server"));
        QFile file(dir.filePath("a.jar"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("ok"));  // and nothing of the page that sent it on
    }

    // Each server gets what is its own, and a sign-in that was left behind does not come back on the way.
    void eachServerGetsItsOwn()
    {
        Server home, other;
        home.sendTo(other.url().toEncoded());
        other.sendTo("/here");
        auto [request, data] = Net::Request::makeByteArray(home.url());
        request->setNetwork(&m_network);
        request->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(QList<Net::HeaderPair>{ { "Authorization", "secret" } }));
        request->addHeaderProxy(std::make_unique<OnePort>(other.serverPort()));
        QVERIFY(run(*request));
        QCOMPARE(*data, QByteArray("here"));
        QVERIFY(!home.asked.first().contains("for-one-server"));
        QCOMPARE(other.asked.size(), 2);
        for (const QByteArray& one : other.asked) {
            QVERIFY(one.contains("for-one-server"));
            QVERIFY(!one.contains("secret"));
        }
    }

    void goingInCirclesEnds()
    {
        Server home;
        home.sendTo("/again");
        auto [request, data] = Net::Request::makeByteArray(home.url());
        request->setNetwork(&m_network);
        request->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(QList<Net::HeaderPair>{ { "Authorization", "secret" } }));
        QVERIFY(!run(*request));
        QVERIFY(home.asked.size() <= 12);
    }

    // A task that asks says why it failed.
    void aTaskSaysWhyNothingWasSent()
    {
        auto [request, data] = Net::Request::makeByteArray(QUrl("http://portal.invalid/file"));
        request->setNetwork(&m_access);
        request->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(QList<Net::HeaderPair>{ { "Authorization", "secret" } }));
        QVERIFY(!run(*request));
        QVERIFY(request->failReason().contains("portal.invalid"));
    }

    // What is sent does not follow to another server at all.
    void anUploadStays()
    {
        Server home, other;
        home.sendTo(other.url().toEncoded());
        auto [request, data] = Net::Request::makeByteArray(home.url(), QByteArray("{}"));
        request->setNetwork(&m_network);
        request->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(QList<Net::HeaderPair>{ { "Authorization", "secret" } }));
        QVERIFY(!run(*request));
        QCOMPARE(home.asked.size(), 1);
        QCOMPARE(other.asked.size(), 0);
        QVERIFY(request->failReason().contains("another server"));
    }

    // "Created" says with the same header where the new thing is. It is not sent again.
    void whatWasMadeIsNoRedirect()
    {
        Server home;
        home.answer = "HTTP/1.1 201 Created\r\nLocation: /here\r\nContent-Length: 4\r\nConnection: close\r\n\r\nmade";
        auto [request, data] = Net::Request::makeByteArray(home.url(), QByteArray("{}"));
        request->setNetwork(&m_network);
        QVERIFY(run(*request));
        QCOMPARE(*data, QByteArray("made"));
        QCOMPARE(home.asked.size(), 1);
    }
#endif
};

QTEST_GUILESS_MAIN(RedirectsTest)

#include "Redirects_test.moc"
