// SPDX-License-Identifier: GPL-3.0-only
#include "SyncTestSupport.h"

using Sync::OptionsDocument;
using Syntax = Sync::OptionsDocument::Syntax;

class OptionsDocumentTest : public QObject {
    Q_OBJECT

   private slots:
    void fixturesAreThere()
    {
        // a missing fixture would make the round trip below pass on empty files
        const QStringList names = { "options-1.8.9.txt",       "options-1.12.2.txt",        "options-1.20.1.txt",
                                    "options-1.21.1.txt",      "options-1.21.1-modded.txt", "options-26.1.2.txt",
                                    "options-26.2.txt",        "optionsof-1.12.2.txt",      "optionsshaders.txt",
                                    "iris.properties",         "iris-older.properties",     "sodium-options-0.5.json",
                                    "sodium-options-0.6.json", "sodium-options-0.8.json" };
        for (const QString& name : names)
            QVERIFY2(Testing::fixture(name).size() > 100, qPrintable(name));
    }

    void roundTripIsByteExact_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("syntax");
        const auto row = [](const char* name, Syntax syntax) { QTest::newRow(name) << QString::fromLatin1(name) << int(syntax); };
        row("options-1.8.9.txt", Syntax::ColonLines);
        row("options-1.12.2.txt", Syntax::ColonLines);
        row("options-1.20.1.txt", Syntax::ColonLines);
        row("options-1.21.1.txt", Syntax::ColonLines);
        row("options-1.21.1-modded.txt", Syntax::ColonLines);
        row("options-26.1.2.txt", Syntax::ColonLines);
        row("options-26.2.txt", Syntax::ColonLines);
        row("optionsof-1.12.2.txt", Syntax::ColonLines);
        row("optionsshaders.txt", Syntax::Properties);
        row("iris.properties", Syntax::Properties);
        row("iris-older.properties", Syntax::Properties);
        row("sodium-options-0.5.json", Syntax::Json);
        row("sodium-options-0.6.json", Syntax::Json);
        row("sodium-options-0.8.json", Syntax::Json);
    }
    void roundTripIsByteExact()
    {
        QFETCH(QString, name);
        QFETCH(int, syntax);
        const QByteArray original = Testing::fixture(name);
        OptionsDocument doc = OptionsDocument::parse(original, Syntax(syntax));
        QVERIFY(doc.isValid());
        QVERIFY(!doc.keys().isEmpty());
        QCOMPARE(doc.malformedLines(), 0);
        QCOMPARE(doc.toBytes(), original);

        // writing every value back over itself must not move a single byte either
        for (const QString& key : doc.keys())
            QVERIFY2(doc.setValue(key, doc.value(key)), qPrintable(key));
        QCOMPARE(doc.toBytes(), original);
    }

    void changingOneValueChangesOnlyThatLine_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("key");
        QTest::addColumn<QString>("value");
        QTest::newRow("1.8.9") << "options-1.8.9.txt" << "fov" << "0.9999";
        QTest::newRow("1.12.2 crlf") << "options-1.12.2.txt" << "resourcePacks" << "[\"A.zip\"]";
        QTest::newRow("1.21.1 shorter") << "options-1.21.1.txt" << "soundCategory_master" << "0.5";
        QTest::newRow("modded longer") << "options-1.21.1-modded.txt" << "key_key.jump" << "key.keyboard.right.control";
        QTest::newRow("26.2 empty") << "options-26.2.txt" << "lang" << "";
    }
    void changingOneValueChangesOnlyThatLine()
    {
        QFETCH(QString, name);
        QFETCH(QString, key);
        QFETCH(QString, value);
        const QByteArray original = Testing::fixture(name);
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::ColonLines);
        QVERIFY(doc.contains(key));
        QVERIFY(doc.setValue(key, value));
        QCOMPARE(doc.value(key), value);
        QCOMPARE(Testing::changedKeys(original, doc.toBytes()), QStringList{ key });
        // and the same edit made by hand gives the same bytes
        QCOMPARE(doc.toBytes(), Testing::setLine(original, key.toUtf8(), value.toUtf8()));
    }

    void everyLineEndingSurvives_data()
    {
        QTest::addColumn<QByteArray>("eol");
        QTest::newRow("LF") << QByteArray("\n");
        QTest::newRow("CRLF") << QByteArray("\r\n");
        QTest::newRow("lone CR") << QByteArray("\r");
    }
    void everyLineEndingSurvives()
    {
        QFETCH(QByteArray, eol);
        const QByteArray original = "version:3955" + eol + "fov:0.5" + eol + "lang:en_us" + eol;
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::ColonLines);
        QCOMPARE(doc.keys(), (QStringList{ "version", "fov", "lang" }));
        QCOMPARE(doc.value("fov"), QStringLiteral("0.5"));
        QVERIFY(doc.setValue("fov", QStringLiteral("0.25")));
        QCOMPARE(doc.toBytes(), "version:3955" + eol + "fov:0.25" + eol + "lang:en_us" + eol);
    }

    void mixedLineEndingsAreKeptAsTheyAre()
    {
        const QByteArray original = "a:1\r\nb:2\nc:3\rd:4\r\n";
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::ColonLines);
        QCOMPARE(doc.keys(), (QStringList{ "a", "b", "c", "d" }));
        QVERIFY(doc.setValue("b", QStringLiteral("22")));
        QVERIFY(doc.setValue("d", QStringLiteral("44")));
        QCOMPARE(doc.toBytes(), QByteArray("a:1\r\nb:22\nc:3\rd:44\r\n"));
    }

    void noTrailingNewlineStaysThatWay()
    {
        OptionsDocument doc = OptionsDocument::parse("a:1\nb:2", Syntax::ColonLines);
        QCOMPARE(doc.value("b"), QStringLiteral("2"));
        QVERIFY(doc.setValue("b", QStringLiteral("20")));
        QCOMPARE(doc.toBytes(), QByteArray("a:1\nb:20"));
        QVERIFY(doc.setValue("b", QStringLiteral("")));
        QCOMPARE(doc.toBytes(), QByteArray("a:1\nb:"));
    }

    void blankFilesAreNotStartedYet()
    {
        QVERIFY(OptionsDocument::parse("", Syntax::ColonLines).isBlank());
        QVERIFY(OptionsDocument::parse("\r\n", Syntax::ColonLines).isBlank());
        QVERIFY(OptionsDocument::parse("  \n\t\n", Syntax::ColonLines).isBlank());
        QVERIFY(OptionsDocument::parse("\xEF\xBB\xBF", Syntax::ColonLines).isBlank());
        QVERIFY(!OptionsDocument::parse("a:1\n", Syntax::ColonLines).isBlank());
        QVERIFY(!OptionsDocument::parse("garbage", Syntax::ColonLines).isBlank());
        QVERIFY(OptionsDocument::parse("", Syntax::ColonLines).keys().isEmpty());
    }

    void malformedLinesAreKeptAndCounted()
    {
        const QByteArray original = "a:1\nthis line has no colon\n:no key\nb:2\n\n   \nc\n";
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::ColonLines);
        QCOMPARE(doc.keys(), (QStringList{ "a", "b" }));
        // no colon, no key, a line of spaces, a bare word; the empty line is just empty
        QCOMPARE(doc.malformedLines(), 4);
        QVERIFY(doc.setValue("a", QStringLiteral("10")));
        QVERIFY(doc.setValue("b", QStringLiteral("20")));
        QCOMPARE(doc.toBytes(), QByteArray("a:10\nthis line has no colon\n:no key\nb:20\n\n   \nc\n"));
    }

    void duplicateKeysLastOneWins()
    {
        const QByteArray original = "a:1\nb:2\na:3\nc:4\n";
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::ColonLines);
        QCOMPARE(doc.keys(), (QStringList{ "a", "b", "c" }));
        QCOMPARE(doc.value("a"), QStringLiteral("3"));
        QVERIFY(doc.setValue("a", QStringLiteral("99")));
        // the first line is somebody else's problem, as it is for the game
        QCOMPARE(doc.toBytes(), QByteArray("a:1\nb:2\na:99\nc:4\n"));
        QCOMPARE(doc.value("a"), QStringLiteral("99"));
    }

    void valueKeepsEverythingAfterTheFirstColon()
    {
        const QByteArray original = "lastServer:play.example.org:25565\nkey_key.a:key.keyboard.k:CONTROL\n";
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::ColonLines);
        QCOMPARE(doc.value("lastServer"), QStringLiteral("play.example.org:25565"));
        QCOMPARE(doc.value("key_key.a"), QStringLiteral("key.keyboard.k:CONTROL"));
    }

    void aKeyThatIsNotThereIsNeverAdded()
    {
        const QByteArray original = "a:1\n";
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::ColonLines);
        QVERIFY(!doc.contains("b"));
        QVERIFY(!doc.setValue("b", QStringLiteral("2")));
        QCOMPARE(doc.toBytes(), original);
        QVERIFY(doc.value("b").isEmpty());
    }

    void aLineBreakInAValueIsRefused()
    {
        const QByteArray original = "a:1\nb:2\n";
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::ColonLines);
        QVERIFY(!doc.setValue("a", QStringLiteral("x\ny:z")));
        QVERIFY(!doc.setValue("a", QStringLiteral("x\ry")));
        QCOMPARE(doc.toBytes(), original);
    }

    void laterEditsFollowTheShiftedText()
    {
        OptionsDocument doc = OptionsDocument::parse("a:1\nb:2\nc:3\n", Syntax::ColonLines);
        QVERIFY(doc.setValue("a", QStringLiteral("a much longer value")));
        QVERIFY(doc.setValue("c", QStringLiteral("33")));
        QVERIFY(doc.setValue("b", QStringLiteral("")));
        QVERIFY(doc.setValue("a", QStringLiteral("s")));
        QCOMPARE(doc.toBytes(), QByteArray("a:s\nb:\nc:33\n"));
        QCOMPARE(doc.value("c"), QStringLiteral("33"));
    }

    void byteOrderMarkIsKept()
    {
        const QByteArray original =
            "\xEF\xBB\xBF"
            "a:1\nb:2\n";
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::ColonLines);
        QCOMPARE(doc.keys(), (QStringList{ "a", "b" }));
        QVERIFY(doc.setValue("a", QStringLiteral("5")));
        QCOMPARE(doc.toBytes(), QByteArray("\xEF\xBB\xBF"
                                           "a:5\nb:2\n"));
    }

    void valuesAreUtf8()
    {
        const QString accented = QString::fromUtf8("caf\xC3\xA9 \xE2\x9C\x93");
        OptionsDocument doc = OptionsDocument::parse("name:plain\nother:x\n", Syntax::ColonLines);
        QVERIFY(doc.setValue("name", accented));
        QCOMPARE(doc.value("name"), accented);
        QCOMPARE(doc.toBytes(), QByteArray("name:caf\xC3\xA9 \xE2\x9C\x93\nother:x\n"));
    }

    void hasValueAgreesWithValue()
    {
        const QString accented = QString::fromUtf8("caf\xC3\xA9");
        const OptionsDocument doc = OptionsDocument::parse("a:1\nb:caf\xC3\xA9\nc:\nd:x\nd:y\n", Syntax::ColonLines);
        QVERIFY(doc.hasValue("a", "1"));
        QVERIFY(!doc.hasValue("a", "2"));
        QVERIFY(!doc.hasValue("a", "12"));
        QVERIFY(doc.hasValue("b", accented));  // five bytes, four characters
        QVERIFY(!doc.hasValue("b", "cafe"));
        QVERIFY(!doc.hasValue("b", "cafe!"));  // as many characters as the value has bytes
        QVERIFY(doc.hasValue("c", ""));
        QVERIFY(!doc.hasValue("c", "x"));
        QVERIFY(doc.hasValue("d", "y"));
        QVERIFY(!doc.hasValue("d", "x"));
        QVERIFY(!doc.hasValue("missing", ""));

        for (const char* name : { "options-1.21.1-modded.txt", "options-1.8.9.txt", "options-26.2.txt" }) {
            const OptionsDocument real = OptionsDocument::parse(Testing::fixture(QString::fromLatin1(name)), Syntax::ColonLines);
            for (const QString& key : real.keys()) {
                QVERIFY2(real.hasValue(key, real.value(key)), qPrintable(key));
                QVERIFY2(!real.hasValue(key, real.value(key) + QLatin1Char('x')), qPrintable(key));
            }
        }
    }

    void propertiesSyntaxKeepsCommentsAndOddLines()
    {
        const QByteArray original =
            "#a comment: with a colon\r\n"
            "! another one\r\n"
            "\r\n"
            "shaderPack = Pack With Spaces.zip\r\n"
            "  enableShaders=true\r\n"
            "weird:colon=ignored? no: key is weird:colon\r\n"
            "long=first \\\r\n"
            "  second\r\n"
            "last=1";
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::Properties);
        QCOMPARE(doc.value("shaderPack"), QStringLiteral("Pack With Spaces.zip"));
        QCOMPARE(doc.value("enableShaders"), QStringLiteral("true"));
        QVERIFY(doc.contains("weird:colon"));
        // a value folded over two lines is understood by nobody here, so it is left alone
        QVERIFY(!doc.contains("long"));
        QVERIFY(doc.malformedLines() > 0);
        QVERIFY(doc.setValue("shaderPack", QStringLiteral("Other.zip")));
        QVERIFY(doc.setValue("last", QStringLiteral("2")));
        QByteArray expected = original;
        expected.replace("Pack With Spaces.zip", "Other.zip");
        expected.replace("last=1", "last=2");
        QCOMPARE(doc.toBytes(), expected);
    }

    void jsonSyntaxUsesDottedPathsAndKeepsTheLayout()
    {
        const QByteArray original = Testing::fixture("sodium-options-0.6.json");
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::Json);
        QVERIFY(doc.isValid());
        QVERIFY(doc.contains("quality.weather_quality"));
        QVERIFY(doc.contains("performance.chunk_builder_threads"));
        QVERIFY(doc.contains("notifications.has_seen_donation_prompt"));
        QCOMPARE(doc.value("quality.weather_quality"), QStringLiteral("\"FANCY\""));
        QCOMPARE(doc.value("performance.chunk_builder_threads"), QStringLiteral("2"));
        QCOMPARE(doc.value("advanced.enable_memory_tracing"), QStringLiteral("false"));

        QVERIFY(doc.setValue("quality.weather_quality", QStringLiteral("\"FAST\"")));
        QVERIFY(doc.setValue("performance.chunk_builder_threads", QStringLiteral("12")));
        QByteArray expected = original;
        expected.replace("\"weather_quality\": \"FANCY\"", "\"weather_quality\": \"FAST\"");
        expected.replace("\"chunk_builder_threads\": 2", "\"chunk_builder_threads\": 12");
        QVERIFY(expected != original);
        QCOMPARE(doc.toBytes(), expected);
        QVERIFY(!doc.toBytes().endsWith('\n'));
    }

    void jsonStringsWithEscapesAndListsAreOneValue()
    {
        const QByteArray original = "{ \"a\": { \"b\": \"say \\\"hi\\\"\", \"list\": [1, [2, 3], {\"x\": 1}] }, \"c\": null }";
        OptionsDocument doc = OptionsDocument::parse(original, Syntax::Json);
        QVERIFY(doc.isValid());
        QCOMPARE(doc.value("a.b"), QStringLiteral("\"say \\\"hi\\\"\""));
        QCOMPARE(doc.value("a.list"), QStringLiteral("[1, [2, 3], {\"x\": 1}]"));
        QCOMPARE(doc.value("c"), QStringLiteral("null"));
        QVERIFY(!doc.contains("a.list.x"));
        QVERIFY(doc.setValue("a.list", QStringLiteral("[]")));
        QCOMPARE(doc.toBytes(), QByteArray("{ \"a\": { \"b\": \"say \\\"hi\\\"\", \"list\": [] }, \"c\": null }"));
    }

    void brokenJsonOffersNoKeysAndStaysUntouched_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("cut off") << QByteArray("{ \"a\": { \"b\": 1 ");
        QTest::newRow("trailing junk") << QByteArray("{ \"a\": 1 } x");
        QTest::newRow("not an object") << QByteArray("[1, 2]");
        QTest::newRow("single quotes") << QByteArray("{ 'a': 1 }");
        QTest::newRow("missing colon") << QByteArray("{ \"a\" 1 }");
        QTest::newRow("bad number") << QByteArray("{ \"a\": 1. }");
    }
    void brokenJsonOffersNoKeysAndStaysUntouched()
    {
        QFETCH(QByteArray, json);
        OptionsDocument doc = OptionsDocument::parse(json, Syntax::Json);
        QVERIFY(!doc.isValid());
        QVERIFY(doc.keys().isEmpty());
        QVERIFY(!doc.setValue("a", QStringLiteral("2")));
        QCOMPARE(doc.toBytes(), json);
    }

    void deeplyNestedJsonDoesNotRunOutOfStack()
    {
        QByteArray json;
        for (int i = 0; i < 5000; ++i)
            json += "{\"a\":";
        json += "1";
        for (int i = 0; i < 5000; ++i)
            json += "}";
        OptionsDocument doc = OptionsDocument::parse(json, Syntax::Json);
        QVERIFY(!doc.isValid());
    }

    void realFilesHaveTheKeysWeSync()
    {
        const OptionsDocument modern = OptionsDocument::parse(Testing::fixture("options-1.21.1.txt"), Syntax::ColonLines);
        QVERIFY(modern.contains("fov"));
        QVERIFY(modern.contains("key_key.jump"));
        QVERIFY(modern.contains("resourcePacks"));
        QCOMPARE(modern.value("version"), QStringLiteral("3955"));
        const OptionsDocument legacy = OptionsDocument::parse(Testing::fixture("options-1.8.9.txt"), Syntax::ColonLines);
        QVERIFY(!legacy.contains("version"));
        QCOMPARE(legacy.value("key_key.jump"), QStringLiteral("57"));
    }
};

PORTAL_TEST_MAIN(OptionsDocumentTest)
#include "OptionsDocument_test.moc"
