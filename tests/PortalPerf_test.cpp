// SPDX-License-Identifier: GPL-3.0-only
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "portalperf/FolderTally.h"
#include "settings/INIFile.h"
#include "settings/INISettingsObject.h"

class PortalPerfTest : public QObject {
    Q_OBJECT

   private slots:
    void countsEachFolder()
    {
        const QStringList folders = { "C:/games/instances", "D:/more" };
        QStringList parents;
        for (int i = 0; i < 1000; i++)
            parents.append("C:/games/instances");
        parents.append("D:/more");
        parents.append("E:/elsewhere");
        const QList<int> counts = PortalPerf::countByFolder(folders, parents, [](const QString& p) { return p; });
        QCOMPARE(counts, (QList<int>{ 1000, 1 }));
    }

    void asksTheDiskOncePerDistinctPath()
    {
        int asked = 0;
        QStringList parents;
        for (int i = 0; i < 500; i++)
            parents.append(i % 2 ? "C:/games/instances" : "C:/games/./instances/");
        const QList<int> counts = PortalPerf::countByFolder({ "C:/games/instances" }, parents, [&asked](const QString& p) {
            asked++;
            return p;
        });
        QCOMPARE(counts, (QList<int>{ 500 }));
        QCOMPARE(asked, 1);
    }

    void followsWhatTheDiskSays()
    {
        // A link: two spellings, one folder.
        const auto solid = [](const QString& p) { return p == QLatin1String("C:/link") ? QStringLiteral("C:/real") : p; };
        const QList<int> counts = PortalPerf::countByFolder({ "C:/real" }, { "C:/link", "C:/link", "C:/real" }, solid);
        QCOMPARE(counts, (QList<int>{ 3 }));
    }

    void sameFolderTwiceCountsOnce()
    {
        const QList<int> counts = PortalPerf::countByFolder({ "C:/a", "C:/a/" }, { "C:/a" }, [](const QString& p) { return p; });
        QCOMPARE(counts, (QList<int>{ 1, 0 }));
    }

#ifdef Q_OS_WIN
    void caseAndSeparatorsDoNotMatter()
    {
        const QList<int> counts = PortalPerf::countByFolder({ "C:\\Games\\Instances" }, { "c:/games/instances" }, [](const QString& p) { return p; });
        QCOMPARE(counts, (QList<int>{ 1 }));
    }
#endif

    // A value written in the background, and a change made while that write is
    // still going: the file ends up with both, never with the older state.
    void backgroundWriteKeepsLaterChanges()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("instance.cfg");
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("name=first\n");
        }
        auto readBack = [&path](const QString& key) {
            INIFile ini;
            ini.loadFile(path);
            return ini.value(key).toString();
        };

        INISettingsObject settings(path);
        settings.registerSetting("name", QString());
        settings.registerSetting("uuid", QString());
        settings.setInBackground("uuid", "abc");
        settings.set("name", "second");
        QCOMPARE(settings.get("uuid").toString(), QStringLiteral("abc"));
        QTRY_COMPARE(readBack("uuid"), QStringLiteral("abc"));
        QTRY_COMPARE(readBack("name"), QStringLiteral("second"));

        // Once it is done, saves are immediate again.
        settings.set("name", "third");
        QCOMPARE(readBack("name"), QStringLiteral("third"));

        // Somebody else holding the saves for a moment meanwhile does not write past the worker, and loses nothing.
        settings.setInBackground("uuid", "def");
        {
            const SettingsObject::Lock lock(&settings);
            settings.set("name", "fourth");
        }
        QTRY_COMPARE(readBack("name"), QStringLiteral("fourth"));
        QCOMPARE(readBack("uuid"), QStringLiteral("def"));
    }
};

QTEST_GUILESS_MAIN(PortalPerfTest)

#include "PortalPerf_test.moc"
