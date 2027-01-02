// SPDX-License-Identifier: GPL-3.0-only
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "playflow/SetAside.h"

using namespace PlayFlow;

class SetAsideTest : public QObject {
    Q_OBJECT

   private slots:
    void theGameSaysItSaves()
    {
        QVERIFY(saysItSaves("[12:01:22] [Server thread/INFO]: Saving and pausing game..."));
        QVERIFY(saysItSaves("[01Jan2027 17:45:10.157] [Server thread/INFO] [net.minecraft.client.server.IntegratedServer/]: Saving and pausing game...\r"));
        QVERIFY(!saysItSaves("[12:01:22] [Render thread/INFO]: [CHAT] <Wren> Saving and pausing game..."));
        QVERIFY(!saysItSaves("[12:01:22] [Server thread/INFO]: Saving chunks for level 'ServerLevel[World]'/minecraft:overworld"));
    }

    void whatIsAsideIsWrittenDown()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("portal-aside.json");
        AsideGame game;
        game.pid = 4711;
        game.started = 134122334455667789ULL;
        game.windows = { 0xFFFFFFFF12345678ULL, 42 };
        QVERIFY(writeAside(path, { game }));
        const auto read = readAside(path);
        QCOMPARE(read.size(), 1);
        QCOMPARE(read.first().pid, game.pid);
        QCOMPARE(read.first().started, game.started);
        QCOMPARE(read.first().windows, game.windows);
        QVERIFY(writeAside(path, {}));
        QVERIFY(!QFile::exists(path));
        QVERIFY(readAside(path).isEmpty());
    }

    // Another program that got the same id later is left alone, and so is Portal itself.
    void onlyTheSameGameIsWoken()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("portal-aside.json");
        AsideGame game;
        game.pid = QCoreApplication::applicationPid();
        game.started = 1;
        QVERIFY(!wake(game));
        QVERIFY(!setAside(game.pid));
        QVERIFY(!setAside(4));
        QVERIFY(writeAside(path, { game }));
        QCOMPARE(wakeLeftBehind(path), 0);
        QVERIFY(!QFile::exists(path));
    }
};

QTEST_GUILESS_MAIN(SetAsideTest)
#include "SetAside_test.moc"
