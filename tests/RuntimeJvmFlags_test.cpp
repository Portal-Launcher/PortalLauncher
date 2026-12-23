// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include "minecraft/runtime/JvmFlags.h"

using namespace Runtime;

class JvmFlagsTest : public QObject {
    Q_OBJECT

   private slots:
    void tableKeysAreUniqueAndSane()
    {
        QSet<QString> seen;
        for (const FlagSpec& flag : jvmFlagTable()) {
            const QString key = flag.key;
            QVERIFY2(!key.isEmpty(), "empty key");
            QVERIFY2(!seen.contains(key), qPrintable(key));
            seen.insert(key);
            QVERIFY2(flag.minJava >= 0, qPrintable(key));
            QVERIFY2(flag.maxJava == 0 || flag.maxJava >= flag.minJava, qPrintable(key));
            QVERIFY2(!QString(flag.what).isEmpty(), qPrintable(key));
            QVERIFY2(!QString(flag.what).contains(QChar(0x2014)), qPrintable(key));
        }
        QVERIFY(jvmFlagTable().size() >= 25);
    }

    void rangesAreExactAtTheEdges()
    {
        struct Edge {
            const char* key;
            int firstOk;
            int lastOk;  // 0: no end
        };
        const Edge edges[] = {
            { "UseG1GC", 8, 0 },
            { "UseZGC", 15, 0 },
            { "ZGenerational", 21, 22 },
            { "UseCompactObjectHeaders", 25, 0 },
            { "UseStringDeduplication", 18, 0 },
            { "G1RSetUpdatingPauseTimePercent", 8, 19 },
            { "AlwaysPreTouch", 8, 0 },
        };
        for (const Edge& edge : edges) {
            const FlagSpec* spec = findJvmFlag(QString::fromLatin1(edge.key));
            QVERIFY2(spec != nullptr, edge.key);
            QVERIFY2(!flagAllowedOn(*spec, edge.firstOk - 1), edge.key);
            QVERIFY2(flagAllowedOn(*spec, edge.firstOk), edge.key);
            if (edge.lastOk > 0) {
                QVERIFY2(flagAllowedOn(*spec, edge.lastOk), edge.key);
                QVERIFY2(!flagAllowedOn(*spec, edge.lastOk + 1), edge.key);
                QVERIFY2(!flagAllowedOn(*spec, 40), edge.key);
            } else {
                QVERIFY2(flagAllowedOn(*spec, 40), edge.key);
            }
        }
    }

    void heapFlagsWorkOnAnyJava()
    {
        for (const char* key : { "Xms", "Xmx" }) {
            const FlagSpec* spec = findJvmFlag(QString::fromLatin1(key));
            QVERIFY(spec);
            for (int java : { 0, 6, 8, 25 })
                QVERIFY(flagAllowedOn(*spec, java));
        }
    }

    void largePagesAreMarkedNeverAutomatic()
    {
        const FlagSpec* spec = findJvmFlag(QStringLiteral("UseLargePages"));
        QVERIFY(spec);
        QVERIFY(!spec->automatic);
        for (const FlagSpec& flag : jvmFlagTable()) {
            if (flag.key != QLatin1String("UseLargePages"))
                QVERIFY2(flag.automatic, flag.key.data());
        }
    }

    void unknownKeysAreNotFound()
    {
        QVERIFY(findJvmFlag(QStringLiteral("UseConcMarkSweepGC")) == nullptr);
        QVERIFY(findJvmFlag(QString()) == nullptr);
    }

    void argumentsAreTakenApart_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("key");
        QTest::addColumn<QString>("value");
        QTest::addColumn<bool>("boolean");
        QTest::addColumn<bool>("on");
        QTest::newRow("plus flag") << "-XX:+UseG1GC" << "UseG1GC" << "" << true << true;
        QTest::newRow("minus flag") << "-XX:-UseG1GC" << "UseG1GC" << "" << true << false;
        QTest::newRow("valued flag") << "-XX:MaxGCPauseMillis=200" << "MaxGCPauseMillis" << "200" << false << false;
        QTest::newRow("size valued flag") << "-XX:G1HeapRegionSize=8M" << "G1HeapRegionSize" << "8M" << false << false;
        QTest::newRow("path valued flag") << "-XX:HeapDumpPath=C:\\a=b\\x.heapdump" << "HeapDumpPath" << "C:\\a=b\\x.heapdump" << false
                                          << false;
        QTest::newRow("xmx") << "-Xmx4096m" << "Xmx" << "4096m" << false << false;
        QTest::newRow("xms in gigabytes") << "-Xms2G" << "Xms" << "2G" << false << false;
        QTest::newRow("xss") << "-Xss1M" << "Xss" << "1M" << false << false;
        QTest::newRow("system property") << "-Dfabric.addMods=@C:\\x.txt" << "D:fabric.addMods" << "@C:\\x.txt" << false << false;
        QTest::newRow("bare property") << "-Dflag" << "D:flag" << "" << false << false;
        QTest::newRow("verbose") << "-Xshare:auto" << "Xshare" << ":auto" << false << false;
        QTest::newRow("other") << "--add-opens" << "--add-opens" << "" << false << false;
    }
    void argumentsAreTakenApart()
    {
        QFETCH(QString, text);
        QFETCH(QString, key);
        QFETCH(QString, value);
        QFETCH(bool, boolean);
        QFETCH(bool, on);
        const JvmArg arg = parseJvmArg(text);
        QCOMPARE(arg.key, key);
        QCOMPARE(arg.value, value);
        QCOMPARE(arg.isBoolean, boolean);
        QCOMPARE(arg.on, on);
        QCOMPARE(arg.text, text);
    }

    void memoryValuesAreReadLikeTheJvmDoes_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<qint64>("mib");
        QTest::addColumn<bool>("valid");
        QTest::newRow("megabytes") << "4096m" << qint64(4096) << true;
        QTest::newRow("upper case megabytes") << "512M" << qint64(512) << true;
        QTest::newRow("gigabytes") << "4G" << qint64(4096) << true;
        QTest::newRow("lower case gigabytes") << "6g" << qint64(6144) << true;
        QTest::newRow("kilobytes") << "2097152k" << qint64(2048) << true;
        QTest::newRow("bytes") << "1073741824" << qint64(1024) << true;
        QTest::newRow("padded") << " 2g " << qint64(2048) << true;
        QTest::newRow("junk") << "lots" << qint64(0) << false;
        QTest::newRow("empty") << "" << qint64(0) << false;
        QTest::newRow("negative") << "-4g" << qint64(0) << false;
        QTest::newRow("fraction") << "1.5g" << qint64(0) << false;
    }
    void memoryValuesAreReadLikeTheJvmDoes()
    {
        QFETCH(QString, text);
        QFETCH(qint64, mib);
        QFETCH(bool, valid);
        const std::optional<qint64> parsed = parseMemoryMiB(text);
        QCOMPARE(parsed.has_value(), valid);
        if (valid)
            QCOMPARE(*parsed, mib);
    }

    void collectorSelectionMatchesTheLaunchersOwnCheck_data()
    {
        QTest::addColumn<QString>("arg");
        QTest::addColumn<bool>("selects");
        QTest::newRow("g1") << "-XX:+UseG1GC" << true;
        QTest::newRow("zgc") << "-XX:+UseZGC" << true;
        QTest::newRow("shenandoah") << "-XX:+UseShenandoahGC" << true;
        QTest::newRow("parallel") << "-XX:+UseParallelGC" << true;
        QTest::newRow("serial") << "-XX:+UseSerialGC" << true;
        QTest::newRow("cms") << "-XX:+UseConcMarkSweepGC" << true;
        QTest::newRow("epsilon") << "-XX:+UseEpsilonGC" << true;
        QTest::newRow("turning one off") << "-XX:-UseG1GC" << true;
        QTest::newRow("openj9") << "-Xgcpolicy:gencon" << true;
        QTest::newRow("pause goal") << "-XX:MaxGCPauseMillis=50" << false;
        QTest::newRow("dedup") << "-XX:+UseStringDeduplication" << false;
        QTest::newRow("heap") << "-Xmx4G" << false;
        QTest::newRow("pretouch") << "-XX:+AlwaysPreTouch" << false;
    }
    void collectorSelectionMatchesTheLaunchersOwnCheck()
    {
        QFETCH(QString, arg);
        QFETCH(bool, selects);
        QCOMPARE(selectsGarbageCollector(arg), selects);
    }

    void theLastHeapLimitCounts_data()
    {
        QTest::addColumn<QStringList>("args");
        QTest::addColumn<qint64>("mib");
        QTest::newRow("none") << QStringList{ "-Xms512m", "-XX:+UseG1GC" } << qint64(0);
        QTest::newRow("one") << QStringList{ "-Xms512m", "-Xmx4096m" } << qint64(4096);
        QTest::newRow("last wins") << QStringList{ "-Xmx4096m", "-Dfoo=-Xmx1m", "-Xmx2G" } << qint64(2048);
        QTest::newRow("long spelling") << QStringList{ "-Xmx4096m", "-XX:MaxHeapSize=6g" } << qint64(6144);
        QTest::newRow("unreadable is skipped") << QStringList{ "-Xmx3072m", "-Xmxlots" } << qint64(3072);
    }
    void theLastHeapLimitCounts()
    {
        QFETCH(QStringList, args);
        QFETCH(qint64, mib);
        QCOMPARE(heapLimitMiB(args), mib);
    }

    void aHeapA32BitJavaCannotHaveIsLowered()
    {
        const QStringList args = heapFor32Bit({ "-Xms3500m", "-Dfoo=-Xmx9g", "-XX:MaxHeapSize=5g", "-Xmx8192m", "-XX:+UseG1GC" });
        QCOMPARE(args.size(), 5);
        const qint64 most = heapLimitMiB(args);
        QVERIFY(most >= 1024 && most <= 2048);
        // It never starts with more than it may grow to: the JVM refuses that as well.
        QCOMPARE(args.at(0), QStringLiteral("-Xms%1m").arg(most));
        QCOMPARE(args.at(1), QStringLiteral("-Dfoo=-Xmx9g"));
        QCOMPARE(args.at(2), QStringLiteral("-XX:MaxHeapSize=%1m").arg(most));
        QCOMPARE(args.at(3), QStringLiteral("-Xmx%1m").arg(most));
        QCOMPARE(args.at(4), QStringLiteral("-XX:+UseG1GC"));
        // What was set so that it starts stays as it is.
        const QStringList small32{ "-Xms512m", "-Xmx1400m" };
        QCOMPARE(heapFor32Bit(small32), small32);
        QCOMPARE(heapFor32Bit({ "-Dfoo=bar" }), QStringList({ "-Dfoo=bar" }));
    }

    void collectorKeysAreRecognised()
    {
        for (const char* key : { "UseG1GC", "G1HeapRegionSize", "G1NewSizePercent", "MaxGCPauseMillis", "ParallelRefProcEnabled",
                                 "ZGenerational", "UseShenandoahGC", "ShenandoahGCMode", "SurvivorRatio", "InitiatingHeapOccupancyPercent",
                                 "ConcGCThreads", "DisableExplicitGC" })
            QVERIFY2(isCollectorKey(QString::fromLatin1(key)), key);
        for (const char* key : { "Xmx", "Xms", "AlwaysPreTouch", "UseCompactObjectHeaders", "UseStringDeduplication",
                                 "PerfDisableSharedMem", "HeapDumpPath", "UnlockExperimentalVMOptions", "UseLargePages" })
            QVERIFY2(!isCollectorKey(QString::fromLatin1(key)), key);
    }
};

PORTAL_TEST_MAIN(JvmFlagsTest)
#include "RuntimeJvmFlags_test.moc"
