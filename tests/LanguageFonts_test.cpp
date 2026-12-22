// SPDX-License-Identifier: GPL-3.0-only
#include <QFontDatabase>
#include <QGlyphRun>
#include <QRawFont>
#include <QSet>
#include <QTest>
#include <QTextLayout>

#include "translations/TranslationsModel.h"

// Chinese, Japanese and Korean come out of one font each, the one made for that language, whatever the PC's own is.
class LanguageFontsTest : public QObject {
    Q_OBJECT

    static QSet<QString> familiesIn(const QString& text)
    {
        QTextLayout layout(text, QFont(QStringLiteral("Arial"), 14));
        layout.beginLayout();
        layout.createLine().setLineWidth(10000);
        layout.endLayout();
        QSet<QString> families;
        for (const QGlyphRun& run : layout.glyphRuns())
            families.insert(run.rawFont().familyName());
        return families;
    }

   private slots:
    void cleanup() { TranslationsModel::useFontsOf("en_US"); }

    void oneFontForAWord_data()
    {
        QTest::addColumn<QString>("code");
        QTest::addColumn<QString>("text");
        QTest::newRow("Chinese") << "zh_CN" << QStringLiteral("继续游戏库启动还没玩过设置电脑");
        QTest::newRow("Japanese") << "ja" << QStringLiteral("続きをプレイ設定起動構成");
        QTest::newRow("Korean") << "ko" << QStringLiteral("이어서플레이라이브러리설정");
    }
    void oneFontForAWord()
    {
        QFETCH(QString, code);
        QFETCH(QString, text);
        TranslationsModel::useFontsOf(code);
        const QStringList mine = QFontDatabase::applicationFallbackFontFamilies(QChar::Script_Han);
        if (mine.isEmpty())
            QSKIP("This system has none of the fonts for it");
        const QSet<QString> used = familiesIn(text);
        QVERIFY2(used.size() == 1, qPrintable(QStringList(used.values()).join(", ")));
    }

    void theOthersKeepTheSystemsChoice()
    {
        TranslationsModel::useFontsOf("ja");
        TranslationsModel::useFontsOf("de");
        QVERIFY(QFontDatabase::applicationFallbackFontFamilies(QChar::Script_Han).isEmpty());
        QVERIFY(TranslationsModel::fontsOf("ru").isEmpty());
        QVERIFY(TranslationsModel::fontsOf("zh_CN").first() != TranslationsModel::fontsOf("zh_TW").first());
    }
};

QTEST_MAIN(LanguageFontsTest)

#include "LanguageFonts_test.moc"
