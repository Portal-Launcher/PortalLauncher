// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTcpSocket>
#include <QTest>

#include <memory>

#include "minecraft/RuntimeLaunch.h"
#include "minecraft/runtime/JvmPolicy.h"

using namespace Runtime;

class RuntimeLaunchTest : public QObject {
    Q_OBJECT

    static JvmPlan planFor(const QStringList& userArgs)
    {
        JvmFacts facts;
        facts.minecraftVersion = QStringLiteral("1.21.1");
        facts.loader = Loader::Fabric;
        facts.javaMajor = 21;
        facts.javaVendor = QStringLiteral("Microsoft");
        facts.physicalRamMiB = 32 * 1024;
        facts.logicalCores = 16;
        facts.performanceCores = 8;
        facts.userArgs = userArgs;
        facts.modCount = 20;
        return JvmPolicy::plan(facts);
    }

    static RuntimeLaunch* launchWith(const JvmPlan* plan, RuntimeSwitches switches = RuntimeSwitches())
    {
        switches.boost = true;
        auto* launch = new RuntimeLaunch(nullptr, switches, false);
        if (plan)
            launch->setJvmPlan(*plan);
        return launch;
    }

   private slots:
    void agentSpecHasEveryOption()
    {
        const QString spec = RuntimeLaunch::buildAgentSpec(QStringLiteral("/jars/portal-agent.jar"), true, QStringLiteral("/data/agent"),
                                                           QStringLiteral("/data/frames.txt"), QStringLiteral("abc123"), 4711);
        const QString jar = QDir::toNativeSeparators(QStringLiteral("/jars/portal-agent.jar"));
        QVERIFY(spec.startsWith(jar + QLatin1Char('=')));
        const QStringList options = spec.mid(jar.size() + 1).split(QLatin1Char(','));
        QCOMPARE(options.value(0), QStringLiteral("timeline=on"));
        QVERIFY(options.contains(QStringLiteral("bridgeDir=") + QDir::toNativeSeparators(QStringLiteral("/data/agent"))));
        const QStringList frames = options.filter(QRegularExpression(QStringLiteral("^frames=")));
        QCOMPARE(frames.size(), 1);
        QVERIFY(frames.first().endsWith(QStringLiteral("frames.txt")));
        QVERIFY(options.contains(QStringLiteral("gate=abc123")));
        QVERIFY(options.contains(QStringLiteral("gatePort=4711")));
        QVERIFY(options.contains(QStringLiteral("gateExpire=exit")));
    }

    void agentSpecWithoutGateOrFrames()
    {
        const QString spec = RuntimeLaunch::buildAgentSpec(QStringLiteral("agent.jar"), false, QString(), QString(), QString(), 0);
        QCOMPARE(spec, QStringLiteral("agent.jar=timeline=off"));
    }

    void commaInAPathLeavesThatOptionOut()
    {
        QStringList problems;
        const QString spec = RuntimeLaunch::buildAgentSpec(QStringLiteral("agent.jar"), true, QStringLiteral("C:/a,b/agent"), QString(), QString(), 0, &problems);
        QCOMPARE(spec, QStringLiteral("agent.jar=timeline=on"));
        QCOMPARE(problems.size(), 1);
        QVERIFY(problems.first().contains(QStringLiteral("comma")));
    }

    void jarPathThatCannotBePassedGivesNoAgent()
    {
        QStringList problems;
        QVERIFY(RuntimeLaunch::buildAgentSpec(QStringLiteral("C:/a,b/agent.jar"), true, QString(), QString(), QString(), 0, &problems).isEmpty());
        QVERIFY(RuntimeLaunch::buildAgentSpec(QStringLiteral("C:/a=b/agent.jar"), true, QString(), QString(), QString(), 0).isEmpty());
    }

    void plansReplaceTheLaunchersMemoryAndCollector()
    {
        const JvmPlan plan = planFor({});
        QVERIFY(plan.heapMaxMiB > 0);
        std::unique_ptr<RuntimeLaunch> launch(launchWith(&plan));
        QVERIFY(launch->tunesJava());
        const QStringList launcherArgs = { QStringLiteral("-Duser.language=en"), QStringLiteral("-XX:+UseSerialGC"), QStringLiteral("-Xms6012m"),
                                           QStringLiteral("-Xmx12096m") };
        const QStringList args = launch->adjustJavaArguments(launcherArgs);
        QVERIFY(!args.contains(QStringLiteral("-Xmx12096m")));
        QVERIFY(!args.contains(QStringLiteral("-Xms6012m")));
        QVERIFY(!args.contains(QStringLiteral("-XX:+UseSerialGC")));
        QVERIFY(args.contains(QStringLiteral("-Duser.language=en")));
        QCOMPARE(args.filter(QRegularExpression(QStringLiteral("^-Xmx"))).size(), 1);
        QVERIFY(args.filter(QRegularExpression(QStringLiteral("^-Xmx"))).first().contains(QString::number(plan.heapMaxMiB)));
    }

    void theUsersOwnHeapStays()
    {
        const QStringList user = { QStringLiteral("-Xmx3g") };
        const JvmPlan plan = planFor(user);
        QCOMPARE(plan.heapMaxMiB, 0);
        std::unique_ptr<RuntimeLaunch> launch(launchWith(&plan));
        const QStringList args = launch->adjustJavaArguments({ QStringLiteral("-Xmx3g"), QStringLiteral("-Xms6012m"), QStringLiteral("-Xmx12096m") });
        // the launcher's own memory settings must not come after the user's argument and override it
        QVERIFY(args.contains(QStringLiteral("-Xmx3g")));
        QVERIFY(!args.contains(QStringLiteral("-Xmx12096m")));
        QVERIFY(!args.contains(QStringLiteral("-Xms6012m")));
    }

    void noPlanChangesNothingButTheAgent()
    {
        std::unique_ptr<RuntimeLaunch> launch(launchWith(nullptr));
        QVERIFY(!launch->tunesJava());
        const QStringList launcherArgs = { QStringLiteral("-Xmx2g"), QStringLiteral("-Dx=y") };
        QCOMPARE(launch->adjustJavaArguments(launcherArgs), launcherArgs);
        launch->setAgent(QStringLiteral("agent.jar"), QString());
        const QStringList withAgent = launch->adjustJavaArguments(launcherArgs);
        QCOMPARE(withAgent.size(), 3);
        QVERIFY(withAgent.last().startsWith(QStringLiteral("-javaagent:")));
    }

    void releaseNeedsAHeldLaunch()
    {
        std::unique_ptr<RuntimeLaunch> launch(launchWith(nullptr));
        QString message;
        QVERIFY(!launch->release(&message));
        QVERIFY(!message.isEmpty());
        QVERIFY(!launch->gateHeld());
    }

    void aHeldGameSaysWhenItsWindowIsLetGo()
    {
        RuntimeSwitches switches;
        switches.boost = true;
        RuntimeLaunch launch(nullptr, switches, true);
        QString error;
        QVERIFY2(launch.startGate(&error), qPrintable(error));
        launch.setAgent(QStringLiteral("agent.jar"), QString());
        const QRegularExpressionMatch port = QRegularExpression(QStringLiteral("gatePort=(\\d+)")).match(launch.agentSpec());
        QVERIFY(port.hasMatch());
        QSignalSpy released(&launch, &RuntimeLaunch::windowReleased);

        QTcpSocket game;
        game.connectToHost(QHostAddress(QHostAddress::LocalHost), port.captured(1).toUShort());
        QVERIFY(game.waitForConnected(5000));
        game.write("hello " + launch.gateToken().toLatin1() + "\nwaiting 5\n");
        QTRY_VERIFY(launch.gateHeld());
        QCOMPARE(released.count(), 0);
        QVERIFY(launch.release(nullptr));
        QCOMPARE(released.count(), 1);
        QVERIFY(!launch.gateHeld());
    }

    void onlyTheGameTakesTheGate()
    {
        RuntimeSwitches switches;
        switches.boost = true;
        RuntimeLaunch launch(nullptr, switches, true);
        QString error;
        QVERIFY2(launch.startGate(&error), qPrintable(error));
        launch.setAgent(QStringLiteral("agent.jar"), QString());
        const QRegularExpressionMatch match = QRegularExpression(QStringLiteral("gatePort=(\\d+)")).match(launch.agentSpec());
        QVERIFY(match.hasMatch());
        const quint16 port = match.captured(1).toUShort();
        const QHostAddress here(QHostAddress::LocalHost);

        // One that says nothing keeps nobody out.
        QTcpSocket silent;
        silent.connectToHost(here, port);
        QVERIFY(silent.waitForConnected(5000));

        // Another word, another line first, and more than a hello can be are all turned away.
        for (const QByteArray& said : { QByteArray("hello somebody\nwaiting 5\n"), QByteArray("waiting 5\n"), QByteArray(300, 'a') }) {
            QTcpSocket other;
            other.connectToHost(here, port);
            QVERIFY(other.waitForConnected(5000));
            other.write(said);
            QTRY_COMPARE(other.state(), QAbstractSocket::UnconnectedState);
            QVERIFY(!launch.gateHeld());
        }

        QTcpSocket game;
        game.connectToHost(here, port);
        QVERIFY(game.waitForConnected(5000));
        game.write("hello " + launch.gateToken().toLatin1() + "\nwaiting 5\n");
        QTRY_VERIFY(launch.gateHeld());

        // The silent one is let go after its moment, the game stays.
        QTRY_COMPARE_WITH_TIMEOUT(silent.state(), QAbstractSocket::UnconnectedState, 15000);
        QCOMPARE(game.state(), QAbstractSocket::ConnectedState);
        QVERIFY(launch.release(nullptr));
        QTRY_VERIFY(game.bytesAvailable() > 0);
        QCOMPARE(game.readAll(), QByteArray("go\n"));
    }
};

QTEST_GUILESS_MAIN(RuntimeLaunchTest)

#include "RuntimeLaunch_test.moc"
