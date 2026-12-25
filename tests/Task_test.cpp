#include <QDir>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QTest>
#include <QThread>
#include <QTimer>

#include <net/NetJob.h>
#include <tasks/ConcurrentTask.h>
#include <tasks/MultipleOptionsTask.h>
#include <tasks/SequentialTask.h>
#include <tasks/Task.h>

#include <array>

/* Does nothing. Only used for testing. */
class BasicTask : public Task {
    Q_OBJECT

    friend class TaskTest;

   public:
    BasicTask(bool show_debug_log = true) : Task(show_debug_log) {}

   private:
    void executeTask() override { emitSucceeded(); }
};

/* Does nothing. Only used for testing. */
class BasicTask_MultiStep : public Task {
    Q_OBJECT

    friend class TaskTest;

   private:
    auto isMultiStep() const -> bool override { return true; }

    void executeTask() override {}
};

/* Says that it failed when it is stopped, as reading the versions of an instance does. */
class FailsWhenStopped : public Task {
    Q_OBJECT

   public:
    bool abort() override
    {
        emitFailed(QStringLiteral("stopped"));
        return true;
    }

   private:
    void executeTask() override {}
};

class BigConcurrentTask : public ConcurrentTask {
    Q_OBJECT

    void executeNextSubTask() override
    {
        // This is here only to help fill the stack a bit more quickly (if there's an issue, of course :^))
        // Each tasks thus adds 1024 * 4 bytes to the stack, at the very least.
        [[maybe_unused]] volatile std::array<uint32_t, 1024> some_data_on_the_stack{};

        ConcurrentTask::executeNextSubTask();
    }
};

class BigConcurrentTaskThread : public QThread {
    Q_OBJECT

    QTimer m_deadline;
    void run() override
    {
        BigConcurrentTask big_task;
        m_deadline.setInterval(10000);

        // NOTE: Arbitrary value that manages to trigger a problem when there is one.
        //       Considering each tasks, in a problematic state, adds 1024 * 4 bytes to the stack,
        //       this number is enough to fill up 16 MiB of stack, more than enough to cause a problem.
        static const unsigned s_num_tasks = 1 << 12;
        for (unsigned i = 0; i < s_num_tasks; i++) {
            auto sub_task = makeShared<BasicTask>(false);
            big_task.addTask(sub_task);
        }

        connect(&big_task, &Task::finished, this, &QThread::quit);
        connect(&m_deadline, &QTimer::timeout, this, [this] {
            passed_the_deadline = true;
            quit();
        });

        if (thread() != QThread::currentThread()) {
            QMetaObject::invokeMethod(this, &BigConcurrentTaskThread::start_timer, Qt::QueuedConnection);
        }
        big_task.run();

        exec();
    }
    void start_timer() { m_deadline.start(); }

   public:
    bool passed_the_deadline = false;
};

class TaskTest : public QObject {
    Q_OBJECT

   private slots:
    void test_SetStatus_NoMultiStep()
    {
        BasicTask t;
        QString status{ "test status" };

        t.setStatus(status);

        QCOMPARE(t.getStatus(), status);
        QCOMPARE(t.getStepProgress().isEmpty(), TaskStepProgressList{}.isEmpty());
    }

    void test_SetStatus_MultiStep()
    {
        BasicTask_MultiStep t;
        QString status{ "test status" };

        t.setStatus(status);

        QCOMPARE(t.getStatus(), status);
        // Even though it is multi step, it does not override the getStepStatus method,
        // so it should remain the same.
        QCOMPARE(t.getStepProgress().isEmpty(), TaskStepProgressList{}.isEmpty());
    }

    void test_SetProgress()
    {
        BasicTask t;
        int current = 42;
        int total = 207;

        t.setProgress(current, total);

        QCOMPARE(t.getProgress(), current);
        QCOMPARE(t.getTotalProgress(), total);
    }

    void test_basicRun()
    {
        BasicTask t;
        connect(&t, &Task::finished, &t,
                [&t] { QVERIFY2(t.wasSuccessful(), "Task finished but was not successful when it should have been."); });
        t.start();

        QVERIFY2(QTest::qWaitFor([&t]() { return t.isFinished(); }, 1000), "Task didn't finish as it should.");
    }

    void test_basicConcurrentRun()
    {
        auto t1 = makeShared<BasicTask>();
        auto t2 = makeShared<BasicTask>();
        auto t3 = makeShared<BasicTask>();

        ConcurrentTask t;

        t.addTask(t1);
        t.addTask(t2);
        t.addTask(t3);

        connect(&t, &Task::finished, &t, [&t, &t1, &t2, &t3] {
            QVERIFY2(t.wasSuccessful(), "Task finished but was not successful when it should have been.");
            QVERIFY(t1->wasSuccessful());
            QVERIFY(t2->wasSuccessful());
            QVERIFY(t3->wasSuccessful());
        });

        t.start();
        QVERIFY2(QTest::qWaitFor([&t]() { return t.isFinished(); }, 1000), "Task didn't finish as it should.");
    }

    // Tests if starting new tasks after the 6 initial ones is working
    void test_moreConcurrentRun()
    {
        auto t1 = makeShared<BasicTask>();
        auto t2 = makeShared<BasicTask>();
        auto t3 = makeShared<BasicTask>();
        auto t4 = makeShared<BasicTask>();
        auto t5 = makeShared<BasicTask>();
        auto t6 = makeShared<BasicTask>();
        auto t7 = makeShared<BasicTask>();
        auto t8 = makeShared<BasicTask>();
        auto t9 = makeShared<BasicTask>();

        ConcurrentTask t;

        t.addTask(t1);
        t.addTask(t2);
        t.addTask(t3);
        t.addTask(t4);
        t.addTask(t5);
        t.addTask(t6);
        t.addTask(t7);
        t.addTask(t8);
        t.addTask(t9);

        connect(&t, &Task::finished, &t, [&t, &t1, &t2, &t3, &t4, &t5, &t6, &t7, &t8, &t9] {
            QVERIFY2(t.wasSuccessful(), "Task finished but was not successful when it should have been.");
            QVERIFY(t1->wasSuccessful());
            QVERIFY(t2->wasSuccessful());
            QVERIFY(t3->wasSuccessful());
            QVERIFY(t4->wasSuccessful());
            QVERIFY(t5->wasSuccessful());
            QVERIFY(t6->wasSuccessful());
            QVERIFY(t7->wasSuccessful());
            QVERIFY(t8->wasSuccessful());
            QVERIFY(t9->wasSuccessful());
        });

        t.start();
        QVERIFY2(QTest::qWaitFor([&t]() { return t.isFinished(); }, 1000), "Task didn't finish as it should.");
    }

    void test_basicSequentialRun()
    {
        auto t1 = makeShared<BasicTask>();
        auto t2 = makeShared<BasicTask>();
        auto t3 = makeShared<BasicTask>();

        SequentialTask t;

        t.addTask(t1);
        t.addTask(t2);
        t.addTask(t3);

        connect(&t, &Task::finished, &t, [&t, &t1, &t2, &t3] {
            QVERIFY2(t.wasSuccessful(), "Task finished but was not successful when it should have been.");
            QVERIFY(t1->wasSuccessful());
            QVERIFY(t2->wasSuccessful());
            QVERIFY(t3->wasSuccessful());
        });

        t.start();
        QVERIFY2(QTest::qWaitFor([&t]() { return t.isFinished(); }, 1000), "Task didn't finish as it should.");
    }

    void test_basicMultipleOptionsRun()
    {
        auto t1 = makeShared<BasicTask>();
        auto t2 = makeShared<BasicTask>();
        auto t3 = makeShared<BasicTask>();

        MultipleOptionsTask t;

        t.addTask(t1);
        t.addTask(t2);
        t.addTask(t3);

        connect(&t, &Task::finished, &t, [&t, &t1, &t2, &t3] {
            QVERIFY2(t.wasSuccessful(), "Task finished but was not successful when it should have been.");
            QVERIFY(t1->wasSuccessful());
            QVERIFY(!t2->wasSuccessful());
            QVERIFY(!t3->wasSuccessful());
        });

        t.start();
        QVERIFY2(QTest::qWaitFor([&t]() { return t.isFinished(); }, 1000), "Task didn't finish as it should.");
    }

    // A task that ends inside start() has said so before anybody could wait for it. Waiting anyway never ended.
    void test_waitingForATaskThatEndsAtOnce()
    {
        auto task = makeShared<BasicTask>();
        QTimer deadline;
        connect(&deadline, &QTimer::timeout, &deadline, [] { qFatal("still waiting for a task that has ended"); });
        deadline.start(5000);
        task->startAndWait();
        QVERIFY(task->wasSuccessful());
    }

    void test_progressOfMoreThanTwoGigabytes()
    {
        BasicTask_MultiStep t;
        const qint64 total = 5'000'000'000;
        t.setProgress(3'000'000'000, total);
        QCOMPARE(t.getProgress(), 3'000'000'000);
        QCOMPARE(t.getTotalProgress(), total);
    }

    // Stopped before its first part, or between two: it used to go on, and even to say that it had worked.
    void test_stoppedBetweenTwoPartsStaysStopped()
    {
        SequentialTask t;
        auto part = makeShared<BasicTask>();
        t.addTask(part);
        QSignalSpy finished(&t, &Task::finished);
        QSignalSpy succeeded(&t, &Task::succeeded);
        t.start();
        QVERIFY(t.abort());
        QTest::qWait(50);
        QCOMPARE(t.getState(), Task::State::AbortedByUser);
        QCOMPARE(finished.size(), 1);
        QCOMPARE(succeeded.size(), 0);
        QVERIFY(!part->isFinished());
    }

    // A new instance deleted while its versions are read: the part fails while the parts are being stopped.
    void test_stoppingPartsThatFail()
    {
        ConcurrentTask t(QStringLiteral("t"), 3);
        QList<Task::Ptr> parts;
        for (int i = 0; i < 3; i++) {
            parts.append(makeShared<FailsWhenStopped>());
            t.addTask(parts.last());
        }
        QSignalSpy finished(&t, &Task::finished);
        QSignalSpy failed(&t, &Task::failed);
        t.start();
        QTRY_VERIFY(parts.last()->isRunning());
        QVERIFY(t.abort());
        QTest::qWait(50);
        QCOMPARE(t.getState(), Task::State::AbortedByUser);
        QCOMPARE(finished.size(), 1);
        QCOMPARE(failed.size(), 0);
        for (const auto& part : parts)
            QCOMPARE(part->getState(), Task::State::Failed);
    }

    void test_stoppedDownloadsStayStopped()
    {
        QNetworkAccessManager network;
        NetJob job(QStringLiteral("job"), &network, 1);
        auto part = Net::Request::makeFile(QUrl(QStringLiteral("http://127.0.0.1:1/nothing")), QDir::temp().filePath(QStringLiteral("portal-test-never-made")));
        job.addNetAction(part);
        QSignalSpy finished(&job, &Task::finished);
        job.start();
        QVERIFY(job.abort());
        QTest::qWait(50);
        QCOMPARE(job.getState(), Task::State::AbortedByUser);
        QCOMPARE(finished.size(), 1);
        QCOMPARE(part->getState(), Task::State::Inactive);
    }

    void test_stackOverflowInConcurrentTask()
    {
        BigConcurrentTaskThread thread;

        thread.start();

        QVERIFY2(QTest::qWaitFor([&thread] { return thread.isFinished(); }, 15000), "Thread didn't finish as it should.");

        QVERIFY(!thread.passed_the_deadline);
    }
};

QTEST_GUILESS_MAIN(TaskTest)

#include "Task_test.moc"
