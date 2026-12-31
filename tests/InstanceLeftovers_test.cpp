// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QFile>
#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "ui/shell/InstanceDetail.h"
#include "ui/shell/InstanceGame.h"
#include "ui/shell/InstanceGoodSets.h"
#include "minecraft/runtime/LaunchStore.h"
#include "ui/shell/InstanceHealth.h"
#include "ui/shell/InstancePerformance.h"
#include "ui/shell/InstancePins.h"
#include "ui/shell/InstanceSettings.h"
#include "ui/shell/InstanceSharing.h"
#include "ui/shell/InstanceTransfer.h"

using Portal::InstanceDetail;
using Portal::InstanceGame;
using Portal::InstanceHealth;
using Portal::InstancePerformance;
using Portal::InstanceSettings;
using Portal::InstanceSharing;
using Portal::InstanceTransfer;
using Portal::Pins;
namespace GoodSets = Portal::GoodSets;

namespace {

GoodSets::Mod mod(const QString& key, const QString& version, const QString& file, bool enabled = true, const QString& index = {})
{
    GoodSets::Mod m;
    m.key = key;
    m.name = key;
    m.version = version;
    m.file = file;
    m.enabled = enabled;
    m.index = index;
    return m;
}

QStringList kinds(const QList<GoodSets::Step>& steps)
{
    QStringList out;
    for (const GoodSets::Step& step : steps)
        out.append(step.key + QLatin1Char(':') + step.kind);
    return out;
}

void write(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

QByteArray read(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

}  // namespace

class InstanceLeftoversTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- pins

    void pinKeyNeedsAProject()
    {
        QCOMPARE(Pins::keyFor("modrinth", "AANobbMI"), QStringLiteral("modrinth:AANobbMI"));
        QVERIFY(Pins::keyFor("", "AANobbMI").isEmpty());
        QVERIFY(Pins::keyFor("modrinth", "").isEmpty());
    }

    void pinsSurviveTheFile()
    {
        const QHash<QString, QString> pins{ { "modrinth:AANobbMI", "0.6.5" }, { "curseforge:238222", "19.21.0.247" } };
        QCOMPARE(Pins::parse(Pins::write(pins)), pins);
        // Rubbish is no pins, not a crash.
        QVERIFY(Pins::parse("not json").isEmpty());
        QVERIFY(Pins::parse("{\"pins\": {\"a\": 4, \"\": \"x\"}}").isEmpty());
    }

    void pinsAreKeptNextToTheInstance()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        {
            Pins pins(dir.path());
            pins.load();
            QVERIFY(!pins.isPinned("modrinth:a"));
            pins.pin("modrinth:a", "1.0");
            pins.pin("", "2.0");
            QVERIFY(pins.save());
        }
        Pins again(dir.path());
        again.load();
        QVERIFY(again.isPinned("modrinth:a"));
        QCOMPARE(again.versionOf("modrinth:a"), QStringLiteral("1.0"));
        QCOMPARE(again.keys().size(), 1);
        // The last pin takes the file with it.
        QVERIFY(again.unpin("modrinth:a"));
        QVERIFY(!again.unpin("modrinth:a"));
        QVERIFY(again.save());
        QVERIFY(!QFile::exists(Pins::fileIn(dir.path())));
    }

    void anUpdateRunSkipsPinnedFiles()
    {
        Pins pins;
        pins.pin("modrinth:sodium", "0.6.5");
        QCOMPARE(Pins::withoutPinned({ "modrinth:sodium", "modrinth:lithium", "" }, pins), QStringList({ "modrinth:lithium", "" }));
    }

    // ---- the sets saved at clean exits

    void goingBackSwapsSwitchesAndLeavesTheRest()
    {
        GoodSets::Set then;
        then.id = "100";
        then.when = 100;
        then.mods = { mod("sodium", "0.6.5", "sodium-0.6.5.jar"), mod("iris", "1.8.6", "iris-1.8.6.jar"), mod("jade", "15", "jade-15.jar", false),
                      mod("lithium", "0.14", "lithium-0.14.jar"), mod("gone", "1", "gone-1.jar") };
        const QList<GoodSets::Mod> now = {
            mod("sodium", "0.6.5", "sodium-0.6.5.jar"),        // the same: nothing
            mod("iris", "1.8.8", "iris-1.8.8.jar"),            // updated since: swapped back
            mod("jade", "15", "jade-15.jar", true),            // switched on since: off again
            mod("lithium", "0.14", "lithium-0.14.jar", false), // switched off since: on again
            mod("dh", "2.3", "dh-2.3.jar"),                    // added since: off, not deleted
            mod("spark", "1.10", "spark-1.10.jar", false),     // added since and already off: nothing
        };
        const QSet<QString> kept{ "iris-1.8.6.jar", "sodium-0.6.5.jar" };
        const QList<GoodSets::Step> steps = GoodSets::diff(now, then, {}, kept);
        QCOMPARE(kinds(steps), QStringList({ "iris:version", "jade:off", "lithium:on", "dh:off" }));
        QCOMPARE(steps.at(0).from, QStringLiteral("1.8.8"));
        QCOMPARE(steps.at(0).to, QStringLiteral("1.8.6"));
        QCOMPARE(steps.at(0).file, QStringLiteral("iris-1.8.8.jar"));
        QCOMPARE(steps.at(0).thenFile, QStringLiteral("iris-1.8.6.jar"));
    }

    void aFileThatWasNotKeptIsNotSwapped()
    {
        GoodSets::Set then;
        then.mods = { mod("iris", "1.8.6", "iris-1.8.6.jar") };
        const QList<GoodSets::Mod> now = { mod("iris", "1.8.8", "iris-1.8.8.jar") };
        QVERIFY(GoodSets::diff(now, then, {}, {}).isEmpty());
        QCOMPARE(GoodSets::diff(now, then, {}, { "iris-1.8.6.jar" }).size(), 1);
    }

    void pinnedModsAreLeftAlone()
    {
        GoodSets::Set then;
        then.mods = { mod("iris", "1.8.6", "iris-1.8.6.jar"), mod("jade", "15", "jade-15.jar") };
        const QList<GoodSets::Mod> now = { mod("iris", "1.8.8", "iris-1.8.8.jar"), mod("jade", "15", "jade-15.jar", false) };
        QCOMPARE(kinds(GoodSets::diff(now, then, { "iris" }, { "iris-1.8.6.jar" })), QStringList({ "jade:on" }));
    }

    void twoCopiesAreMatchedByFile()
    {
        // Both copies were there when it worked; neither is "the other one at another version".
        GoodSets::Set then;
        then.mods = { mod("journeymap", "44", "jm-44.jar"), mod("journeymap", "39", "jm-39.jar", false) };
        const QList<GoodSets::Mod> now = { mod("journeymap", "44", "jm-44.jar"), mod("journeymap", "39", "jm-39.jar", true) };
        QCOMPARE(kinds(GoodSets::diff(now, then, {}, { "jm-44.jar", "jm-39.jar" })), QStringList({ "journeymap:off" }));
    }

    void metadataFilesAreFoundWithEitherSlug()
    {
        // A slug read from the folder already carries the ending; one made by a download does not.
        QCOMPARE(GoodSets::indexName("sodium"), QStringLiteral("sodium.pw.toml"));
        QCOMPARE(GoodSets::indexName("sodium.pw.toml"), QStringLiteral("sodium.pw.toml"));
        QVERIFY(GoodSets::indexName("").isEmpty());
    }

    void theNewestSetBeforeTheCrashIsTheOne()
    {
        GoodSets::Set a;
        a.id = "a";
        a.when = 300;
        GoodSets::Set b;
        b.id = "b";
        b.when = 200;
        const QList<GoodSets::Set> sets{ a, b };
        QCOMPARE(GoodSets::lastBefore(sets, 250)->id, QStringLiteral("b"));
        QCOMPARE(GoodSets::lastBefore(sets, 301)->id, QStringLiteral("a"));
        QVERIFY(!GoodSets::lastBefore(sets, 200));
        QVERIFY(!GoodSets::lastBefore({}, 500));
    }

    void aSetSurvivesItsFile()
    {
        GoodSets::Set set;
        set.id = "1700000000000";
        set.when = 1700000000000.0;
        set.reason = "Closed cleanly after 12 min of play";
        set.mods = { mod("sodium", "0.6.5", "sodium-0.6.5.jar", true, "sodium.pw.toml"), mod("local.jar", "", "local.jar", false) };
        const auto back = GoodSets::fromJson(GoodSets::toJson(set));
        QVERIFY(back.has_value());
        QCOMPARE(back->id, set.id);
        QCOMPARE(back->when, set.when);
        QCOMPARE(back->reason, set.reason);
        QCOMPARE(back->mods, set.mods);
        QCOMPARE(back->enabledCount(), 1);
        QVERIFY(!GoodSets::fromJson("[]").has_value());
        // Files are put back by these names, so a name that leads out of the mods folder is not one of the set's.
        GoodSets::Set odd = set;
        odd.mods = { set.mods.first(), set.mods.first(), set.mods.first() };
        odd.mods[1].file = QStringLiteral("../../../startup.jar");
        odd.mods[2].index = QStringLiteral("../../x.pw.toml");
        const auto read = GoodSets::fromJson(GoodSets::toJson(odd));
        QVERIFY(read.has_value());
        QCOMPARE(read->mods.size(), 2);
        QCOMPARE(read->mods.at(0).file, set.mods.first().file);
        QCOMPARE(read->mods.at(1).index, QString());
        QVERIFY(!GoodSets::fromJson("{\"id\": \"x\"}").has_value());
    }

    void aSetKeepsTheFilesAndCanPutOneBack()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        const QString mods = root + "/minecraft/mods";
        const QString index = mods + "/.index";
        write(mods + "/iris-1.8.6.jar", "old iris");
        write(mods + "/jade-15.jar.disabled", "jade");
        write(index + "/iris.pw.toml", "iris 1.8.6");

        GoodSets::Set first;
        first.when = 1000;
        first.reason = "first";
        first.mods = { mod("iris", "1.8.6", "iris-1.8.6.jar", true, "iris.pw.toml"), mod("jade", "15", "jade-15.jar", false) };
        QVERIFY(GoodSets::capture(root, mods, index, first));

        QList<GoodSets::Set> sets = GoodSets::list(root);
        QCOMPARE(sets.size(), 1);
        QCOMPARE(sets.first().id, QStringLiteral("1000"));
        QCOMPARE(GoodSets::keptFiles(root, "1000"), QSet<QString>({ "iris-1.8.6.jar", "jade-15.jar" }));
        QCOMPARE(read(GoodSets::storedIndex(root, "1000", "iris.pw.toml")), QByteArray("iris 1.8.6"));

        // The same mods at the next clean exit: no second set, the one that is there is newer.
        GoodSets::Set same = first;
        same.when = 2000;
        same.reason = "second";
        QVERIFY(GoodSets::capture(root, mods, index, same));
        sets = GoodSets::list(root);
        QCOMPARE(sets.size(), 1);
        QCOMPARE(sets.first().when, 2000.0);
        QCOMPARE(sets.first().id, QStringLiteral("1000"));

        // The mod is updated: the old file leaves the folder, and the set still has it.
        QVERIFY(QFile::remove(mods + "/iris-1.8.6.jar"));
        write(mods + "/iris-1.8.8.jar", "new iris");
        QVERIFY(!GoodSets::deploy(GoodSets::storedFile(root, "1000", "iris-1.8.6.jar"), mods + "/iris-1.8.8.jar"));
        QVERIFY(GoodSets::deploy(GoodSets::storedFile(root, "1000", "iris-1.8.6.jar"), mods + "/iris-1.8.6.jar"));
        QCOMPARE(read(mods + "/iris-1.8.6.jar"), QByteArray("old iris"));

        // Only the newest sets stay.
        for (int i = 0; i < 4; i++) {
            GoodSets::Set next;
            next.when = 3000 + i;
            next.mods = { mod("iris", QString::number(i), "iris-1.8.8.jar") };
            QVERIFY(GoodSets::capture(root, mods, index, next, 3));
        }
        sets = GoodSets::list(root);
        QCOMPARE(sets.size(), 3);
        QCOMPARE(sets.first().when, 3003.0);
        QVERIFY(!QDir(GoodSets::rootFor(root) + "/1000").exists());
    }

    void aSetThatWasPlayedLongStays()
    {
        const auto set = [](const char* id, int longest) {
            GoodSets::Set one;
            one.id = QLatin1String(id);
            one.longest = longest;
            return one;
        };
        // Newest first. The short ones make room before the proven one, however old it is.
        QCOMPARE(GoodSets::tooMany({ set("5", 320), set("4", 400), set("3", 310), set("2", 900) }, 3), QStringList({ "3" }));
        // Nothing but proven ones: the newest, short one gets a place of its own, and the next one takes it.
        QVERIFY(GoodSets::tooMany({ set("5", 320), set("4", 4000), set("3", 700), set("2", 900) }, 3).isEmpty());
        QCOMPARE(GoodSets::tooMany({ set("6", 320), set("5", 320), set("4", 4000), set("3", 700), set("2", 900) }, 3), QStringList({ "5" }));
        QCOMPARE(GoodSets::tooMany({ set("5", 3200), set("4", 4000), set("3", 700), set("2", 900) }, 3), QStringList({ "2" }));
        QVERIFY(GoodSets::tooMany({ set("5", 0) }, 3).isEmpty());
    }

    void whatElseChangedSinceItWorked()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        const QString game = root + "/minecraft";
        write(game + "/mods/sodium.jar", "sodium");
        write(game + "/options.txt", "version:3955\r\nresourcePacks:[\"vanilla\",\"fabric\"]\r\nfov:0.0\r\n");
        write(game + "/config/iris.properties", "#This file stores configuration options for Iris\nenableShaders=false\nshaderPack=ComplementaryReimagined_r5.3.zip\n");
        write(game + "/config/sodium-options.json", "{\"quality\":1}");
        write(game + "/config/create/client.toml", "ponder = true");
        write(game + "/config/session.json", "1");

        GoodSets::Set set;
        set.when = 1000;
        set.seconds = 4320;
        set.mods = { mod("sodium", "0.6.1", "sodium.jar") };
        set.setup.known = true;
        set.setup.minecraft = "1.21.1";
        set.setup.memory = 6144;
        set.setup.javaVersion = "21.0.4";
        QVERIFY(GoodSets::capture(root, game + "/mods", game + "/mods/.index", set, 3, game, 1));
        const GoodSets::Set saved = GoodSets::list(root).first();
        QCOMPARE(saved.seconds, 4320);
        const QString store = GoodSets::storedConfig(root, saved.id);
        const QSet<QString> kept = PlaySetup::keptFiles(store);
        QVERIFY(kept.contains("config/create/client.toml"));

        PlaySetup::Setup now = saved.setup;
        PlaySetup::readFiles(game, now, saved.setup);
        QVERIFY(PlaySetup::since(saved.setup, now, kept).isEmpty());

        write(game + "/options.txt", "version:3955\r\nresourcePacks:[\"vanilla\",\"fabric\",\"file/Faithful 32x.zip\"]\r\nfov:0.0\r\n");
        write(game + "/config/iris.properties", "enableShaders=true\nshaderPack=ComplementaryReimagined_r5.3.zip\n");
        write(game + "/config/create/client.toml", "ponder = false, and more");
        QVERIFY(QFile::remove(game + "/config/sodium-options.json"));
        write(game + "/config/new-mod.json", "{}");
        now.memory = 8192;
        now.javaVersion = "21.0.7";
        PlaySetup::readFiles(game, now, saved.setup);
        QHash<QString, PlaySetup::Line> lines;
        for (const PlaySetup::Line& line : PlaySetup::since(saved.setup, now, kept))
            lines.insert(line.key, line);
        QCOMPARE(lines.size(), 5);
        QCOMPARE(lines.value("memory").from, QStringLiteral("6 GB"));
        QCOMPARE(lines.value("java").to, QStringLiteral("21.0.7"));
        QVERIFY(!lines.value("java").back);
        QCOMPARE(lines.value("packs").to, QStringLiteral("Faithful 32x.zip"));
        QCOMPARE(lines.value("shaders").from, QStringLiteral("off"));
        // Changed or gone, and nothing about a file that is new.
        QCOMPARE(lines.value("files").files, QStringList({ "config/create/client.toml", "config/sodium-options.json" }));
        QVERIFY(lines.value("files").back);

        // The game wrote this one itself while it ran, and it went well: a change in it says nothing.
        PlaySetup::Setup next = now;
        next.files["config/session.json"] = { 2, 5000, "other" };
        PlaySetup::learnRestless(next, saved.setup, 4000);
        QVERIFY(next.restless.contains("config/session.json"));

        // Only the one line is touched, and the line ends stay as they were.
        const QByteArray options = "version:3955\r\nresourcePacks:[\"vanilla\"]\r\nfov:0.0\r\n";
        QCOMPARE(PlaySetup::withValue(options, "resourcePacks", "[]"), QByteArray("version:3955\r\nresourcePacks:[]\r\nfov:0.0\r\n"));
        QCOMPARE(PlaySetup::withValue(options, "shaderPack", "x"), options);

        // A set somebody wrote by hand names nothing outside the game.
        QJsonObject odd = PlaySetup::toJson(saved.setup);
        odd.insert("files", QJsonObject{ { "config/../../../a.txt", QJsonArray{ 1, 1, "x" } }, { "mods/a.jar", QJsonArray{ 1, 1, "x" } } });
        QVERIFY(PlaySetup::fromJson(odd).files.isEmpty());
    }

    // ---- version and loader

    void changingVersionTouchesOnlyWhatDiffers()
    {
        using C = InstanceGame::Component;
        const QString fabric = "net.fabricmc.fabric-loader";
        const QString neoforge = "net.neoforged";
        const QList<C> vanilla{ { "net.minecraft", "1.21.1" }, { "org.lwjgl3", "3.3.3" } };
        const QList<C> withFabric{ { "net.minecraft", "1.21.1" }, { "net.fabricmc.intermediary", "1.21.1" }, { fabric, "0.16.9" } };

        // Nothing asked for, nothing done.
        QVERIFY(InstanceGame::plan(vanilla, "1.21.1", "", "").nothing());
        QVERIFY(InstanceGame::plan(withFabric, "1.21.1", fabric, "0.16.9").nothing());

        // A loader for a vanilla instance.
        auto steps = InstanceGame::plan(vanilla, "1.21.1", fabric, "0.16.9");
        QVERIFY(steps.remove.isEmpty());
        QCOMPARE(steps.set, QList<C>({ { fabric, "0.16.9" } }));

        // Another game version keeps the loader build.
        steps = InstanceGame::plan(withFabric, "1.21.4", fabric, "0.16.9");
        QVERIFY(steps.remove.isEmpty());
        QCOMPARE(steps.set, QList<C>({ { "net.minecraft", "1.21.4" } }));

        // Another loader: the old one goes, the new one comes.
        steps = InstanceGame::plan(withFabric, "1.21.1", neoforge, "21.1.172");
        QCOMPARE(steps.remove, QStringList({ fabric }));
        QCOMPARE(steps.set, QList<C>({ { neoforge, "21.1.172" } }));

        // Back to vanilla.
        steps = InstanceGame::plan(withFabric, "1.21.1", "", "");
        QCOMPARE(steps.remove, QStringList({ fabric }));
        QVERIFY(steps.set.isEmpty());
    }

    // ---- what is bound when an instance arrives

    void theOpenTabIsBoundFirst()
    {
        // The health checks read the files, so the content is always before them.
        QCOMPARE(InstanceDetail::partsFor("overview"), QStringList({ "content", "health", "worlds", "screenshots" }));
        QCOMPARE(InstanceDetail::partsFor("content"), QStringList({ "content" }));
        QCOMPARE(InstanceDetail::partsFor("logs"), QStringList({ "log", "content", "health" }));
        QVERIFY(InstanceDetail::partsFor("settings").isEmpty());

        // Every part is bound exactly once, the open tab's first.
        for (const QString& view : { "overview", "content", "worlds", "servers", "screenshots", "logs", "settings" }) {
            const QStringList order = InstanceDetail::bindOrder(view);
            QCOMPARE(order.size(), InstanceDetail::parts().size());
            QCOMPARE(QSet<QString>(order.begin(), order.end()).size(), order.size());
            QCOMPARE(order.mid(0, InstanceDetail::partsFor(view).size()), InstanceDetail::partsFor(view));
            QVERIFY(order.indexOf("content") < order.indexOf("health"));
        }
        QCOMPARE(InstanceDetail::bindOrder("servers").first(), QStringLiteral("servers"));
    }

    // ---- the crash banner

    void theCrashBannerRecommendsOneFix()
    {
        // The first is the banner's main action; the rest go under "Other ways".
        QCOMPARE(InstanceHealth::crashFixOrder(true, true, true), QStringList({ "undo", "goBack", "fix" }));
        QCOMPARE(InstanceHealth::crashFixOrder(false, true, true), QStringList({ "goBack", "fix" }));
        QCOMPARE(InstanceHealth::crashFixOrder(false, false, true), QStringList({ "fix" }));
        QCOMPARE(InstanceHealth::crashFixOrder(true, false, false), QStringList({ "undo" }));
        // Nothing the launcher can do: the page offers the log.
        QVERIFY(InstanceHealth::crashFixOrder(false, false, false).isEmpty());
    }

    void aReportFromTheRunBeforeIsNoCrashOfThisOne()
    {
        QTemporaryDir game;
        const QString report = game.filePath(QStringLiteral("crash-reports/crash-2026-12-20_18.00.00-client.txt"));
        write(report, "---- Minecraft Crash Report ----\nDescription: Ticking entity\n");
        write(game.filePath(QStringLiteral("logs/latest.log")), "[18:01:00] [Render thread/INFO]: Stopping!\n");
        const QDateTime launched = QDateTime::currentDateTimeUtc();
        const double stamp = static_cast<double>(launched.toMSecsSinceEpoch());
        const auto dated = [&report](const QDateTime& when) {
            QFile file(report);
            return file.open(QIODevice::ReadWrite) && file.setFileTime(when, QFileDevice::FileModificationTime);
        };
        // It crashed, and Play was pressed again half a minute later: that run went well.
        QVERIFY(dated(launched.addSecs(-30)));
        QVERIFY(InstanceHealth::lastCrashOf(game.path(), stamp, {}).isEmpty());
        // The same report from after the start is this run's.
        QVERIFY(dated(launched.addSecs(5)));
        QVERIFY(!InstanceHealth::lastCrashOf(game.path(), stamp, {}).isEmpty());
    }

    // ---- duplicate and export

    void aCopyGetsANameThatIsFree()
    {
        QCOMPARE(InstanceTransfer::freeCopyName("Pack", {}), QStringLiteral("Pack (copy)"));
        QCOMPARE(InstanceTransfer::freeCopyName("Pack", { "Pack", "Pack (copy)" }), QStringLiteral("Pack (copy 2)"));
        QCOMPARE(InstanceTransfer::freeCopyName("Pack", { "Pack (copy)", "Pack (copy 2)", "Pack (copy 3)" }), QStringLiteral("Pack (copy 4)"));
    }

    // ---- advanced settings

    void environmentVariablesAreKeptAsOneObject()
    {
        QString stored;
        stored = InstanceSettings::environmentWith(stored, "MESA_GL", "4.5");
        stored = InstanceSettings::environmentWith(stored, "EMPTY", QStringLiteral(""));
        stored = InstanceSettings::environmentWith(stored, "MESA_GL", "4.6");
        const QVariantList list = InstanceSettings::environmentList(stored);
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.at(0).toMap().value("name").toString(), QStringLiteral("EMPTY"));
        QCOMPARE(list.at(0).toMap().value("value").toString(), QString());
        QCOMPARE(list.at(1).toMap().value("name").toString(), QStringLiteral("MESA_GL"));
        QCOMPARE(list.at(1).toMap().value("value").toString(), QStringLiteral("4.6"));
        // A null value takes the variable out.
        stored = InstanceSettings::environmentWith(stored, "MESA_GL", QString());
        QCOMPARE(InstanceSettings::environmentList(stored).size(), 1);
        QVERIFY(InstanceSettings::environmentList("nonsense").isEmpty());
    }

    void environmentNamesAreChecked()
    {
        QVERIFY(InstanceSettings::environmentNameProblem("JAVA_OPTS").isEmpty());
        QVERIFY(!InstanceSettings::environmentNameProblem("").isEmpty());
        QVERIFY(!InstanceSettings::environmentNameProblem("A=B").isEmpty());
        QVERIFY(!InstanceSettings::environmentNameProblem("TWO WORDS").isEmpty());
        QVERIFY(!InstanceSettings::environmentNameProblem("1ST").isEmpty());
        QVERIFY(!InstanceSettings::environmentNameProblem("TWO\nLINES").isEmpty());
        QVERIFY(InstanceSettings::environmentValueProblem("-Xmx2G \"a b\"").isEmpty());
        QVERIFY(InstanceSettings::environmentValueProblem("").isEmpty());
        QVERIFY(!InstanceSettings::environmentValueProblem("one\ntwo").isEmpty());
        QVERIFY(!InstanceSettings::environmentValueProblem(QString(20000, QLatin1Char('x'))).isEmpty());
    }

    void oneVariableIsOneOnWindows()
    {
        const QString stored = InstanceSettings::environmentWith("{}", "Path", "a");
        const QString again = InstanceSettings::environmentWith(stored, "PATH", "b");
#ifdef Q_OS_WIN
        QCOMPARE(InstanceSettings::environmentList(again).size(), 1);
#else
        QCOMPARE(InstanceSettings::environmentList(again).size(), 2);
#endif
        // Taking out the old spelling leaves the new one alone.
        QVERIFY(InstanceSettings::environmentWith(again, "Path", QString()).contains("PATH"));
    }

    // ---- the performance card

    void theCardShowsWhatTheRuntimeTimed()
    {
        auto launch = [](qint64 millis, bool complete, int minutesAgo) {
            Runtime::LaunchRecord record;
            record.when = QDateTime::fromMSecsSinceEpoch(1790000000000LL - minutesAgo * 60000LL);
            record.totalMillis = millis;
            record.complete = complete;
            return record;
        };
        // Nothing timed, nothing shown.
        QCOMPARE(InstancePerformance::factsFrom({}), InstancePerformance::Facts());
        // How the last games ran, in words: with what was changed when it got slower, and never as its cause.
        {
            const auto game = [](int day, int fps, int pauses, int memoryPauses, const QStringList& changed = {}) {
                PortalSocial::Run one;
                one.at = QDateTime(QDate(2026, 12, day), QTime(20, 0)).toMSecsSinceEpoch();
                one.measured = 1800;
                one.fps = fps;
                one.lowFps = fps / 2;
                one.pauses = pauses;
                one.memoryPauses = memoryPauses;
                one.longestMs = pauses > 0 ? 900 : 0;
                one.changed = changed;
                one.changes = static_cast<int>(changed.size());
                return one;
            };
            const QList<PortalSocial::Run> games{ game(1, 120, 0, 0), game(2, 120, 0, 0), game(3, 120, 0, 0), game(4, 80, 9, 8, { QStringLiteral("mod:Distant Horizons") }), game(5, 80, 9, 8), game(6, 80, 9, 8) };
            const QDateTime now(QDate(2026, 12, 7), QTime(12, 0));
            InstancePerformance::Facts ran;
            InstancePerformance::addRuns(ran, games, { { QStringLiteral("memory"), QStringLiteral("4096") } }, 4096, 32768, now);
            QCOMPARE(ran.games, 5);
            QCOMPARE(ran.freezes, 27);
            QCOMPARE(ran.runs.size(), 6);
            QVERIFY(ran.shift.startsWith(QStringLiteral("Slower since ")));
            QVERIFY(ran.shift.contains(QStringLiteral("Distant Horizons")));
            QCOMPARE(ran.advice.value(QStringLiteral("to")).toInt(), 6144);
            // Another amount since: the games before say nothing about it.
            InstancePerformance::Facts later;
            InstancePerformance::addRuns(later, games, { { QStringLiteral("memory"), QStringLiteral("4096") } }, 6144, 32768, now);
            QVERIFY(later.advice.isEmpty());
            InstancePerformance::Facts none;
            InstancePerformance::addRuns(none, {}, {}, 4096, 32768, now);
            QCOMPARE(none, InstancePerformance::Facts());
        }
        QCOMPARE(InstancePerformance::factsFrom({ launch(9000, false, 5) }).startupSeconds, 0);

        // One launch: its time, and nothing to call usual yet.
        auto facts = InstancePerformance::factsFrom({ launch(18200, true, 5) });
        QCOMPARE(facts.startupSeconds, 18);
        QCOMPARE(facts.usualStartupSeconds, 0);
        QCOMPARE(facts.launchCount, 1);
        QCOMPARE(facts.measuredAt, 1790000000000.0 - 5 * 60000.0);

        // Enough history: the newest against the median of the ones before, a launch that never got there left out.
        facts = InstancePerformance::factsFrom({ launch(24000, true, 50), launch(90000, true, 40), launch(25000, true, 30), launch(4000, false, 20), launch(18400, true, 10) });
        QCOMPARE(facts.startupSeconds, 18);
        QCOMPARE(facts.usualStartupSeconds, 25);
        QCOMPARE(facts.launchCount, 4);
    }

    // ---- sharing

    void whatWaitsToBePushedIsSaidInWords()
    {
        const QVariantMap changes{ { "updated", QVariantList{ 1, 2, 3 } }, { "added", QVariantList{ 1 } }, { "removed", QVariantList() } };
        QCOMPARE(InstanceSharing::describeChanges(changes), QStringLiteral("3 files updated, 1 added"));
        QVERIFY(InstanceSharing::describeChanges({}).isEmpty());
    }
};

QTEST_GUILESS_MAIN(InstanceLeftoversTest)

#include "InstanceLeftovers_test.moc"
