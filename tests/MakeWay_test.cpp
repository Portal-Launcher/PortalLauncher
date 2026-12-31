// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "net/MakeWay.h"

using Net::MakeWay;
using Play = MakeWay::Play;

class MakeWayTest : public QObject {
    Q_OBJECT

    // Ten seconds of a line that gives this many bytes a second.
    static qint64 line(MakeWay& way, qint64 speed, qint64 at = 0)
    {
        for (int step = 0; step <= 100; step++)
            way.passed(speed / 10, at + step * 100);
        return at + 10'000;
    }

   private slots:
    void nobodyPlaysNothingIsHeld()
    {
        MakeWay way;
        QCOMPARE(way.rate(), qint64{ 0 });
        line(way, 20'000'000);
        QCOMPARE(way.rate(), qint64{ 0 });
    }

    void aloneHalfOfTheLineIsLeft()
    {
        MakeWay way;
        const qint64 now = line(way, 20'000'000);
        way.setPlay(Play::Alone, now);
        QVERIFY2(way.rate() > 9'000'000 && way.rate() < 11'000'000, qPrintable(QString::number(way.rate())));
    }

    void aLineNobodyMeasuredGetsAGuess()
    {
        MakeWay way;
        way.setPlay(Play::Alone, 0);
        QCOMPARE(way.rate(), MakeWay::UNKNOWN);
        way.setPlay(Play::Together, 0);
        QCOMPARE(way.rate(), MakeWay::SHARED);
    }

    void withOthersItStartsSmall()
    {
        MakeWay fast;
        fast.setPlay(Play::Together, line(fast, 50'000'000));
        QCOMPARE(fast.rate(), MakeWay::SHARED);
        MakeWay slow;
        slow.setPlay(Play::Together, line(slow, 1'000'000));
        QVERIFY(slow.rate() < 600'000);
        QVERIFY(slow.rate() >= MakeWay::FLOOR);
    }

    void aBusyLineHalvesItAndACalmOneGivesItBack()
    {
        MakeWay way;
        qint64 now = line(way, 10'000'000);
        way.setPlay(Play::Together, now);
        const qint64 start = way.rate();
        // Too soon after it began to say what it made of the line.
        way.felt(true, now + 1'000);
        QCOMPARE(way.rate(), start);
        now += 5'000;
        way.felt(true, now);
        QCOMPARE(way.rate(), start / 2);
        for (int i = 0; i < 20; i++)
            way.felt(true, now += 5'000);
        QCOMPARE(way.rate(), MakeWay::FLOOR);
        way.felt(false, now + 5'000);
        QCOMPARE(way.rate(), MakeWay::FLOOR);
        way.felt(false, now += 11'000);
        QVERIFY(way.rate() > MakeWay::FLOOR);
        for (int i = 0; i < 40; i++)
            way.felt(false, now += 11'000);
        QVERIFY2(way.rate() > 4'500'000 && way.rate() < 5'500'000, qPrintable(QString::number(way.rate())));
    }

    void fullSpeedLastsUntilTheGameCloses()
    {
        MakeWay way;
        way.setFull(true);
        QVERIFY(!way.full());
        way.setPlay(Play::Alone, 0);
        way.setFull(true);
        QCOMPARE(way.rate(), qint64{ 0 });
        way.setPlay(Play::Together, 0);
        QCOMPARE(way.rate(), qint64{ 0 });
        way.setPlay(Play::None, 0);
        way.setPlay(Play::Alone, 0);
        QCOMPARE(way.rate(), MakeWay::UNKNOWN);
    }

    // Small files one at a time, with a wait before each, do not make a fast line look slow.
    void pausesAreNoMeasurement()
    {
        MakeWay way;
        qint64 now = line(way, 20'000'000);
        for (int i = 0; i < 100; i++)
            way.passed(10'000, now += 700);
        way.setPlay(Play::Alone, now);
        QVERIFY(way.rate() > 9'000'000);
    }
};

QTEST_GUILESS_MAIN(MakeWayTest)

#include "MakeWay_test.moc"
