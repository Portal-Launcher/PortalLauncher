// SPDX-License-Identifier: GPL-3.0-only
#include "SyncTestSupport.h"

#include "minecraft/sync/SyncDisplay.h"

#include <QCoreApplication>
#include <QTranslator>

using namespace Sync;

Q_DECLARE_METATYPE(Sync::Change)

namespace {

Change change(const QString& file, const QString& key, Category category, const QString& from, const QString& to)
{
    Change c;
    c.file = file;
    c.key = key;
    c.category = category;
    c.from = from;
    c.to = to;
    return c;
}

Change option(const char* key, Category category, const char* from, const char* to)
{
    return change(Files::Options, QString::fromLatin1(key), category, QString::fromLatin1(from), QString::fromLatin1(to));
}

}  // namespace

class SyncDisplayTest : public QObject {
    Q_OBJECT

    QTranslator m_english;

   private slots:
    // Counts are said with Qt's plural forms, and English's ("1 server", "2 servers") come from the built-in en_US.qm,
    // which the launcher always loads
    void initTestCase()
    {
        Q_INIT_RESOURCE(portal_i18n);
        QVERIFY(m_english.load(QStringLiteral(":/i18n/launcher/en_US.qm")));
        QCoreApplication::installTranslator(&m_english);
    }

    // ---- the field of view ---------------------------------------------------------

    void fovIsStoredAsDegreesMinus70OverFortyInEveryRealFile()
    {
        // Fresh instances of 26.1 and 26.2 write 0.0, which can only be the default of 70 degrees.
        // The older real files have 0.25 and 0.5, which are 80 and 90 on the same scale.
        const auto fov = [](const char* file) {
            return Testing::valueOf(Testing::fixture(QString::fromLatin1(file)), QStringLiteral("fov"));
        };
        QCOMPARE(fov("options-26.1.2.txt"), QStringLiteral("0.0"));
        QCOMPARE(fov("options-26.2.txt"), QStringLiteral("0.0"));
        QCOMPARE(fovDegrees(fov("options-26.2.txt")), 70.0);
        QCOMPARE(fov("options-1.20.1.txt"), QStringLiteral("0.25"));
        QCOMPARE(fovDegrees(fov("options-1.20.1.txt")), 80.0);
        QCOMPARE(fov("options-1.21.1.txt"), QStringLiteral("0.5"));
        QCOMPARE(fovDegrees(fov("options-1.21.1.txt")), 90.0);
        // the hand written old files follow the same rule
        QCOMPARE(fovDegrees(fov("options-1.8.9.txt")), 80.0);
        QCOMPARE(fovDegrees(fov("options-1.12.2.txt")), 90.0);
    }

    void fovDegreesCoversTheWholeScale_data()
    {
        QTest::addColumn<QString>("value");
        QTest::addColumn<double>("degrees");
        QTest::newRow("minimum") << "-1.0" << 30.0;
        QTest::newRow("default") << "0.0" << 70.0;
        QTest::newRow("maximum") << "1.0" << 110.0;
        QTest::newRow("quake pro") << "1" << 110.0;
        QTest::newRow("eighty") << "0.25" << 80.0;
        QTest::newRow("padded") << " 0.5 " << 90.0;
        QTest::newRow("plain degrees") << "90" << 90.0;
        QTest::newRow("plain degrees with decimals") << "70.0" << 70.0;
        QTest::newRow("nonsense") << "abc" << -1.0;
        QTest::newRow("empty") << "" << -1.0;
        QTest::newRow("out of range") << "500" << -1.0;
        QTest::newRow("infinity") << "inf" << -1.0;
    }
    void fovDegreesCoversTheWholeScale()
    {
        QFETCH(QString, value);
        QFETCH(double, degrees);
        QCOMPARE(fovDegrees(value), degrees);
    }

    // ---- names -----------------------------------------------------------------------

    void friendlyNamesOfTheGamesOwnSettings_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QString>("name");
        QTest::newRow("fov") << "fov" << "FOV";
        QTest::newRow("jump") << "key_key.jump" << "Jump";
        QTest::newRow("attack") << "key_key.attack" << "Attack/Destroy";
        QTest::newRow("inventory") << "key_key.inventory" << "Open/Close Inventory";
        QTest::newRow("hotbar") << "key_key.hotbar.3" << "Hotbar Slot 3";
        QTest::newRow("sound") << "soundCategory_master" << "Master volume";
        QTest::newRow("skin") << "modelPart_cape" << "Cape";
        QTest::newRow("render distance") << "renderDistance" << "Render distance";
        QTest::newRow("language") << "lang" << "Language";
        QTest::newRow("iris") << "shaderPack" << "Shader pack";
    }
    void friendlyNamesOfTheGamesOwnSettings()
    {
        QFETCH(QString, key);
        QFETCH(QString, name);
        QCOMPARE(friendlyKeyName(key), name);
    }

    void aKeyWeHaveNoNameForComesBackRaw_data()
    {
        QTest::addColumn<QString>("key");
        QTest::newRow("mod bind") << "key_key.craftingtweaks.compress_one";
        QTest::newRow("mod sound") << "soundCategory_extrasounds$chat";
        QTest::newRow("future setting") << "somethingNewInTheGame";
        QTest::newRow("sodium") << "quality.weather_quality";
        QTest::newRow("hotbar nonsense") << "key_key.hotbar.x";
        QTest::newRow("empty") << "";
    }
    void aKeyWeHaveNoNameForComesBackRaw()
    {
        QFETCH(QString, key);
        QCOMPARE(friendlyKeyName(key), key);
    }

    void everyRealKeyGetsSomeName()
    {
        const OptionsDocument doc =
            OptionsDocument::parse(Testing::fixture(QStringLiteral("options-1.21.1-modded.txt")), OptionsDocument::Syntax::ColonLines);
        for (const QString& key : doc.keys()) {
            const QString name = friendlyKeyName(key);
            QVERIFY2(!name.isEmpty(), qPrintable(key));
            QVERIFY2(!friendlyValue(key, doc.value(key)).isEmpty(), qPrintable(key));
        }
    }

    // ---- key codes -----------------------------------------------------------------------

    void keyCodes_data()
    {
        QTest::addColumn<QString>("code");
        QTest::addColumn<QString>("text");
        // 1.13 and newer
        QTest::newRow("space") << "key.keyboard.space" << "Space";
        QTest::newRow("letter") << "key.keyboard.w" << "W";
        QTest::newRow("digit") << "key.keyboard.1" << "1";
        QTest::newRow("function key") << "key.keyboard.f5" << "F5";
        QTest::newRow("left shift") << "key.keyboard.left.shift" << "Left Shift";
        QTest::newRow("control") << "key.keyboard.left.control" << "Left Ctrl";
        QTest::newRow("page up") << "key.keyboard.page.up" << "Page Up";
        QTest::newRow("caps lock") << "key.keyboard.caps.lock" << "Caps Lock";
        QTest::newRow("keypad") << "key.keyboard.keypad.7" << "Keypad 7";
        QTest::newRow("keypad plus") << "key.keyboard.keypad.add" << "Keypad +";
        QTest::newRow("grave") << "key.keyboard.grave.accent" << "`";
        QTest::newRow("bracket") << "key.keyboard.left.bracket" << "[";
        QTest::newRow("slash") << "key.keyboard.slash" << "/";
        QTest::newRow("arrow") << "key.keyboard.up" << "Up";
        QTest::newRow("not bound") << "key.keyboard.unknown" << "Not bound";
        QTest::newRow("left button") << "key.mouse.left" << "Left Mouse Button";
        QTest::newRow("right button") << "key.mouse.right" << "Right Mouse Button";
        QTest::newRow("middle button") << "key.mouse.middle" << "Middle Mouse Button";
        QTest::newRow("button 4") << "key.mouse.4" << "Mouse 4";
        QTest::newRow("button 5") << "key.mouse.5" << "Mouse 5";
        QTest::newRow("scancode") << "scancode.86" << "Scan code 86";
        QTest::newRow("modifier") << "key.keyboard.k:CONTROL" << "Ctrl + K";
        QTest::newRow("two modifiers") << "key.keyboard.k:CONTROL,SHIFT" << "Ctrl + Shift + K";
        QTest::newRow("alt") << "key.keyboard.f4:ALT" << "Alt + F4";
        QTest::newRow("no modifier") << "key.keyboard.k:NONE" << "K";
        // 1.12 and older
        QTest::newRow("numeric space") << "57" << "Space";
        QTest::newRow("numeric w") << "17" << "W";
        QTest::newRow("numeric left shift") << "42" << "Left Shift";
        QTest::newRow("numeric left control") << "29" << "Left Ctrl";
        QTest::newRow("numeric f5") << "63" << "F5";
        QTest::newRow("numeric f11") << "87" << "F11";
        QTest::newRow("numeric tab") << "15" << "Tab";
        QTest::newRow("numeric slash") << "53" << "/";
        QTest::newRow("numeric up") << "200" << "Up";
        QTest::newRow("numeric keypad 0") << "82" << "Keypad 0";
        QTest::newRow("numeric not bound") << "0" << "Not bound";
        QTest::newRow("numeric left button") << "-100" << "Left Mouse Button";
        QTest::newRow("numeric right button") << "-99" << "Right Mouse Button";
        QTest::newRow("numeric middle button") << "-98" << "Middle Mouse Button";
        QTest::newRow("numeric button 4") << "-97" << "Mouse 4";
        QTest::newRow("numeric button 5") << "-96" << "Mouse 5";
        QTest::newRow("numeric modifier") << "33:CONTROL" << "Ctrl + F";
        // what we do not understand comes back as written
        QTest::newRow("unknown number") << "9999" << "9999";
        QTest::newRow("gibberish") << "whatever" << "whatever";
        QTest::newRow("empty") << "" << "Not bound";
    }
    void keyCodes()
    {
        QFETCH(QString, code);
        QFETCH(QString, text);
        QCOMPARE(friendlyKeyCode(code), text);
    }

    void theSameKeyReadsTheSameInEitherFormat()
    {
        // the fixtures hold the default binds of 1.12.2 and of 1.21.1: they must read alike
        const OptionsDocument old =
            OptionsDocument::parse(Testing::fixture(QStringLiteral("options-1.12.2.txt")), OptionsDocument::Syntax::ColonLines);
        const OptionsDocument modern =
            OptionsDocument::parse(Testing::fixture(QStringLiteral("options-1.21.1.txt")), OptionsDocument::Syntax::ColonLines);
        for (const char* name : { "attack",
                                  "use",
                                  "forward",
                                  "left",
                                  "back",
                                  "right",
                                  "jump",
                                  "sneak",
                                  "sprint",
                                  "drop",
                                  "inventory",
                                  "chat",
                                  "playerlist",
                                  "pickItem",
                                  "command",
                                  "screenshot",
                                  "togglePerspective",
                                  "fullscreen",
                                  "advancements",
                                  "hotbar.1",
                                  "hotbar.9" }) {
            const QString key = QStringLiteral("key_key.") + QString::fromLatin1(name);
            QVERIFY2(old.contains(key) && modern.contains(key), qPrintable(key));
            QCOMPARE(friendlyKeyCode(old.value(key)), friendlyKeyCode(modern.value(key)));
        }
    }

    // ---- values ---------------------------------------------------------------------------

    void friendlyValues_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QString>("value");
        QTest::addColumn<QString>("text");
        const auto row = [](const char* name, const char* key, const char* value, const char* text) {
            QTest::newRow(name) << QString::fromLatin1(key) << QString::fromLatin1(value) << QString::fromLatin1(text);
        };
        row("fov default", "fov", "0.0", "70");
        row("fov 90", "fov", "0.5", "90");
        row("fov max", "fov", "1.0", "110");
        row("volume", "soundCategory_master", "0.06456953642384106", "6%");
        row("full volume", "soundCategory_music", "1.0", "100%");
        row("sensitivity middle", "mouseSensitivity", "0.5", "100%");
        row("sensitivity top", "mouseSensitivity", "1.0", "200%");
        row("moody", "gamma", "0.0", "Moody");
        row("bright", "gamma", "1.0", "Bright");
        row("gamma between", "gamma", "0.5", "50%");
        row("gui scale auto", "guiScale", "0", "Auto");
        row("gui scale", "guiScale", "3", "3");
        row("unlimited fps", "maxFps", "260", "Unlimited");
        row("fps", "maxFps", "120", "120");
        row("true", "enableVsync", "true", "On");
        row("false", "fullscreen", "false", "Off");
        row("graphics mode", "graphicsMode", "1", "Fancy");
        row("fabulous", "graphicsMode", "2", "Fabulous");
        row("graphics preset", "graphicsPreset", "\"fancy\"", "Fancy");
        row("clouds fancy", "renderClouds", "\"true\"", "Fancy");
        row("clouds off", "renderClouds", "\"false\"", "Off");
        row("clouds fast", "renderClouds", "\"fast\"", "Fast");
        row("clouds on in 1.8", "renderClouds", "true", "On");
        row("main hand", "mainHand", "\"right\"", "Right");
        row("main hand 1.12", "mainHand", "left", "left");
        row("particles", "particles", "2", "Minimal");
        row("attack indicator", "attackIndicator", "2", "Hotbar");
        row("narrator", "narrator", "0", "Off");
        row("smooth lighting numeric", "ao", "2", "Maximum");
        row("smooth lighting boolean", "ao", "true", "On");
        row("language", "lang", "en_us", "English (US)");
        row("old style language", "lang", "de_DE", "German");
        row("unknown language", "lang", "tlh_aa", "tlh_aa");
        row("plain number", "renderDistance", "12", "12");
        row("plain decimal", "chatOpacity", "0.8", "0.8");
        row("empty", "lastServer", "", "(none)");
        row("quoted text", "soundDevice", "\"Speakers\"", "Speakers");
        row("empty pack list", "resourcePacks", "[]", "(none)");
        row("pack list", "resourcePacks", "[\"vanilla\",\"file/Faithful.zip\"]", "Default, Faithful.zip");
        row("long pack list", "resourcePacks", "[\"a\",\"b\",\"c\",\"d\",\"e\",\"f\"]", "a, b, c, d and 2 more");
        row("broken pack list", "resourcePacks", "[\"a\"", "[\"a\"");
        row("key bind", "key_key.jump", "key.keyboard.space", "Space");
        row("unknown bind", "key_whatever", "key.keyboard.unknown", "Not bound");
    }
    void friendlyValues()
    {
        QFETCH(QString, key);
        QFETCH(QString, value);
        QFETCH(QString, text);
        QCOMPARE(friendlyValue(key, value), text);
    }

    // ---- a line per change -----------------------------------------------------------------

    void describeChange_data()
    {
        QTest::addColumn<Change>("change");
        QTest::addColumn<QString>("text");
        const auto row = [](const char* name, const Change& c, const char* text) { QTest::newRow(name) << c << QString::fromLatin1(text); };
        row("fov", option("fov", Category::Video, "0.0", "0.5"), "FOV: 70 to 90");
        row("jump on the new format", option("key_key.jump", Category::Controls, "key.keyboard.space", "key.mouse.4"),
            "Jump: Space to Mouse 4");
        row("jump on the old format", option("key_key.jump", Category::Controls, "57", "-97"), "Jump: Space to Mouse 4");
        row("volume", option("soundCategory_music", Category::Audio, "1.0", "0.5"), "Music volume: 100% to 50%");
        row("toggle", option("enableVsync", Category::Video, "true", "false"), "VSync: On to Off");
        row("language", option("lang", Category::Accessibility, "en_us", "de_de"), "Language: English (US) to German");
        row("skin layer", option("modelPart_hat", Category::Skin, "true", "false"), "Hat layer: On to Off");
        row("main hand", option("mainHand", Category::Skin, "\"right\"", "\"left\""), "Main hand: Right to Left");
        row("packs", option("resourcePacks", Category::ResourcePacks, "[\"vanilla\"]", "[\"vanilla\",\"file/A.zip\"]"),
            "Resource packs: Default to Default, A.zip");
        row("modifier bind",
            option("key_key.craftingtweaks.compress_one", Category::Controls, "key.keyboard.k:CONTROL", "key.keyboard.unknown"),
            "key_key.craftingtweaks.compress_one: Ctrl + K to Not bound");
        // Sodium writes its choices in capitals; they read better as words
        row("unknown key falls back to the raw key",
            change(Files::Sodium, QStringLiteral("quality.weather_quality"), Category::ModSettings, QStringLiteral("\"FANCY\""),
                   QStringLiteral("\"FAST\"")),
            "quality.weather_quality: Fancy to Fast");
        row("capitals with underscores",
            change(Files::Sodium, QStringLiteral("performance.chunk_build_defer_mode"), Category::ModSettings,
                   QStringLiteral("\"ONE_FRAME\""), QStringLiteral("\"ALWAYS\"")),
            "performance.chunk_build_defer_mode: One frame to Always");
        row("iris",
            change(Files::Iris, QStringLiteral("shaderPack"), Category::ModSettings, QStringLiteral("A.zip"), QStringLiteral("B.zip")),
            "Shader pack: A.zip to B.zip");
        Change servers = change(Files::Servers, QString(), Category::ServerList, QStringLiteral("aa"), QStringLiteral("bb"));
        servers.additions = 2;
        row("servers", servers, "Server list: 2 servers added");
        servers.additions = 1;
        row("one server", servers, "Server list: 1 server added");
        servers.additions = 0;
        row("servers without a count", servers, "Server list: updated");
    }
    void describeChange()
    {
        QFETCH(Change, change);
        QFETCH(QString, text);
        QCOMPARE(describe(change), text);
    }

    void describeSkip()
    {
        Skip skip;
        skip.file = Files::Options;
        skip.key = QStringLiteral("key_key.jump");
        skip.category = Category::Controls;
        skip.reason = SkipReason::ShapeMismatch;
        skip.detail = QStringLiteral("This instance writes it as a named key, the shared value is a numeric key code.");
        QCOMPARE(describe(skip), QStringLiteral("Jump: This instance writes it as a named key, the shared value is a numeric key code."));
        skip.detail.clear();
        QCOMPARE(describe(skip), QStringLiteral("Jump: The instance writes this setting in a different way."));
        skip.key.clear();
        skip.file = Files::Iris;
        QCOMPARE(describe(skip), QStringLiteral("config/iris.properties: The instance writes this setting in a different way."));
    }

    void skipReasonsHaveStableCodesAndSentences()
    {
        const SkipReason all[] = { SkipReason::KeyNotInTarget,
                                   SkipReason::FileNotInTarget,
                                   SkipReason::ShapeMismatch,
                                   SkipReason::PackNotInstalled,
                                   SkipReason::ShaderPackNotInstalled,
                                   SkipReason::FileUnparseable,
                                   SkipReason::OutOfRange,
                                   SkipReason::NoMergeHook,
                                   SkipReason::StoreNewer,
                                   SkipReason::NoBaseline };
        QSet<QString> codes;
        QSet<QString> texts;
        for (const SkipReason reason : all) {
            const QString code = skipReasonCode(reason);
            const QString text = skipReasonText(reason);
            QVERIFY(!code.isEmpty());
            QVERIFY(!text.isEmpty());
            QVERIFY(text.endsWith(QLatin1Char('.')));
            QVERIFY2(!codes.contains(code), qPrintable(code));
            QVERIFY2(!texts.contains(text), qPrintable(text));
            codes.insert(code);
            texts.insert(text);
            for (const QChar c : code)
                QVERIFY(c.isLower() || c == QLatin1Char('-'));
        }
        QCOMPARE(skipReasonCode(SkipReason::KeyNotInTarget), QStringLiteral("key-not-in-target"));
        QCOMPARE(skipReasonCode(SkipReason::ShapeMismatch), QStringLiteral("shape-mismatch"));
        QCOMPARE(skipReasonCode(SkipReason::PackNotInstalled), QStringLiteral("pack-not-installed"));
    }

    // ---- counts per category -------------------------------------------------------------

    void aSummaryCountsPerCategoryInTheOrderOfTheSettingsPage()
    {
        Plan plan;
        plan.instance.id = QStringLiteral("a");
        plan.instance.name = QStringLiteral("Instance A");
        plan.changes = { option("soundCategory_music", Category::Audio, "1.0", "0.5"), option("fov", Category::Video, "0.0", "0.5"),
                         option("key_key.jump", Category::Controls, "57", "30"), option("key_key.sneak", Category::Controls, "42", "54"),
                         option("renderDistance", Category::Video, "12", "16") };
        Skip missing;
        missing.file = Files::Options;
        missing.key = QStringLiteral("key_key.mymod.thing");
        missing.category = Category::Controls;
        missing.reason = SkipReason::KeyNotInTarget;
        Skip pack;
        pack.file = Files::Options;
        pack.key = QStringLiteral("resourcePacks");
        pack.category = Category::ResourcePacks;
        pack.reason = SkipReason::PackNotInstalled;
        pack.detail = QStringLiteral("The pack file/Gone.zip is not in this instance's resourcepacks folder.");
        plan.skipped = { missing, pack };

        const PlanSummary summary = summarize(plan);
        QCOMPARE(summary.instance.id, QStringLiteral("a"));
        QCOMPARE(summary.outcome, Outcome::Ok);
        QCOMPARE(summary.totalChanges, 5);
        QCOMPARE(summary.totalSkipped, 2);
        // the settings page lists controls first, then video, audio, resource packs
        QCOMPARE(summary.counts.size(), qsizetype(4));
        QCOMPARE(summary.counts.at(0).category, Category::Controls);
        QCOMPARE(summary.counts.at(0).changes, 2);
        QCOMPARE(summary.counts.at(0).skipped, 1);
        QCOMPARE(summary.counts.at(1).category, Category::Video);
        QCOMPARE(summary.counts.at(1).changes, 2);
        QCOMPARE(summary.counts.at(1).skipped, 0);
        QCOMPARE(summary.counts.at(2).category, Category::Audio);
        QCOMPARE(summary.counts.at(2).changes, 1);
        QCOMPARE(summary.counts.at(3).category, Category::ResourcePacks);
        QCOMPARE(summary.counts.at(3).changes, 0);
        QCOMPARE(summary.counts.at(3).skipped, 1);

        // one readable line per change, in plan order
        QCOMPARE(summary.changeLines, (QStringList{ "Music volume: 100% to 50%", "FOV: 70 to 90", "Jump: Space to A",
                                                    "Sneak: Left Shift to Right Shift", "Render distance: 12 to 16" }));
        QCOMPARE(summary.skipLines.size(), qsizetype(2));
        QVERIFY(summary.skipLines.at(1).contains(QStringLiteral("file/Gone.zip")));
    }

    void aSummaryOfNothingIsEmpty()
    {
        const PlanSummary summary = summarize(Plan());
        QVERIFY(summary.counts.isEmpty());
        QVERIFY(summary.changeLines.isEmpty());
        QVERIFY(summary.skipLines.isEmpty());
        QCOMPARE(summary.totalChanges, 0);
    }

    void aSummaryCarriesTheOutcomeOfAnInstanceThatSitsThisOut()
    {
        Plan plan;
        plan.outcome = Outcome::OptedOut;
        QCOMPARE(summarize(plan).outcome, Outcome::OptedOut);
    }
};

PORTAL_TEST_MAIN(SyncDisplayTest)
#include "SyncDisplay_test.moc"
