// SPDX-License-Identifier: GPL-3.0-only
// Pictures from packs, worlds and sites are taken by what is in them, not by their names.
#include <QBuffer>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>

#include <ForeignPicture.h>

namespace {

QByteArray picture(const char* format)
{
    QImage image(12, 8, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, format);
    return bytes;
}

const QByteArray kDrawing = R"(<svg xmlns="http://www.w3.org/2000/svg" width="12" height="8"><rect width="12" height="8" fill="red"/></svg>)";

}  // namespace

class ForeignPictureTest : public QObject {
    Q_OBJECT

   private slots:
    void picturesAreRead_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<bool>("taken");
        QTest::newRow("png") << "pack.png" << picture("PNG") << true;
        QTest::newRow("jpeg") << "pack.jpg" << picture("JPG") << true;
        QTest::newRow("bmp") << "pack.bmp" << picture("BMP") << true;
        QTest::newRow("jpeg called png") << "pack.png" << picture("JPG") << true;
        QTest::newRow("png without an ending") << "icon" << picture("PNG") << true;
        QTest::newRow("svg") << "pack.svg" << kDrawing << false;
        QTest::newRow("svg called png") << "pack.png" << kDrawing << false;
        QTest::newRow("svg with a header") << "pack.png" << "<?xml version=\"1.0\"?>\n" + kDrawing << false;
        QTest::newRow("words") << "pack.png" << QByteArray("not a picture") << false;
        QTest::newRow("nothing") << "pack.png" << QByteArray() << false;
    }
    void picturesAreRead()
    {
        QFETCH(QString, name);
        QFETCH(QByteArray, bytes);
        QFETCH(bool, taken);
        const QSize expected = taken ? QSize(12, 8) : QSize();

        QCOMPARE(ForeignPicture::accepts(bytes), taken);
        QCOMPARE(ForeignPicture::read(bytes).isNull(), !taken);

        QTemporaryDir dir;
        QFile file(dir.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(bytes);
        file.close();
        QCOMPARE(ForeignPicture::accepts(file.fileName()), taken);
        QCOMPARE(ForeignPicture::size(file.fileName()), expected);
        QCOMPARE(ForeignPicture::read(file.fileName()).isNull(), !taken);
    }

    void aFileThatIsNotThereIsNoPicture()
    {
        QTemporaryDir dir;
        QVERIFY(!ForeignPicture::accepts(dir.filePath("gone.png")));
        QVERIFY(ForeignPicture::read(dir.filePath("gone.png")).isNull());
    }
};

QTEST_GUILESS_MAIN(ForeignPictureTest)

#include "ForeignPicture_test.moc"
