// SPDX-License-Identifier: GPL-3.0-only
#include "SyncTestSupport.h"

using namespace Sync;

class SyncRulesTest : public QObject {
    Q_OBJECT

   private slots:
    void categoryTable_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("key");
        QTest::addColumn<int>("category");
        const auto row = [](const char* name, const QString& file, const char* key, Category category) {
            QTest::newRow(name) << file << QString::fromLatin1(key) << int(category);
        };
        const QString o = Files::Options;

        row("bind exact", o, "key_key.attack", Category::Controls);
        row("bind of a mod", o, "key_key.craftingtweaks.compress_one", Category::Controls);
        row("bind with a space", o, "key_Options Gui", Category::Controls);
        row("bare key_ prefix", o, "key_", Category::Controls);
        row("mouse", o, "mouseSensitivity", Category::Controls);
        row("toggle", o, "toggleSprint", Category::Controls);
        row("fov", o, "fov", Category::Video);
        row("render distance", o, "renderDistance", Category::Video);
        row("graphics preset", o, "graphicsPreset", Category::Video);
        row("graphics mode", o, "graphicsMode", Category::Video);
        row("sound master", o, "soundCategory_master", Category::Audio);
        row("sound of a mod", o, "soundCategory_extrasounds$chat", Category::Audio);
        row("directional audio", o, "directionalAudio", Category::Audio);
        row("language", o, "lang", Category::Accessibility);
        row("subtitles", o, "showSubtitles", Category::Accessibility);
        row("chat", o, "chatOpacity", Category::Chat);
        row("secure chat", o, "onlyShowSecureChat", Category::Chat);
        row("skin layer", o, "modelPart_hat", Category::Skin);
        row("main hand", o, "mainHand", Category::Skin);
        row("packs", o, "resourcePacks", Category::ResourcePacks);
        row("of key", Files::OptiFine, "ofFogType", Category::ModSettings);
        row("of zoom key", Files::OptiFine, "key_of.key.zoom", Category::Controls);
        row("of shaders anything", Files::OptiFineShaders, "shadowResMul", Category::ModSettings);
        row("iris shader pack", Files::Iris, "shaderPack", Category::ModSettings);
        row("iris enable", Files::Iris, "enableShaders", Category::ModSettings);
        row("sodium quality", Files::Sodium, "quality.weather_quality", Category::ModSettings);
        row("sodium performance", Files::Sodium, "performance.use_entity_culling", Category::ModSettings);
        row("sodium advanced", Files::Sodium, "advanced.cpu_render_ahead_limit", Category::ModSettings);
        row("servers.dat", Files::Servers, "*", Category::ServerList);

        // these belong to nobody
        row("unknown", o, "somethingTheGameInventedLater", Category::None);
        row("mod toggle", o, "toggleCrawl", Category::None);
        row("case matters", o, "FOV", Category::None);
        row("prefix needs its underscore", o, "keyboardLayout", Category::None);
        row("sodium debug", Files::Sodium, "debug.terrain_sorting_enabled", Category::None);
        row("iris debug", Files::Iris, "enableDebugOptions", Category::None);
        row("servers.dat has no keys", Files::Servers, "anything", Category::None);
        row("unknown file", QStringLiteral("config/other.json"), "quality.x", Category::None);
        row("key in the wrong file", Files::Iris, "fov", Category::None);
    }
    void categoryTable()
    {
        QFETCH(QString, file);
        QFETCH(QString, key);
        QFETCH(int, category);
        QCOMPARE(int(categoryFor(file, key)), category);
    }

    void denyList_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("key");
        QTest::addColumn<int>("reason");
        const auto row = [](const char* key, DenyReason reason, const QString& file = Files::Options) {
            QTest::newRow(key) << file << QString::fromLatin1(key) << int(reason);
        };
        row("version", DenyReason::DataVersion);
        row("lastServer", DenyReason::Session);
        row("startedCleanly", DenyReason::Session);
        row("incompatibleResourcePacks", DenyReason::Session);
        row("telemetryOptInExtra", DenyReason::Telemetry);
        row("snooperEnabled", DenyReason::Telemetry);
        row("onboardAccessibility", DenyReason::Onboarding);
        row("tutorialStep", DenyReason::Onboarding);
        row("skipMultiplayerWarning", DenyReason::Onboarding);
        row("joinedFirstServer", DenyReason::Onboarding);
        row("soundDevice", DenyReason::MachineSpecific);
        row("fullscreenResolution", DenyReason::MachineSpecific);
        row("overrideWidth", DenyReason::MachineSpecific);
        row("preferredGraphicsBackend", DenyReason::MachineSpecific);
        row("syncChunkWrites", DenyReason::MachineSpecific);
        row("streamPreferredServer", DenyReason::AccountSpecific);
        row("streamKbps", DenyReason::AccountSpecific);
        row("ofFullscreenMode", DenyReason::MachineSpecific, Files::OptiFine);
        row("disableUpdateMessage", DenyReason::Onboarding, Files::Iris);
        row("notifications.has_seen_donation_prompt", DenyReason::Onboarding, Files::Sodium);
    }
    void denyList()
    {
        QFETCH(QString, file);
        QFETCH(QString, key);
        QFETCH(int, reason);
        QCOMPARE(int(denyReason(file, key)), reason);
        // denied keys are in no category, so no code path can pick them up by mistake
        QCOMPARE(categoryFor(file, key), Category::None);
    }

    void ordinaryKeysAreNotDenied()
    {
        for (const char* key : { "fov", "key_key.jump", "lang", "resourcePacks", "toggleCrawl" })
            QCOMPARE(denyReason(Files::Options, QString::fromLatin1(key)), DenyReason::NotDenied);
    }

    void thePrefixesTheTaskNamesAreInTheTable()
    {
        QCOMPARE(categoryFor(Files::Options, QStringLiteral("key_anything.at.all")), Category::Controls);
        QCOMPARE(categoryFor(Files::Options, QStringLiteral("soundCategory_anything")), Category::Audio);
        QCOMPARE(categoryFor(Files::Options, QStringLiteral("modelPart_anything")), Category::Skin);
    }

    void everyKeyInTheRealFilesEndsUpSomewhereSensible()
    {
        QSet<QString> unknown;
        QSet<QString> denied;
        QSet<QString> sorted;
        const QStringList names = { "options-1.8.9.txt",  "options-1.12.2.txt", "options-1.20.1.txt",       "options-1.21.1.txt",
                                    "options-26.1.2.txt", "options-26.2.txt",   "options-1.21.1-modded.txt" };
        for (const QString& name : names) {
            const OptionsDocument doc = OptionsDocument::parse(Testing::fixture(name), OptionsDocument::Syntax::ColonLines);
            QVERIFY(!doc.keys().isEmpty());
            for (const QString& key : doc.keys()) {
                if (denyReason(Files::Options, key) != DenyReason::NotDenied)
                    denied.insert(key);
                else if (categoryFor(Files::Options, key) == Category::None)
                    unknown.insert(key);
                else
                    sorted.insert(key);
            }
        }
        // what we choose not to know about: per-world or per-install values, and one mod's toggle
        QStringList unknownList(unknown.cbegin(), unknown.cend());
        unknownList.sort();
        QCOMPARE(unknownList, (QStringList{ "allowBlockAlternatives", "difficulty", "enableWeakAttacks", "saturation", "toggleCrawl" }));
        QVERIFY(denied.contains(QStringLiteral("version")));
        QVERIFY(denied.contains(QStringLiteral("lastServer")));
        QVERIFY(sorted.size() > 400);
    }

    void categoriesAreIndependentBits()
    {
        int seen = 0;
        for (const Category category : categoryOrder()) {
            const int bit = int(category);
            QVERIFY(bit != 0);
            QCOMPARE(bit & (bit - 1), 0);  // one bit each
            QCOMPARE(seen & bit, 0);
            seen |= bit;
        }
        QCOMPARE(seen, allCategories().toInt());
        QCOMPARE(categoryOrder().size(), qsizetype(9));
    }

    void categoryInfosAreReadyForAUi()
    {
        const QList<CategoryInfo> infos = categoryInfos();
        QCOMPARE(infos.size(), categoryOrder().size());
        QSet<QString> ids;
        QSet<QString> names;
        for (qsizetype i = 0; i < infos.size(); ++i) {
            const CategoryInfo& info = infos.at(i);
            QCOMPARE(info.category, categoryOrder().at(i));
            QCOMPARE(info.id, categoryId(info.category));
            QCOMPARE(categoryFromId(info.id), info.category);
            QVERIFY(!info.id.isEmpty());
            QVERIFY(!info.name.isEmpty());
            QVERIFY(info.description.size() > 20);
            QVERIFY2(info.description.size() < 120, qPrintable(info.description));
            QVERIFY(!info.description.contains(QLatin1Char('\n')));
            QVERIFY(!info.name.contains(QChar(0x2014)));
            QVERIFY(!info.description.contains(QChar(0x2014)));
            QVERIFY(!ids.contains(info.id));
            QVERIFY(!names.contains(info.name));
            ids.insert(info.id);
            names.insert(info.name);
            QCOMPARE(categoryInfo(info.category).name, info.name);
        }
    }

    void categoryKeysAreStable()
    {
        // these end up in the store and in the launcher's settings: they must never change
        QCOMPARE(categoryId(Category::Controls), QStringLiteral("controls"));
        QCOMPARE(categoryId(Category::Video), QStringLiteral("video"));
        QCOMPARE(categoryId(Category::Audio), QStringLiteral("audio"));
        QCOMPARE(categoryId(Category::Accessibility), QStringLiteral("accessibility"));
        QCOMPARE(categoryId(Category::Chat), QStringLiteral("chat"));
        QCOMPARE(categoryId(Category::Skin), QStringLiteral("skin"));
        QCOMPARE(categoryId(Category::ResourcePacks), QStringLiteral("resource-packs"));
        QCOMPARE(categoryId(Category::ModSettings), QStringLiteral("mod-settings"));
        QCOMPARE(categoryId(Category::ServerList), QStringLiteral("server-list"));
        QCOMPARE(categoryFromId(QStringLiteral("nonsense")), Category::None);
        QCOMPARE(categoryInfo(Category::None).id, QString());
    }

    void thereAreSixSyncFilesAndOptionsComesFirst()
    {
        const QList<SyncFile>& files = syncFiles();
        QCOMPARE(files.size(), qsizetype(6));
        QCOMPARE(files.first().path, QStringLiteral("options.txt"));
        QVERIFY(findSyncFile(QStringLiteral("servers.dat"))->wholeFile);
        QVERIFY(!findSyncFile(QStringLiteral("options.txt"))->wholeFile);
        QCOMPARE(findSyncFile(QStringLiteral("config/sodium-options.json"))->syntax, OptionsDocument::Syntax::Json);
        QCOMPARE(findSyncFile(QStringLiteral("config/iris.properties"))->syntax, OptionsDocument::Syntax::Properties);
        QCOMPARE(findSyncFile(QStringLiteral("optionsof.txt"))->syntax, OptionsDocument::Syntax::ColonLines);
        QVERIFY(findSyncFile(QStringLiteral("nope.txt")) == nullptr);
    }

    void eachFileKnowsWhichCategoriesLiveInIt()
    {
        QCOMPARE(categoriesOfFile(Files::Options), Category::Controls | Category::Video | Category::Audio | Category::Accessibility |
                                                       Category::Chat | Category::Skin | Category::ResourcePacks);
        QCOMPARE(categoriesOfFile(Files::OptiFine), Category::ModSettings | Category::Controls);
        QCOMPARE(categoriesOfFile(Files::OptiFineShaders), Categories(Category::ModSettings));
        QCOMPARE(categoriesOfFile(Files::Iris), Categories(Category::ModSettings));
        QCOMPARE(categoriesOfFile(Files::Sodium), Categories(Category::ModSettings));
        QCOMPARE(categoriesOfFile(Files::Servers), Categories(Category::ServerList));
        QCOMPARE(categoriesOfFile(QStringLiteral("something/else.txt")), Categories());
    }

    void legacyVersions_data()
    {
        QTest::addColumn<QString>("version");
        QTest::addColumn<bool>("legacy");
        QTest::newRow("1.8.9") << "1.8.9" << true;
        QTest::newRow("1.12.2") << "1.12.2" << true;
        QTest::newRow("1.7.10") << "1.7.10" << true;
        QTest::newRow("1.13") << "1.13" << false;
        QTest::newRow("1.13.2") << "1.13.2" << false;
        QTest::newRow("1.14.4-pre3") << "1.14.4-pre3" << false;
        QTest::newRow("1.20.1") << "1.20.1" << false;
        QTest::newRow("1.21.11") << "1.21.11" << false;
        QTest::newRow("26.1.2") << "26.1.2" << false;
        QTest::newRow("26.2") << "26.2" << false;
        QTest::newRow("beta") << "b1.7.3" << true;
        QTest::newRow("alpha") << "a1.2.6" << true;
        QTest::newRow("snapshot before 1.13") << "17w42a" << true;
        QTest::newRow("first 1.13 snapshot") << "17w43a" << false;
        QTest::newRow("recent snapshot") << "24w14a" << false;
        QTest::newRow("unknown") << "" << false;
        QTest::newRow("padded") << " 1.12.2 " << true;
    }
    void legacyVersions()
    {
        QFETCH(QString, version);
        QFETCH(bool, legacy);
        QCOMPARE(isLegacyVersion(version), legacy);
    }

    void whatTheGameTakesDependsOnItsVersion()
    {
        QVERIFY(!readsFastClouds(QStringLiteral("1.7.10")));
        QVERIFY(readsFastClouds(QStringLiteral("1.8.9")));
        QVERIFY(readsFastClouds(QStringLiteral("1.18.2")));
        QVERIFY(!readsFastClouds(QString()));

        QVERIFY(!resetsOutOfRange(QStringLiteral("1.18.2")));
        QVERIFY(!resetsOutOfRange(QStringLiteral("22w11a")));
        QVERIFY(resetsOutOfRange(QStringLiteral("22w12a")));
        QVERIFY(resetsOutOfRange(QStringLiteral("1.19")));
        QVERIFY(resetsOutOfRange(QStringLiteral("26.2")));
        QVERIFY(resetsOutOfRange(QString()));
    }

    void configWorksOutWhatAnInstanceTakesPartIn()
    {
        Config config;
        QCOMPARE(config.categoriesFor(QStringLiteral("a")), allCategories());
        config.enabled = Category::Controls | Category::Video | Category::Audio;
        config.categoryOptOuts.insert(QStringLiteral("b"), Category::Audio | Category::Chat);
        QCOMPARE(config.categoriesFor(QStringLiteral("a")), Category::Controls | Category::Video | Category::Audio);
        QCOMPARE(config.categoriesFor(QStringLiteral("b")), Category::Controls | Category::Video);
        QCOMPARE(config.categoriesFor(QStringLiteral("c")), Category::Controls | Category::Video | Category::Audio);
    }
};

PORTAL_TEST_MAIN(SyncRulesTest)
#include "SyncRules_test.moc"
