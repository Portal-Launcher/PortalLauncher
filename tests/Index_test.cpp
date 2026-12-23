#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

#include <utility>

#include <meta/Index.h>
#include <meta/JsonFormat.h>
#include <meta/Version.h>
#include <meta/VersionList.h>
#include <net/Mode.h>

class IndexTest : public QObject {
    Q_OBJECT
   private slots:
    void test_hasUid_and_getList()
    {
        Meta::Index windex({ std::make_shared<Meta::VersionList>("list1"), std::make_shared<Meta::VersionList>("list2"),
                             std::make_shared<Meta::VersionList>("list3") });
        QVERIFY(windex.hasUid("list1"));
        QVERIFY(!windex.hasUid("asdf"));
        QVERIFY(windex.get("list2") != nullptr);
        QCOMPARE(windex.get("list2")->uid(), QString("list2"));
        QVERIFY(windex.get("adsf") != nullptr);
    }

    void test_merge()
    {
        Meta::Index windex({ std::make_shared<Meta::VersionList>("list1"), std::make_shared<Meta::VersionList>("list2"),
                             std::make_shared<Meta::VersionList>("list3") });
        QCOMPARE(windex.lists().size(), 3);
        windex.merge(std::shared_ptr<Meta::Index>(
            new Meta::Index({ std::make_shared<Meta::VersionList>("list1"), std::make_shared<Meta::VersionList>("list2"),
                              std::make_shared<Meta::VersionList>("list3") })));
        QCOMPARE(windex.lists().size(), 3);
        windex.merge(std::shared_ptr<Meta::Index>(
            new Meta::Index({ std::make_shared<Meta::VersionList>("list4"), std::make_shared<Meta::VersionList>("list2"),
                              std::make_shared<Meta::VersionList>("list5") })));
        QCOMPARE(windex.lists().size(), 5);
        windex.merge(std::shared_ptr<Meta::Index>(new Meta::Index({ std::make_shared<Meta::VersionList>("list6") })));
        QCOMPARE(windex.lists().size(), 6);
    }

    void namesArePlain_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("plain");
        for (const char* name : { "net.minecraft", "org.multimc.jarmod.0a1b", "1.14 Pre-Release 1", "0.15.4+mixin.0.8.7", "1.20.1-47.2.0",
                                  "26w14a_or-later", "b1.7.3", "1..2", "" })
            QTest::newRow(qPrintable(QStringLiteral("plain '%1'").arg(QLatin1String(name)))) << QString(name) << true;
        for (const char* name : { "..", ".", ".. ", "../../accounts", "a/b", "a\\b", "//host/share", "https:a", "C:", "1.2\n3" })
            QTest::newRow(qPrintable(QStringLiteral("not '%1'").arg(QLatin1String(name)))) << QString(name) << false;
    }
    void namesArePlain()
    {
        QFETCH(QString, name);
        QFETCH(bool, plain);
        QCOMPARE(Meta::isPlainName(name), plain);


        for (const char* key : { "uid", "equals", "suggests" }) {
            QJsonObject one{ { "uid", "a" }, { "equals", "1" }, { "suggests", "2" } };
            one.insert(key, name);
            Meta::RequireSet set;
            const QJsonObject component{ { "requires", QJsonArray{ one } } };
            QCOMPARE(Meta::parseRequires(component, &set).has_value(), plain);
        }
    }

    void onlyFilesOfTheIndexAreRead()
    {
        QTemporaryDir dir;
        const auto back = qScopeGuard([was = QDir::currentPath()] { QDir::setCurrent(was); });
        QVERIFY(QDir::setCurrent(dir.path()));
        QVERIFY(QDir().mkpath("meta/a"));
        QFile file("beside.json");
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not a version");
        file.close();

        Meta::Index windex;
        for (const auto& [uid, version] : { std::pair{ "..", "beside" }, std::pair{ "a", "../../beside" }, std::pair{ "", "beside" } }) {
            const Meta::Version::Ptr one = windex.get(uid, version);
            const Task::Ptr task = one->loadTask(Net::Mode::Offline);
            task->startAndWait();
            QVERIFY(task->isFinished());
            QVERIFY(!task->wasSuccessful());
            QVERIFY(file.exists());
        }
    }
};

QTEST_GUILESS_MAIN(IndexTest)

#include "Index_test.moc"
