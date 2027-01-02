// SPDX-License-Identifier: GPL-3.0-only
#include <QHash>
#include <QSet>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "portalsettings/SettingsCatalog.h"
#include "portalsettings/SettingsChecks.h"
#include "portalsettings/SettingsInherit.h"
#include "settings/INISettingsObject.h"
#include "settings/Setting.h"
#include "ui/shell/InstanceComponents.h"
#include "ui/shell/InstanceSettings.h"
#include "ui/shell/SettingsMore.h"

using namespace PortalSettings;

namespace {

// An instance next to a launcher, the way the launcher's own settings behave:
// a value behind a gate reads as the launcher's until the gate is on.
struct Pair {
    QHash<QString, QVariant> launcher;
    QHash<QString, QVariant> instance;
    QHash<QString, QString> gateOf;

    InheritStore store()
    {
        return { [this](const QString& id) {
                    const QString gate = gateOf.value(id);
                    if (!gate.isEmpty() && !instance.value(gate).toBool())
                        return launcher.value(id);
                    return instance.contains(id) ? instance.value(id) : launcher.value(id);
                },
                 [this](const QString& id) { return launcher.value(id); },
                 [this](const QString& id, const QVariant& value) { instance.insert(id, value); },
                 [this](const QString& id) { instance.remove(id); } };
    }
};

Pair memoryPair()
{
    Pair pair;
    pair.launcher = { { "MaxMemAlloc", 6144 }, { "MinMemAlloc", 512 }, { "LowMemWarning", true } };
    for (const QString& id : gateIds(instanceCatalog(), "OverrideMemory"))
        pair.gateOf.insert(id, "OverrideMemory");
    return pair;
}

}  // namespace

class SettingsPolishTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- What is basic and what is advanced

    void everyKeyIsNamedOnce()
    {
        for (const auto* catalog : { &launcherCatalog(), &instanceCatalog() }) {
            QSet<QString> keys;
            QSet<QString> ids;
            for (const CatalogEntry& entry : *catalog) {
                QVERIFY2(!keys.contains(entry.key), entry.key);
                QVERIFY2(!ids.contains(entry.id), entry.id);
                keys.insert(entry.key);
                ids.insert(entry.id);
            }
        }
    }

    void launcherLevels()
    {
        const QVariantMap map = levels(launcherCatalog());
        // What a player who never read a guide may still want.
        for (const char* key : { "quitWhenGameEnds", "recordPlayTime", "checkPackUpdates", "modUpdateTypes", "modUpdatesOnStart", "modUpdatesEvery",
                                 "gcTuning", "sandbox", "systemLocale", "systemTitleBar", "uiStyle", "proxyType", "concurrentDownloads", "downloadLimit",
                                 "downloadLimitWhen", "discordLauncher", "discordName",
                                 "discordVersion", "discordLoader", "discordElapsed", "discordPlayed", "discordIcon", "discordButton",
                                 "discordGetPortal", "discordLine1", "discordLine2" })
            QCOMPARE(map.value(key).toString(), QStringLiteral("basic"));
        // What a guide, a pack author or a support person asks for.
        for (const char* key : { "javaArguments", "minMemoryMb", "skipJavaCheck", "preLaunchCommand", "wrapperCommand", "postExitCommand",
                                 "proxyAddress", "consoleFont", "consoleMaxLines", "iconsDir", "javaDir", "skinsDir",
                                 "downloadRetries", "modMetadata", "modDependencies", "curseforgeKey", "msaClientId",
                                 "userAgent", "metaUrl", "jsonEditor", "onlineFixes", "gcPreset", "modsDir", "logUploadUrl" })
            QCOMPARE(map.value(key).toString(), QStringLiteral("advanced"));
        // Exactly the basic ones above: a new row is advanced until someone decides otherwise here.
        int basic = 0;
        for (const QVariant& level : map)
            basic += level.toString() == QLatin1String("basic") ? 1 : 0;
        QCOMPARE(basic, 26);
        QCOMPARE(levels(launcherCatalog(), { "environment" }).value("environment").toString(), QStringLiteral("advanced"));
        QVERIFY(!advancedKeys(launcherCatalog()).contains("modUpdateTypes"));
        QVERIFY(advancedKeys(launcherCatalog()).contains("requestTimeout"));
    }

    void instanceLevels()
    {
        const QVariantMap map = levels(instanceCatalog());
        for (const char* key : { "memoryMb", "javaPath", "maximized", "windowWidth", "windowHeight", "gcTuning", "showConsole", "joinServer",
                                 "joinWorld", "ownAccount", "accountId", "discordHidden" })
            QCOMPARE(map.value(key).toString(), QStringLiteral("basic"));
        for (const char* key : { "javaArguments", "minMemoryMb", "skipJavaCheck", "preLaunchCommand", "wrapperCommand", "postExitCommand",
                                 "environment", "stayOnNewest", "closeWhenGameStarts", "consoleAutoClose", "dataPacksFolder" })
            QCOMPARE(map.value(key).toString(), QStringLiteral("advanced"));
    }

    void gatesHoldWhatTheLauncherPutsBehindThem()
    {
        QCOMPARE(gateIds(instanceCatalog(), "OverrideMemory"), QStringList({ "MaxMemAlloc", "MinMemAlloc", "LowMemWarning" }));
        QCOMPARE(gateIds(instanceCatalog(), "OverrideWindow"), QStringList({ "LaunchMaximized", "MinecraftWinWidth", "MinecraftWinHeight" }));
        QCOMPARE(gateIds(instanceCatalog(), "OverrideJavaArgs"), QStringList({ "JvmArgs", "OptimizedGcArgs", "OptimizedGcPreset" }));
        QCOMPARE(gateIds(instanceCatalog(), "OverrideCommands"),
                 QStringList({ "PreLoadCommand", "PreLaunchCommand", "WrapperCommand", "PostExitCommand" }));
        QCOMPARE(gateIds(instanceCatalog(), "OverrideConsole"), QStringList({ "ShowConsole", "ShowConsoleOnError", "AutoCloseConsole" }));
        QVERIFY(gateIds(instanceCatalog(), "").isEmpty());
        // Every launcher default an instance can override is a launcher setting of the same id and kind.
        for (const CatalogEntry& entry : instanceCatalog()) {
            if (entry.gate[0] == '\0')
                continue;
            for (const CatalogEntry& global : launcherCatalog()) {
                if (qstrcmp(global.id, entry.id) == 0)
                    QCOMPARE(int(global.kind), int(entry.kind));
            }
        }
    }

    // ---- Values on their way to the page and back

    void togglesAndInvertedToggles()
    {
        const CatalogEntry* plain = findEntry(launcherCatalog(), "checkPackUpdates");
        const CatalogEntry* inverted = findEntry(launcherCatalog(), "modMetadata");
        QVERIFY(plain && inverted);
        QCOMPARE(toPage(*plain, true).toBool(), true);
        QCOMPARE(toStored(*plain, false).toBool(), false);
        // "ModMetadataDisabled" false is the switch on.
        QCOMPARE(toPage(*inverted, false).toBool(), true);
        QCOMPARE(toStored(*inverted, true).toBool(), false);
        QCOMPARE(toStored(*inverted, false).toBool(), true);
    }

    void numbersStayInRange()
    {
        const CatalogEntry* port = findEntry(launcherCatalog(), "proxyPort");
        QVERIFY(port);
        QCOMPARE(toStored(*port, 8080).toInt(), 8080);
        QCOMPARE(toStored(*port, 0).toInt(), 1);
        QCOMPARE(toStored(*port, 700000).toInt(), 65535);
        QCOMPARE(toStored(*port, QStringLiteral("3128")).toInt(), 3128);
        QVERIFY(!toStored(*port, QStringLiteral("eighty")).isValid());
        const CatalogEntry* lines = findEntry(launcherCatalog(), "consoleMaxLines");
        QCOMPARE(toStored(*lines, 5).toInt(), 10000);
    }

    void choices()
    {
        const CatalogEntry* proxy = findEntry(launcherCatalog(), "proxyType");
        QCOMPARE(toPage(*proxy, QStringLiteral("SOCKS5")).toString(), QStringLiteral("socks5"));
        QCOMPARE(toPage(*proxy, QStringLiteral("None")).toString(), QStringLiteral("none"));
        QCOMPARE(toStored(*proxy, QStringLiteral("http")).toString(), QStringLiteral("HTTP"));
        QVERIFY(!toStored(*proxy, QStringLiteral("carrier pigeon")).isValid());
        // Stored as a number, and kept one.
        const CatalogEntry* paste = findEntry(launcherCatalog(), "logUploadService");
        QCOMPARE(toPage(*paste, 3).toString(), QStringLiteral("mclogs"));
        QCOMPARE(toStored(*paste, QStringLiteral("pastegg")), QVariant(2));
        QCOMPARE(toStored(*paste, QStringLiteral("pastegg")).typeId(), int(QMetaType::Int));
    }

    void modUpdateKinds()
    {
        QCOMPARE(updateTypesToPage("[\"release\"]"), QStringLiteral("release"));
        QCOMPARE(updateTypesToPage("[\"release\", \"beta\"]"), QStringLiteral("beta"));
        QCOMPARE(updateTypesToPage("[\"release\",\"beta\"]"), QStringLiteral("beta"));
        QCOMPARE(updateTypesToPage("[]"), QStringLiteral("all"));
        QCOMPARE(updateTypesToPage("[\"release\", \"beta\", \"alpha\"]"), QStringLiteral("all"));
        QCOMPARE(updateTypesToPage("nonsense"), QStringLiteral("all"));
        for (const char* page : { "release", "beta", "all" })
            QCOMPARE(updateTypesToPage(updateTypesToStored(page)), QString::fromLatin1(page));
        const CatalogEntry* entry = findEntry(launcherCatalog(), "modUpdateTypes");
        QCOMPARE(toPage(*entry, QStringLiteral("[\"release\"]")).toString(), QStringLiteral("release"));
        QVERIFY(!toStored(*entry, QStringLiteral("nightly")).isValid());
    }

    void addresses()
    {
        QCOMPARE(tidyUrl("https://meta.example.org/v1"), QStringLiteral("https://meta.example.org/v1/"));
        QCOMPARE(tidyUrl("  https://meta.example.org/v1/  "), QStringLiteral("https://meta.example.org/v1/"));
        // Only this PC itself may be asked without encryption.
        QCOMPARE(tidyUrl("http://meta.example.org/"), QStringLiteral("https://meta.example.org/"));
        QCOMPARE(tidyUrl("http://localhost:8080/meta"), QStringLiteral("http://localhost:8080/meta/"));
        QVERIFY(tidyUrl("not an address").isEmpty());
        const CatalogEntry* meta = findEntry(launcherCatalog(), "metaUrl");
        QCOMPARE(toStored(*meta, QString()).toString(), QString());
        QVERIFY(toStored(*meta, QString()).isValid());
        QVERIFY(!toStored(*meta, QStringLiteral("meta server")).isValid());
    }

    void textIsOneLine()
    {
        const CatalogEntry* args = findEntry(launcherCatalog(), "javaArguments");
        QCOMPARE(toStored(*args, QStringLiteral("  -XX:+UseZGC\n-Dfoo=bar ")).toString(), QStringLiteral("-XX:+UseZGC -Dfoo=bar"));
    }

    // ---- An instance next to the launcher's defaults

    void followsTheDefaultUntilSet()
    {
        Pair pair = memoryPair();
        const InheritStore store = pair.store();
        const QStringList gate = gateIds(instanceCatalog(), "OverrideMemory");
        QVERIFY(!isOwn(store, "OverrideMemory", { "MaxMemAlloc" }));
        QCOMPARE(store.own("MaxMemAlloc").toInt(), 6144);
        // The default moves, and the instance moves with it.
        pair.launcher["MaxMemAlloc"] = 8192;
        QCOMPARE(store.own("MaxMemAlloc").toInt(), 8192);
        QVERIFY(!isOwn(store, "OverrideMemory", { "MaxMemAlloc" }));
    }

    void settingOneRowKeepsItsNeighbours()
    {
        Pair pair = memoryPair();
        const InheritStore store = pair.store();
        const QStringList gate = gateIds(instanceCatalog(), "OverrideMemory");
        setOwn(store, "OverrideMemory", gate, "MaxMemAlloc", 10240);
        QVERIFY(isOwn(store, "OverrideMemory", { "MaxMemAlloc" }));
        // The other rows behind the gate still show the launcher's values, and count as default.
        QCOMPARE(store.own("MinMemAlloc").toInt(), 512);
        QCOMPARE(store.own("LowMemWarning").toBool(), true);
        QVERIFY(!isOwn(store, "OverrideMemory", { "MinMemAlloc" }));
        QVERIFY(!isOwn(store, "OverrideMemory", { "LowMemWarning" }));
        // The default moving later no longer moves the instance's own row.
        pair.launcher["MaxMemAlloc"] = 4096;
        QCOMPARE(store.own("MaxMemAlloc").toInt(), 10240);
    }

    void aRowNobodySetGoesOnFollowingTheLauncher()
    {
        Pair pair = memoryPair();
        // left behind the switch by an earlier choice
        pair.instance["MinMemAlloc"] = 3072;
        const InheritStore store = pair.store();
        const QStringList gate = gateIds(instanceCatalog(), "OverrideMemory");
        setOwn(store, "OverrideMemory", gate, "MaxMemAlloc", 10240);
        pair.launcher["MinMemAlloc"] = 1024;
        pair.launcher["LowMemWarning"] = false;
        QCOMPARE(store.own("MinMemAlloc").toInt(), 1024);
        QCOMPARE(store.own("LowMemWarning").toBool(), false);
        QVERIFY(!isOwn(store, "OverrideMemory", { "MinMemAlloc" }));

        // the same for a row that was put back on the default
        setOwn(store, "OverrideMemory", gate, "MinMemAlloc", 2048);
        resetOwn(store, "OverrideMemory", gate, { "MaxMemAlloc" });
        pair.launcher["MaxMemAlloc"] = 8192;
        QCOMPARE(store.own("MaxMemAlloc").toInt(), 8192);
        QVERIFY(!isOwn(store, "OverrideMemory", { "MaxMemAlloc" }));
        QVERIFY(isOwn(store, "OverrideMemory", { "MinMemAlloc" }));
    }

    void resetPutsOneRowBackAndLeavesTheOthers()
    {
        Pair pair = memoryPair();
        const InheritStore store = pair.store();
        const QStringList gate = gateIds(instanceCatalog(), "OverrideMemory");
        setOwn(store, "OverrideMemory", gate, "MaxMemAlloc", 10240);
        setOwn(store, "OverrideMemory", gate, "MinMemAlloc", 2048);
        resetOwn(store, "OverrideMemory", gate, { "MaxMemAlloc" });
        QVERIFY(!isOwn(store, "OverrideMemory", { "MaxMemAlloc" }));
        QCOMPARE(store.own("MaxMemAlloc").toInt(), 6144);
        QVERIFY(isOwn(store, "OverrideMemory", { "MinMemAlloc" }));
        QCOMPARE(pair.instance.value("OverrideMemory").toBool(), true);
        // The last own row going back switches the gate off, so the instance follows the launcher again.
        resetOwn(store, "OverrideMemory", gate, { "MinMemAlloc" });
        QCOMPARE(pair.instance.value("OverrideMemory").toBool(), false);
        pair.launcher["MaxMemAlloc"] = 3072;
        QCOMPARE(store.own("MaxMemAlloc").toInt(), 3072);
    }

    void settingTheDefaultValueIsNotAnOverride()
    {
        Pair pair = memoryPair();
        const InheritStore store = pair.store();
        const QStringList gate = gateIds(instanceCatalog(), "OverrideMemory");
        setOwn(store, "OverrideMemory", gate, "MaxMemAlloc", 6144);
        QVERIFY(!isOwn(store, "OverrideMemory", { "MaxMemAlloc" }));
        QCOMPARE(pair.instance.value("OverrideMemory").toBool(), false);
        // Dragging a slider away and back ends where it began.
        setOwn(store, "OverrideMemory", gate, "MaxMemAlloc", 8192);
        setOwn(store, "OverrideMemory", gate, "MaxMemAlloc", 6144);
        QCOMPARE(pair.instance.value("OverrideMemory").toBool(), false);
    }

    void textFromTheFileEqualsTheNumberItStandsFor()
    {
        Pair pair = memoryPair();
        const InheritStore store = pair.store();
        const QStringList gate = gateIds(instanceCatalog(), "OverrideMemory");
        setOwn(store, "OverrideMemory", gate, "MaxMemAlloc", 8192);
        // What a settings file hands back after a restart.
        pair.instance["MinMemAlloc"] = QStringLiteral("512");
        pair.instance["LowMemWarning"] = QStringLiteral("true");
        QVERIFY(sameValue(512, QStringLiteral("512")));
        QVERIFY(!isOwn(store, "OverrideMemory", { "MinMemAlloc" }));
        QVERIFY(!isOwn(store, "OverrideMemory", { "LowMemWarning" }));
        resetOwn(store, "OverrideMemory", gate, { "MaxMemAlloc" });
        QCOMPARE(pair.instance.value("OverrideMemory").toBool(), false);
    }

    void aRowOfTwoValuesIsOwnWhenEitherDiffers()
    {
        Pair pair;
        pair.launcher = { { "LaunchMaximized", false }, { "MinecraftWinWidth", 854 }, { "MinecraftWinHeight", 480 } };
        const QStringList gate = gateIds(instanceCatalog(), "OverrideWindow");
        for (const QString& id : gate)
            pair.gateOf.insert(id, "OverrideWindow");
        const InheritStore store = pair.store();
        const QStringList size = { "MinecraftWinWidth", "MinecraftWinHeight" };
        QVERIFY(!isOwn(store, "OverrideWindow", size));
        setOwn(store, "OverrideWindow", gate, "MinecraftWinHeight", 720);
        QVERIFY(isOwn(store, "OverrideWindow", size));
        QVERIFY(!isOwn(store, "OverrideWindow", { "LaunchMaximized" }));
        resetOwn(store, "OverrideWindow", gate, size);
        QVERIFY(!isOwn(store, "OverrideWindow", size));
        QCOMPARE(pair.instance.value("OverrideWindow").toBool(), false);
    }

    void valuesWithoutAGateAreSimplyTheInstances()
    {
        Pair pair;
        const InheritStore store = pair.store();
        setOwn(store, QString(), {}, "JoinServerOnLaunch", true);
        QCOMPARE(pair.instance.value("JoinServerOnLaunch").toBool(), true);
        QVERIFY(!isOwn(store, QString(), { "JoinServerOnLaunch" }));
        // Nothing to go back to.
        resetOwn(store, QString(), {}, { "JoinServerOnLaunch" });
        QCOMPARE(pair.instance.value("JoinServerOnLaunch").toBool(), true);
    }

    // ---- Automatic Java

    void automaticJavaIsOnUnlessSomeoneTurnedItOff_data()
    {
        QTest::addColumn<QByteArray>("lines");
        QTest::addColumn<bool>("finds");
        QTest::addColumn<bool>("downloads");
        QTest::newRow("a fresh start") << QByteArray() << true << true;
        QTest::newRow("a Java picked in another launcher") << QByteArray("JavaPath=C:/java/bin/javaw.exe\n") << false << false;
        QTest::newRow("a Java picked, and on") << QByteArray("JavaPath=C:/java/bin/javaw.exe\nAutomaticJavaSwitch=true\nAutomaticJavaDownload=true\n") << true << true;
        QTest::newRow("turned off") << QByteArray("AutomaticJavaSwitch=false\nAutomaticJavaDownload=false\n") << false << false;
    }

    void automaticJavaIsOnUnlessSomeoneTurnedItOff()
    {
        QFETCH(QByteArray, lines);
        QFETCH(bool, finds);
        QFETCH(bool, downloads);
        QTemporaryDir dir;
        const QString path = dir.filePath("portallauncher.cfg");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[General]\nConfigVersion=1.3\n" + lines);
        file.close();
        // Started twice: what was worked out the first time is what the second one reads.
        for (int start = 0; start < 2; start++) {
            INISettingsObject settings(path);
            settings.registerSetting("JavaPath", "");
            registerAutomaticJava(settings);
            QCOMPARE(settings.get("AutomaticJavaSwitch").toBool(), finds);
            QCOMPARE(settings.get("AutomaticJavaDownload").toBool(), downloads);
            // What Reset goes back to does not depend on the Java that is picked.
            for (const char* id : { "AutomaticJavaSwitch", "AutomaticJavaDownload", "AutomaticJavaUpdate" })
                QCOMPARE(settings.getSetting(id)->defValue(), QVariant(true));
        }
    }

    // ---- Small rules of the pages

    void gameLogModes()
    {
        QCOMPARE(Portal::InstanceSettings::consoleModeOf(true, true), QStringLiteral("always"));
        QCOMPARE(Portal::InstanceSettings::consoleModeOf(true, false), QStringLiteral("always"));
        QCOMPARE(Portal::InstanceSettings::consoleModeOf(false, true), QStringLiteral("crash"));
        QCOMPARE(Portal::InstanceSettings::consoleModeOf(false, false), QStringLiteral("never"));
    }

    void offlineNames()
    {
        QVERIFY(Portal::SettingsMore::offlineNameProblem("Steve_01").isEmpty());
        QVERIFY(!Portal::SettingsMore::offlineNameProblem("ab").isEmpty());
        QVERIFY(!Portal::SettingsMore::offlineNameProblem("a_name_that_is_too_long").isEmpty());
        QVERIFY(!Portal::SettingsMore::offlineNameProblem("two words").isEmpty());
    }

    void componentIds()
    {
        const QStringList taken = { "net.minecraft", "net.fabricmc.fabric-loader" };
        QVERIFY(Portal::InstanceComponents::uidProblem("org.example.patch", taken).isEmpty());
        QVERIFY(!Portal::InstanceComponents::uidProblem("", taken).isEmpty());
        QVERIFY(!Portal::InstanceComponents::uidProblem("has space", taken).isEmpty());
        QVERIFY(!Portal::InstanceComponents::uidProblem(".hidden", taken).isEmpty());
        QVERIFY(!Portal::InstanceComponents::uidProblem("net.minecraft", taken).isEmpty());
    }
};

QTEST_GUILESS_MAIN(SettingsPolishTest)

#include "SettingsPolish_test.moc"
