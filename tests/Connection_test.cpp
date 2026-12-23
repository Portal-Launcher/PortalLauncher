// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Whether there is a connection, what is wrong with it, and how fast downloads may go. No network is used.
 */
#include <QSignalSpy>
#include <QTest>

#include "net/LineCheck.h"
#include "net/Online.h"
#include "net/SpeedLimit.h"

using Net::LineAnswer;
using Net::LineFindings;
using Net::LineSense;
using How = LineAnswer::How;
using Verdict = LineFindings::Verdict;

class ConnectionTest : public QObject {
    Q_OBJECT

    static LineFindings found(const QList<How>& hows)
    {
        LineFindings findings;
        for (const How how : hows)
            findings.answers.append({ .name = QString::number(findings.answers.size()), .url = {}, .how = how, .ms = 40 });
        return findings;
    }

   private slots:
    void oneServerDownIsNotOffline()
    {
        LineSense sense;
        QVERIFY(!sense.offline());
        sense.missed.insert("a");
        QVERIFY(!sense.offline() && !sense.troubled());
        // Two of them kept out by a filter, while Microsoft has not been asked: no reason to play without signing in.
        sense.missed.insert("b");
        QVERIFY(!sense.silent());
        // Everybody was asked and nobody answers, and no system says there is a network.
        sense.deaf = true;
        QVERIFY(sense.offline());
        // The system sees one: then it is trouble, not the lack of a network.
        sense.system = LineSense::System::Online;
        QVERIFY(!sense.offline() && sense.troubled());
        sense.missed.clear();
        QVERIFY(!sense.troubled());
        sense.system = LineSense::System::Unplugged;
        QVERIFY(sense.offline() && sense.unplugged());
        sense.system = LineSense::System::Local;
        QVERIFY(!sense.offline());
    }

    void aSignInPageIsTroubleOnItsOwn()
    {
        LineSense sense;
        sense.system = LineSense::System::Online;
        QVERIFY(!sense.silent());
        // Everything seems to answer in a hotel: with the hotel's own page.
        sense.signInPage = true;
        QVERIFY(sense.troubled() && sense.silent() && !sense.offline());
        // Without a network there is no page either: one sign, not two.
        sense.system = LineSense::System::Unplugged;
        QVERIFY(sense.offline() && !sense.troubled());
    }

    void aServerThatKeepsQuietCounts()
    {
        Net::Online& line = *Net::Online::get();
        QSignalSpy changed(&line, &Net::Online::changed);
        QSignalSpy back(&line, &Net::Online::cameBack);
        line.pretend(true);
        QVERIFY(line.offline());
        QCOMPARE(changed.count(), 1);
        QCOMPARE(back.count(), 0);
        // What requests say does not count while the cable is out by order.
        line.silence(QStringLiteral("example.com"));
        QVERIFY(line.sense().missed.isEmpty());
        line.pretend(false);
        QVERIFY(!line.offline());
        QCOMPARE(back.count(), 1);
        // This PC itself is never the internet.
        line.silence(QStringLiteral("localhost"));
        QVERIFY(line.sense().missed.isEmpty());
    }

    void anyAnswerIsAnAnswer()
    {
        QCOMPARE(Net::howItWent(QNetworkReply::ContentNotFoundError, 404), How::Works);
        QCOMPARE(Net::howItWent(QNetworkReply::NoError, 200), How::Works);
        QCOMPARE(Net::howItWent(QNetworkReply::HostNotFoundError, 0), How::NoName);
        QCOMPARE(Net::howItWent(QNetworkReply::TimeoutError, 0), How::Silent);
        QCOMPARE(Net::howItWent(QNetworkReply::OperationCanceledError, 0), How::Silent);
        QCOMPARE(Net::howItWent(QNetworkReply::SslHandshakeFailedError, 0), How::NotSecure);
        QCOMPARE(Net::howItWent(QNetworkReply::ProxyAuthenticationRequiredError, 407), How::Proxy);
    }

    void theVerdictNamesTheCause()
    {
        QCOMPARE(found({ How::Works, How::Works }).verdict(), Verdict::Fine);

        auto down = found({ How::NoName, How::NoName, How::NoName });
        QCOMPARE(down.verdict(), Verdict::NoNames);
        down.behindProxy = true;
        QCOMPARE(down.verdict(), Verdict::Nothing);
        down.behindProxy = false;
        down.unplugged = true;
        QCOMPARE(down.verdict(), Verdict::NoNetwork);

        auto hotel = found({ How::NotSecure, How::NotSecure });
        hotel.otherPage = true;
        QCOMPARE(hotel.verdict(), Verdict::SignInPage);

        auto unsafe = found({ How::NotSecure, How::NotSecure, How::Silent });
        QCOMPARE(unsafe.verdict(), Verdict::NotSecure);
        unsafe.clockOff = -qint64{ 400 } * 86400;
        QCOMPARE(unsafe.verdict(), Verdict::ClockWrong);
        // An hour is a time zone set wrong, which breaks no certificate.
        unsafe.clockOff = 3600;
        QCOMPARE(unsafe.verdict(), Verdict::NotSecure);

        QCOMPARE(found({ How::Proxy, How::Proxy }).verdict(), Verdict::ProxyBroken);
        QCOMPARE(found({ How::Silent, How::Refused }).verdict(), Verdict::Nothing);

        // Whatever the system says, something answered.
        auto one = found({ How::Works, How::Silent, How::Works });
        one.unplugged = true;
        one.otherPage = true;
        QCOMPARE(one.verdict(), Verdict::SomeDown);
        QCOMPARE(one.failing(), QStringList{ "1" });
    }

    void noLimitHoldsNothingBack()
    {
        Net::Bucket bucket;
        QVERIFY(bucket.allowed(0) > qint64{ 1 } << 40);
        bucket.spend(qint64{ 1 } << 40, 0);
        QCOMPARE(bucket.owedMs(0), 0);
    }

    void aLimitIsKeptOnAverage()
    {
        Net::Bucket bucket;
        bucket.setRate(100'000, 0);
        qint64 taken = 0;
        for (qint64 at = 0; at < 10'000; at += 50) {
            const qint64 now = bucket.allowed(at);
            QVERIFY(now >= 0);
            bucket.spend(now, at);
            taken += now;
        }
        QVERIFY2(taken > 950'000 && taken <= 1'000'000, qPrintable(QString::number(taken)));
    }

    // A quiet minute is not saved up and spent at once.
    void aPauseIsNoCredit()
    {
        Net::Bucket bucket;
        bucket.setRate(100'000, 0);
        QCOMPARE(bucket.allowed(60'000), qint64{ 25'000 });
    }

    // Small files arrive whole. Thousands of them still come to the limit, since the next waits for what is owed.
    void whatWasTakenAtOnceIsPaidBack()
    {
        Net::Bucket bucket;
        bucket.setRate(100'000, 0);
        qint64 at = 0;
        for (int file = 0; file < 200; file++) {
            at += bucket.owedMs(at);
            bucket.spend(20'000, at);
        }
        // 4 MB at 100 kB a second.
        QVERIFY2(at > 39'000 && at < 41'000, qPrintable(QString::number(at)));
        // A limit that is lifted leaves no debt.
        bucket.setRate(0, at);
        QCOMPARE(bucket.owedMs(at), 0);
    }
};

QTEST_GUILESS_MAIN(ConnectionTest)

#include "Connection_test.moc"
