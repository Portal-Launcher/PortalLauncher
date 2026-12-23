// SPDX-License-Identifier: GPL-3.0-only
#include <QElapsedTimer>
#include <QTest>

#include "logs/CrashAnalyzer.h"

using CrashAnalyzer::analyze;

class CrashAnalyzerTest : public QObject {
    Q_OBJECT
   private slots:
    void test_cleanLogHasNoFindings()
    {
        const auto findings = analyze(QStringLiteral(
            "[12:00:00] [main/INFO]: Loading Minecraft 1.21.1\n"
            "[12:00:05] [Render thread/INFO]: Sound engine started\n"
            "[12:00:09] [Render thread/INFO]: Created: 1024x512 textures-atlas\n"));
        QVERIFY(findings.isEmpty());
    }

    void test_outOfMemory()
    {
        const auto findings = analyze(QStringLiteral(
            "[12:00:09] [Server thread/ERROR]: Encountered an unexpected exception\n"
            "java.lang.OutOfMemoryError: Java heap space\n"
            "\tat net.minecraft.world.chunk.ChunkSection.<init>(ChunkSection.java:21)\n"));
        QCOMPARE(findings.size(), 1);
        QVERIFY(findings[0].title.contains("memory"));
    }

    void test_wrongJavaVersion()
    {
        const auto findings = analyze(QStringLiteral(
            "Error: LinkageError occurred while loading main class net.fabricmc.loader.impl.launch.knot.KnotClient\n"
            "\tjava.lang.UnsupportedClassVersionError: net/fabricmc/loader/impl/launch/knot/KnotClient has been "
            "compiled by a more recent version of the Java Runtime (class file version 65.0), this version of the "
            "Java Runtime only recognizes class file versions up to 61.0\n"));
        QCOMPARE(findings.size(), 1);
        // class file 65 = Java 21
        QVERIFY(findings[0].explanation.contains("Java 21"));
    }

    void test_mixinFailureNamesTheMod()
    {
        const auto findings = analyze(QStringLiteral(
            "org.spongepowered.asm.mixin.throwables.MixinApplyError: Mixin apply for mod sodium_extra failed "
            "sodium-extra.mixins.json:MixinWorldRenderer from mod sodium_extra -> net.minecraft.class_761: Unable to "
            "locate obfuscation mapping\n"));
        QCOMPARE(findings.size(), 1);
        QVERIFY(findings[0].culprits.contains(QStringLiteral("sodium_extra")));
    }

    void test_fabricMissingDependency()
    {
        const auto findings = analyze(QStringLiteral(
            "net.fabricmc.loader.impl.FormattedException: Some of your mods are incompatible with the game or each "
            "other!\nA potential solution has been determined:\n"
            "Mod 'Sodium Extra' (sodium-extra) 0.5.4+mc1.20.4 requires version 0.5.8 or later of 'Sodium' (sodium), "
            "but only the wrong version is present: 0.5.3+mc1.20.4!\n"));
        QCOMPARE(findings.size(), 1);
        QVERIFY(findings[0].title.contains(QStringLiteral("Sodium")));
        QVERIFY(findings[0].culprits.contains(QStringLiteral("sodium-extra")));
    }

    void test_forgeMissingDependency()
    {
        const auto findings = analyze(QStringLiteral(
            "Missing or unsupported mandatory dependencies:\n"
            "\tMod ID: 'geckolib', Requested by: 'ironsspellbooks', Expected range: '[4.2.1,)', Actual version: "
            "'[MISSING]'\n"));
        QCOMPARE(findings.size(), 1);
        QVERIFY(findings[0].title.contains(QStringLiteral("geckolib")));
        QVERIFY(findings[0].culprits.contains(QStringLiteral("ironsspellbooks")));
    }

    // ---- What mods ask for, in the words of each loader --------------------
    // Lines marked with an issue are copied from it; the others are the loader's own wording, filled in.

    void test_aMissingModIsNamedOnEveryLoader_data()
    {
        QTest::addColumn<QString>("log");
        QTest::addColumn<QString>("id");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("minimum");
        QTest::addColumn<QString>("requester");

        // github.com/Sweenus/simplytooltips/issues/14
        QTest::newRow("fabric, id only")
            << QStringLiteral(" - Mod 'Simply Bows' (simplybows) 0.1.2 requires any version of simplytooltips, which is missing!\n")
            << "simplytooltips" << "simplytooltips" << "" << "Simply Bows";
        QTest::newRow("fabric, id only with a version")
            << QStringLiteral(
                   "\t - Mod 'Farmer's Delight' (farmersdelight) 2.0 requires version 0.90.0 or later of fabric-api, which is missing!\n")
            << "fabric-api" << "Fabric API" << "0.90.0" << "Farmer's Delight";
        QTest::newRow("fabric 0.11")
            << QStringLiteral(" - Mod 'Roughly Enough Items' (roughlyenoughitems) requires any version of mod fabric, which is missing!\n")
            << "fabric-api" << "Fabric API" << "" << "Roughly Enough Items";
        QTest::newRow("fabric before 0.10") << QStringLiteral(
                                                   "net.fabricmc.loader.discovery.ModResolutionException: Could not find required mod: rei "
                                                   "requires {cloth-config2 @ [>=1.2.0]}\n")
                                            << "cloth-config2" << "cloth-config2" << "1.2.0" << "rei";
        QTest::newRow("quilt") << QStringLiteral("Mod Menu requires any version of quilted_fabric_api, which is missing!\n")
                               << "quilted_fabric_api"
                               << "Quilted Fabric API" << "" << "Mod Menu";
        QTest::newRow("quilt, a range")
            << QStringLiteral(
                   "Mod Menu requires at least version 7.0.0 or any newer version of some.group:cloth-config, which is missing!\n")
            << "cloth-config" << "cloth-config" << "7.0.0" << "Mod Menu";
        // github.com/PorcupineStudios/ModernMiddleEarth_TARDIS/issues/182
        QTest::newRow("neoforge report") << QStringLiteral(
                                                "Failure message: Mod regions_unexplored requires lithostitched 1.8.0 or above\n")
                                         << "lithostitched"
                                         << "lithostitched" << "1.8.0" << "regions_unexplored";
        // github.com/xGabou/Oculus-for-SimpleClouds/issues/18
        QTest::newRow("neoforge, any version") << QStringLiteral("Failure message: Mod sereneseasonsplus requires gaboulibs any\n")
                                               << "gaboulibs" << "gaboulibs" << ""
                                               << "sereneseasonsplus";
        QTest::newRow("neoforge, color codes")
            << QStringLiteral(
                   "\t- Mod \u00A7ecreate\u00A7r requires \u00A76flywheel\u00A7r \u00A7o1.0.0 or above\u00A7r\n\u00A77Currently, "
                   "\u00A76flywheel\u00A7r\u00A77 is \u00A7o\u00A7nnot installed\u00A7r\n")
            << "flywheel" << "flywheel" << "1.0.0" << "create";
        QTest::newRow("neoforge, color codes lost to the encoding")
            << QStringLiteral(
                   "Mod \uFFFDecreate\uFFFDr requires \uFFFD6flywheel\uFFFDr \uFFFDo1.0.0 or above\uFFFDr\n\uFFFD7Currently, "
                   "\uFFFD6flywheel\uFFFDr\uFFFD7 is \uFFFDo\uFFFDnnot installed\n")
            << "flywheel" << "flywheel" << "1.0.0" << "create";
        QTest::newRow("forge, a language mod") << QStringLiteral(
                                                      "Mod File /mods/thing-1.0.jar needs language provider kotlinforforge:4.10.0 or above "
                                                      "to load\n\u00A77We have found none\n")
                                               << "kotlinforforge"
                                               << "Kotlin for Forge" << "4.10.0" << "thing-1.0.jar";
        // github.com/AlexModGuy/AlexsCaves/issues/1097
        QTest::newRow("forge log")
            << QStringLiteral("Mod ID: 'citadel', Requested by: 'alexscaves', Expected range: '[2.5.3,)', Actual version: '[MISSING]'\n")
            << "citadel"
            << "citadel" << "2.5.3" << "alexscaves";
        // github.com/ForestryMC/Binnie/issues/652
        QTest::newRow("forge 1.12")
            << QStringLiteral(
                   "net.minecraftforge.fml.common.MissingModsException: Mod forestry (Forestry) requires [binniecore@[2.5.1.184,)]\n")
            << "binniecore"
            << "binniecore" << "2.5.1.184" << "Forestry";
        // github.com/trentech/StackBan/issues/23
        QTest::newRow("forge 1.12, any version")
            << QStringLiteral("net.minecraftforge.fml.common.MissingModsException: Mod stackban (StackBan) requires [pjc]\n") << "pjc"
            << "pjc" << "" << "StackBan";
    }

    void test_aMissingModIsNamedOnEveryLoader()
    {
        QFETCH(QString, log);
        QFETCH(QString, id);
        QFETCH(QString, name);
        QFETCH(QString, minimum);
        QFETCH(QString, requester);
        const auto findings = analyze(log);
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].kind, QStringLiteral("dependency"));
        QCOMPARE(findings[0].title, name + QStringLiteral(" is missing"));
        QCOMPARE(findings[0].requirements.size(), 1);
        const auto& need = findings[0].requirements[0];
        QCOMPARE(need.id, id);
        QCOMPARE(need.name, name);
        QCOMPARE(need.minimum, minimum);
        QCOMPARE(need.requesterName, requester);
        QVERIFY(need.present.isEmpty());
        QVERIFY(findings[0].explanation.startsWith(requester + QStringLiteral(" needs ")));
    }

    void test_aModThatIsThereInTheWrongVersion_data()
    {
        QTest::addColumn<QString>("log");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("present");

        QTest::newRow("fabric 0.11")
            << QStringLiteral(
                   " - Mod 'A' (a-mod) requires version 2.0 or later of mod 'B' (b-mod), but a non-matching version is present: 1.4!\n")
            << "B is too old" << "1.4";
        QTest::newRow("newer than it may be")
            << QStringLiteral("\tMod ID: 'curios', Requested by: 'artifacts', Expected range: '[9.0.4,10)', Actual version: '11.1.0'\n")
            << "curios is the wrong version"
            << "11.1.0";
        QTest::newRow("neoforge") << QStringLiteral(
                                         "Mod \u00A7ecreate\u00A7r requires \u00A76flywheel\u00A7r \u00A7o1.0.0 or "
                                         "above\u00A7r\n\u00A77Currently, \u00A76flywheel\u00A7r\u00A77 is \u00A7o0.9.1\u00A7r\n")
                                  << "flywheel is too old" << "0.9.1";
        QTest::newRow("neoforge, optional") << QStringLiteral("Mod create only supports jei 19.0 or above\nCurrently, jei is 15.2\n")
                                            << "jei is too old" << "15.2";
        QTest::newRow("quilt") << QStringLiteral(
                                      "Mod Menu requires version [7.0.0,8.0.0) of cloth-config, but only wrong versions are present:\n\n- "
                                      "version 6.1.0 from <mods>/cloth.jar\n")
                               << "cloth-config is too old" << "6.1.0";
        QTest::newRow("forge 1.12") << QStringLiteral(
                                           "net.minecraftforge.fml.common.MissingModsException: Mod tconstruct (Tinkers' Construct) "
                                           "requires [mantle@[1.3.3.49,)]\nMissing Mods:\n\tmantle : need [1.3.3.49,): have 1.3.1\n")
                                    << "mantle is too old" << "1.3.1";
        QTest::newRow("fabric, there but not usable") << QStringLiteral(
                                                             " - Mod 'A' (a-mod) 1.0 requires any version of mod 'B' (b-mod), which is "
                                                             "disabled for this environment (client/server only)!\n")
                                                      << "B is the wrong version" << "";
    }

    void test_aModThatIsThereInTheWrongVersion()
    {
        QFETCH(QString, log);
        QFETCH(QString, title);
        QFETCH(QString, present);
        const auto findings = analyze(log);
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].title, title);
        QCOMPARE(findings[0].requirements.size(), 1);
        QCOMPARE(findings[0].requirements[0].present, present);
    }

    void test_aVersionThatIsTooNewIsToldTheWholeRange()
    {
        const auto findings = analyze(
            QStringLiteral("\tMod ID: 'curios', Requested by: 'artifacts', Expected range: '[9.0.4,10)', Actual version: '11.1.0'\n"));
        QCOMPARE(findings.size(), 1);
        QVERIFY(findings[0].explanation.startsWith(
            QStringLiteral("artifacts needs curios 9.0.4 up to, but not, 10, and this instance has 11.1.0.")));
    }

    void test_aLoaderThatIsNotThereIsNotAVersionProblem()
    {
        const auto findings =
            analyze(QStringLiteral("\tMod ID: 'forge', Requested by: 'jei', Expected range: '[47,)', Actual version: '[MISSING]'\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].title, QStringLiteral("jei is made for Forge"));
        QVERIFY(findings[0].requirements.isEmpty());
    }

    void test_neoForgesLogOfAClash()
    {
        const auto findings =
            analyze(QStringLiteral("Incompatibilities between mods:\n\tMod 'embeddium' is incompatible with 'sodium', versions: '[0,)'; "
                                   "Version found: '0.6.0'\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].title, QStringLiteral("embeddium and sodium do not work together"));
        QVERIFY(findings[0].explanation.endsWith("incompatible with sodium, and this instance has 0.6.0."));
    }

    void test_oldForgeSaysWhetherTheModIsThere()
    {
        const auto wrong = analyze(
            QStringLiteral("The mod TConstruct (Tinkers' Construct) requires mod versions [Mantle@[1.7.10-0.3.2,)] to be available\n"));
        QCOMPARE(wrong.size(), 1);
        QCOMPARE(wrong[0].title, QStringLiteral("Mantle is the wrong version"));
        const auto missing = analyze(QStringLiteral("The mod TConstruct (Tinkers' Construct) requires mods [Mantle] to be available\n"));
        QCOMPARE(missing.size(), 1);
        QCOMPARE(missing[0].title, QStringLiteral("Mantle is missing"));
    }

    void test_forgesJavaFeature()
    {
        const auto findings =
            analyze(QStringLiteral("\t- Some Mod (somemod) is missing a feature it requires to run\n\u00A77It requires "
                                   "javaVersion 21 or above but 17 is available\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].kind, QStringLiteral("java"));
        QCOMPARE(findings[0].javaNeeded, 21);
        QVERIFY(findings[0].explanation.startsWith("Some Mod needs Java 21"));
    }

    void test_whatPlayersSayIsNoFinding()
    {
        QVERIFY(analyze(QStringLiteral("[Render thread/INFO]: [CHAT] <bob> Create requires version 6 of flywheel, which is missing\n"))
                    .isEmpty());
    }

    void test_theChatIsLeftOut_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<bool>("chat");
        const QString words = QStringLiteral("Mod 'Some Mod' (some-mod) 1.0 requires any version of other-mod, which is missing!");
        const auto row = [&words](const char* name, const QString& before, bool chat) { QTest::newRow(name) << before + words << chat; };
        row("vanilla", "[14:31:52] [Render thread/INFO]: [CHAT] ", true);
        row("vanilla, from a server", "[14:31:52] [Render thread/INFO]: [System] [CHAT] ", true);
        row("vanilla, by a player", "[14:31:52] [Render thread/INFO]: [Not Secure] [CHAT] <Sam> ", true);
        row("Fabric", "[14:31:52] [Render thread/INFO] (Minecraft) [System] [CHAT] ", true);
        row("NeoForge", "[23Dec2026 14:31:52.123] [Render thread/INFO] [net.minecraft.client.gui.components.ChatComponent/]: [CHAT] ", true);
        row("old Forge", "[14:31:52] [Client thread/INFO] [minecraft/GuiNewChat]: [CHAT] ", true);
        row("the oldest", "2013-07-01 14:31:52 [CLIENT] [INFO] [CHAT] ", true);
        row("the world's side", "[14:31:52] [Server thread/INFO]: <Sam> ", true);
        row("the world's side, unsigned", "[14:31:52] [Server thread/INFO]: [Not Secure] <Sam> ", true);
        row("the world's side on Fabric", "[14:31:52] [Server thread/INFO] (Minecraft) <Sam> ", true);
        row("the loader", "[14:31:52] [main/ERROR]: ", false);
        row("the loader on Fabric", "[14:31:52] [main/ERROR] (FabricLoader) ", false);
        row("the loader's own list", "\t - ", false);
        row("the loader, about the chat", "[14:31:52] [main/ERROR]: Beside [CHAT] and <Sam>: ", false);
    }
    void test_theChatIsLeftOut()
    {
        QFETCH(QString, line);
        QFETCH(bool, chat);
        const QString before = QStringLiteral("[14:31:51] [main/INFO]: Loading\n");
        const QString after = QStringLiteral("\n[14:31:53] [main/INFO]: Done\n");
        QCOMPARE(CrashAnalyzer::withoutChat(before + line + after), chat ? before + after.mid(1) : before + line + after);
        QCOMPARE(analyze(before + line + after).isEmpty(), chat);
        QCOMPARE(CrashAnalyzer::withoutChat(line), chat ? QString() : line);
    }

    void test_theChatEndsNoRun()
    {
        const QString error = QStringLiteral("Reported exception thrown!");
        QVERIFY(CrashAnalyzer::endsInError("[14:31:52] [Render thread/FATAL]: " + error));
        QVERIFY(!CrashAnalyzer::endsInError("[14:31:52] [Render thread/INFO]: [CHAT] <Sam> " + error));
        QVERIFY(CrashAnalyzer::endsInError("[14:31:52] [Render thread/FATAL]: " + error + "\n[14:31:52] [Render thread/INFO]: [CHAT] <Sam> Stopping!"));
    }

    void test_onlyTheGameSaysGoodbye()
    {
        const auto left = [](const QString& line) { return CrashAnalyzer::withoutChat(line).contains("Stopping!"); };
        QVERIFY(left("[14:31:52] [Render thread/INFO]: Stopping!\n"));
        QVERIFY(left("[14:31:52] [Render thread/INFO] (Minecraft) Stopping!\r\n"));
        QVERIFY(!left("[14:31:52] [Render thread/INFO]: [CHAT] <Sam> Stopping!\n"));
        QVERIFY(!left("[14:31:52] [Render thread/INFO] (Minecraft) [CHAT] <Sam> Stopping!\r\n"));
    }

    void test_versionsAreToldInPlainWords_data()
    {
        QTest::addColumn<QString>("range");
        QTest::addColumn<QString>("said");
        QTest::addColumn<QString>("minimum");
        QTest::newRow("series") << "any 0.5.x version" << "Sodium 0.5.x," << "";
        QTest::newRow("one") << "version 0.5.3" << "Sodium 0.5.3," << "";
        QTest::newRow("two ends") << "any version between 1.21.2- (inclusive) and 1.21.4 (exclusive)"
                                  << "Sodium 1.21.2 up to, but not, 1.21.4," << "1.21.2";
        QTest::newRow("both count") << "any version between 1 (inclusive) and 2 (inclusive)" << "Sodium 1 to 2," << "1";
        QTest::newRow("after") << "any version after 3.0" << "Sodium newer than 3.0," << "3.0";
        QTest::newRow("before") << "any version before 3.0" << "Sodium older than 3.0," << "";
        QTest::newRow("two series") << "any 0.5.x version or any 0.6.x version" << "Sodium 0.5.x or 0.6.x," << "";
        QTest::newRow("either") << "version 1.0 or later or version 0.5" << "Sodium 1.0 or later or version 0.5," << "";
    }

    void test_versionsAreToldInPlainWords()
    {
        QFETCH(QString, range);
        QFETCH(QString, said);
        QFETCH(QString, minimum);
        const auto findings =
            analyze(QStringLiteral("Mod 'A' (a-mod) 1.0 requires %1 of 'Sodium' (sodium), which is missing!\n").arg(range));
        QCOMPARE(findings.size(), 1);
        QVERIFY2(findings[0].explanation.startsWith("A needs " + said), qPrintable(findings[0].explanation));
        QCOMPARE(findings[0].requirements[0].minimum, minimum);
    }

    void test_forgesOwnRangesAreToldInPlainWords()
    {
        const auto findings = analyze(QStringLiteral("Failure message: Mod a requires b 1.0 or above, and below 2.0\n"));
        QCOMPARE(findings.size(), 1);
        QVERIFY2(findings[0].explanation.startsWith("a needs b 1.0 up to, but not, 2.0,"), qPrintable(findings[0].explanation));
    }

    void test_aPieceOfFabricApiGetsFabricApi()
    {
        const auto findings = analyze(
            QStringLiteral("Mod 'A' (a-mod) 1.0 requires version 0.4.0 or later of fabric-resource-loader-v0, which is missing!\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].title, QStringLiteral("Fabric API is missing or too old"));
        QCOMPARE(findings[0].requirements[0].id, QStringLiteral("fabric-api"));
        QCOMPARE(findings[0].requirements[0].name, QStringLiteral("Fabric API"));
        QVERIFY(findings[0].requirements[0].minimum.isEmpty());
    }

    void test_aPieceOfFabricApiInTheWrongVersion()
    {
        const auto findings =
            analyze(QStringLiteral("Mod 'A' (a-mod) 1.0 requires version 3.0.0 or later of mod 'Fabric Networking API (v1)' "
                                   "(fabric-networking-api-v1), but only the wrong version is present: 2.1.0!\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].title, QStringLiteral("Fabric API is the wrong version"));
        QVERIFY(findings[0].explanation.startsWith("A needs another version of fabric-networking-api-v1, which is a part of Fabric API."));
        QCOMPARE(findings[0].requirements[0].id, QStringLiteral("fabric-api"));
        QVERIFY(findings[0].requirements[0].present.isEmpty());
    }

    void test_quiltNamesTheModsItCounted()
    {
        const auto findings = analyze(QStringLiteral(
            "3 mods requires any version of cloth-config, which is missing!\n\nMod Menu is loaded from <mods>/modmenu.jar\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].requirements[0].requesterName, QStringLiteral("Mod Menu"));
    }

    void test_theNewestJavaAskedForWins()
    {
        const auto findings = analyze(QStringLiteral(
            "Mod 'A' (a-mod) 1.0 requires version 17 or later of 'OpenJDK' (java), but only the wrong version is present: 8!\n"
            "Mod 'B' (b-mod) 1.0 requires version 21 or later of 'OpenJDK' (java), but only the wrong version is present: 8!\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].javaNeeded, 21);
    }

    void test_aLibraryModsCarryInTwoVersions()
    {
        const auto findings = analyze(QStringLiteral(
            "Some mods have requested conflicting versions of: \u00A76com.example:lib\u00A7r. Requested by: \u00A7eone\u00A7r - "
            "\u00A74[1.0,2.0)\u00A74 - \u00A721.5\u00A72, \u00A7etwo\u00A7r - \u00A74[2.0,)\u00A74 - \u00A722.1\u00A72.\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].title, QStringLiteral("Some mods want different versions of com.example:lib"));
        QCOMPARE(findings[0].culprits, QStringList({ "one", "two" }));
        QVERIFY(findings[0].requirements.isEmpty());
    }

    void test_severalMissingModsAreOneFinding()
    {
        const auto findings =
            analyze(QStringLiteral("Mod 'A' (a-mod) 1.0 requires any version of one, which is missing!\nMod 'A' (a-mod) 1.0 requires any "
                                   "version of two, which is missing!\n"
                                   "Mod 'B' (b-mod) 1.0 requires any version of one, which is missing!\nMod 'A' (a-mod) 1.0 requires any "
                                   "version of one, which is missing!\n"
                                   "net.minecraftforge.fml.common.MissingModsException: Mod c (C) requires [three@[1.0,2.0), four]\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].title, QStringLiteral("Missing or outdated required mods: one, two, three, four"));
        QCOMPARE(findings[0].requirements.size(), 5);
        QCOMPARE(findings[0].requirements[3].minimum, QStringLiteral("1.0"));
        QCOMPARE(findings[0].culprits, QStringList({ "a-mod", "b-mod", "c" }));
    }

    // Minecraft, the loader and Java are asked for in the same words, and none of them is a mod to get.
    void test_theGameTheLoaderAndJavaAreNotMods_data()
    {
        QTest::addColumn<QString>("log");
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("said");
        QTest::addColumn<int>("java");

        // github.com/Ezzenix/ChatAnimation/issues/41
        QTest::newRow("minecraft, fabric") << QStringLiteral(
                                                  " - Mod 'ChatAnimation' (chatanimation) 1.3.6 requires version 26.4 of 'Minecraft' "
                                                  "(minecraft), but only the wrong version is present: 26.4.1!\n")
                                           << "mismatch" << "ChatAnimation is for another Minecraft version"
                                           << "asks for Minecraft 26.4, and this instance is on 26.4.1" << 0;
        // github.com/Prunoideae/PowerfulJS/issues/5
        QTest::newRow("minecraft, forge") << QStringLiteral(
                                                 "Missing or unsupported mandatory dependencies:\n\tMod ID: 'minecraft', Requested by: "
                                                 "'powerfuljs', Expected range: '[1.19.2,1.20)', Actual version: '1.20.1'\n")
                                          << "mismatch" << "powerfuljs is for another Minecraft version"
                                          << "1.19.2 up to, but not, 1.20, and this instance is on 1.20.1" << 0;
        QTest::newRow("minecraft, forge 1.12") << QStringLiteral(
                                                      "The mod thing does not wish to run in Minecraft version 1.12.2. You will have to "
                                                      "remove it to play.\nWrong Minecraft version for thing\n")
                                               << "mismatch" << "thing is for another Minecraft version"
                                               << "does not run on Minecraft 1.12.2" << 0;
        QTest::newRow("minecraft, refused") << QStringLiteral(
                                                   "Mod 'A' (a-mod) 1.0 is incompatible with any version after 1.21 of 'Minecraft' "
                                                   "(minecraft), yet a conflicting version is present: 1.21.1!\n")
                                            << "mismatch" << "A is for another Minecraft version" << "does not run on Minecraft 1.21.1"
                                            << 0;
        QTest::newRow("fabric loader") << QStringLiteral(
                                              " - Mod 'Sodium' (sodium) 0.6.0 requires version 0.16.0 or later of 'Fabric Loader' "
                                              "(fabricloader), but only the wrong version is present: 0.15.11!\n")
                                       << "mismatch" << "Sodium needs another version of Fabric Loader"
                                       << "version 0.16.0 or newer, and this instance has 0.15.11" << 0;
        QTest::newRow("neoforge")
            << QStringLiteral("Failure message: Mod create requires neoforge 21.1.100 or above\nCurrently, neoforge is 21.1.50\n")
            << "mismatch"
            << "create needs another version of NeoForge" << "21.1.100 or newer, and this instance has 21.1.50" << 0;
        QTest::newRow("forge's own language")
            << QStringLiteral("Mod File thing.jar needs language provider javafml:47 or above to load\nWe have found 43.2\n") << "mismatch"
            << "thing.jar needs another version of the mod loader" << "47 or newer, and this instance has 43.2" << 0;
        QTest::newRow("java") << QStringLiteral(
                                     " - Mod 'A' (a-mod) 1.0 requires version 21 or later of 'OpenJDK 64-Bit Server VM' (java), but only "
                                     "the wrong version is present: 17!\n")
                              << "java" << "This pack needs another Java" << "A needs Java 21, and the game was started with Java 17" << 21;
    }

    void test_theGameTheLoaderAndJavaAreNotMods()
    {
        QFETCH(QString, log);
        QFETCH(QString, kind);
        QFETCH(QString, title);
        QFETCH(QString, said);
        QFETCH(int, java);
        const auto findings = analyze(log);
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].kind, kind);
        QCOMPARE(findings[0].title, title);
        QVERIFY2(findings[0].explanation.contains(said), qPrintable(findings[0].explanation));
        QCOMPARE(findings[0].javaNeeded, java);
        QVERIFY(findings[0].requirements.isEmpty());
    }

    void test_twoModsThatRefuseEachOther_data()
    {
        QTest::addColumn<QString>("log");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("said");
        QTest::addColumn<QStringList>("culprits");

        // github.com/IrisShaders/Iris/issues/3349
        QTest::newRow("fabric") << QStringLiteral(
                                       " - Mod 'Sodium' (sodium) 0.8.14+mc1.21.11 is incompatible with version 1.10.7 or earlier of mod "
                                       "'Iris' (iris), yet a conflicting version is present: 1.10.7+mc1.21.11!\n")
                                << "Sodium and Iris do not work together"
                                << "Iris 1.10.7 or older, and this instance has 1.10.7+mc1.21.11" << QStringList({ "sodium", "iris" });
        QTest::newRow("neoforge") << QStringLiteral(
                                         "Mod \u00A7eembeddium\u00A7r is \u00A7cincompatible\u00A7r with \u00A73sodium\u00A7r "
                                         "\u00A7oany\u00A7r\n\u00A77Currently, \u00A73sodium\u00A7r\u00A77 is \u00A7o0.6.0\u00A7r\n")
                                  << "embeddium and sodium do not work together" << "incompatible with sodium, and this instance has 0.6.0"
                                  << QStringList({ "embeddium", "sodium" });
        QTest::newRow("quilt") << QStringLiteral(
                                      "Sodium breaks with all versions of optifabric, but an incompatible version is present: 1.13\n")
                               << "Sodium and optifabric do not work together" << "incompatible with optifabric, and this instance has 1.13"
                               << QStringList({ "Sodium", "optifabric" });
    }

    void test_twoModsThatRefuseEachOther()
    {
        QFETCH(QString, log);
        QFETCH(QString, title);
        QFETCH(QString, said);
        QFETCH(QStringList, culprits);
        const auto findings = analyze(log);
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].kind, QStringLiteral("mismatch"));
        QCOMPARE(findings[0].title, title);
        QVERIFY2(findings[0].explanation.contains(said), qPrintable(findings[0].explanation));
        QCOMPARE(findings[0].culprits, culprits);
        QVERIFY(findings[0].requirements.isEmpty());
    }

    void test_aModsOwnRemarkIsNoFinding()
    {
        QVERIFY(analyze(QStringLiteral("[Render thread/INFO]: Mod fancymenu requires konkrete 1.6 or above, found 1.8\n"
                                       "[main/WARN]: Mod foo is incompatible with bar in some cases\n"
                                       "[main/WARN]: Mod 'A' (a-mod) 1.0 recommends any version of b-mod, which is missing!\n"))
                    .isEmpty());
    }

    void test_aLongLogIsReadQuickly()
    {
        const QString log =
            QStringLiteral("[12:00:00] [Render thread/INFO]: Mod 'x' requires nothing of note in a mixin apply, move along\n")
                .repeated(40000);
        QElapsedTimer timer;
        timer.start();
        QVERIFY(analyze(log).isEmpty());
        QVERIFY2(timer.elapsed() < 10000, qPrintable(QString::number(timer.elapsed())));
    }

    void test_duplicateMod()
    {
        const auto findings = analyze(QStringLiteral(
            "net.fabricmc.loader.impl.FormattedException: Duplicate mod 'sodium' (from sodium-fabric-0.5.8.jar and "
            "sodium-fabric-0.5.3.jar)\n"));
        QCOMPARE(findings.size(), 1);
        QVERIFY(findings[0].suggestion.contains(QStringLiteral("Find Duplicates")));
        QVERIFY(findings[0].culprits.contains(QStringLiteral("sodium")));
    }

    void test_graphicsDriver()
    {
        const auto findings = analyze(QStringLiteral(
            "Caused by: org.lwjgl.LWJGLException: Pixel format not accelerated\n"
            "\tat org.lwjgl.opengl.WindowsPeerInfo.nChoosePixelFormat(Native Method)\n"));
        QCOMPARE(findings.size(), 1);
        QVERIFY(findings[0].title.contains(QStringLiteral("graphics")));
    }

    void test_noSuchMethod()
    {
        const auto findings = analyze(QStringLiteral(
            "java.lang.NoSuchMethodError: net.minecraft.class_310.method_1551()Lnet/minecraft/class_310;\n"
            "\tat someone.mod.Thing.tick(Thing.java:50)\n"));
        QCOMPARE(findings.size(), 1);
        QVERIFY(findings[0].explanation.contains(QStringLiteral("class_310")));
    }

    void test_multipleFindingsCoexist()
    {
        const auto findings = analyze(QStringLiteral(
            "java.lang.OutOfMemoryError: Java heap space\n"
            "Caused by: org.lwjgl.LWJGLException: Pixel format not accelerated\n"));
        QCOMPARE(findings.size(), 2);
    }
};

QTEST_GUILESS_MAIN(CrashAnalyzerTest)

#include "CrashAnalyzer_test.moc"
