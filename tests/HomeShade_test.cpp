// SPDX-License-Identifier: GPL-3.0-only
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QTest>

#include "home/HomeShade.h"

using namespace Portal::Home;

class HomeShadeTest : public QObject {
    Q_OBJECT

   private slots:
    void itIsTheColourOfTheLeft()
    {
        QImage picture(400, 200, QImage::Format_RGB32);
        picture.fill(QColor(20, 40, 200));
        QPainter(&picture).fillRect(0, 0, 200, 200, QColor(200, 90, 20));
        QCOMPARE(colorBehindWords(picture), QColor(200, 90, 20));

        QTemporaryDir dir;
        const QString path = dir.filePath("picture.png");
        QVERIFY(picture.save(path));
        const QColor read = colorBehindWords(path);
        QVERIFY(read.red() > 180 && read.blue() < 40);
    }

    void greyDoesNotMakeItMuddy()
    {
        QImage picture(400, 200, QImage::Format_RGB32);
        picture.fill(QColor(120, 120, 120));
        QPainter(&picture).fillRect(0, 0, 400, 100, QColor(200, 90, 20));
        QVERIFY(colorBehindWords(picture).hsvSaturationF() > 0.8);
    }

    void noPictureHasNoColour()
    {
        QCOMPARE(colorBehindWords(QImage()).alpha(), 0);
        QCOMPARE(colorBehindWords(QString("nothing-here.png")).alpha(), 0);
    }
};

QTEST_GUILESS_MAIN(HomeShadeTest)

#include "HomeShade_test.moc"
