// SPDX-License-Identifier: GPL-3.0-only
#include "SyncTestSupport.h"

#include "minecraft/sync/SyncValues.h"

using namespace Sync;

Q_DECLARE_METATYPE(Sync::ValueShape)

class SyncValuesTest : public QObject {
    Q_OBJECT

   private slots:
    void shapeOf_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QString>("value");
        QTest::addColumn<ValueShape>("shape");
        const auto row = [](const char* name, const char* key, const char* value, ValueShape shape) {
            QTest::newRow(name) << QString::fromLatin1(key) << QString::fromUtf8(value) << shape;
        };
        row("empty", "lastServer", "", ValueShape::Empty);
        row("true", "ao", "true", ValueShape::Boolean);
        row("false", "fullscreen", "false", ValueShape::Boolean);
        row("integer", "renderDistance", "12", ValueShape::Integer);
        row("negative integer", "x", "-3", ValueShape::Integer);
        row("decimal", "fov", "0.5", ValueShape::Decimal);
        row("negative decimal", "fov", "-0.25", ValueShape::Decimal);
        row("java exponent", "x", "1.0E-4", ValueShape::Decimal);
        row("quoted", "renderClouds", "\"true\"", ValueShape::QuotedString);
        row("quoted empty", "soundDevice", "\"\"", ValueShape::QuotedString);
        row("list", "resourcePacks", "[\"vanilla\"]", ValueShape::List);
        row("empty list", "resourcePacks", "[]", ValueShape::List);
        row("bare word", "mainHand", "right", ValueShape::Word);
        row("language", "lang", "en_us", ValueShape::Word);
        row("legacy language", "lang", "en_US", ValueShape::LegacyLocale);
        row("capitals elsewhere are words", "tutorialStep", "Movement", ValueShape::Word);
        row("named key", "key_key.jump", "key.keyboard.space", ValueShape::KeyName);
        row("named mouse", "key_key.attack", "key.mouse.left", ValueShape::KeyName);
        row("scancode", "key_key.x", "scancode.86", ValueShape::KeyName);
        row("named key with modifier", "key_key.x", "key.keyboard.k:CONTROL", ValueShape::KeyNameWithModifier);
        row("numeric key", "key_key.jump", "57", ValueShape::KeyCode);
        row("numeric mouse", "key_key.attack", "-100", ValueShape::KeyCode);
        row("numeric key with modifier", "key_key.x", "33:CONTROL", ValueShape::KeyCodeWithModifier);
        row("a number that is not a key", "fov", "57", ValueShape::Integer);
        row("empty bind", "key_key.x", "", ValueShape::Empty);
        row("odd bind", "key_key.x", "whatever", ValueShape::Word);
    }
    void shapeOf()
    {
        QFETCH(QString, key);
        QFETCH(QString, value);
        QFETCH(ValueShape, shape);
        QCOMPARE(Sync::shapeOf(key, value), shape);
    }

    void compatibility_data()
    {
        QTest::addColumn<ValueShape>("stored");
        QTest::addColumn<ValueShape>("current");
        QTest::addColumn<bool>("modifiers");
        QTest::addColumn<bool>("ok");
        const auto row = [](const char* name, ValueShape stored, ValueShape current, bool modifiers, bool ok) {
            QTest::newRow(name) << stored << current << modifiers << ok;
        };
        // the pairs the task names as never to be mixed
        row("numeric vs named key", ValueShape::KeyCode, ValueShape::KeyName, false, false);
        row("named vs numeric key", ValueShape::KeyName, ValueShape::KeyCode, false, false);
        row("number vs quoted string", ValueShape::Integer, ValueShape::QuotedString, false, false);
        row("quoted string vs number", ValueShape::QuotedString, ValueShape::Integer, false, false);
        row("boolean vs number", ValueShape::Boolean, ValueShape::Integer, false, false);
        row("number vs boolean", ValueShape::Integer, ValueShape::Boolean, false, false);
        row("list vs scalar", ValueShape::List, ValueShape::Word, false, false);
        row("scalar vs list", ValueShape::Integer, ValueShape::List, false, false);
        // and a few more that would be just as wrong
        row("integer vs decimal", ValueShape::Integer, ValueShape::Decimal, false, false);
        row("boolean vs quoted", ValueShape::Boolean, ValueShape::QuotedString, false, false);
        row("word vs quoted", ValueShape::Word, ValueShape::QuotedString, false, false);
        row("old locale vs new", ValueShape::LegacyLocale, ValueShape::Word, false, false);
        row("new locale vs old", ValueShape::Word, ValueShape::LegacyLocale, false, false);
        // alike is fine
        row("same shape", ValueShape::Decimal, ValueShape::Decimal, false, true);
        row("same key kind", ValueShape::KeyCode, ValueShape::KeyCode, false, true);
        row("same list", ValueShape::List, ValueShape::List, false, true);
        row("word vs empty", ValueShape::Word, ValueShape::Empty, false, true);
        row("empty vs word", ValueShape::Empty, ValueShape::Word, false, true);
        row("empty vs integer", ValueShape::Empty, ValueShape::Integer, false, false);
        // modifiers: plain binds can go anywhere, modified ones only where the loader reads them
        row("plain into modifier target", ValueShape::KeyName, ValueShape::KeyNameWithModifier, false, true);
        row("plain code into modifier target", ValueShape::KeyCode, ValueShape::KeyCodeWithModifier, false, true);
        row("modifier into plain, unproven", ValueShape::KeyNameWithModifier, ValueShape::KeyName, false, false);
        row("modifier into plain, proven", ValueShape::KeyNameWithModifier, ValueShape::KeyName, true, true);
        row("modifier code into plain, unproven", ValueShape::KeyCodeWithModifier, ValueShape::KeyCode, false, false);
        row("modifier code into plain, proven", ValueShape::KeyCodeWithModifier, ValueShape::KeyCode, true, true);
        row("modifier name vs modifier code", ValueShape::KeyNameWithModifier, ValueShape::KeyCodeWithModifier, true, false);
    }
    void compatibility()
    {
        QFETCH(ValueShape, stored);
        QFETCH(ValueShape, current);
        QFETCH(bool, modifiers);
        QFETCH(bool, ok);
        QCOMPARE(shapesCompatible(stored, current, modifiers), ok);
    }

    void aSwitchWithAThirdWordIsOneSetting()
    {
        const QString clouds = QStringLiteral("renderClouds");
        QVERIFY(isSwitchWithThirdWord(clouds, QStringLiteral("fast"), QStringLiteral("true")));
        QVERIFY(isSwitchWithThirdWord(clouds, QStringLiteral("false"), QStringLiteral("fast")));
        QVERIFY(isSwitchWithThirdWord(QStringLiteral("oldLighting"), QStringLiteral("default"), QStringLiteral("true")));
        QVERIFY(isSwitchWithThirdWord(QStringLiteral("oldHandLight"), QStringLiteral("false"), QStringLiteral("default")));
        // with quotes it is another version's way of writing it, and other keys have no such word
        QVERIFY(!isSwitchWithThirdWord(clouds, QStringLiteral("\"fast\""), QStringLiteral("true")));
        QVERIFY(!isSwitchWithThirdWord(clouds, QStringLiteral("default"), QStringLiteral("true")));
        QVERIFY(!isSwitchWithThirdWord(QStringLiteral("ao"), QStringLiteral("fast"), QStringLiteral("true")));
    }

    void everyShapeHasWordsForTheSkipSentence()
    {
        const ValueShape all[] = { ValueShape::Empty,        ValueShape::Boolean,
                                   ValueShape::Integer,      ValueShape::Decimal,
                                   ValueShape::QuotedString, ValueShape::List,
                                   ValueShape::Word,         ValueShape::LegacyLocale,
                                   ValueShape::KeyName,      ValueShape::KeyNameWithModifier,
                                   ValueShape::KeyCode,      ValueShape::KeyCodeWithModifier };
        QSet<QString> seen;
        for (const ValueShape shape : all) {
            const QString text = shapeText(shape);
            QVERIFY(!text.isEmpty());
            QVERIFY(!seen.contains(text));
            seen.insert(text);
        }
    }

    void realFilesSayWhatShapesTheyUse()
    {
        // The same setting in three eras of the game, as the fixtures have it.
        const auto shape = [](const char* file, const char* key) {
            const OptionsDocument doc =
                OptionsDocument::parse(Testing::fixture(QString::fromLatin1(file)), OptionsDocument::Syntax::ColonLines);
            return Sync::shapeOf(QString::fromLatin1(key), doc.value(QString::fromLatin1(key)));
        };
        QCOMPARE(shape("options-1.8.9.txt", "key_key.jump"), ValueShape::KeyCode);
        QCOMPARE(shape("options-1.12.2.txt", "key_key.jump"), ValueShape::KeyCode);
        QCOMPARE(shape("options-1.21.1.txt", "key_key.jump"), ValueShape::KeyName);
        QCOMPARE(shape("options-26.2.txt", "key_key.jump"), ValueShape::KeyName);
        QCOMPARE(shape("options-1.8.9.txt", "renderClouds"), ValueShape::Boolean);
        QCOMPARE(shape("options-1.21.1.txt", "renderClouds"), ValueShape::QuotedString);
        QCOMPARE(shape("options-1.12.2.txt", "mainHand"), ValueShape::Word);
        QCOMPARE(shape("options-1.21.1.txt", "mainHand"), ValueShape::QuotedString);
        QCOMPARE(shape("options-1.8.9.txt", "ao"), ValueShape::Integer);
        QCOMPARE(shape("options-1.21.1.txt", "ao"), ValueShape::Boolean);
        QCOMPARE(shape("options-1.8.9.txt", "lang"), ValueShape::LegacyLocale);
        QCOMPARE(shape("options-1.12.2.txt", "lang"), ValueShape::Word);
        QCOMPARE(shape("options-1.21.1.txt", "fov"), ValueShape::Decimal);
        QCOMPARE(shape("options-26.1.2.txt", "graphicsPreset"), ValueShape::QuotedString);
        QCOMPARE(shape("options-1.21.1.txt", "graphicsMode"), ValueShape::Integer);
        QCOMPARE(shape("options-1.21.1-modded.txt", "key_key.craftingtweaks.compress_one"), ValueShape::KeyNameWithModifier);
    }

    void propertyEscapes()
    {
        QCOMPARE(unescapeProperty(QStringLiteral("plain")), QStringLiteral("plain"));
        QCOMPARE(unescapeProperty(QStringLiteral("a\\tb\\nc")), QStringLiteral("a\tb\nc"));
        QCOMPARE(unescapeProperty(QStringLiteral("back\\\\slash")), QStringLiteral("back\\slash"));
        QCOMPARE(unescapeProperty(QStringLiteral("colon\\:equals\\=")), QStringLiteral("colon:equals="));
        QCOMPARE(unescapeProperty(QStringLiteral("caf\\u00e9")), QString::fromUtf8("caf\xC3\xA9"));
        QCOMPARE(unescapeProperty(QStringLiteral("bad \\u12")), QStringLiteral("bad u12"));
        QCOMPARE(unescapeProperty(QStringLiteral("trailing\\")), QStringLiteral("trailing\\"));
    }

    // ---- resource pack lists -------------------------------------------------

    void packListParsing_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("ok");
        QTest::addColumn<QStringList>("ids");
        QTest::newRow("empty") << "[]" << true << QStringList();
        QTest::newRow("padded empty") << " [ ] " << true << QStringList();
        QTest::newRow("one") << "[\"vanilla\"]" << true << QStringList{ "vanilla" };
        QTest::newRow("several") << "[\"vanilla\",\"file/A.zip\",\"mod:x\"]" << true << QStringList{ "vanilla", "file/A.zip", "mod:x" };
        QTest::newRow("spaces") << "[ \"a b\" , \"c\" ]" << true << QStringList{ "a b", "c" };
        QTest::newRow("escaped quote") << "[\"say \\\"hi\\\".zip\"]" << true << QStringList{ "say \"hi\".zip" };
        QTest::newRow("escaped backslash then quote") << "[\"a\\\\\",\"b\"]" << true << QStringList{ "a\\", "b" };
        QTest::newRow("not a list") << "\"vanilla\"" << false << QStringList();
        QTest::newRow("scalar") << "vanilla" << false << QStringList();
        QTest::newRow("unterminated") << "[\"vanilla\"" << false << QStringList();
        QTest::newRow("unterminated string") << "[\"vanilla]" << false << QStringList();
        QTest::newRow("numbers") << "[1,2]" << false << QStringList();
        QTest::newRow("missing comma") << "[\"a\" \"b\"]" << false << QStringList();
        QTest::newRow("trailing comma") << "[\"a\",]" << false << QStringList();
        QTest::newRow("nested") << "[[\"a\"]]" << false << QStringList();
        QTest::newRow("empty text") << "" << false << QStringList();
    }
    void packListParsing()
    {
        QFETCH(QString, text);
        QFETCH(bool, ok);
        QFETCH(QStringList, ids);
        QList<PackList::Entry> entries;
        QCOMPARE(PackList::parse(text, entries), ok);
        QStringList got;
        for (const PackList::Entry& entry : entries)
            got.append(entry.id);
        QCOMPARE(got, ids);
    }

    void packMergeKeepsStoreOrderOnlyForPacksThatAreThere()
    {
        const QString stored = QStringLiteral("[\"vanilla\",\"file/B.zip\",\"file/Gone.zip\",\"file/A.zip\",\"fabric\"]");
        const QString current = QStringLiteral("[\"vanilla\",\"file/Extra.zip\",\"file/A.zip\"]");
        const QSet<QString> installed = { QStringLiteral("A.zip"), QStringLiteral("B.zip"), QStringLiteral("Extra.zip") };
        const PackList::Merged merged = PackList::merge(stored, current, installed);
        QVERIFY(merged.ok);
        // store order first, built-ins allowed, the missing pack out, the target's own extras last
        QCOMPARE(merged.value, QStringLiteral("[\"vanilla\",\"file/B.zip\",\"file/A.zip\",\"fabric\",\"file/Extra.zip\"]"));
        QCOMPARE(merged.dropped, QStringList{ "file/Gone.zip" });
    }

    void packMergeLeavesTheTargetsTextAloneWhenNothingChanges()
    {
        // same packs, same order, different spacing: still no change, so no line gets rewritten
        const QString current = QStringLiteral("[ \"vanilla\" , \"file/A.zip\" ]");
        const PackList::Merged merged =
            PackList::merge(QStringLiteral("[\"vanilla\",\"file/A.zip\"]"), current, { QStringLiteral("A.zip") });
        QVERIFY(merged.ok);
        QCOMPARE(merged.value, current);
        QVERIFY(merged.dropped.isEmpty());
    }

    void packMergeKeepsPacksThatModsRegisterWhenTheTargetAlreadyListsThem()
    {
        const QString stored = QStringLiteral("[\"vanilla\",\"moonlight:merged_pack\",\"file/A.zip\"]");
        const QString current = QStringLiteral("[\"file/A.zip\",\"vanilla\",\"moonlight:merged_pack\"]");
        const PackList::Merged merged = PackList::merge(stored, current, { QStringLiteral("A.zip") });
        QVERIFY(merged.ok);
        QCOMPARE(merged.value, QStringLiteral("[\"vanilla\",\"moonlight:merged_pack\",\"file/A.zip\"]"));
        QVERIFY(merged.dropped.isEmpty());

        // but a pack no file stands behind is not invented for an instance that lacks it
        const PackList::Merged other = PackList::merge(stored, QStringLiteral("[\"vanilla\"]"), { QStringLiteral("A.zip") });
        QCOMPARE(other.value, QStringLiteral("[\"vanilla\",\"file/A.zip\"]"));
        QCOMPARE(other.dropped, QStringList{ "moonlight:merged_pack" });
    }

    void packMergeWorksOnTheBareNamesOfOldVersions()
    {
        const PackList::Merged merged =
            PackList::merge(QStringLiteral("[\"Moo Pack.zip\",\"Faithful.zip\",\"Lost.zip\"]"), QStringLiteral("[\"Faithful.zip\"]"),
                            { QStringLiteral("Faithful.zip"), QStringLiteral("Moo Pack.zip") });
        QVERIFY(merged.ok);
        QCOMPARE(merged.value, QStringLiteral("[\"Moo Pack.zip\",\"Faithful.zip\"]"));
        QCOMPARE(merged.dropped, QStringList{ "Lost.zip" });
    }

    void packMergeDropsDuplicatesAndKeepsEscapes()
    {
        const PackList::Merged merged =
            PackList::merge(QStringLiteral("[\"file/A.zip\",\"file/A.zip\",\"file/q\\\"x.zip\"]"), QStringLiteral("[\"vanilla\"]"),
                            { QStringLiteral("A.zip"), QStringLiteral("q\"x.zip") });
        QVERIFY(merged.ok);
        QCOMPARE(merged.value, QStringLiteral("[\"file/A.zip\",\"file/q\\\"x.zip\",\"vanilla\"]"));
    }

    void packMergeRefusesWhatIsNotAList()
    {
        QVERIFY(!PackList::merge(QStringLiteral("vanilla"), QStringLiteral("[]"), {}).ok);
        QVERIFY(!PackList::merge(QStringLiteral("[]"), QStringLiteral("\"vanilla\""), {}).ok);
        QVERIFY(!PackList::merge(QStringLiteral("[1]"), QStringLiteral("[]"), {}).ok);
    }

    void builtInPacks()
    {
        for (const char* id : { "vanilla", "programmer_art", "high_contrast", "fabric", "mod_resources" })
            QVERIFY2(PackList::isBuiltIn(QString::fromLatin1(id)), id);
        QVERIFY(!PackList::isBuiltIn(QStringLiteral("file/vanilla")));
        QVERIFY(!PackList::isBuiltIn(QStringLiteral("Vanilla")));
        QVERIFY(!PackList::isBuiltIn(QStringLiteral("moonlight:merged_pack")));
    }
};

PORTAL_TEST_MAIN(SyncValuesTest)
#include "SyncValues_test.moc"
