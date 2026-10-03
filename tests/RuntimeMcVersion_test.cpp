// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include "minecraft/runtime/McVersion.h"
#include "minecraft/runtime/RuntimeTypes.h"

using namespace Runtime;

class McVersionTest : public QObject {
    Q_OBJECT

   private slots:
    void parsesReleases_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("major");
        QTest::addColumn<int>("minor");
        QTest::addColumn<int>("patch");
        QTest::addColumn<bool>("yearly");
        QTest::newRow("1.21.1") << "1.21.1" << 1 << 21 << 1 << false;
        QTest::newRow("1.16.5") << "1.16.5" << 1 << 16 << 5 << false;
        QTest::newRow("short form") << "1.20" << 1 << 20 << 0 << false;
        QTest::newRow("26.1") << "26.1" << 26 << 1 << 0 << true;
        QTest::newRow("26.3.1") << "26.3.1" << 26 << 3 << 1 << true;
        QTest::newRow("spaces around") << "  1.21.4 " << 1 << 21 << 4 << false;
    }
    void parsesReleases()
    {
        QFETCH(QString, text);
        QFETCH(int, major);
        QFETCH(int, minor);
        QFETCH(int, patch);
        QFETCH(bool, yearly);
        const McVersion version = McVersion::parse(text);
        QVERIFY(version.isValid());
        QCOMPARE(version.major(), major);
        QCOMPARE(version.minor(), minor);
        QCOMPARE(version.patch(), patch);
        QCOMPARE(version.isYearly(), yearly);
        QVERIFY(!version.isPreRelease());
    }

    void rejectsWhatIsNotARelease_data()
    {
        QTest::addColumn<QString>("text");
        QTest::newRow("empty") << "";
        QTest::newRow("word") << "latest";
        QTest::newRow("weekly snapshot") << "24w14a";
        QTest::newRow("beta era") << "b1.7.3";
        QTest::newRow("one number") << "1";
        QTest::newRow("trailing dot") << "1.21.";
    }
    void rejectsWhatIsNotARelease()
    {
        QFETCH(QString, text);
        QVERIFY(!McVersion::parse(text).isValid());
    }

    void weeklySnapshotsAreRecognised()
    {
        QVERIFY(looksLikeWeeklySnapshot(QStringLiteral("24w14a")));
        QVERIFY(looksLikeWeeklySnapshot(QStringLiteral("25w45b")));
        QVERIFY(!looksLikeWeeklySnapshot(QStringLiteral("1.21.1")));
        QVERIFY(!looksLikeWeeklySnapshot(QStringLiteral("24w14")));
    }

    void ordersByNumbersNotText()
    {
        QVERIFY(McVersion::parse(QStringLiteral("1.9")) < McVersion::parse(QStringLiteral("1.10")));
        QVERIFY(McVersion::parse(QStringLiteral("1.21.9")) < McVersion::parse(QStringLiteral("1.21.11")));
        QVERIFY(McVersion::parse(QStringLiteral("1.21.11")) < McVersion::parse(QStringLiteral("26.1")));
        QVERIFY(McVersion::parse(QStringLiteral("26.2")) < McVersion::parse(QStringLiteral("26.10")));
        QCOMPARE(McVersion::parse(QStringLiteral("1.20")), McVersion::parse(QStringLiteral("1.20.0")));
    }

    void preReleasesSortBelowTheirRelease()
    {
        const McVersion pre = McVersion::parse(QStringLiteral("1.21.4-pre1"));
        QVERIFY(pre.isValid());
        QVERIFY(pre.isPreRelease());
        QVERIFY(pre < McVersion::parse(QStringLiteral("1.21.4")));
        QVERIFY(McVersion::parse(QStringLiteral("1.21.3")) < pre);
    }

    void invalidSortsBelowEverything()
    {
        QVERIFY(McVersion::parse(QStringLiteral("junk")) < McVersion::parse(QStringLiteral("1.0")));
        QVERIFY(!(McVersion::parse(QStringLiteral("1.0")) < McVersion::parse(QStringLiteral("junk"))));
    }

    void atLeastComparesAllThreeParts()
    {
        const McVersion version = McVersion::parse(QStringLiteral("1.20.4"));
        QVERIFY(version.atLeast(1, 20, 4));
        QVERIFY(version.atLeast(1, 20, 3));
        QVERIFY(version.atLeast(1, 19, 9));
        QVERIFY(!version.atLeast(1, 20, 5));
        QVERIFY(!version.atLeast(1, 21));
        QVERIFY(!McVersion().atLeast(1, 0));
    }

    void requiredJavaFollowsTheGameVersion_data()
    {
        QTest::addColumn<QString>("version");
        QTest::addColumn<int>("java");
        QTest::newRow("1.12.2") << "1.12.2" << 8;
        QTest::newRow("1.16.5") << "1.16.5" << 8;
        QTest::newRow("1.17.1") << "1.17.1" << 16;
        QTest::newRow("1.18.2") << "1.18.2" << 17;
        QTest::newRow("1.20.1") << "1.20.1" << 17;
        QTest::newRow("1.20.4") << "1.20.4" << 17;
        QTest::newRow("1.20.5") << "1.20.5" << 21;
        QTest::newRow("1.21.11") << "1.21.11" << 21;
        QTest::newRow("26.1") << "26.1" << 25;
        QTest::newRow("26.3") << "26.3" << 25;
        QTest::newRow("unknown") << "nonsense" << 0;
    }
    void requiredJavaFollowsTheGameVersion()
    {
        QFETCH(QString, version);
        QFETCH(int, java);
        QCOMPARE(requiredJavaMajor(McVersion::parse(version)), java);
    }

    void loaderIdsRoundTrip()
    {
        for (Loader loader : { Loader::Vanilla, Loader::Fabric, Loader::Quilt, Loader::Forge, Loader::NeoForge }) {
            const std::optional<Loader> back = loaderFromId(loaderId(loader));
            QVERIFY(back.has_value());
            QCOMPARE(*back, loader);
        }
        QVERIFY(!loaderFromId(QStringLiteral("liteloader")).has_value());
        QCOMPARE(*loaderFromId(QStringLiteral("  NeoForge ")), Loader::NeoForge);
    }

    void compatibleLoadersMatchWhatRuns_data()
    {
        QTest::addColumn<int>("loader");
        QTest::addColumn<QString>("version");
        QTest::addColumn<QStringList>("expected");
        QTest::newRow("vanilla") << int(Loader::Vanilla) << "1.21.1" << QStringList();
        QTest::newRow("fabric") << int(Loader::Fabric) << "1.21.1" << QStringList{ "fabric" };
        QTest::newRow("quilt runs fabric mods") << int(Loader::Quilt) << "1.21.1" << QStringList{ "quilt", "fabric" };
        QTest::newRow("forge") << int(Loader::Forge) << "1.20.1" << QStringList{ "forge" };
        QTest::newRow("neoforge 1.20.1 still takes forge mods") << int(Loader::NeoForge) << "1.20.1" << QStringList{ "neoforge", "forge" };
        QTest::newRow("neoforge 1.21.1 does not") << int(Loader::NeoForge) << "1.21.1" << QStringList{ "neoforge" };
        QTest::newRow("neoforge 26.3") << int(Loader::NeoForge) << "26.3" << QStringList{ "neoforge" };
    }
    void compatibleLoadersMatchWhatRuns()
    {
        QFETCH(int, loader);
        QFETCH(QString, version);
        QFETCH(QStringList, expected);
        QCOMPARE(compatibleLoaderIds(static_cast<Loader>(loader), version), expected);
    }

    void gpuVendorsComeFromPciIdsAndNames()
    {
        QCOMPARE(gpuVendorFromPci(0x10DE), GpuVendor::Nvidia);
        QCOMPARE(gpuVendorFromPci(0x1002), GpuVendor::Amd);
        QCOMPARE(gpuVendorFromPci(0x1022), GpuVendor::Amd);
        QCOMPARE(gpuVendorFromPci(0x8086), GpuVendor::Intel);
        QCOMPARE(gpuVendorFromPci(0x1414), GpuVendor::Other);
        QCOMPARE(gpuVendorFromPci(0), GpuVendor::Unknown);
        QCOMPARE(gpuVendorFromName(QStringLiteral("NVIDIA GeForce RTX 4060 Laptop GPU")), GpuVendor::Nvidia);
        QCOMPARE(gpuVendorFromName(QStringLiteral("AMD Radeon RX 7600")), GpuVendor::Amd);
        QCOMPARE(gpuVendorFromName(QStringLiteral("Intel(R) UHD Graphics 770")), GpuVendor::Intel);
        QCOMPARE(gpuVendorFromName(QStringLiteral("Microsoft Basic Render Driver")), GpuVendor::Other);
        QCOMPARE(gpuVendorFromName(QString()), GpuVendor::Unknown);
        QCOMPARE(*gpuVendorFromId(gpuVendorId(GpuVendor::Intel)), GpuVendor::Intel);
    }

    void memoryIsWrittenForPeople()
    {
        QCOMPARE(formatMiB(512), QStringLiteral("512 MB"));
        QCOMPARE(formatMiB(1024), QStringLiteral("1 GB"));
        QCOMPARE(formatMiB(6144), QStringLiteral("6 GB"));
        QCOMPARE(formatMiB(6656), QStringLiteral("6.5 GB"));
        QCOMPARE(formatMiB(1536), QStringLiteral("1.5 GB"));
    }
};

PORTAL_TEST_MAIN(McVersionTest)
#include "RuntimeMcVersion_test.moc"
