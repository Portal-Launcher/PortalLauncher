// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QNetworkReply>
#include <QObject>
#include <QString>
#include <QUrl>

#include <memory>

class QNetworkAccessManager;

namespace Net {

// How one server took a small question.
struct LineAnswer {
    enum class How { Waiting, Works, NoName, Silent, Refused, NotSecure, Proxy };
    QString name;
    QUrl url;
    How how = How::Waiting;
    // How long the answer took.
    int ms = 0;
};

// Everything the check found, and what it comes down to. Without any network in it, so it can be tested.
struct LineFindings {
    enum class Verdict {
        Fine,
        NoNetwork,    // nothing is plugged in or connected
        SignInPage,   // a hotel or school network answers in place of the internet
        ProxyBroken,  // the proxy does not answer
        ClockWrong,   // secure connections fail because the PC's clock is off
        NotSecure,    // secure connections fail though the clock is right: something reads along
        NoNames,      // names cannot be looked up: the DNS server
        Nothing,      // nothing answers
        SomeDown,     // most answer, these do not
    };

    bool unplugged = false;
    // A plain page came back as something else than what is there.
    bool otherPage = false;
    bool behindProxy = false;
    // How far the PC's clock is from the servers', in seconds; 0 when it is not known.
    qint64 clockOff = 0;
    QList<LineAnswer> answers;

    Verdict verdict() const;
    QStringList failing() const;
};

LineAnswer::How howItWent(QNetworkReply::NetworkError error, int status);

// "Check the connection": asks each service Portal needs one small question, all at the same time, and says in
// a sentence what is wrong. Only ever started by a person.
class LineCheck : public QObject {
    Q_OBJECT

   public:
    explicit LineCheck(QObject* parent = nullptr);
    ~LineCheck() override;

    void start();
    void stop();
    bool running() const { return m_left > 0; }
    const LineFindings& findings() const { return m_found; }

    // Which servers are asked.
    static QList<LineAnswer> services();

   signals:
    void changed();
    void finished();

   private:
    void one();

    // Its own, so a connection that was opened before the trouble began does not answer for a new one.
    std::unique_ptr<QNetworkAccessManager> m_network;
    LineFindings m_found;
    int m_left = 0;
    int m_run = 0;
};

}  // namespace Net
