// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "net/ResumableSink.h"

// A small server that can cut a download off, forget about ranges, or say the range is gone.
class CutOffServer : public QTcpServer {
    Q_OBJECT
   public:
    QByteArray body;
    bool ranges = true;
    // Closes the connection after this many bytes of the next answer. -1 sends all of it.
    qint64 cutAfter = -1;
    int status = 0;
    QByteArray lastRange;

    CutOffServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* socket = nextPendingConnection();
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                const QByteArray asked = socket->property("asked").toByteArray() + socket->readAll();
                socket->setProperty("asked", asked);
                if (asked.contains("\r\n\r\n"))
                    answer(socket, asked);
            });
        });
    }

    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/java.zip").arg(serverPort())); }

   private:
    void answer(QTcpSocket* socket, const QByteArray& asked)
    {
        lastRange.clear();
        for (const QByteArray& line : asked.split('\n')) {
            if (line.toLower().startsWith("range:"))
                lastRange = line.mid(6).trimmed();
        }
        qint64 from = 0;
        QByteArray head = "HTTP/1.1 200 OK\r\n";
        if (status != 0) {
            socket->write("HTTP/1.1 " + QByteArray::number(status) + " No\r\nContent-Length: 4\r\nConnection: close\r\n\r\nnope");
            socket->disconnectFromHost();
            return;
        }
        if (ranges && !lastRange.isEmpty()) {
            from = lastRange.mid(6).chopped(1).toLongLong();
            if (from >= body.size()) {
                socket->write("HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                socket->disconnectFromHost();
                return;
            }
            head = "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + QByteArray::number(from) + "-" + QByteArray::number(body.size() - 1) + "/" +
                   QByteArray::number(body.size()) + "\r\n";
        }
        const QByteArray rest = body.mid(from);
        socket->write(head + "Content-Length: " + QByteArray::number(rest.size()) + "\r\nConnection: close\r\n\r\n");
        socket->write(cutAfter >= 0 ? rest.left(cutAfter) : rest);
        cutAfter = -1;
        socket->disconnectFromHost();
    }
};

class ResumableSinkTest : public QObject {
    Q_OBJECT

    // What Net::Request does with a sink, without the launcher around it.
    static bool fetch(const QUrl& url, Net::ResumableSink& sink)
    {
        QNetworkAccessManager network;
        QNetworkRequest request(url);
        if (!sink.init(request))
            return false;
        std::unique_ptr<QNetworkReply> reply(network.get(request));
        bool begun = false;
        bool ok = true;
        auto take = [&] {
            if (!begun) {
                begun = true;
                ok = sink.begin(*reply).has_value();
            }
            const QByteArray data = reply->readAll();
            ok = ok && (data.isEmpty() || sink.write(data).has_value());
        };
        QEventLoop loop;
        connect(reply.get(), &QNetworkReply::readyRead, &loop, take);
        connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        take();
        if (ok && reply->error() == QNetworkReply::NoError && sink.finalize(*reply))
            return true;
        sink.abort();
        return false;
    }

    static QByteArray read(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    QTemporaryDir m_dir;
    CutOffServer m_server;
    QString m_file;

   private slots:
    void init()
    {
        if (!m_server.isListening())
            QVERIFY(m_server.listen(QHostAddress::LocalHost));
        m_server.body.clear();
        for (int i = 0; i < 40000; i++)
            m_server.body.append(QByteArray::number(i));
        m_server.ranges = true;
        m_server.cutAfter = -1;
        m_server.status = 0;
        m_file = m_dir.filePath(QString::fromLatin1(QTest::currentTestFunction()) + "/java.zip");
    }

    void wholeFile()
    {
        Net::ResumableSink sink(m_file);
        QVERIFY(fetch(m_server.url(), sink));
        QVERIFY(m_server.lastRange.isEmpty());
        QCOMPARE(read(m_file), m_server.body);
        QVERIFY(!QFile::exists(Net::ResumableSink::partOf(m_file)));
        QCOMPARE(sink.resumedFrom(), qint64(0));
    }

    void goesOnWhereItStopped()
    {
        m_server.cutAfter = 50000;
        {
            Net::ResumableSink sink(m_file);
            QVERIFY(!fetch(m_server.url(), sink));
        }
        QVERIFY(!QFile::exists(m_file));
        const qint64 had = QFileInfo(Net::ResumableSink::partOf(m_file)).size();
        QVERIFY(had > 0 && had <= 50000);

        Net::ResumableSink sink(m_file);
        QVERIFY(fetch(m_server.url(), sink));
        QCOMPARE(m_server.lastRange, QByteArray("bytes=" + QByteArray::number(had) + "-"));
        QCOMPARE(sink.resumedFrom(), had);
        QCOMPARE(read(m_file), m_server.body);
    }

    void aServerWithoutRangesStartsOver()
    {
        m_server.cutAfter = 50000;
        Net::ResumableSink sink(m_file);
        QVERIFY(!fetch(m_server.url(), sink));
        m_server.ranges = false;
        QVERIFY(fetch(m_server.url(), sink));
        QVERIFY(!m_server.lastRange.isEmpty());
        QCOMPARE(sink.resumedFrom(), qint64(0));
        QCOMPARE(read(m_file), m_server.body);
    }

    void aPartThatDoesNotFitIsThrownAway()
    {
        QVERIFY(QDir().mkpath(QFileInfo(m_file).path()));
        QFile part(Net::ResumableSink::partOf(m_file));
        QVERIFY(part.open(QIODevice::WriteOnly));
        part.write(m_server.body + "more");
        part.close();

        Net::ResumableSink sink(m_file);
        QVERIFY(!fetch(m_server.url(), sink));
        QVERIFY(!part.exists());
        QVERIFY(fetch(m_server.url(), sink));
        QCOMPARE(read(m_file), m_server.body);
    }

    void anErrorPageIsNotPartOfTheFile()
    {
        m_server.cutAfter = 50000;
        Net::ResumableSink sink(m_file);
        QVERIFY(!fetch(m_server.url(), sink));
        const QByteArray before = read(Net::ResumableSink::partOf(m_file));
        m_server.status = 503;
        QVERIFY(!fetch(m_server.url(), sink));
        QCOMPARE(read(Net::ResumableSink::partOf(m_file)), before);
    }

    void answers()
    {
        using Sink = Net::ResumableSink;
        QCOMPARE(Sink::answerFor(206, "bytes 100-199/200", 100), Sink::Answer::Append);
        QCOMPARE(Sink::answerFor(206, "bytes 0-199/200", 100), Sink::Answer::Discard);
        QCOMPARE(Sink::answerFor(206, "", 100), Sink::Answer::Discard);
        QCOMPARE(Sink::answerFor(200, "", 100), Sink::Answer::Restart);
        QCOMPARE(Sink::answerFor(0, "", 0), Sink::Answer::Restart);
        QCOMPARE(Sink::answerFor(416, "bytes */200", 300), Sink::Answer::Discard);
        QCOMPARE(Sink::answerFor(302, "", 100), Sink::Answer::Ignore);
        QCOMPARE(Sink::answerFor(404, "", 100), Sink::Answer::Ignore);
    }
};

QTEST_GUILESS_MAIN(ResumableSinkTest)
#include "ResumableSink_test.moc"
