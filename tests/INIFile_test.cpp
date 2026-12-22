#include <QTest>

#include <settings/INIFile.h>
#include <QDir>
#include <QFileSystemWatcher>
#include <QHash>
#include <QList>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QVariant>
#include "BuildConfig.h"
#include "FileSystem.h"

namespace QVariantUtils {

template <typename T>
inline QList<T> toList(QVariant src)
{
    QVariantList variantList = src.toList();

    QList<T> list_t;
    list_t.reserve(variantList.size());
    for (const QVariant& v : variantList) {
        list_t.append(v.value<T>());
    }
    return list_t;
}

template <typename T>
inline QVariant fromList(QList<T> val)
{
    QVariantList variantList;
    variantList.reserve(val.size());
    for (const T& v : val) {
        variantList.append(v);
    }

    return variantList;
}

}  // namespace QVariantUtils

class IniFileTest : public QObject {
    Q_OBJECT
   private slots:
    void initTestCase() {}
    void cleanupTestCase() {}

    void test_Escape_data()
    {
        QTest::addColumn<QString>("through");

        QTest::newRow("unix path") << "/abc/def/ghi/jkl";
        QTest::newRow("windows path") << "C:\\Program files\\terrible\\name\\of something\\";
        QTest::newRow("Plain text") << "Lorem ipsum dolor sit amet.";
        QTest::newRow("Escape sequences") << "Lorem\n\t\n\\n\\tAAZ\nipsum dolor\n\nsit amet.";
        QTest::newRow("Escape sequences 2") << "\"\n\n\"";
        QTest::newRow("Hashtags") << "some data#something";
    }

#ifndef Q_OS_WIN
    // Portal's own settings hold sign-ins: nobody else on the computer reads them, not even one that was open before.
    void test_PortalsOwnSettingsAreForThisUserAlone()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(BuildConfig.LAUNCHER_CONFIGFILE);
        INIFile f;
        f.set("a", "b");
        QVERIFY(f.saveFile(path));
        const auto others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther;
        QVERIFY(!(QFileInfo(path).permissions() & others));
        QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther));
        QVERIFY(f.saveFile(path));
        QVERIFY(!(QFileInfo(path).permissions() & others));
    }
#endif

    void test_SaveLoad()
    {
        QString a = "a";
        QString b = "a\nb\t\n\\\\\\C:\\Program files\\terrible\\name\\of something\\#thisIsNotAComment";
        QString filename = "test_SaveLoad.ini";

        // save
        INIFile f;
        f.set("a", a);
        f.set("b", b);
        f.saveFile(filename);

        // load
        INIFile f2;
        f2.loadFile(filename);
        QCOMPARE(f2.get("a", "NOT SET").toString(), a);
        QCOMPARE(f2.get("b", "NOT SET").toString(), b);
    }

    // The temp folder cannot be used: here it would be inside a file, which no system allows.
    void savesWithoutATempFolder()
    {
        QTemporaryDir dir;
        QFile block(dir.filePath("block"));
        QVERIFY(block.open(QIODevice::WriteOnly));
        block.close();
        QHash<const char*, QByteArray> before;
        for (const char* name : { "TMP", "TEMP", "TMPDIR" }) {
            before.insert(name, qgetenv(name));
            qputenv(name, QFile::encodeName(QDir::toNativeSeparators(dir.filePath("block/inside"))));
        }
        const auto usual = qScopeGuard([] { INIFile::workIn({}); });
        INIFile::workIn(dir.path());
        INIFile f;
        f.set("a", "kept");
        const bool saved = f.saveFile(dir.filePath("settings.cfg"));
        for (auto it = before.cbegin(); it != before.cend(); ++it) {
            if (it.value().isEmpty())
                qunsetenv(it.key());
            else
                qputenv(it.key(), it.value());
        }
        QVERIFY(saved);
        INIFile f2;
        QVERIFY(f2.loadFile(dir.filePath("settings.cfg")));
        QCOMPARE(f2.get("a", "NOT SET").toString(), QStringLiteral("kept"));
        // Nothing is left of putting it together.
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList({ "block", "settings.cfg" }));
    }

    // It holds passwords for a moment, so it is made in the data folder, and what a killed Portal left of it goes.
    void whatWasLeftHalfWrittenGoes()
    {
        QTemporaryDir dir;
        const auto left = [&dir](const QString& name, int secondsAgo) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("ProxyPass=secret\n");
            // or writing it at the close dates it anew
            QVERIFY(file.flush());
            QVERIFY(file.setFileTime(QDateTime::currentDateTime().addSecs(-secondsAgo), QFileDevice::FileModificationTime));
        };
        const QString id(32, QLatin1Char('a'));
        const QString young(32, QLatin1Char('b'));
        left("settings." + id + ".part", 3600);
        left("settings." + young + ".part", 0);  // another Portal's, at this moment
        left("other." + id + ".part", 3600);
        left("settings.AbCdEf.part", 3600);
        left("settings." + id + ".part.lock", 3600);
        left("settings." + id + ".part.XyZabc", 3600);
        left("settings.mine.part", 3600);
        const auto usual = qScopeGuard([] { INIFile::workIn({}); });
        INIFile::workIn(dir.path());
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files),
                 QStringList({ "other." + id + ".part", "settings." + young + ".part", "settings.mine.part" }));
    }

    // An instance that is being copied or packed must not meet a file that is gone a moment later.
    void nothingIsMadeBesideTheFile()
    {
        QTemporaryDir work;
        QTemporaryDir instance;
        const auto usual = qScopeGuard([] { INIFile::workIn({}); });
        INIFile::workIn(work.path());
        QFileSystemWatcher watcher({ work.path() });
        QSignalSpy used(&watcher, &QFileSystemWatcher::directoryChanged);
        INIFile f;
        f.set("a", "kept");
        QVERIFY(f.saveFile(instance.filePath("instance.cfg")));
        QTRY_VERIFY(!used.isEmpty());
        QVERIFY(QDir(work.path()).isEmpty());
        QCOMPARE(QDir(instance.path()).entryList(QDir::Files | QDir::Hidden), QStringList({ "instance.cfg" }));
    }

    void test_SaveLoadLists()
    {
        QString slist_strings = "(\"a\",\"b\",\"c\")";
        QStringList list_strings = { "a", "b", "c" };

        QString slist_numbers = "(1,2,3,10)";
        QList<int> list_numbers = { 1, 2, 3, 10 };

        QString filename = "test_SaveLoadLists.ini";

        INIFile f;
        f.set("list_strings", list_strings);
        f.set("list_numbers", QVariantUtils::fromList(list_numbers));
        f.saveFile(filename);

        // load
        INIFile f2;
        f2.loadFile(filename);

        QStringList out_list_strings = f2.get("list_strings", QStringList()).toStringList();
        qDebug() << "OutStringList" << out_list_strings;

        QList<int> out_list_numbers = QVariantUtils::toList<int>(f2.get("list_numbers", QVariantUtils::fromList(QList<int>())));
        qDebug() << "OutNumbersList" << out_list_numbers;

        QCOMPARE(out_list_strings, list_strings);
        QCOMPARE(out_list_numbers, list_numbers);
    }

    void test_SaveAlreadyExistingFile()
    {
        QString fileContent = R"(InstanceType=OneSix
iconKey=vanillia_icon
name=Minecraft Vanillia
OverrideCommands=true
PreLaunchCommand="$INST_JAVA" -jar packwiz-installer-bootstrap.jar link
Wrapperommand=)";
        fileContent += "\"";
        fileContent += +R"(\"$INST_JAVA\" -jar packwiz-installer-bootstrap.jar link =)";
        fileContent += "\"\n";
#if defined(Q_OS_WIN)
        QString fileName = "test_SaveAlreadyExistingFile.ini";
        QFile file(fileName);
        QCOMPARE(file.open(QFile::WriteOnly | QFile::Text), true);
#else
        QTemporaryFile file;
        QCOMPARE(file.open(), true);
        QCOMPARE(file.fileName().isEmpty(), false);
        QString fileName = file.fileName();
#endif
        QTextStream stream(&file);
        stream << fileContent;
        file.close();

        // load
        INIFile f1;
        f1.loadFile(fileName);
        QCOMPARE(f1.get("PreLaunchCommand", "NOT SET").toString(), "\"$INST_JAVA\" -jar packwiz-installer-bootstrap.jar link");
        QCOMPARE(f1.get("Wrapperommand", "NOT SET").toString(), "\"$INST_JAVA\" -jar packwiz-installer-bootstrap.jar link =");
        f1.saveFile(fileName);
        INIFile f2;
        f2.loadFile(fileName);
        QCOMPARE(f2.get("PreLaunchCommand", "NOT SET").toString(), "\"$INST_JAVA\" -jar packwiz-installer-bootstrap.jar link");
        QCOMPARE(f2.get("Wrapperommand", "NOT SET").toString(), "\"$INST_JAVA\" -jar packwiz-installer-bootstrap.jar link =");
        QCOMPARE(f2.get("ConfigVersion", "NOT SET").toString(), "1.3");
#if defined(Q_OS_WIN)
        FS::deletePath(fileName);
#endif
    }

    void test_SaveAlreadyExistingFileWithSpecialChars()
    {
#if defined(Q_OS_WIN)
        QString fileName = "test_SaveAlreadyExistingFileWithSpecialChars.ini";
#else
        QTemporaryFile file;
        QCOMPARE(file.open(), true);
        QCOMPARE(file.fileName().isEmpty(), false);
        QString fileName = file.fileName();
        file.close();
#endif
        QSettings settings{ fileName, QSettings::Format::IniFormat };
        settings.setFallbacksEnabled(false);

        settings.setValue("simple", "value1");
        settings.setValue("withQuotes", R"("value2" with quotes)");
        settings.setValue("withSpecialCharacters", "env mesa=true");
        settings.setValue("withSpecialCharacters2", "1,2,3,4");
        settings.setValue("withSpecialCharacters2", "1;2;3;4");
        settings.setValue("withAll", "val=\"$INST_JAVA\" -jar; ls ");

        settings.sync();

        QCOMPARE(settings.status(), QSettings::Status::NoError);

        // load
        INIFile f1;
        f1.loadFile(fileName);
        for (auto key : settings.allKeys())
            QCOMPARE(f1.get(key, "NOT SET").toString(), settings.value(key).toString());
        f1.saveFile(fileName);
        INIFile f2;
        f2.loadFile(fileName);
        for (auto key : settings.allKeys())
            QCOMPARE(f2.get(key, "NOT SET").toString(), settings.value(key).toString());
        QCOMPARE(f2.get("ConfigVersion", "NOT SET").toString(), "1.3");
#if defined(Q_OS_WIN)
        FS::deletePath(fileName);
#endif
    }

    void test_SaveAlreadyExistingFileWithSpecialCharsV1()
    {
        QString fileContent = R"(InstanceType=OneSix
ConfigVersion=1.1
iconKey=vanillia_icon
name=Minecraft Vanillia
OverrideCommands=true
PreLaunchCommand=)";
        fileContent += "\"\\\"env mesa=true\\\"\"\n";

#if defined(Q_OS_WIN)
        QString fileName = "test_SaveAlreadyExistingFileWithSpecialCharsV1.ini";
        QFile file(fileName);
        QCOMPARE(file.open(QFile::WriteOnly | QFile::Text), true);
#else
        QTemporaryFile file;
        QCOMPARE(file.open(), true);
        QCOMPARE(file.fileName().isEmpty(), false);
        QString fileName = file.fileName();
#endif
        QTextStream stream(&file);
        stream << fileContent;
        file.close();

        // load
        INIFile f1;
        f1.loadFile(fileName);
        QCOMPARE(f1.get("PreLaunchCommand", "NOT SET").toString(), "env mesa=true");
        QCOMPARE(f1.get("ConfigVersion", "NOT SET").toString(), "1.3");
#if defined(Q_OS_WIN)
        FS::deletePath(fileName);
#endif
    }
};

QTEST_GUILESS_MAIN(IniFileTest)

#include "INIFile_test.moc"
