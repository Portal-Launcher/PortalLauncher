// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include "ui/shell/CrashJava.h"

using Portal::CrashJava;

class CrashJavaTest : public QObject {
    Q_OBJECT

    static void touch(const QString& path)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
    }

   private slots:
    void folderNamesStayInside_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("folder");
        QTest::newRow("mojang") << "java-runtime-delta" << "java-runtime-delta";
        QTest::newRow("temurin") << "jdk-21.0.8+9-jre" << "jdk-21.0.8+9-jre";
        QTest::newRow("spaces around") << "  zulu21.44.17-ca-jre21.0.8-win_x64 " << "zulu21.44.17-ca-jre21.0.8-win_x64";
        // Anything that would unpack outside the Java folder, or into the folder itself.
        QTest::newRow("empty") << "" << "";
        QTest::newRow("blank") << "   " << "";
        QTest::newRow("dot") << "." << "";
        QTest::newRow("up") << ".." << "";
        QTest::newRow("up and over") << "../instances" << "";
        QTest::newRow("backslash") << "..\\..\\Windows" << "";
        QTest::newRow("drive") << "C:" << "";
        QTest::newRow("nested") << "java/inner" << "";
        QTest::newRow("hidden") << ".cache" << "";
        QTest::newRow("from the root") << "/usr/lib/jvm/java" << "";
        QTest::newRow("another PC") << "//server/share" << "";
        QTest::newRow("another PC, backslashes") << "\\\\server\\share" << "";
    }
    void folderNamesStayInside()
    {
        QFETCH(QString, name);
        QFETCH(QString, folder);
        QCOMPARE(CrashJava::safeFolder(name), folder);
    }

    void theLaunchersOwnSourceComesFirst()
    {
        const QStringList sources = CrashJava::sources();
        QCOMPARE(sources, QStringList({ QStringLiteral("net.minecraft.java"), QStringLiteral("net.adoptium.java"), QStringLiteral("com.azul.java") }));
    }

    void aFolderCutOffHalfWayIsALeftover()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString done = root.filePath(QStringLiteral("jdk-21.0.8+9-jre"));
        const QString half = root.filePath(QStringLiteral("java-runtime-delta"));
        const QString missing = root.filePath(QStringLiteral("not-there"));
#ifdef Q_OS_WIN
        touch(done + QStringLiteral("/bin/javaw.exe"));
#else
        touch(done + QStringLiteral("/bin/java"));
#endif
        touch(done + QStringLiteral("/release"));
        // Unpacking stopped before it reached bin.
        touch(half + QStringLiteral("/lib/modules"));

        QVERIFY(!CrashJava::programIn(done).isEmpty());
        QVERIFY(!CrashJava::leftover(done));
        QVERIFY(CrashJava::programIn(half).isEmpty());
        QVERIFY(CrashJava::leftover(half));
        // Nothing there is nothing to tidy.
        QVERIFY(!CrashJava::leftover(missing));
        QVERIFY(CrashJava::programIn(missing).isEmpty());
    }

#ifdef Q_OS_WIN
    void theWindowlessProgramIsPreferred()
    {
        QTemporaryDir root;
        const QString folder = root.filePath(QStringLiteral("jre"));
        touch(folder + QStringLiteral("/bin/java.exe"));
        QVERIFY(CrashJava::programIn(folder).endsWith(QStringLiteral("/bin/java.exe")));
        touch(folder + QStringLiteral("/bin/javaw.exe"));
        QVERIFY(CrashJava::programIn(folder).endsWith(QStringLiteral("/bin/javaw.exe")));
    }
#endif

    void undoPutsBackExactlyWhatWasThere_data()
    {
        QTest::addColumn<bool>("automatic");
        QTest::addColumn<bool>("overridden");
        QTest::addColumn<QString>("path");
        QTest::newRow("launcher picks") << true << false << QString();
        QTest::newRow("picked by hand") << false << true << QStringLiteral("C:/Program Files/Eclipse Adoptium/jdk-17.0.12+7/bin/javaw.exe");
        QTest::newRow("a bar in the path") << false << true << QStringLiteral("D:/odd|folder/java|17/bin/javaw.exe");
        QTest::newRow("automatic with a stale path") << true << true << QStringLiteral("C:/gone/bin/javaw.exe");
    }
    void undoPutsBackExactlyWhatWasThere()
    {
        QFETCH(bool, automatic);
        QFETCH(bool, overridden);
        QFETCH(QString, path);
        const CrashJava::Saved saved = CrashJava::readToken(CrashJava::tokenOf(automatic, overridden, path));
        QVERIFY(saved.valid);
        QCOMPARE(saved.automatic, automatic);
        QCOMPARE(saved.overridden, overridden);
        QCOMPARE(saved.path, path);
    }

    void aBrokenTokenIsNotTakenForSettings()
    {
        QVERIFY(!CrashJava::readToken(QString()).valid);
        QVERIFY(!CrashJava::readToken(QStringLiteral("1|0")).valid);
    }
};

QTEST_GUILESS_MAIN(CrashJavaTest)

#include "CrashJava_test.moc"
