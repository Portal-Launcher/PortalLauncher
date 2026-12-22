// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Closing: threads that do not end in time, background work that is waited for, and lists that go
 *  away while their folder is being read.
 */
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>

#include <atomic>
#include <memory>

#include "Leaving.h"
#include "minecraft/mod/ResourceFolderModel.h"

class LeavingTest : public QObject {
    Q_OBJECT

   private slots:
    void aThreadEnds()
    {
        Leaving::Thread thread(QStringLiteral("quick"));
        QVERIFY(thread.get()->isRunning());
        QVERIFY(thread.stop());
        QVERIFY(!thread.get());
        // Asked again it still knows.
        QVERIFY(thread.stop());
    }

    // Destroying a QThread that still runs ends the program on the spot. That was the error while closing on a busy PC.
    void aThreadThatIsStuckDoesNotTakeTheProgramDown()
    {
        auto go = std::make_shared<QSemaphore>();
        auto in = std::make_shared<QSemaphore>();
        auto out = std::make_shared<QSemaphore>();
        {
            Leaving::Thread thread(QStringLiteral("stuck"));
            auto* hand = new QObject;
            hand->moveToThread(thread.get());
            QMetaObject::invokeMethod(hand, [go, in, out] {
                in->release();
                go->acquire();
                out->release();
            });
            in->acquire();
            QVERIFY(!thread.stop(50));
            // What lives on it is left alone too.
        }
        go->release();
        QVERIFY(out->tryAcquire(1, 5000));
    }

    void backgroundWorkIsWaitedFor()
    {
        std::atomic<bool> done{ false };
        QThreadPool::globalInstance()->start([&done] {
            QThread::msleep(200);
            done = true;
        });
        Leaving::finishWork();
        QVERIFY(done);
    }

    void aListGoesAwayWhileItsFolderIsRead()
    {
        QTemporaryDir folder;
        for (int i = 0; i < 300; i++) {
            QFile file(QDir(folder.path()).filePath(QStringLiteral("mod%1.jar").arg(i)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("not really a jar");
        }
        for (int i = 0; i < 20; i++) {
            auto model = std::make_unique<ResourceFolderModel>(QDir(folder.path()), nullptr, false, true);
            model->update();
            if (i % 2)
                QTest::qWait(i);
            model.reset();
        }
        Leaving::finishWork();
        QCoreApplication::processEvents();
        // One that stays is read as always.
        ResourceFolderModel model(QDir(folder.path()), nullptr, false, true);
        model.update();
        QTRY_COMPARE(model.size(), qsizetype(300));
    }

    // Last: it is never unset.
    void closingIsSeenByEverybody()
    {
        QVERIFY(!Leaving::begun());
        Leaving::begin();
        QVERIFY(Leaving::begun());
    }
};

QTEST_GUILESS_MAIN(LeavingTest)

#include "Leaving_test.moc"
