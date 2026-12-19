// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include "store/CloudFolders.h"

// Which folders a cloud client keeps in sync: from what the clients write down, from the environment, and
// from the names they give their folders.
class CloudFoldersTest : public QObject {
    Q_OBJECT

    static void write(const QString& path, const QByteArray& data)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(data);
    }

    static QString serviceIn(const QList<CloudFolders::Root>& roots, const QString& path)
    {
        for (const CloudFolders::Root& root : roots) {
            if (root.path.compare(path, Qt::CaseInsensitive) == 0)
                return root.service;
        }
        return {};
    }

   private slots:
    void names_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("service");
        QTest::newRow("OneDrive") << "C:/Users/me/OneDrive/Documents/Portal/instances" << "OneDrive";
        QTest::newRow("OneDrive at work") << "C:/Users/me/OneDrive - Contoso Ltd/instances" << "OneDrive";
#ifdef Q_OS_WIN
        QTest::newRow("backslashes") << "C:\\Users\\me\\OneDrive\\instances" << "OneDrive";
#endif
        QTest::newRow("Dropbox") << "D:/Dropbox/Minecraft" << "Dropbox";
        QTest::newRow("Dropbox for a team") << "C:/Users/me/Dropbox (Personal)/mc" << "Dropbox";
        QTest::newRow("Google Drive") << "C:/Users/me/Google Drive/mc" << "Google Drive";
        QTest::newRow("Google Drive, one word") << "/home/me/GoogleDrive/mc" << "Google Drive";
        QTest::newRow("My Drive in the home folder") << "C:/Users/me/My Drive/mc" << "Google Drive";
        QTest::newRow("My Drive on its own drive") << "G:/My Drive/mc" << "Google Drive";
        QTest::newRow("iCloud on Windows") << "C:/Users/me/iCloudDrive/mc" << "iCloud Drive";
        QTest::newRow("iCloud on a Mac") << "/Users/me/Library/Mobile Documents/com~apple~CloudDocs/mc" << "iCloud Drive";
        QTest::newRow("MEGA") << "C:/Users/me/MEGAsync/mc" << "MEGA";
        QTest::newRow("pCloud") << "P:/pCloudDrive/mc" << "pCloud";
        QTest::newRow("Proton") << "C:/Users/me/Proton Drive/mc" << "Proton Drive";
        QTest::newRow("Nextcloud in the home folder") << "C:/Users/me/Nextcloud/mc" << "Nextcloud";
        QTest::newRow("Box in the home folder") << "C:/Users/me/Box/mc" << "Box";

        QTest::newRow("a plain folder") << "C:/Users/me/AppData/Roaming/PortalLauncher/instances" << "";
        QTest::newRow("a word that only sounds like it") << "C:/Users/me/Games/Dropbox2/mc" << "";
        QTest::newRow("a plain word deeper down") << "C:/Users/me/Games/Box/mc" << "";
        QTest::newRow("a drive of one's own") << "D:/Minecraft/My Drive Backups/mc" << "";
        QTest::newRow("OneDriveTemp") << "C:/OneDriveTemp/mc" << "";
        QTest::newRow("nothing") << "" << "";
    }
    void names()
    {
        QFETCH(QString, path);
        QFETCH(QString, service);
        QCOMPARE(CloudFolders::byName(path, QStringLiteral("C:/Users/me")), service);
    }

    void whatTheClientsWriteDown()
    {
        QTemporaryDir dir;
        CloudFolders::Places places;
        places.home = dir.filePath("home");
        places.roaming = dir.filePath("roaming");
        places.local = dir.filePath("local");
        places.oneDrive = { QDir::toNativeSeparators(QStringLiteral("D:/Cloud/Mine")), QString() };
        write(places.local + "/Dropbox/info.json",
              R"({"personal": {"path": "D:/Sync/Box of mine", "host": 1}, "business": {"path": "E:/Work"}})");
        write(places.roaming + "/Nextcloud/nextcloud.cfg",
              "[General]\nclientVersion=3.1\n\n[Accounts]\n0\\Folders\\1\\localPath=D:/Shared/\r\n0\\Folders\\1\\paused=false\n"
              "0\\Folders\\2\\localPath=E:/Other\n");

        const QList<CloudFolders::Root> roots = CloudFolders::rootsFrom(places);
        QCOMPARE(roots.size(), 5);
        QCOMPARE(serviceIn(roots, "D:/Cloud/Mine"), QStringLiteral("OneDrive"));
        QCOMPARE(serviceIn(roots, "D:/Sync/Box of mine"), QStringLiteral("Dropbox"));
        QCOMPARE(serviceIn(roots, "E:/Work"), QStringLiteral("Dropbox"));
        QCOMPARE(serviceIn(roots, "D:/Shared"), QStringLiteral("Nextcloud"));
        QCOMPARE(serviceIn(roots, "E:/Other"), QStringLiteral("Nextcloud"));
    }

    void nothingWrittenDownIsNoRoot()
    {
        QTemporaryDir dir;
        CloudFolders::Places places;
        places.home = dir.path();
        write(dir.filePath(".dropbox/info.json"), "not json at all");
        QVERIFY(CloudFolders::rootsFrom(places).isEmpty());
        QVERIFY(CloudFolders::rootsFrom({}).isEmpty());
    }

    // OneDrive says where it is in the environment, whatever the folder is called.
    void theEnvironmentCounts()
    {
        QTemporaryDir dir;
        const QString cloud = dir.filePath("Sky");
        QVERIFY(QDir().mkpath(cloud + "/instances"));
        const QByteArray old = qgetenv("OneDrive");
        qputenv("OneDrive", QDir::toNativeSeparators(cloud).toLocal8Bit());
        QCOMPARE(CloudFolders::serviceOf(cloud + "/instances"), QStringLiteral("OneDrive"));
        QCOMPARE(CloudFolders::serviceOf(cloud), QStringLiteral("OneDrive"));
        QCOMPARE(CloudFolders::look(cloud + "/instances"), QStringLiteral("OneDrive"));
        // A folder that only starts the same is another folder.
        QCOMPARE(CloudFolders::serviceOf(cloud + "light/instances"), QString());
        qputenv("OneDrive", old);
        QCOMPARE(CloudFolders::serviceOf(cloud + "/instances"), QString());
    }

    void aRenamedDropboxIsKnownByItsCache()
    {
        QTemporaryDir dir;
        const QString renamed = dir.filePath("Stuff");
        QVERIFY(QDir().mkpath(renamed + "/games/instances"));
        QCOMPARE(CloudFolders::look(renamed + "/games/instances"), QString());
        QVERIFY(QDir().mkpath(renamed + "/.dropbox.cache"));
        QCOMPARE(CloudFolders::look(renamed + "/games/instances"), QStringLiteral("Dropbox"));
        QCOMPARE(CloudFolders::look(dir.filePath("elsewhere")), QString());
    }
};

QTEST_GUILESS_MAIN(CloudFoldersTest)
#include "CloudFolders_test.moc"
