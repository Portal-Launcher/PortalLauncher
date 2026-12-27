// SPDX-License-Identifier: GPL-3.0-only
/*
 *  A PC that turns off while a world is on its way to Google Drive: it is held up for that alone, never for long, and it
 *  goes on by itself when that is done.
 */
#include <QSignalSpy>
#include <QTest>

#include "ui/shell/ShutdownWait.h"

using Portal::ShutdownPort;
using Portal::ShutdownWait;

namespace {

struct System {
    QStringList said;
    bool held = false;
    bool goingDown = false;
    bool waits = true;
};

class FakePort : public ShutdownPort {
   public:
    explicit FakePort(System* system) : m_system(system) {}
    void hold(const QString& why) override
    {
        m_system->said.append(why);
        m_system->held = true;
    }
    void letGo() override { m_system->held = false; }
    bool goingDown() const override { return m_system->goingDown; }
    bool waits() const override { return m_system->waits; }

   private:
    System* m_system;
};

}  // namespace

class ShutdownWaitTest : public QObject {
    Q_OBJECT

   private slots:
    void nothingUnderWay()
    {
        System system;
        ShutdownWait wait(std::make_unique<FakePort>(&system));
        wait.setUploading({});
        QVERIFY(wait.mayEnd());
        QVERIFY(system.said.isEmpty());
    }

    void itWaitsAndGoesOn()
    {
        System system;
        ShutdownWait wait(std::make_unique<FakePort>(&system));
        wait.setTimes(60'000, 200);
        QSignalSpy done(&wait, &ShutdownWait::done);
        wait.setUploading({ "Skyhold" });
        QVERIFY(system.held);
        QCOMPARE(system.said.size(), 1);
        system.goingDown = true;
        QVERIFY(!wait.mayEnd());
        // Said again it is still the same, and with another world it is another sentence.
        wait.setUploading({ "Skyhold" });
        QCOMPARE(system.said.size(), 1);
        wait.setUploading({ "Skyhold", "Alone" });
        QCOMPARE(system.said.size(), 2);
        QVERIFY(system.said.first() != system.said.last());
        // A moment with nothing to see isn't the end.
        wait.setUploading({});
        QTest::qWait(50);
        wait.setUploading({ "Skyhold" });
        QTest::qWait(400);
        QVERIFY(system.held);
        QCOMPARE(done.size(), 0);
        wait.setUploading({});
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
        QVERIFY(!system.held);
        QVERIFY(wait.mayEnd());
    }

    // The player turned back, so Portal stays open.
    void theyStayAfterAll()
    {
        System system;
        ShutdownWait wait(std::make_unique<FakePort>(&system));
        wait.setTimes(60'000, 50);
        QSignalSpy done(&wait, &ShutdownWait::done);
        wait.setUploading({ "Skyhold" });
        QVERIFY(!wait.mayEnd());
        wait.setUploading({});
        QTRY_VERIFY_WITH_TIMEOUT(!system.held, 5000);
        QCOMPARE(done.size(), 0);
    }

    void neverForLong()
    {
        System system;
        ShutdownWait wait(std::make_unique<FakePort>(&system));
        wait.setTimes(200, 50);
        QSignalSpy done(&wait, &ShutdownWait::done);
        wait.setUploading({ "Skyhold" });
        system.goingDown = true;
        QVERIFY(!wait.mayEnd());
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
        QVERIFY(!system.held);
        // Not again for the same upload.
        wait.setUploading({ "Skyhold" });
        QVERIFY(!system.held);
        QVERIFY(wait.mayEnd());
        // The next one counts anew.
        wait.setUploading({});
        QTest::qWait(300);
        wait.setUploading({ "Skyhold" });
        QVERIFY(system.held);
    }

    // Linux: everybody gets the same few seconds, and nobody is told no.
    void aSystemThatDoesNotAsk()
    {
        System system;
        system.waits = false;
        ShutdownWait wait(std::make_unique<FakePort>(&system));
        wait.setUploading({ "Skyhold" });
        QVERIFY(system.held);
        QVERIFY(wait.mayEnd());
    }

    void aSystemWithoutAnyOfIt()
    {
        ShutdownWait wait(nullptr);
        wait.setUploading({ "Skyhold" });
        QVERIFY(wait.mayEnd());
    }
};

QTEST_GUILESS_MAIN(ShutdownWaitTest)

#include "ShutdownWait_test.moc"
