// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Asking servers how they are, against small servers on this PC: one that answers, one that takes
 *  the connection and stays silent, and an address where nobody listens.
 */
#include <QPointer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

#include "ui/pages/instance/ServerPinger.h"

namespace {

// What a Minecraft server sends back for a status request: length, packet 0, length, json.
QByteArray statusPacket(const QByteArray& json)
{
    const auto varInt = [](int value) {
        QByteArray out;
        do {
            const int rest = value >> 7;
            out.append(static_cast<char>((value & 0x7F) | (rest ? 0x80 : 0)));
            value = rest;
        } while (value);
        return out;
    };
    const QByteArray body = varInt(0) + varInt(static_cast<int>(json.size())) + json;
    return varInt(static_cast<int>(body.size())) + body;
}

class StatusServer : public QTcpServer {
   public:
    explicit StatusServer(bool answers, int players = 3)
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this, answers, players] {
            QTcpSocket* socket = nextPendingConnection();
            socket->setParent(this);
            connections++;
            connect(socket, &QTcpSocket::disconnected, this, [this] { left++; });
            if (answers) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket, players] {
                    socket->readAll();
                    socket->write(statusPacket(QStringLiteral(R"({"version":{"name":"1.21.1"},"players":{"max":20,"online":%1},"description":"Hello"})")
                                                   .arg(players)
                                                   .toUtf8()));
                    socket->flush();
                });
            }
        });
    }
    QString address() const { return QStringLiteral("127.0.0.1:%1").arg(serverPort()); }

    int connections = 0;
    int left = 0;
};

// Keeps the last thing said about each row.
struct Rows {
    QHash<QString, int> players;  // -1 for unreachable
    int answers = 0;

    explicit Rows(ServerPinger& pinger)
    {
        QObject::connect(&pinger, &ServerPinger::online, &pinger, [this](const QString& id, const ServerPingTask* said) {
            players.insert(id, said->m_outputOnlinePlayers);
            answers++;
        });
        QObject::connect(&pinger, &ServerPinger::unreachable, &pinger, [this](const QString& id) {
            players.insert(id, -1);
            answers++;
        });
    }
};

}  // namespace

class ServerPingerTest : public QObject {
    Q_OBJECT

   private slots:
    void aServerAnswers()
    {
        StatusServer server(true, 7);
        ServerPinger pinger;
        Rows rows(pinger);
        QSignalSpy busy(&pinger, &ServerPinger::busyChanged);
        pinger.ask(QStringLiteral("a"), server.address());
        QVERIFY(pinger.busy());
        QTRY_VERIFY(!pinger.busy());
        QCOMPARE(rows.players.value(QStringLiteral("a")), 7);
        QCOMPARE(busy.count(), 2);
    }

    // The bug players saw: a server added while the others were still being asked left those on "pinging" for good.
    void aServerAddedWhileOthersAreAsked()
    {
        StatusServer silent(false);
        StatusServer server(true);
        ServerPinger pinger(nullptr, 1500);
        Rows rows(pinger);
        pinger.ask(QStringLiteral("a"), silent.address());
        pinger.ask(QStringLiteral("b"), silent.address());
        QTRY_COMPARE(silent.connections, 2);
        pinger.ask(QStringLiteral("c"), server.address());
        QTRY_COMPARE(rows.players.value(QStringLiteral("c"), -2), 3);
        QVERIFY(pinger.asking(QStringLiteral("a")));
        QTRY_VERIFY(!pinger.busy());
        QCOMPARE(rows.players.value(QStringLiteral("a"), -2), -1);
        QCOMPARE(rows.players.value(QStringLiteral("b"), -2), -1);
        QCOMPARE(rows.answers, 3);
        // And the connections nobody waits for are closed.
        QTRY_COMPARE(silent.left, 2);
    }

    void silentServersDoNotHoldUpTheRest()
    {
        StatusServer silent(false);
        StatusServer server(true);
        ServerPinger pinger(nullptr, 400);
        pinger.setAtOnce(2);
        Rows rows(pinger);
        for (int i = 0; i < 4; i++)
            pinger.ask(QStringLiteral("silent%1").arg(i), silent.address());
        pinger.ask(QStringLiteral("last"), server.address());
        QTRY_COMPARE(silent.connections, 2);
        QTest::qWait(100);
        QCOMPARE(silent.connections, 2);
        QTRY_VERIFY(!pinger.busy());
        QCOMPARE(rows.players.value(QStringLiteral("last")), 3);
        QCOMPARE(rows.answers, 5);
    }

    // The address of a row was changed: what the old one says is not about it any more.
    void askingAgainReplacesTheQuestion()
    {
        StatusServer before(true, 1);
        StatusServer after(true, 2);
        ServerPinger pinger;
        Rows rows(pinger);
        pinger.ask(QStringLiteral("a"), before.address());
        pinger.ask(QStringLiteral("a"), after.address());
        QTRY_VERIFY(!pinger.busy());
        QTest::qWait(100);
        QCOMPARE(rows.answers, 1);
        QCOMPARE(rows.players.value(QStringLiteral("a")), 2);
    }

    void aRowThatIsGoneSaysNothing()
    {
        StatusServer silent(false);
        StatusServer server(true);
        ServerPinger pinger;
        pinger.setAtOnce(1);
        Rows rows(pinger);
        pinger.ask(QStringLiteral("a"), silent.address());
        pinger.ask(QStringLiteral("b"), server.address());
        QTRY_COMPARE(silent.connections, 1);
        // Its place goes to the next one.
        pinger.forget(QStringLiteral("a"));
        QTRY_VERIFY(!pinger.busy());
        QCOMPARE(rows.answers, 1);
        QCOMPARE(rows.players.value(QStringLiteral("b")), 3);
    }

    void clearingEndsEveryQuestion()
    {
        StatusServer silent(false);
        ServerPinger pinger;
        pinger.setAtOnce(1);
        Rows rows(pinger);
        for (int i = 0; i < 3; i++)
            pinger.ask(QString::number(i), silent.address());
        QTRY_COMPARE(silent.connections, 1);
        pinger.clear();
        QVERIFY(!pinger.busy());
        QTest::qWait(100);
        QCOMPARE(rows.answers, 0);
        QCOMPARE(silent.connections, 1);
        // It can be used again.
        StatusServer server(true);
        pinger.ask(QStringLiteral("a"), server.address());
        QTRY_COMPARE(rows.answers, 1);
    }

    void goingAwayInTheMiddle()
    {
        StatusServer silent(false);
        {
            ServerPinger pinger;
            pinger.ask(QStringLiteral("a"), silent.address());
            QTRY_COMPARE(silent.connections, 1);
        }
        QTRY_COMPARE(silent.left, 1);
    }

    void aPingEndsAtItsLimitAndCanBeStopped()
    {
        StatusServer silent(false);
        ServerPingTask late(QStringLiteral("127.0.0.1"), silent.serverPort(), 200);
        QSignalSpy failed(&late, &Task::failed);
        late.start();
        QTRY_COMPARE(failed.count(), 1);
        ServerPingTask stopped(QStringLiteral("127.0.0.1"), silent.serverPort());
        QSignalSpy finished(&stopped, &Task::finished);
        stopped.start();
        QVERIFY(stopped.canAbort());
        QVERIFY(stopped.abort());
        QCOMPARE(finished.count(), 1);
        QCOMPARE(stopped.getState(), Task::State::AbortedByUser);
        QTest::qWait(50);
        QCOMPARE(finished.count(), 1);
    }
};

QTEST_GUILESS_MAIN(ServerPingerTest)

#include "ServerPinger_test.moc"
