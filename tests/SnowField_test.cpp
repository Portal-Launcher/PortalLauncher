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
        // Nor does the bank behind it.
        Drift drift;
        QVERIFY(drift.paint(pile, true));
        const QImage& image = drift.picture();
        for (int x = 0; x < image.width(); x++)
            QVERIFY2(qAlpha(image.pixel(x, image.height() - 1 - 16)) == 0, qPrintable(QString::number(x)));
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
        // At most a few pieces still come down the sides.
        QVERIFY2(loose() < 12, qPrintable(QString::number(loose())));
    }

    void aHeapFromBothSidesIsASnowman()
    {
        const auto sweep = [](Pile& pile, float from, float to) {
            for (int i = 0; i <= 42; i++)
                pile.step(1.0F / 60, QPointF(from + (to - from) * float(i) / 42, 264));
            run(pile, 0.3F);
        };
        Pile pile = page(430, 268);
        pile.away(1000);
        // One sweep alone makes none.
        sweep(pile, 60, 200);
        run(pile, 3);
        QVERIFY(!pile.snowman());
        pile = page(430, 268);
        pile.away(1000);
        sweep(pile, 60, 200);
        sweep(pile, 360, 232);
        run(pile, 2);
        QVERIFY(pile.snowman());
        QCOMPARE(pile.snowman()->lift, 0);
        const int x = pile.snowman()->x;
        QVERIFY(x > 180 && x < 250);

        // It is in the picture and lower than the words above it, however long it snows on.
        run(pile, 200);
        QVERIFY(pile.snowman());
        Drift drift;
        QVERIFY(drift.paint(pile, true));
        const auto alpha = [&drift, x](int row) { return qAlpha(drift.picture().pixel(x, Portal::Snow::kRows - 1 - row)); };
        QCOMPARE(alpha(12), 255);
        QCOMPARE(alpha(17), 0);
        // It looks at the pointer, which goes past above it, and is a new picture then.
        run(pile, 0.5F, QPointF(x - 60, 100));
        QCOMPARE(pile.snowman()->looks, -1);
        drift.paint(pile, true);
        run(pile, 0.5F, QPointF(x + 60, 100));
        QCOMPARE(pile.snowman()->looks, 1);
        QVERIFY(drift.paint(pile, true));
        // With the pointer far away it mostly faces you.
        int faces = 0;
        for (int i = 0; i < 60; i++) {
            run(pile, 0.5F, QPointF(x - 150, 100));
            faces += pile.snowman()->looks == 0;
        }
        QVERIFY(faces > 30);
        // It waves at who comes close, and is startled by who rushes past.
        pile.step(1.0F / 60, std::nullopt);
        run(pile, 0.5F, QPointF(x + 30, 240));
        QVERIFY(pile.snowman()->arm > 0);
        QCOMPARE(pile.snowman()->looks, 0);
        pile.step(1.0F / 60, QPointF(x + 20, 236));
        QVERIFY(pile.snowman()->startled);
        run(pile, 1);
        QVERIFY(!pile.snowman()->startled);
        QCOMPARE(pile.snowman()->lift, 0);
        // Who goes through it has snow.
        for (int i = 0; i < 20; i++)
            pile.step(1.0F / 60, QPointF(x - 40 + i * 4, 258));
        QVERIFY(!pile.snowman());
        QVERIFY(pile.powder() > 20);
        // On a smaller page than it stands on there is none.
        run(pile, 4);
        pile.resize(120, 268);
        run(pile, 1);
        QVERIFY(!pile.snowman());
    }

    void everyDayHasOtherHills()
    {
        Pile one, other;
        one.shape(61401);
        other.shape(61402);
        one.resize(1280, 480);
        other.resize(1280, 480);
        float apart = 0;
        for (int i = 0; i < one.columns(); i++) {
            apart = std::max(apart, std::abs(one.full(i) - other.full(i)));
            QVERIFY(one.full(i) > 1 && one.full(i) < 11);
        }
        QVERIFY(apart > 1);
    }

    void aGustGoesBy()
    {
        // The wind picks up now and then: more goes to one side then, a little snow comes off the banks, and it is calm again.
        Pile pile = page(1280, 480);
        pile.away(1000);
        const auto loose = [&pile] {
            return std::count_if(pile.flakes().begin(), pile.flakes().end(), [](const auto& flake) { return flake.loose; });
        };
        run(pile, 20);
        QCOMPARE(loose(), 0);
        qsizetype most = 0;
        for (int i = 0; i < 16; i++) {
            run(pile, 0.5F);
            most = std::max<qsizetype>(most, loose());
        }
        QVERIFY(most > 0);
        QVERIFY2(most < 60, qPrintable(QString::number(most)));
        run(pile, 8);
        QCOMPARE(loose(), 0);
    }

    void flakesDriftAsideFromThePointer()
    {
        const auto middle = [](const Pile& pile) {
            float sum = 0;
            int count = 0;
            for (const auto& flake : pile.flakes()) {
                if (flake.vx > 0.5F)
                    count++;
                sum += flake.vx;
            }
            return std::pair(sum, count);
        };
        Pile pile = page();
        QCOMPARE(middle(pile).second, 0);
        // Also where it only falls.
        for (int i = 0; i < 40; i++)
            pile.step(1.0F / 60, QPointF(20 + i * 8, 120), false);
        const auto [sum, count] = middle(pile);
        QVERIFY(count > 3);
        QVERIFY(sum > 0);
        // Only those near by, and it wears off.
        QVERIFY(count < int(pile.flakes().size()) / 2);
        for (int i = 0; i < 360; i++)
            pile.step(1.0F / 60, std::nullopt, false);
        QVERIFY(middle(pile).second <= 1);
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
        QVERIFY(drift.paint(pile, true));
        const QImage first = drift.picture();
        QCOMPARE(first.size(), QSize(pile.columns(), Portal::Snow::kRows));
        QVERIFY(!drift.paint(pile, true));
        QCOMPARE(qAlpha(first.pixel(10, 0)), 0);
        QCOMPARE(qAlpha(first.pixel(10, first.height() - 1)), 255);
        QVERIFY(drift.paint(pile, false));
        QVERIFY(drift.picture() != first);
        QVERIFY(drift.paint(pile, true));
        QCOMPARE(drift.picture(), first);
        // Another size of the window, and one with nothing in it.
        pile.resize(500, 260);
        QVERIFY(drift.paint(pile, true));
        QCOMPARE(drift.picture().width(), 501);
        QVERIFY(!drift.paint(Pile(), true));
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
            drift.paint(pile, true);
        }
    }
};

QTEST_GUILESS_MAIN(SnowFieldTest)

#include "SnowField_test.moc"
