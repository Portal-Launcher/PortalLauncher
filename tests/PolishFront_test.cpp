// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "java/JavaMetadata.h"
#include "ui/shell/SettingsJavaGet.h"
#include "ui/shell/SettingsSourceUpdate.h"
#include "updater/ForkUpdater.h"

namespace {

Java::MetadataPtr build(const QString& version, const QString& system, const QString& package)
{
    auto meta = std::make_shared<Java::Metadata>();
    meta->m_name = QStringLiteral("%1-%2-%3").arg(package, version, system);
    meta->version = JavaVersion(version);
    meta->runtimeOS = system;
    meta->packageType = package;
    return meta;
}

}  // namespace

class PolishFrontTest : public QObject {
    Q_OBJECT

   private slots:
    void javaIdsReadAsVersions()
    {
        QCOMPARE(Portal::JavaGet::majorOf(QStringLiteral("java21")), 21);
        QCOMPARE(Portal::JavaGet::majorOf(QStringLiteral("java8")), 8);
        // Mojang's own names say nothing about the version, and are not offered.
        QCOMPARE(Portal::JavaGet::majorOf(QStringLiteral("java-runtime-delta")), 0);
        QCOMPARE(Portal::JavaGet::majorOf(QStringLiteral("jre-legacy")), 0);
        QCOMPARE(Portal::JavaGet::majorOf(QString()), 0);
        QCOMPARE(Portal::JavaGet::labelOf(QStringLiteral("java17")), QStringLiteral("Java 17"));
    }

    void newestBuildForThisKindOfPc()
    {
        const QList<Java::MetadataPtr> all = { build(QStringLiteral("21.0.3"), QStringLiteral("windows-x64"), QStringLiteral("jre")),
                                               build(QStringLiteral("21.0.8"), QStringLiteral("linux-x64"), QStringLiteral("jre")),
                                               build(QStringLiteral("21.0.7"), QStringLiteral("windows-x64"), QStringLiteral("jdk")),
                                               build(QStringLiteral("21.0.7"), QStringLiteral("windows-x64"), QStringLiteral("jre")),
                                               build(QStringLiteral("21.0.5"), QStringLiteral("windows-x64"), QStringLiteral("jre")),
                                               nullptr };
        const Java::MetadataPtr best = Portal::JavaGet::newestFor(all, QStringLiteral("windows-x64"));
        QVERIFY(best);
        QCOMPARE(best->version.toString(), QStringLiteral("21.0.7"));
        // Of two packages of the same build, the smaller one that only runs things.
        QCOMPARE(best->packageType, QStringLiteral("jre"));
    }

    void nothingForAnUnknownPc()
    {
        const QList<Java::MetadataPtr> all = { build(QStringLiteral("17.0.1"), QStringLiteral("linux-x64"), QStringLiteral("jre")) };
        QVERIFY(!Portal::JavaGet::newestFor(all, QStringLiteral("windows-arm64")));
        QVERIFY(!Portal::JavaGet::newestFor({}, QStringLiteral("windows-x64")));
    }

    void aJdkWhenThereIsNoJre()
    {
        const QList<Java::MetadataPtr> all = { build(QStringLiteral("8.0.452"), QStringLiteral("windows-x64"), QStringLiteral("jdk")) };
        const Java::MetadataPtr best = Portal::JavaGet::newestFor(all, QStringLiteral("windows-x64"));
        QVERIFY(best);
        QCOMPARE(best->packageType, QStringLiteral("jdk"));
    }

    void releaseNewerThanTheBuild_data()
    {
        QTest::addColumn<QString>("latest");
        QTest::addColumn<QString>("current");
        QTest::addColumn<bool>("newer");
        QTest::newRow("next patch") << "1.0.9" << "1.0.8" << true;
        QTest::newRow("with a v") << "v1.1.0" << "1.0.8" << true;
        QTest::newRow("same") << "1.0.8" << "1.0.8" << false;
        QTest::newRow("a branch build of the same") << "1.0.8" << "1.0.8-polish-front" << false;
        QTest::newRow("older") << "1.0.7" << "1.0.8" << false;
        QTest::newRow("ten after nine") << "1.0.10" << "1.0.9" << true;
        QTest::newRow("not a version") << "nightly" << "1.0.8" << false;
        QTest::newRow("empty") << "" << "1.0.8" << false;
    }

    // A script that rebuilds the launcher is only for a build made with the option for it; a Mac offers the download.
    void updatesFromSourceOnlyWhereBuiltIn()
    {
        Portal::SourceUpdate update;
#if defined(Q_OS_MACOS)
        QCOMPARE(update.way(), QString("download"));
#elif defined(PORTAL_SOURCE_UPDATES)
        QCOMPARE(update.way(), QString("script"));
#else
        QCOMPARE(update.way(), QString());
#endif
        // Without an answer that something newer is out, nothing starts.
        update.rebuild();
        QCOMPARE(update.state(), QString("idle"));
    }

    void releaseNewerThanTheBuild()
    {
        QFETCH(QString, latest);
        QFETCH(QString, current);
        QFETCH(bool, newer);
        QCOMPARE(ForkUpdater::isNewer(latest, current), newer);
    }
};

QTEST_GUILESS_MAIN(PolishFrontTest)

#include "PolishFront_test.moc"
