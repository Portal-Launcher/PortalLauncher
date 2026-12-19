// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "java/JavaCare.h"

// The launcher's own Java folder: what is found in it, which builds are replaced, where new ones come from and
// how they get their place.
class JavaCareTest : public QObject {
    Q_OBJECT

    static void write(const QString& path, const QByteArray& data)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(data);
    }

    static QString program()
    {
#ifdef Q_OS_WIN
        return QStringLiteral("bin/javaw.exe");
#else
        return QStringLiteral("bin/java");
#endif
    }

    static void makeJava(const QString& home, const QByteArray& version, const QByteArray& vendor = "Eclipse Adoptium")
    {
        write(home + QLatin1Char('/') + program(), version);
        write(home + QStringLiteral("/release"), "IMPLEMENTOR=\"" + vendor + "\"\nJAVA_VERSION=\"" + version + "\"\n");
    }

    static Java::MetadataPtr build(const QString& name, const JavaVersion& version, const QString& system, const QString& package)
    {
        auto one = std::make_shared<Java::Metadata>();
        one->m_name = name;
        one->version = version;
        one->runtimeOS = system;
        one->packageType = package;
        return one;
    }

   private slots:
    void releaseFileIsRead()
    {
        const auto release = JavaCare::parseRelease("IMPLEMENTOR=\"Azul Systems, Inc.\"\r\nJAVA_RUNTIME_VERSION=\"25.0.5+1\"\r\nJAVA_VERSION=\"25.0.5\"\r\n");
        QVERIFY(release.valid());
        QCOMPARE(release.version.major(), 25);
        QCOMPARE(release.version.security(), 5);
        QCOMPARE(release.vendor, QStringLiteral("Azul Systems, Inc."));
        QVERIFY(!JavaCare::parseRelease("nothing").valid());
        QVERIFY(!JavaCare::releaseIn(QString()).valid());
    }

    void heapBug_data()
    {
        QTest::addColumn<QString>("version");
        QTest::addColumn<QString>("vendor");
        QTest::addColumn<bool>("affected");
        QTest::newRow("first 25") << "25" << "Microsoft" << true;
        QTest::newRow("25.0.1") << "25.0.1" << "Microsoft" << true;
        QTest::newRow("25.0.2") << "25.0.2" << "Eclipse Adoptium" << true;
        QTest::newRow("fixed in OpenJDK") << "25.0.3" << "Eclipse Adoptium" << false;
        QTest::newRow("four parts") << "25.0.5.1" << "Azul Systems, Inc." << false;
        QTest::newRow("Oracle later") << "25.0.4" << "Oracle Corporation" << true;
        QTest::newRow("Oracle fixed") << "25.0.5" << "Oracle Corporation" << false;
        QTest::newRow("OpenJ9") << "25.0.1" << "IBM Corporation" << false;
        QTest::newRow("21") << "21.0.1" << "Microsoft" << false;
        QTest::newRow("8") << "1.8.0_51" << "Oracle Corporation" << false;
        QTest::newRow("26") << "26" << "Oracle Corporation" << false;
    }
    void heapBug()
    {
        QFETCH(QString, version);
        QFETCH(QString, vendor);
        QFETCH(bool, affected);
        QCOMPARE(JavaCare::hasHeapBug(JavaVersion(version), vendor), affected);
    }

    void otherCollectorsAreLeftAlone()
    {
        QVERIFY(!JavaCare::avoidsG1(QString()));
        QVERIFY(!JavaCare::avoidsG1("-Xmx4G -XX:+UseG1GC"));
        QVERIFY(!JavaCare::avoidsG1("-XX:+UseStringDeduplication"));
        QVERIFY(JavaCare::avoidsG1("-XX:+UseZGC"));
        QVERIFY(JavaCare::avoidsG1("-Xmx4G -XX:+UseShenandoahGC -Dx=y"));
        QVERIFY(JavaCare::avoidsG1("-XX:-UseG1GC"));
    }

    void onlyFoldersUnderTheRootAreManaged()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath("java");
        makeJava(root + "/java-runtime-epsilon", "25.0.1");
        QCOMPARE(JavaCare::managedFolder(root + "/java-runtime-epsilon/" + program(), root), root + "/java-runtime-epsilon");
        QCOMPARE(JavaCare::managedFolder(dir.filePath("other/bin/java"), root), QString());
        QCOMPARE(JavaCare::managedFolder(root + "/java", root), QString());
        QCOMPARE(JavaCare::managedFolder(QString(), root), QString());
        QCOMPARE(JavaCare::homeOf(root + "/x/bin/java"), root + "/x");
        QCOMPARE(JavaCare::homeOf("java"), QString());
    }

    void newestFittingIsFound()
    {
        QTemporaryDir dir;
        makeJava(dir.filePath("a"), "21.0.1");
        makeJava(dir.filePath("b"), "21.0.9");
        makeJava(dir.filePath("c"), "25.0.5");
        write(dir.filePath("half/release"), "JAVA_VERSION=\"21.0.10\"\n");
        QCOMPARE(JavaCare::findFitting(dir.path(), { 21 }), dir.filePath("b/" + program()));
        QCOMPARE(JavaCare::findFitting(dir.path(), { 24, 25, 21 }), dir.filePath("c/" + program()));
        QCOMPARE(JavaCare::findFitting(dir.path(), { 17 }), QString());
    }

    void thePublisherComesFirst()
    {
        const auto tries = JavaCare::attempts({ 21, 22 });
        QCOMPARE(tries.size(), 6);
        QCOMPARE(tries.at(0), (JavaCare::Attempt{ "net.minecraft.java", 21 }));
        QCOMPARE(tries.at(1), (JavaCare::Attempt{ "net.minecraft.java", 22 }));
        QCOMPARE(tries.at(2), (JavaCare::Attempt{ "net.adoptium.java", 21 }));
        QCOMPARE(tries.at(3), (JavaCare::Attempt{ "com.azul.java", 21 }));
        QCOMPARE(JavaCare::sourcesFor("Eclipse Adoptium").first(), QStringLiteral("net.adoptium.java"));
        QCOMPARE(JavaCare::sourcesFor("Azul Systems, Inc.").first(), QStringLiteral("com.azul.java"));
        QCOMPARE(JavaCare::sourcesFor("Microsoft").first(), QStringLiteral("net.minecraft.java"));
        QCOMPARE(JavaCare::sourcesFor("Azul Systems, Inc.").size(), 3);
    }

    void aJreOfTheNewestBuildIsTaken()
    {
        const QList<Java::MetadataPtr> all = { build("old", JavaVersion(25, 0, 1), "windows-x64", "jre"),
                                               build("jdk", JavaVersion(25, 0, 5), "windows-x64", "jdk"),
                                               build("jre", JavaVersion(25, 0, 5), "windows-x64", "jre"),
                                               build("mac", JavaVersion(25, 0, 6), "mac-os-x64", "jre") };
        QCOMPARE(JavaCare::newestFor(all, "windows-x64")->m_name, QStringLiteral("jre"));
        QVERIFY(!JavaCare::newestFor(all, "linux-x64"));
    }

    void aNewJavaTakesThePlaceOfTheOld()
    {
        QTemporaryDir dir;
        const QString place = dir.filePath("java/epsilon");
        makeJava(place, "25.0.1");
        write(place + "/only-in-the-old-one", "x");
        const QString staged = JavaCare::stagingFor(place);
        QVERIFY(staged.startsWith(dir.filePath("java/.unfinished/")));
        makeJava(staged, "25.0.5");

        QCOMPARE(JavaCare::putInPlace(staged, place), QString());
        QCOMPARE(JavaCare::releaseIn(place).version.security(), 5);
        QVERIFY(!QFileInfo::exists(place + "/only-in-the-old-one"));
        QVERIFY(QDir(dir.filePath("java/.unfinished")).isEmpty());
    }

    void nothingStagedLeavesTheOldOne()
    {
        QTemporaryDir dir;
        const QString place = dir.filePath("java/epsilon");
        makeJava(place, "25.0.1");
        QVERIFY(!JavaCare::putInPlace(JavaCare::stagingFor(place), place).isEmpty());
        QCOMPARE(JavaCare::releaseIn(place).version.security(), 1);
    }

#ifdef Q_OS_WIN
    void aJavaInUseStaysWhereItIs()
    {
        QTemporaryDir dir;
        const QString place = dir.filePath("java/epsilon");
        makeJava(place, "25.0.1");
        makeJava(JavaCare::stagingFor(place), "25.0.5");
        QFile running(place + QLatin1Char('/') + program());
        QVERIFY(running.open(QIODevice::ReadOnly));
        QVERIFY(!JavaCare::putInPlace(JavaCare::stagingFor(place), place).isEmpty());
        running.close();
        QCOMPARE(JavaCare::releaseIn(place).version.security(), 1);
    }
#endif

    void whatWasSetAsideIsTidied()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath("java");
        makeJava(root + "/kept", "25.0.5");
        makeJava(root + "/.unfinished/old-123-kept", "25.0.1");
        // Set aside, and its successor never came: this is the only copy.
        makeJava(root + "/.unfinished/old-123-java-runtime-delta", "21.0.1");
        makeJava(root + "/.unfinished/half", "21.0.9");
        JavaCare::tidyStaging(root);
        QCOMPARE(JavaCare::releaseIn(root + "/kept").version.security(), 5);
        QCOMPARE(JavaCare::releaseIn(root + "/java-runtime-delta").version.major(), 21);
        QCOMPARE(QDir(root + "/.unfinished").entryList(QDir::Dirs | QDir::NoDotAndDotDot), QStringList("half"));
    }
};

QTEST_GUILESS_MAIN(JavaCareTest)
#include "JavaCare_test.moc"
