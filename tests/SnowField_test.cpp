// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - Minecraft Launcher
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <QTest>

#include "ui/shell/SnowField.h"

using Portal::Snow::Drift;
using Portal::Snow::Pile;

namespace {

Pile page(float width = 400, float height = 260)
{
    Pile pile;
    pile.resize(width, height);
    return pile;
}

void run(Pile& pile, float seconds, std::optional<QPointF> pointer = std::nullopt)
{
    for (int i = 0; i < int(seconds * 60); i++)
        pile.step(1.0F / 60, pointer);
}

float average(const Pile& pile, int from, int to)
{
    float sum = 0;
    for (int i = from; i < to; i++)
        sum += pile.top(i);
    return sum / float(to - from);
}

}  // namespace

class SnowFieldTest : public QObject {
    Q_OBJECT

   private slots:
    void itSnowsFromTheStart()
    {
        const Pile pile = page();
        const auto& flakes = pile.flakes();
        QVERIFY(flakes.size() > 100);
        QVERIFY(std::any_of(flakes.begin(), flakes.end(), [](const auto& flake) { return flake.y > 200; }));
    }

    void growsAndStops()
    {
        Pile pile = page();
        const float first = average(pile, 0, pile.columns());
        QVERIFY(first > 0);
        run(pile, 60);
        const float later = average(pile, 0, pile.columns());
        QVERIFY(later > first);
        run(pile, 900);
        for (int i = 0; i < pile.columns(); i++)
            QVERIFY2(pile.top(i) < pile.full(i) * 1.5F && pile.top(i) < Portal::Snow::kMostHigh, qPrintable(QString::number(i)));
        QVERIFY(pile.flakes().size() <= size_t(Portal::Snow::kMostFlakes));
    }

    void theBanksStayLow()
    {
        // The words of the last row begin some 50 pixels above the edge.
        Pile pile = page(1280, 720);
        pile.away(10000);
        run(pile, 60);
        for (int i = 0; i < pile.columns(); i++)
            QVERIFY2(pile.top(i) < 13, qPrintable(QString::number(i)));
        // Nor does the one behind it cover anything there: at most a little light is left.
        Drift drift;
        QVERIFY(drift.paint(pile, 1280 * 3, 3, 1, true));
        const QImage& image = drift.picture();
        for (int x = 0; x < image.width(); x++)
            QVERIFY2(qAlpha(image.pixel(x, image.height() - 1 - 16 * 3)) < 20, qPrintable(QString::number(x)));
    }

    void aSweepThrowsPowderToItsEnd()
    {
        // Across a full 2560x1440 window, where the most falls.
        Pile pile = page(853, 480);
        pile.away(1000);
        run(pile, 20);
        const auto loose = [&pile] {
            return std::count_if(pile.flakes().begin(), pile.flakes().end(), [](const auto& flake) { return flake.loose; });
        };
        QCOMPARE(loose(), 0);
        for (int i = 0; i <= 45; i++) {
            pile.step(1.0F / 60, QPointF(30 + i * 17, 476));
            if (i % 9 != 8)
                continue;
            const float at = 30 + float(i) * 17;
            const auto there = std::count_if(pile.flakes().begin(), pile.flakes().end(), [at](const auto& flake) { return flake.loose && std::abs(flake.x - at) < 60; });
            QVERIFY2(there > 20, qPrintable(QString::number(i)));
        }
        QVERIFY(loose() <= Portal::Snow::kMostPowder);
        run(pile, 3);
        QCOMPARE(loose(), 0);
    }

    void itSnowedMeanwhile()
    {
        Pile pile = page();
        const float before = average(pile, 0, pile.columns());
        pile.later(600);
        pile.step(1.0F / 60, std::nullopt);
        QVERIFY(average(pile, 0, pile.columns()) < pile.full(200));
        run(pile, 3);
        QVERIFY(average(pile, 0, pile.columns()) > before * 2);
    }

    void noSlopeStaysSteep()
    {
        Pile pile = page();
        pile.away(1000);
        for (int i = 0; i < 40; i++)
            pile.step(1.0F / 60, QPointF(100 + i * 4, 255));
        run(pile, 5);
        for (int i = 0; i + 1 < pile.columns(); i++)
            QVERIFY(std::abs(pile.top(i) - pile.top(i + 1)) < 1.6F);
    }

    void thePointerClearsWhereItGoes()
    {
        Pile pile = page();
        pile.away(1000);
        const float aside = average(pile, 330, 390), here = average(pile, 120, 220);
        for (int i = 0; i <= 40; i++)
            pile.step(1.0F / 60, QPointF(100 + i * 3.5, 256));
        QVERIFY(average(pile, 120, 220) < here * 0.25F);
        QVERIFY(std::abs(average(pile, 330, 390) - aside) < 1);
        // It snows on, and the gap closes.
        const float cleared = average(pile, 120, 220);
        run(pile, 120);
        QVERIFY(average(pile, 120, 220) > cleared + 2);
    }

    void aPointerAboveTheSnowLeavesIt()
    {
        Pile pile = page();
        pile.away(1000);
        const float before = average(pile, 0, pile.columns());
        for (int i = 0; i <= 40; i++)
            pile.step(1.0F / 60, QPointF(i * 9, 120));
        QVERIFY(average(pile, 0, pile.columns()) >= before - 0.1F);
    }

    void anotherSizeKeepsWhatLies()
    {
        Pile pile = page();
        pile.away(1000);
        const float before = pile.top(200);
        pile.resize(700, 300);
        QCOMPARE(pile.top(200), before);
        QCOMPARE(pile.columns(), 701);
        // The new part is as full as the edge was.
        QVERIFY(pile.top(600) > pile.full(600) * 0.8F);
        pile.resize(100, 300);
        run(pile, 1, QPointF(500, 299));
        pile.resize(0, 0);
        run(pile, 1);
    }

    void onAPageWithoutAPileItOnlyFalls()
    {
        Pile pile = page();
        pile.away(1000);
        const std::vector<float> before = pile.tops();
        for (int i = 0; i < 60 * 60; i++)
            pile.step(1.0F / 60, QPointF(10 + i % 380, 256), false);
        QCOMPARE(pile.tops(), before);
        const auto& flakes = pile.flakes();
        QVERIFY(flakes.size() > 50);
        QVERIFY(std::none_of(flakes.begin(), flakes.end(), [](const auto& flake) { return flake.loose || flake.y > 265; }));
    }

    void nothingIsPushedUpHigh()
    {
        Pile pile = page(1280, 720);
        pile.away(10000);
        for (int i = 0; i < 1500; i++) {
            pile.step(1.0F / 60, QPointF(20 + i, 719));
            for (int c = 0; c < pile.columns(); c++)
                QVERIFY(pile.top(c) <= Portal::Snow::kMostHigh + 1);
        }
    }

    void aPictureOnlyWhenItChanged()
    {
        Pile pile = page();
        pile.away(1000);
        Drift drift;
        QVERIFY(drift.paint(pile, 1500, 4, 1.25F, true));
        const QImage first = drift.picture();
        QCOMPARE(first.size(), QSize(1500, Portal::Snow::kRows * 4));
        QVERIFY(!drift.paint(pile, 1500, 4, 1.25F, true));
        QCOMPARE(qAlpha(first.pixel(10, 0)), 0);
        QCOMPARE(qAlpha(first.pixel(10, first.height() - 1)), 255);
        QVERIFY(drift.paint(pile, 1500, 4, 1.25F, false));
        QVERIFY(drift.picture() != first);
        // Back to how it was, to the last pixel, and only the swept part is drawn anew.
        QVERIFY(drift.paint(pile, 1500, 4, 1.25F, true));
        QCOMPARE(drift.picture(), first);
        for (int i = 0; i < 5; i++)
            pile.step(1.0F / 60, QPointF(60 + i * 4, 256));
        QVERIFY(drift.paint(pile, 1500, 4, 1.25F, true));
        Drift fresh;
        QVERIFY(fresh.paint(pile, 1500, 4, 1.25F, true));
        QCOMPARE(drift.picture().size(), fresh.picture().size());
        // Another size of the window, and one with nothing in it.
        QVERIFY(drift.paint(pile, 1600, 4, 1.25F, true));
        QCOMPARE(drift.picture().width(), 1600);
        QVERIFY(!drift.paint(Pile(), 1600, 4, 1.25F, true));
    }

    void oneStepIsCheap()
    {
        // The widest window anybody has: 3840 pixels, with somebody sweeping through it.
        Pile pile = page(1280, 720);
        run(pile, 30);
        Drift drift;
        float x = 0;
        QBENCHMARK {
            x = x > 1200 ? 0 : x + 8;
            pile.step(1.0F / 60, QPointF(x, 715));
            drift.paint(pile, 3840, 3, 1, true);
        }
    }
};

QTEST_GUILESS_MAIN(SnowFieldTest)

#include "SnowField_test.moc"
