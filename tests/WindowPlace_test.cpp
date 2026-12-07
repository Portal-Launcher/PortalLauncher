// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "ui/shell/WindowPlace.h"

using Portal::openingRect;

class WindowPlaceTest : public QObject {
    Q_OBJECT

    const QRect screen{ 0, 0, 1920, 1080 };
    const QSize usual{ 1280, 800 };
    const QSize least{ 960, 600 };
    const QRect middle{ 320, 140, 1280, 800 };

   private slots:
    void aShapeThatFitsIsKept()
    {
        const QRect saved(100, 80, 1400, 900);
        QCOMPARE(openingRect(saved, screen, usual, least), saved);
    }

    // What the settings held on the PC this was found on: the screen's size,
    // eight pixels taller, saved as an ordinary window.
    void whatAMaximizeLeftBehindIsDropped()
    {
        QCOMPARE(openingRect(QRect(-158, 127, 1920, 1088), screen, usual, least), middle);
        QCOMPARE(openingRect(QRect(0, 0, 1920, 1080), screen, usual, least), middle);
        QCOMPARE(openingRect(QRect(0, -8, 1920, 1088), screen, usual, least), middle);
    }

    void nearlyTheWholeScreenCountsAsTheWholeScreen()
    {
        QCOMPARE(openingRect(QRect(2, 2, 1910, 1070), screen, usual, least), middle);
    }

    // As wide as the screen but not as tall is a shape somebody chose.
    void fullWidthAloneIsKept()
    {
        const QRect saved(0, 100, 1920, 700);
        QCOMPARE(openingRect(saved, screen, usual, least), saved);
    }

    void aShapeHangingOffIsMovedBackOn()
    {
        QCOMPARE(openingRect(QRect(-300, 50, 1280, 800), screen, usual, least), QRect(0, 50, 1280, 800));
        QCOMPARE(openingRect(QRect(400, 700, 1280, 800), screen, usual, least), QRect(400, 280, 1280, 800));
        QCOMPARE(openingRect(QRect(900, -40, 1000, 700), screen, usual, least), QRect(900, 0, 1000, 700));
    }

    void tooSmallOrNothingSavedOpensInTheMiddle()
    {
        QCOMPARE(openingRect(QRect(10, 10, 500, 300), screen, usual, least), middle);
        QCOMPARE(openingRect(QRect(), screen, usual, least), middle);
    }

    void aScreenSmallerThanTheUsualSizeIsFilled()
    {
        const QRect small(0, 0, 1024, 700);
        QCOMPARE(openingRect(QRect(), small, usual, least), small);
    }

    void aSecondScreenKeepsItsOwnCoordinates()
    {
        const QRect second(1920, 0, 2560, 1440);
        const QRect saved(2000, 100, 1600, 900);
        QCOMPARE(openingRect(saved, second, usual, least), saved);
        QCOMPARE(openingRect(QRect(), second, usual, least), QRect(2560, 320, 1280, 800));
    }

    // The part of a screen a window may use starts below or beside a taskbar.
    void theUsableAreaNeedNotStartAtZero()
    {
        const QRect beside(60, 0, 1860, 1080);
        QCOMPARE(openingRect(QRect(0, 0, 1280, 800), beside, usual, least), QRect(60, 0, 1280, 800));
        QCOMPARE(openingRect(QRect(), beside, usual, least), QRect(350, 140, 1280, 800));
    }
};

QTEST_GUILESS_MAIN(WindowPlaceTest)

#include "WindowPlace_test.moc"
