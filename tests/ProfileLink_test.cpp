// SPDX-License-Identifier: GPL-3.0-only
#include <QFile>
#include <QJSEngine>
#include <QTest>

// The address of a profile that Portal gives to others (people/PeopleLinks.js). It is put together the way the website
// reads it: the number says who it is, and without one it is the Minecraft id, never the name.
class ProfileLinkTest : public QObject {
    Q_OBJECT

    QJSEngine m_engine;

    QString address(const QString& name, const QJSValue& number)
    {
        QJSValue said = m_engine.globalObject().property(QStringLiteral("profileAddress"));
        return said.call({ QStringLiteral("0a096e2acdd74737aaeefde876360886"), name, number }).toString();
    }

   private slots:
    void initTestCase()
    {
        QFile file(QFINDTESTDATA("../launcher/qml/Portal/people/PeopleLinks.js"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QString script = QString::fromUtf8(file.readAll());
        // for the QML engine alone
        script.remove(QStringLiteral(".pragma library"));
        const QJSValue ran = m_engine.evaluate(script);
        QVERIFY2(!ran.isError(), qPrintable(ran.toString()));
    }

    void a_number_and_a_name()
    {
        QCOMPARE(address(QStringLiteral("ZambieD"), 0), QStringLiteral("https://portallauncher.com/0/ZambieD"));
        QCOMPARE(address(QStringLiteral("Robin_2"), 18), QStringLiteral("https://portallauncher.com/18/Robin_2"));
        // as an answer of the service has it
        QCOMPARE(address(QStringLiteral("Robin_2"), 18.0), QStringLiteral("https://portallauncher.com/18/Robin_2"));
        QCOMPARE(address(QString(), 18), QStringLiteral("https://portallauncher.com/18"));
        QCOMPARE(address(QStringLiteral("a/b?c#d"), 18), QStringLiteral("https://portallauncher.com/18/a%2Fb%3Fc%23d"));
    }

    void no_number()
    {
        const QString byId = QStringLiteral("https://portallauncher.com/player/0a096e2acdd74737aaeefde876360886");
        // an older service, a closed profile, a player who is not on Portal
        QCOMPARE(address(QStringLiteral("Robin"), QJSValue(QJSValue::UndefinedValue)), byId);
        QCOMPARE(address(QStringLiteral("Robin"), QJSValue(QJSValue::NullValue)), byId);
        QCOMPARE(address(QStringLiteral("Robin"), -1), byId);
        QCOMPARE(address(QStringLiteral("Robin"), QStringLiteral("18")), byId);
        QCOMPARE(address(QStringLiteral("Robin"), 1.5), byId);
    }
};

QTEST_GUILESS_MAIN(ProfileLinkTest)

#include "ProfileLink_test.moc"
