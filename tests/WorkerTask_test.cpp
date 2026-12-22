// SPDX-License-Identifier: GPL-3.0-only
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <semaphore>

#include "FileSystem.h"
#include "net/ContentCache.h"
#include "tasks/WorkerTask.h"

namespace {

bool put(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    return FS::ensureFilePathExists(path) && file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray bytesOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString sha1(const QByteArray& bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex());
}

}  // namespace

class WorkerTaskTest : public QObject {
    Q_OBJECT

   private slots:
    void theWorkIsDoneSomewhereElse()
    {
        QThread* where = nullptr;
        WorkerTask task([&where](WorkerTask::Job& job) -> Result<> {
            where = QThread::currentThread();
            job.progress(3, 3);
            return {};
        });
        QSignalSpy progress(&task, &Task::progress);
        task.startAndWait();
        QVERIFY(task.wasSuccessful());
        QVERIFY(where && where != QThread::currentThread());
        QCOMPARE(progress.size(), 1);
        QCOMPARE(progress.first().at(1).toLongLong(), 3);
    }

    void whatWentWrongIsSaid()
    {
        WorkerTask task([](WorkerTask::Job&) -> Result<> { return std::unexpected(QStringLiteral("no room")); });
        task.startAndWait();
        QCOMPARE(task.getState(), Task::State::Failed);
        QCOMPARE(task.failReason(), QStringLiteral("no room"));
    }

    // Whoever hears that it was stopped deletes what it was filling, so it may not say so while it still is.
    void stoppedMeansTheWorkHasEnded()
    {
        std::binary_semaphore working(0), goOn(0);
        std::atomic_bool ended = false;
        WorkerTask task([&](WorkerTask::Job& job) -> Result<> {
            working.release();
            goOn.acquire();
            const bool stopped = job.stopped();
            ended = true;
            return stopped ? Result<>(std::unexpected(QStringLiteral("stopped"))) : Result<>();
        });
        bool endedWhenSaid = false;
        connect(&task, &Task::aborted, &task, [&] { endedWhenSaid = ended; });
        QSignalSpy finished(&task, &Task::finished);
        task.start();
        working.acquire();
        QVERIFY(task.abort());
        QTest::qWait(30);
        QCOMPARE(finished.size(), 0);
        goOn.release();
        QVERIFY(QTest::qWaitFor([&] { return finished.size() > 0; }));
        QCOMPARE(task.getState(), Task::State::AbortedByUser);
        QVERIFY(endedWhenSaid);
    }

    void aTaskThatGoesAwayStopsItsWork()
    {
        std::binary_semaphore working(0);
        auto saw = std::make_shared<std::atomic_bool>(false);
        {
            WorkerTask task([&working, saw](WorkerTask::Job& job) -> Result<> {
                working.release();
                while (!job.stopped())
                    QThread::msleep(1);
                job.progress(1, 1);
                *saw = true;
                return {};
            });
            task.start();
            working.acquire();
        }
        QVERIFY(QTest::qWaitFor([&] { return saw->load(); }));
        QTest::qWait(20);  // what it reported afterwards finds nobody, and nothing else
    }

    void aCopyStopsBetweenTwoFiles()
    {
        QTemporaryDir dir;
        for (int i = 0; i < 20; i++)
            QVERIFY(put(dir.filePath(QStringLiteral("from/%1.txt").arg(i)), "x"));
        int asked = 0;
        FS::copy copy(dir.filePath(QStringLiteral("from")), dir.filePath(QStringLiteral("to")));
        copy.stopWhen([&asked] { return ++asked > 5; });
        QVERIFY(!copy());
        QCOMPARE(QDir(dir.filePath(QStringLiteral("to"))).entryList(QDir::Files).size(), 5);

        FS::create_link link(dir.filePath(QStringLiteral("from")), dir.filePath(QStringLiteral("linked")));
        link.useHardLinks(true).stopWhen([] { return true; });
        QVERIFY(!link());
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("linked"))));
    }

    // What an install asks of the shared store: some it has, some it has not, one that went bad.
    void theStoreGivesWhatItHasAndSaysSo()
    {
        QTemporaryDir dir;
        ContentCache::setFolder(dir.filePath(QStringLiteral("store")));
        const QByteArray one = "the first mod", two = "the second mod", bad = "the third mod";
        const QString here = dir.filePath(QStringLiteral("a/%1.jar"));
        QVERIFY(put(here.arg(1), one));
        QVERIFY(put(here.arg(3), bad));
        ContentCache::KeepTask keep({ { here.arg(1), QStringLiteral("sha1"), sha1(one) },
                                      { here.arg(3), QStringLiteral("sha1"), sha1(bad) },
                                      { here.arg(4), QStringLiteral("sha1"), sha1("never there") } });
        keep.startAndWait();
        QVERIFY(keep.wasSuccessful());
        const QString entry = ContentCache::find(QStringLiteral("sha1"), sha1(bad));
        QVERIFY(!entry.isEmpty());
        QVERIFY(QFile::remove(entry) && put(entry, "something else entirely"));

        const QString there = dir.filePath(QStringLiteral("b/%1.jar"));
        ContentCache::TakeTask take({ { there.arg(1), QStringLiteral("sha1"), sha1(one) },
                                      { there.arg(2), QStringLiteral("sha1"), sha1(two) },
                                      { there.arg(3), QStringLiteral("sha1"), sha1(bad) } });
        take.startAndWait();
        QVERIFY(take.wasSuccessful());
        QCOMPARE(take.taken(), QSet<QString>{ there.arg(1) });
        QCOMPARE(bytesOf(there.arg(1)), one);
        QVERIFY(!QFileInfo::exists(there.arg(2)));
        QVERIFY(!QFileInfo::exists(there.arg(3)));
        ContentCache::setFolder({});
    }
};

QTEST_GUILESS_MAIN(WorkerTaskTest)

#include "WorkerTask_test.moc"
