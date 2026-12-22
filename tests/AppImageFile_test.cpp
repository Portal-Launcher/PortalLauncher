// SPDX-License-Identifier: GPL-3.0-only
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "updater/AppImageFile.h"

// How a new version takes the place of an AppImage. A script stands in for appimageupdatetool: like it, it changes the
// file it is given (its last argument).
class AppImageFileTest : public QObject {
    Q_OBJECT

    using End = AppImageFile::End;

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_image;

    static QByteArray read(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("nothing there");
    }

    static void put(const QString& path, const QByteArray& text, bool program = false)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(text);
        file.close();
        if (program)
            QVERIFY(file.setPermissions(file.permissions() | QFileDevice::ExeOwner));
    }

    QString tool(const QByteArray& does)
    {
        const QString path = m_dir->filePath("tool");
        put(path, "#!/bin/sh\nfor file; do :; done\n" + does + "\n", true);
        return path;
    }

    static QString sum(const QByteArray& text) { return QString::fromLatin1(QCryptographicHash::hash(text, QCryptographicHash::Sha256).toHex()); }

    End run(const QString& program, const QString& sha256, int cancelAfter = -1)
    {
        AppImageFile change(m_image, program, "https://example.invalid/new.zsync", sha256);
        QSignalSpy ended(&change, &AppImageFile::ended);
        change.start();
        if (cancelAfter >= 0) {
            QTest::qWait(cancelAfter);
            change.cancel();
        }
        if (ended.isEmpty())
            ended.wait(20000);
        return ended.size() == 1 ? ended.first().first().value<End>() : End::NoPlace;
    }

    // Beside the AppImage lies only what was there before.
    QStringList around() const { return QDir(QFileInfo(m_image).absolutePath()).entryList(QDir::Files | QDir::Hidden, QDir::Name); }

   private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(QDir(m_dir->path()).mkpath("my apps"));
        m_image = m_dir->filePath("my apps/Portal Launcher.AppImage");
        put(m_image, "the old version", true);
        // What Portal 2.2.0 and older left there. It is not this update's to put back.
        put(m_image + ".zs-old", "an even older version");
    }

    void test_putsTheNewOneInPlace()
    {
        const QString old = tool("cp \"$file\" \"$file.zs-old\"\nprintf 'the new version' > \"$file\"\necho '50% done'");
        QCOMPARE(run(old, sum("the new version")), End::Done);
        QCOMPARE(read(m_image), QByteArray("the new version"));
        QVERIFY(QFileInfo(m_image).isExecutable());
        QCOMPARE(read(m_image + ".zs-old"), QByteArray("an even older version"));
        QCOMPARE(around(), (QStringList{ "Portal Launcher.AppImage", "Portal Launcher.AppImage.zs-old" }));
    }

    void test_aFailureChangesNothing_data()
    {
        QTest::addColumn<QByteArray>("does");
        QTest::addColumn<int>("how");
        QTest::newRow("the tool fails") << QByteArray("printf 'half' > \"$file\"\nexit 1") << static_cast<int>(End::NotFetched);
        QTest::newRow("something else came") << QByteArray("printf 'not Portal' > \"$file\"") << static_cast<int>(End::NotTheSame);
        QTest::newRow("the copy is gone") << QByteArray("rm \"$file\"") << static_cast<int>(End::NotTheSame);
    }
    void test_aFailureChangesNothing()
    {
        QFETCH(QByteArray, does);
        QFETCH(int, how);
        QCOMPARE(static_cast<int>(run(tool(does), sum("the new version"))), how);
        QCOMPARE(read(m_image), QByteArray("the old version"));
        QCOMPARE(around(), (QStringList{ "Portal Launcher.AppImage", "Portal Launcher.AppImage.zs-old" }));
    }

    void test_noTool()
    {
        QCOMPARE(run(m_dir->filePath("not there"), sum("x")), End::NotFetched);
        QCOMPARE(read(m_image), QByteArray("the old version"));
    }

    // Unpacked, the real tool is a child of what was started. Cancelling ends it as well, and nothing is written later.
    void test_cancelEndsTheWholeTool()
    {
        const QString began = m_dir->filePath("began");
        const QByteArray child = "sh -c 'echo yes > \"" + QFile::encodeName(began) + "\"; sleep 2; printf late > \"$1\"' x \"$file\"\nexit $?";
        QCOMPARE(run(tool(child), sum("late"), 700), End::Cancelled);
        QCOMPARE(read(began).trimmed(), QByteArray("yes"));
        QTest::qWait(2500);  // a child that went on would have made the copy again by now
        QCOMPARE(read(m_image), QByteArray("the old version"));
        QCOMPARE(around(), (QStringList{ "Portal Launcher.AppImage", "Portal Launcher.AppImage.zs-old" }));
    }

    // Of a link on the desktop, the file it leads to is the one that changes.
    void test_followsALink()
    {
        const QString real = m_image;
        m_image = m_dir->filePath("link");
        QVERIFY(QFile::link(real, m_image));
        QCOMPARE(run(tool("printf new > \"$file\""), sum("new")), End::Done);
        QVERIFY(QFileInfo(m_image).isSymLink());
        QCOMPARE(read(real), QByteArray("new"));
    }

    // The tool unpacks itself into a folder of its own, not one that anybody can name, and it is gone afterwards.
    void test_unpacksInAPlaceOfItsOwn()
    {
        const QString said = m_dir->filePath("where");
        QCOMPARE(run(tool("printf '%s' \"$TMPDIR\" > \"" + QFile::encodeName(said) + "\"; printf new > \"$file\""), sum("new")), End::Done);
        const QString where = QString::fromUtf8(read(said));
        QVERIFY(where.size() > 5 && where != QDir::tempPath());
        QVERIFY(!QFileInfo::exists(where));
    }
};

QTEST_GUILESS_MAIN(AppImageFileTest)

#include "AppImageFile_test.moc"
