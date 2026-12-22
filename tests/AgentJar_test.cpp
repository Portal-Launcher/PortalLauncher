// SPDX-License-Identifier: GPL-3.0-only
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "minecraft/runtime/AgentJar.h"

using namespace Runtime;

class AgentJarTest : public QObject {
    Q_OBJECT

   private slots:
    void theJarThisBuildMadeIsTheOneItShips()
    {
        QFile jar(QStringLiteral(PORTAL_AGENT_JAR));
        QVERIFY2(jar.open(QIODevice::ReadOnly), PORTAL_AGENT_JAR);
        QVERIFY(AgentJar::isShipped(jar.readAll()));
        QCOMPARE(AgentJar::check(jar.fileName()), AgentJar::State::Shipped);
    }

    void anyOtherJarIsNot()
    {
        QFile jar(QStringLiteral(PORTAL_AGENT_JAR));
        QVERIFY(jar.open(QIODevice::ReadOnly));
        QByteArray changed = jar.readAll();
        QVERIFY(changed.size() > 1000);
        changed[changed.size() / 2] = char(changed[changed.size() / 2] ^ 1);
        QVERIFY(!AgentJar::isShipped(changed));
        QVERIFY(!AgentJar::isShipped({}));

        QTemporaryDir dir;
        QFile other(dir.filePath("portal-agent.jar"));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write(changed);
        other.close();
        QCOMPARE(AgentJar::check(other.fileName()), AgentJar::State::Different);
    }

    void aMissingOneIsSaidToBeMissing()
    {
        QTemporaryDir dir;
        QCOMPARE(AgentJar::check(dir.filePath("portal-agent.jar")), AgentJar::State::Missing);
        QCOMPARE(AgentJar::check({}), AgentJar::State::Missing);
    }
};

QTEST_GUILESS_MAIN(AgentJarTest)

#include "AgentJar_test.moc"
