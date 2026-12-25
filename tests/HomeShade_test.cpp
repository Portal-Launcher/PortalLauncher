// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

#include "discover/DiscoverParse.h"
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

    void theFileBehindAPicture()
    {
        const auto kept = [](const QString& url) { return "kept " + url; };
        QCOMPARE(pictureFile(QUrl("qrc:/art/scene.webp"), kept), QString(":/art/scene.webp"));
        const QString file = QDir::temp().filePath("my picture.png");
        QCOMPARE(pictureFile(QUrl::fromLocalFile(file), kept), file);
        // What a pack brings from its site.
        const QString remote = "https://cdn.example.org/a%20b/art.webp?size=2";
        QCOMPARE(pictureFile(QUrl(Discovery::imageUrl(remote)), kept), "kept " + remote);
        // The player's own screenshot.
        QUrl shot("image://content/file");
        QUrlQuery query;
        query.addQueryItem("path", "C:/My games/shots/1.png");
        query.addQueryItem("stamp", "7");
        shot.setQuery(query);
        QCOMPARE(pictureFile(shot, kept), QString("C:/My games/shots/1.png"));
        QVERIFY(pictureFile(QUrl("image://icons/grass"), kept).isEmpty());
        QVERIFY(pictureFile(QUrl(), kept).isEmpty());
    }

    void noPictureHasNoColour()
    {
        QCOMPARE(colorBehindWords(QImage()).alpha(), 0);
        QCOMPARE(colorBehindWords(QString("nothing-here.png")).alpha(), 0);
    }
};

QTEST_GUILESS_MAIN(HomeShadeTest)

#include "HomeShade_test.moc"
