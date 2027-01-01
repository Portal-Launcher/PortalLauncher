// SPDX-License-Identifier: GPL-3.0-only
/*
 *  The other end of a link need not be Portal. Here it is a program of its own that speaks the same protocol and does
 *  not keep to what a launcher says: the host hangs up, and hears none of it.
 */
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QPointer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QUdpSocket>
#include <QtEndian>

#include "portalaccount/PeerLink.h"

#ifdef PORTAL_PEER_LINK
#include <rtc/rtc.hpp>

#include <atomic>
#include <functional>
#include <memory>
#endif

using PortalAccount::PeerLink;

class PeerStrangerTest : public QObject {
    Q_OBJECT

#ifdef PORTAL_PEER_LINK
    using Channel = std::shared_ptr<rtc::DataChannel>;

    // Links itself to `host` the way a friend's launcher does.
    struct Stranger {
        explicit Stranger(PeerLink* host) : peer(std::make_shared<rtc::PeerConnection>(rtc::Configuration{}))
        {
            const auto tell = [host](const QJsonObject& note) {
                const QString text = QString::fromUtf8(QJsonDocument(note).toJson(QJsonDocument::Compact));
                QMetaObject::invokeMethod(host, [host, text] { host->hear(text); }, Qt::QueuedConnection);
            };
            peer->onLocalDescription([tell](const rtc::Description& description) {
                tell({ { "type", QString::fromStdString(description.typeString()) }, { "sdp", QString::fromStdString(std::string(description)) } });
            });
            peer->onLocalCandidate([tell](const rtc::Candidate& candidate) {
                const QJsonObject one{ { "at", QString::fromStdString(candidate.candidate()) }, { "mid", QString::fromStdString(candidate.mid()) } };
                tell({ { "candidates", QJsonArray{ one } } });
            });
        }
        // As the host: the friend's launcher opens the first channel, and gets one back that nobody asked for.
        void answer()
        {
            peer->onDataChannel([this](const Channel& channel) {
                control = channel;
                extra = peer->createDataChannel("portal");
                extra->onOpen([this] {
                    try {
                        for (int i = 0; i < 50; i++)
                            extra->send(std::string(16 * 1024, 'x'));
                    } catch (const std::exception&) {
                        // The friend has hung up already.
                    }
                });
            });
        }
        // Only once somebody listens to the host: its answer comes at once, from a thread of its own.
        void begin() { control = open(); }
        ~Stranger()
        {
            if (extra)
                extra->resetCallbacks();
            peer->resetCallbacks();
            peer->close();
        }

        Channel open()
        {
            Channel channel = peer->createDataChannel("portal");
            channel->onOpen([count = opened] { ++*count; });
            return channel;
        }
        void hear(const QString& text)
        {
            const QJsonObject note = QJsonDocument::fromJson(text.toUtf8()).object();
            if (note.contains("sdp"))
                peer->setRemoteDescription(rtc::Description(note.value("sdp").toString().toStdString(), note.value("type").toString().toStdString()));
            for (const auto& value : note.value("candidates").toArray())
                peer->addRemoteCandidate(rtc::Candidate(value.toObject().value("at").toString().toStdString(), value.toObject().value("mid").toString().toStdString()));
        }

        std::shared_ptr<rtc::PeerConnection> peer;
        std::shared_ptr<std::atomic<int>> opened = std::make_shared<std::atomic<int>>(0);
        Channel control;
        Channel extra;
    };
#endif

   private slots:
    void cleanupTestCase() { PeerLink::endAll(); }

    void whatNoLauncherSaysEndsTheLink_data()
    {
        QTest::addColumn<QString>("what");
        QTest::addColumn<int>("heard");
        QTest::newRow("bytes") << "bytes" << 0;
        QTest::newRow("nothing") << "nothing" << 0;
        QTest::newRow("too long") << "long" << 0;
        QTest::newRow("too often") << "often" << PeerLinkWords;
        QTest::newRow("a second channel") << "second" << 0;
    }
    void whatNoLauncherSaysEndsTheLink()
    {
#ifndef PORTAL_PEER_LINK
        QSKIP("built without the connection library");
#else
        QFETCH(QString, what);
        QFETCH(int, heard);
        QPointer<PeerLink> host = PeerLink::make(PeerLink::Side::Host, {});
        QSignalSpy up(host, &PeerLink::connected);
        QSignalSpy told(host, &PeerLink::told);
        QSignalSpy ended(host, &PeerLink::ended);
        QMetaObject::invokeMethod(host, &PeerLink::start, Qt::QueuedConnection);
        auto stranger = std::make_unique<Stranger>(host);
        connect(host, &PeerLink::say, this, [&stranger](const QString& text) { stranger->hear(text); });
        stranger->begin();
        QTRY_COMPARE_WITH_TIMEOUT(up.size(), 1, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(stranger->opened->load() == 1, 20000);
        QCOMPARE(ended.size(), 0);

        if (what == "bytes") {
            stranger->control->send(rtc::binary(16, std::byte{ 1 }));
        } else if (what == "nothing") {
            stranger->control->send(std::string());
        } else if (what == "long") {
            stranger->control->send(std::string(static_cast<size_t>(PeerLink::kLongestWord) + 1, 'x'));
        } else if (what == "often") {
            try {
                for (int i = 0; i < PeerLink::kMostWords + 200; i++)
                    stranger->control->send(std::string("again"));
            } catch (const std::exception&) {
                // The host has hung up already.
            }
        } else {
            stranger->open();
        }
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 10000);
        QCOMPARE(told.size(), heard);
        // Whatever still comes after it is not heard either.
        QTest::qWait(200);
        QCOMPARE(told.size(), heard);
        QCOMPARE(ended.size(), 1);
        host->disconnect(this);
        // First the stranger, whose library could still have a note for the host.
        stranger.reset();
        host->deleteLater();
#endif
    }

    // Voice chat: nothing gets to the mod before the friend's game is in the world, and then only to the port that was
    // named. The answers come back the same way.
    void voiceWaitsForTheGame()
    {
#ifndef PORTAL_PEER_LINK
        QSKIP("built without the connection library");
#else
        QTcpServer world;
        QVERIFY(world.listen(QHostAddress::LocalHost, 0));
        QUdpSocket mod;
        QUdpSocket other;
        QVERIFY(mod.bind(QHostAddress::Any, 0) && other.bind(QHostAddress::Any, 0));
        QList<QByteArray> heard;
        connect(&mod, &QUdpSocket::readyRead, this, [&] {
            while (mod.hasPendingDatagrams()) {
                QByteArray said(2048, 0);
                QHostAddress from;
                quint16 port = 0;
                said.resize(mod.readDatagram(said.data(), said.size(), &from, &port));
                heard.append(said);
                mod.writeDatagram("heard " + said, from, port);
            }
        });

        QPointer<PeerLink> host = PeerLink::make(PeerLink::Side::Host, {});
        QSignalSpy up(host, &PeerLink::connected);
        connect(host, &PeerLink::wantsDoor, this, [host](quint16 from) {
            QMetaObject::invokeMethod(host, [host, from] { host->doorOpen(from); }, Qt::QueuedConnection);
        });
        QMetaObject::invokeMethod(
            host,
            [host, port = world.serverPort()] {
                host->admit("Steve");
                host->start();
                host->worldAt(port);
            },
            Qt::QueuedConnection);
        auto stranger = std::make_unique<Stranger>(host);
        connect(host, &PeerLink::say, this, [&stranger](const QString& text) { stranger->hear(text); });
        QMutex lock;
        QStringList words;
        QList<QByteArray> back;
        stranger->begin();
        stranger->control->onMessage([&](const rtc::message_variant& data) {
            const QMutexLocker locker(&lock);
            if (const auto* text = std::get_if<std::string>(&data))
                words.append(QString::fromStdString(*text));
        });
        QTRY_COMPARE_WITH_TIMEOUT(up.size(), 1, 20000);
        QMetaObject::invokeMethod(host, [host, port = mod.localPort()] { host->voiceAt({ port }); }, Qt::QueuedConnection);
        const auto said = [&] {
            const QMutexLocker locker(&lock);
            return words;
        };
        QTRY_COMPARE_WITH_TIMEOUT(said(), QStringList{ QString("{\"ports\":[%1],\"t\":\"voice\"}").arg(mod.localPort()) }, 10000);

        Channel voice = stranger->peer->createDataChannel("voice");
        voice->onMessage([&](const rtc::message_variant& data) {
            const QMutexLocker locker(&lock);
            if (const auto* bytes = std::get_if<rtc::binary>(&data))
                back.append(QByteArray(reinterpret_cast<const char*>(bytes->data()), static_cast<qsizetype>(bytes->size())));
        });
        QTRY_VERIFY_WITH_TIMEOUT(voice->isOpen(), 10000);
        const auto packet = [](quint16 port, const QByteArray& text) {
            QByteArray out(4, 0);
            qToBigEndian(port, out.data());
            qToBigEndian(quint16(5001), out.data() + 2);
            return out + text;
        };
        const auto send = [](const Channel& channel, const QByteArray& data) {
            channel->send(reinterpret_cast<const std::byte*>(data.constData()), static_cast<size_t>(data.size()));
        };
        send(voice, packet(mod.localPort(), "early"));
        QTest::qWait(300);
        QCOMPARE(heard.size(), 0);

        Channel game = stranger->peer->createDataChannel("game");
        QTRY_VERIFY_WITH_TIMEOUT(game->isOpen(), 10000);
        // a handshake that goes on to a login, and the login of Steve
        send(game, QByteArray::fromHex("1000ff05093132372e302e302e3163dd02") + QByteArray::fromHex("1700055374657665") + QByteArray(16, '\x11'));
        QTRY_VERIFY_WITH_TIMEOUT(world.hasPendingConnections(), 10000);
        send(voice, packet(other.localPort(), "elsewhere"));
        send(voice, packet(mod.localPort(), "hello"));
        const auto answers = [&] {
            const QMutexLocker locker(&lock);
            return back;
        };
        QTRY_COMPARE_WITH_TIMEOUT(answers(), QList<QByteArray>{ packet(mod.localPort(), "heard hello") }, 10000);
        QCOMPARE(heard, QList<QByteArray>{ "hello" });
        QVERIFY(!other.hasPendingDatagrams());

        host->disconnect(this);
        voice->resetCallbacks();
        stranger->control->resetCallbacks();
        game.reset();
        voice.reset();
        stranger.reset();
        host->deleteLater();
#endif
    }

    // And the other way round: the friend's side takes no channel from a host.
    void aHostOpensNoChannel()
    {
#ifndef PORTAL_PEER_LINK
        QSKIP("built without the connection library");
#else
        QPointer<PeerLink> guest = PeerLink::make(PeerLink::Side::Friend, {});
        QSignalSpy told(guest, &PeerLink::told);
        QSignalSpy ended(guest, &PeerLink::ended);
        auto stranger = std::make_unique<Stranger>(guest);
        stranger->answer();
        connect(guest, &PeerLink::say, this, [&stranger](const QString& text) { stranger->hear(text); });
        QMetaObject::invokeMethod(guest, &PeerLink::start, Qt::QueuedConnection);
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 20000);
        QCOMPARE(ended.at(0).at(0).toString(), QString("lost"));
        QCOMPARE(told.size(), 0);
        guest->disconnect(this);
        stranger.reset();
        guest->deleteLater();
#endif
    }

   private:
    static constexpr int PeerLinkWords = PeerLink::kMostWords;
};

QTEST_GUILESS_MAIN(PeerStrangerTest)

#include "PeerStranger_test.moc"
