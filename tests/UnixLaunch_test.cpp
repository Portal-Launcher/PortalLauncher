// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTest>

#include <signal.h>

#include "LibraryUtils.h"
#include "LoggedProcess.h"
#include "java/download/SymlinkTask.h"

// What a game's start needs on Linux and macOS only.
class UnixLaunchTest : public QObject {
    Q_OBJECT

    static void put(const QString& path, const QByteArray& text = "x")
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(text);
    }

   private slots:
    // A Mac's Java lies in a bundle and is found through links beside it. They outlive a move of the launcher's folder.
    void test_javaLinksSurviveAMove()
    {
        QTemporaryDir place;
        const QString before = place.filePath("before/java/java-runtime");
        put(before + "/jre.bundle/Contents/Home/bin/java");
        put(before + "/jre.bundle/Contents/Home/release");

        for (int time = 0; time < 2; ++time) {
            // The second time over links that lead nowhere, as an earlier version left them after a move.
            if (time == 1) {
                QVERIFY(QFile::remove(before + "/bin"));
                QVERIFY(QFile::link("/nowhere/bin", before + "/bin"));
                QVERIFY(QFile::remove(before + "/release"));
            }
            Java::SymlinkTask task(before);
            QSignalSpy done(&task, &Task::succeeded);
            task.start();
            QTRY_COMPARE(done.count(), 1);
            QVERIFY(QFileInfo::exists(before + "/bin/java"));
        }

        QVERIFY(QDir().rename(place.filePath("before"), place.filePath("after")));
        QVERIFY(QFileInfo::exists(place.filePath("after/java/java-runtime/bin/java")));
        QVERIFY(QFileInfo::exists(place.filePath("after/java/java-runtime/release")));
    }

    // A wrapper script that waits for the game: Stop ends the game too, not the script alone.
    void test_stopReachesTheGameBehindAScript()
    {
        QTemporaryDir place;
        const QString script = place.filePath("wrapper.sh");
        const QString said = place.filePath("game.pid");
        put(script, "sleep 300 &\necho $! > \"$1\"\nwait\n");

        LoggedProcess process;
        process.setKillsChildren();
        process.start("/bin/sh", { script, said });
        QVERIFY(process.waitForStarted());
        pid_t game = 0;
        QTRY_VERIFY_WITH_TIMEOUT(
            [&] {
                QFile file(said);
                if (file.open(QIODevice::ReadOnly))
                    game = file.readAll().trimmed().toInt();
                return game > 0;
            }(),
            10000);
        QCOMPARE(::kill(game, 0), 0);

        process.kill();
        QVERIFY(process.waitForFinished());
        QTRY_VERIFY_WITH_TIMEOUT(::kill(game, 0) != 0, 10000);
        QCOMPARE(process.state(), LoggedProcess::Aborted);
    }

    // MangoHud's own file names its library as /usr/$LIB/mangohud/libMangoHud.so where several kinds can be installed.
    void test_libraryFolderWord()
    {
        QTemporaryDir place;
        const QString plain = place.filePath("lib/mangohud/libMangoHud.so");
        put(plain);
        const QString word = place.filePath("$LIB/mangohud/libMangoHud.so");
        QCOMPARE(LibraryUtils::withLibFolder(word), plain);
        QCOMPARE(LibraryUtils::withLibFolder(place.filePath("${LIB}/mangohud/libMangoHud.so")), plain);
        QCOMPARE(LibraryUtils::withLibFolder(plain), plain);
        QCOMPARE(LibraryUtils::withLibFolder("/$LIBRARY/x.so"), QStringLiteral("/$LIBRARY/x.so"));

        // Where a system has both, the folder for this kind of processor comes first.
        QString arch = QSysInfo::currentCpuArchitecture();
        if (arch == "arm64")
            arch = "aarch64";
        const QString own = place.filePath("lib/%1-linux-gnu/mangohud/libMangoHud.so").arg(arch);
        put(own);
        QCOMPARE(LibraryUtils::withLibFolder(word), own);

        const QString gone = place.filePath("$LIB/mangohud/none.so");
        QCOMPARE(LibraryUtils::withLibFolder(gone), gone);
    }
};

QTEST_GUILESS_MAIN(UnixLaunchTest)

#include "UnixLaunch_test.moc"
