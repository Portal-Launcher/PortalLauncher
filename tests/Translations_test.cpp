// SPDX-License-Identifier: GPL-3.0-only
// Portal's built-in languages: that each one is in the launcher, says its plurals right, and is the one a PC gets.
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QTranslator>
#include <atomic>
#include <thread>
#include <vector>

#include "translations/TranslationsModel.h"
#include "translations/WaitingTranslator.h"

namespace {

QJsonArray registryLanguages()
{
    QFile file(QStringLiteral(":/i18n/languages.json"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("languages")).toArray();
}

QStringList bundled()
{
    QStringList codes;
    for (const QJsonValue& v : registryLanguages())
        if (v.toObject().value(QStringLiteral("launcher")).toString() == QLatin1String("bundled"))
            codes.append(v.toObject().value(QStringLiteral("code")).toString());
    return codes;
}

}  // namespace

class TranslationsTest : public QObject {
    Q_OBJECT

   private slots:
    // On a Linux without a font for them these are never picked by themselves, so each has to be known as one.
    void charactersThatNeedAFont()
    {
        QCOMPARE(TranslationsModel::charactersOf("zh_CN"), QFontDatabase::SimplifiedChinese);
        QCOMPARE(TranslationsModel::charactersOf("zh_TW"), QFontDatabase::TraditionalChinese);
        QCOMPARE(TranslationsModel::charactersOf("ja"), QFontDatabase::Japanese);
        QCOMPARE(TranslationsModel::charactersOf("ko_KR"), QFontDatabase::Korean);
        for (const char* code : { "en_US", "de", "es", "fr", "pt_BR", "ru", "ms", "fil" }) {
            QCOMPARE(TranslationsModel::charactersOf(code), QFontDatabase::Any);
            QVERIFY(TranslationsModel::canShow(code));
        }
    }

    // The words are built into Launcher_logic, a static library, so the test names them as main.cpp does
    void initTestCase() { Q_INIT_RESOURCE(portal_i18n); }

    void everyBundledLanguageIsBuiltIn()
    {
        const QStringList codes = bundled();
        QVERIFY2(codes.size() >= 2, "i18n/languages.json is built in and names Portal's own languages");
        for (const QString& code : codes) {
            QTranslator t;
            QVERIFY2(t.load(QStringLiteral(":/i18n/launcher/%1.qm").arg(code)), qPrintable(code));
            QVERIFY2(!t.isEmpty(), qPrintable(code));
        }
        QFile status(QStringLiteral(":/i18n/status.json"));
        QVERIFY(status.open(QIODevice::ReadOnly));
        const QJsonObject languages = QJsonDocument::fromJson(status.readAll()).object().value(QStringLiteral("languages")).toObject();
        for (const QString& code : codes) {
            if (code == QLatin1String("en_US"))
                continue;
            const QJsonObject c = languages.value(code).toObject();
            QVERIFY2(c.value(QStringLiteral("total")).toInt() > 0, qPrintable(code));
            QCOMPARE(c.value(QStringLiteral("translated")).toInt(), c.value(QStringLiteral("total")).toInt());
        }
    }

    // Pages are made and words are looked up on more than one thread. A word asked for while another thread is asking must
    // not come out in English.
    void aWordIsFoundWhileOthersAreLookingToo()
    {
        const auto misses = [](const QTranslator& german) {
            std::atomic<int> missed = 0;
            std::atomic<bool> go = false;
            std::vector<std::thread> threads;
            for (int i = 0; i < 4; i++)
                threads.emplace_back([&] {
                    while (!go)
                        std::this_thread::yield();
                    for (int n = 0; n < 50000; n++)
                        if (german.translate("Sidebar", "Library") != QLatin1String("Bibliothek"))
                            missed++;
                });
            go = true;
            for (std::thread& thread : threads)
                thread.join();
            return missed.load();
        };
        const QString file = QStringLiteral(":/i18n/launcher/de.qm");
        QTranslator plain;
        QVERIFY(plain.load(file));
        qInfo() << "Qt's own translator missed" << misses(plain) << "of 200000";
        WaitingTranslator waiting;
        QVERIFY(waiting.load(file));
        QCOMPARE(misses(waiting), 0);
    }

    void englishSaysItsOwnPlurals()
    {
        QTranslator en;
        QVERIFY(en.load(QStringLiteral(":/i18n/launcher/en_US.qm")));
        QCoreApplication::installTranslator(&en);
        QCOMPARE(QCoreApplication::translate("LibraryPage", "%Ln instances", "", 1), QStringLiteral("1 instance"));
        QCOMPARE(QCoreApplication::translate("LibraryPage", "%Ln instances", "", 2), QStringLiteral("2 instances"));
        QCoreApplication::removeTranslator(&en);
    }

    void russianHasThreeForms()
    {
        QTranslator en, ru;
        QVERIFY(en.load(QStringLiteral(":/i18n/launcher/en_US.qm")));
        QVERIFY(ru.load(QStringLiteral(":/i18n/launcher/ru.qm")));
        QCoreApplication::installTranslator(&en);
        QCoreApplication::installTranslator(&ru);
        const QString one = QCoreApplication::translate("LibraryPage", "%Ln instances", "", 1);
        const QString few = QCoreApplication::translate("LibraryPage", "%Ln instances", "", 3);
        const QString many = QCoreApplication::translate("LibraryPage", "%Ln instances", "", 5);
        QVERIFY(one != few && few != many && one != many);
        QCOMPARE(QCoreApplication::translate("LibraryPage", "%Ln instances", "", 21), QString(one).replace(QStringLiteral("1"), QStringLiteral("21")));
        QCoreApplication::removeTranslator(&ru);
        QCoreApplication::removeTranslator(&en);
    }

    // Only a finished language can be picked, so each one marked as built in has to be there in full.
    void everyOfferedLanguageIsFinished()
    {
        QFile file(QStringLiteral(":/i18n/status.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject counts = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("languages")).toObject();
        for (const QString& code : bundled()) {
            if (code == QLatin1String("en_US"))
                continue;
            const QJsonObject one = counts.value(code).toObject();
            QVERIFY2(one.value(QStringLiteral("total")).toInt() > 0, qPrintable(code));
            QVERIFY2(one.value(QStringLiteral("percent")).toDouble() >= 99.9, qPrintable(code));
        }
    }

    void pcLanguagePicksTheRightOne_data()
    {
        QTest::addColumn<QStringList>("wanted");
        QTest::addColumn<QString>("expected");
        QTest::newRow("exact") << QStringList{ "de_DE" } << "de";
        QTest::newRow("region of a language Portal has") << QStringList{ "es_MX" } << "es";
        QTest::newRow("Portugal reads Brazilian Portuguese") << QStringList{ "pt_PT" } << "pt_BR";
        QTest::newRow("simplified Chinese") << QStringList{ "zh_Hans_CN", "zh_CN" } << "zh_CN";
        QTest::newRow("Singapore") << QStringList{ "zh_SG" } << "zh_CN";
        QTest::newRow("Singapore, as Windows says it") << QStringList{ "zh_Hans_SG" } << "zh_CN";
        QTest::newRow("Chinese in Malaysia") << QStringList{ "zh_Hans_MY" } << "zh_CN";
        QTest::newRow("Argentina") << QStringList{ "es_AR" } << "es";
        QTest::newRow("Malaysia") << QStringList{ "ms_MY" } << "ms";
        QTest::newRow("Malay in Singapore") << QStringList{ "ms_SG" } << "ms";
        QTest::newRow("the Philippines") << QStringList{ "fil_PH" } << "fil";
        QTest::newRow("Filipino by its older name") << QStringList{ "tl_PH" } << "fil";
        QTest::newRow("English in the Philippines") << QStringList{ "en_PH", "fil_PH" } << "en_US";
        QTest::newRow("traditional Chinese is not simplified") << QStringList{ "zh_TW", "en_US" } << "en_US";
        QTest::newRow("British English") << QStringList{ "en_GB" } << "en_US";
        QTest::newRow("first wish that fits") << QStringList{ "it_IT", "fr_FR", "en_US" } << "fr";
        QTest::newRow("English before a later wish") << QStringList{ "en_US", "de_DE" } << "en_US";
        QTest::newRow("nothing fits") << QStringList{ "it_IT" } << "";
        QTest::newRow("C locale") << QStringList{ "C" } << "";
    }

    void pcLanguagePicksTheRightOne()
    {
        QFETCH(QStringList, wanted);
        QFETCH(QString, expected);
        QMultiHash<QString, QString> also;
        for (const QJsonValue& v : registryLanguages())
            for (const QJsonValue& alias : v.toObject().value(QStringLiteral("also")).toArray())
                also.insert(alias.toString(), v.toObject().value(QStringLiteral("code")).toString());
        QCOMPARE(TranslationsModel::bestMatch(wanted, bundled(), also), expected);
    }
};

QTEST_GUILESS_MAIN(TranslationsTest)

#include "Translations_test.moc"
