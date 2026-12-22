// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>
#include <functional>

#include "crashfix/CrashHunt.h"
#include "crashfix/CrashLadder.h"
#include "crashfix/LogScrub.h"
#include "crashfix/RunStage.h"
#include "logs/CrashAnalyzer.h"
#include "ui/shell/InstanceHunt.h"

using namespace CrashHunt;

namespace {

// A pack shaped like a real Fabric one: a few libraries most mods need, a pair that need each other,
// add-ons that need their main mod, and plenty that need only the API.
QList<Mod> pack(int count)
{
    QList<Mod> mods;
    const auto add = [&mods](const QString& file, const QStringList& needs) { mods.append({ file, file.section(QLatin1Char('-'), 0, 0), QStringLiteral("1.0"), needs }); };
    add(QStringLiteral("fabric-api-0.107.0+1.21.1.jar"), {});
    add(QStringLiteral("cloth-config-15.0.140-fabric.jar"), { QStringLiteral("fabric-api-0.107.0+1.21.1.jar") });
    add(QStringLiteral("trinkets-3.10.0.jar"), { QStringLiteral("cardinal-components-api-6.1.1.jar") });
    add(QStringLiteral("cardinal-components-api-6.1.1.jar"), { QStringLiteral("trinkets-3.10.0.jar") });
    add(QStringLiteral("create-fabric-0.5.1-j-build.1631+mc1.20.1.jar"), { QStringLiteral("fabric-api-0.107.0+1.21.1.jar") });
    for (int i = 0; mods.size() < count; i++) {
        QStringList needs{ QStringLiteral("fabric-api-0.107.0+1.21.1.jar") };
        if (i % 4 == 0)
            needs.append(QStringLiteral("cloth-config-15.0.140-fabric.jar"));
        if (i % 9 == 0)
            needs.append(QStringLiteral("trinkets-3.10.0.jar"));
        if (i % 13 == 0)
            needs.append(QStringLiteral("create-fabric-0.5.1-j-build.1631+mc1.20.1.jar"));
        add(QStringLiteral("some-mod-%1-fabric-%2.%3.jar").arg(i).arg(i % 7).arg(i % 11), needs);
    }
    return mods;
}

// Plays the search through with a game that crashes by `rule`, checking every test on the way.
State play(const QList<Mod>& mods, const std::function<bool(const QSet<QString>&)>& rule, int limit = 80)
{
    State state = begin(mods);
    QHash<QString, QStringList> needs;
    for (const Mod& mod : mods)
        needs.insert(mod.file, mod.needs);
    for (int i = 0; i < limit && !over(state); i++) {
        const QStringList on = onNow(state);
        const QSet<QString> lit(on.begin(), on.end());
        // Never a mod on without what it needs.
        for (const QString& file : on) {
            for (const QString& need : needs.value(file))
                if (!lit.contains(need))
                    qFatal("%s is on without %s", qPrintable(file), qPrintable(need));
        }
        answer(state, rule(lit));
    }
    return state;
}

}  // namespace

class CrashRepairTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- The analyzer -------------------------------------------------------

    void fabricSaysWhatIsMissingAndWhatIsTooOld()
    {
        const auto findings = CrashAnalyzer::analyze(QStringLiteral(
            "\t - Mod 'Zoomify' (zoomify) 2.14.0+1.21.1 requires version 3.6.1 or later of mod 'YetAnotherConfigLib' (yet_another_config_lib_v3), which is missing!\n"
            "\t - Mod 'Iris Shaders' (iris) 1.8.8+mc1.21.1 requires version 0.6.13 or later of mod 'Sodium' (sodium), but only the wrong version is present: 0.6.0+mc1.21.1!\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].kind, QStringLiteral("dependency"));
        QCOMPARE(findings[0].requirements.size(), 2);
        const auto& missing = findings[0].requirements[0];
        QCOMPARE(missing.id, QStringLiteral("yet_another_config_lib_v3"));
        QCOMPARE(missing.name, QStringLiteral("YetAnotherConfigLib"));
        QCOMPARE(missing.minimum, QStringLiteral("3.6.1"));
        QVERIFY(missing.present.isEmpty());
        const auto& old = findings[0].requirements[1];
        QCOMPARE(old.requesterName, QStringLiteral("Iris Shaders"));
        QCOMPARE(old.minimum, QStringLiteral("0.6.13"));
        QCOMPARE(old.present, QStringLiteral("0.6.0+mc1.21.1"));
    }

    void forgeRangesBecomeTheLowestVersion()
    {
        const auto findings = CrashAnalyzer::analyze(QStringLiteral(
            "Missing or unsupported mandatory dependencies:\n"
            "\tMod ID: 'geckolib', Requested by: 'ironsspellbooks', Expected range: '[4.2.1,)', Actual version: '[MISSING]'\n"
            "\tMod ID: 'curios', Requested by: 'artifacts', Expected range: '[9.0.4,10)', Actual version: '9.0.2'\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].requirements.size(), 2);
        QCOMPARE(findings[0].requirements[0].minimum, QStringLiteral("4.2.1"));
        QVERIFY(findings[0].requirements[0].present.isEmpty());
        QCOMPARE(findings[0].requirements[1].present, QStringLiteral("9.0.2"));
    }

    void oldLoadersNeedJava8()
    {
        const auto findings = CrashAnalyzer::analyze(QStringLiteral(
            "java.lang.ClassCastException: class jdk.internal.loader.ClassLoaders$AppClassLoader cannot be cast to class java.net.URLClassLoader"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].kind, QStringLiteral("java"));
        QCOMPARE(findings[0].javaNeeded, 8);
    }

    void aNeoForgeFrameNamesTheModAndItsJar()
    {
        const auto findings = CrashAnalyzer::analyze(QStringLiteral(
            "Description: Ticking block entity\n\n"
            "java.lang.NullPointerException: Cannot invoke \"BlockState.getBlock()\" because \"state\" is null\n"
            "\tat java.base/java.util.Objects.requireNonNull(Objects.java:233) ~[?:?] {}\n"
            "\tat TRANSFORMER/minecraft@1.21.1/net.minecraft.world.level.Level.getBlockState(Level.java:400) ~[client-1.21.1-srg.jar%23998!/:?] {re:mixin}\n"
            "\tat TRANSFORMER/supplementaries@4.5.20/net.mehvahdjukaar.supplementaries.Thing.tick(Thing.java:84) ~[supplementaries-neoforge-1.21.1-4.5.20.jar%23412!/:4.5.20] {}\n"
            "\tat TRANSFORMER/create@6.0.4/com.simibubi.create.Other.tick(Other.java:1) ~[create-1.21.1-6.0.4.jar%23300!/:6.0.4] {}\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].kind, QStringLiteral("inside"));
        QCOMPARE(findings[0].culprits.first(), QStringLiteral("supplementaries"));
        QCOMPARE(findings[0].culpritFile, QStringLiteral("supplementaries-neoforge-1.21.1-4.5.20.jar"));
        QVERIFY(!findings[0].namedCause);
    }

    void forgesOwnSuspectIsACause()
    {
        const auto findings = CrashAnalyzer::analyze(QStringLiteral(
            "Description: Rendering screen\nSuspected Mods: \n\tStarcatcher (starcatcher), Version: 3.0.6\n\t\tIssue tracker URL: https://example.invalid\n"));
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].culprits.first(), QStringLiteral("starcatcher"));
        QVERIFY(findings[0].namedCause);
    }

    void aLogThatEndsInAnErrorIsACrash()
    {
        const QString crashed = QStringLiteral("[12:00:00] [main/INFO]: Loading\nException in thread \"main\" java.lang.IllegalStateException: Failed to load registries\n");
        QVERIFY(CrashAnalyzer::endsInError(crashed));
        const auto findings = CrashAnalyzer::analyze(crashed);
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].kind, QStringLiteral("exception"));
        QVERIFY(findings[0].explanation.contains(QStringLiteral("IllegalStateException")));
        // An error early on, then a clean close, is not a crash.
        QVERIFY(!CrashAnalyzer::endsInError(QStringLiteral("[main/ERROR]: Encountered an unexpected exception\n[Render thread/INFO]: Stopping!\n")));
    }

    void fatalErrorsSayWhoseDriver()
    {
        const auto amd = CrashAnalyzer::analyzeFatalError(QStringLiteral("# Problematic frame:\n# C  [atio6axx.dll+0x1a2b3c]\n"));
        QCOMPARE(amd.size(), 1);
        QCOMPARE(amd[0].kind, QStringLiteral("driver"));
        QCOMPARE(amd[0].driverMaker, QStringLiteral("AMD"));
        const auto nvidia = CrashAnalyzer::analyzeFatalError(QStringLiteral("# Problematic frame:\n# C  [nvoglv64.dll+0x9f12]\n"));
        QCOMPARE(nvidia[0].driverMaker, QStringLiteral("NVIDIA"));
        const auto memory = CrashAnalyzer::analyzeFatalError(QStringLiteral("# There is insufficient memory for the Java Runtime Environment to continue.\n# Native memory allocation (malloc) failed"));
        QCOMPARE(memory[0].kind, QStringLiteral("nativeMemory"));
        const auto jvm = CrashAnalyzer::analyzeFatalError(QStringLiteral("# Problematic frame:\n# V  [jvm.dll+0x3c4e1]\n"));
        QCOMPARE(jvm[0].kind, QStringLiteral("exception"));
    }

    // ---- The ladder ---------------------------------------------------------

    void theLadderPutsTheNamedCauseFirst()
    {
        CrashLadder::Facts f;
        f.kind = QStringLiteral("memory");
        f.memoryCanChange = true;
        f.modsOn = 200;
        QCOMPARE(CrashLadder::order(f), QStringList({ "memory" }));

        f = {};
        f.kind = QStringLiteral("java");
        f.modsOn = 40;
        QCOMPARE(CrashLadder::order(f), QStringList({ "getJava" }));
        f.javaHere = true;
        QCOMPARE(CrashLadder::order(f), QStringList({ "java" }));

        // A missing library: get it first, then play without the mod that asks, then the search.
        f = {};
        f.kind = QStringLiteral("dependency");
        f.dependencyMissing = true;
        f.suspectIsFile = true;
        f.suspectEnabled = true;
        f.suspectUpdateKnown = true;
        f.modsOn = 40;
        QCOMPARE(CrashLadder::order(f), QStringList({ "getDependency", "fix", "hunt" }));
        f.dependencyMissing = false;
        f.dependencyUpdateFits = true;
        QCOMPARE(CrashLadder::order(f).first(), QStringLiteral("updateDependency"));
    }

    void theLadderKeepsTheModBeforeTurningItOff()
    {
        CrashLadder::Facts f;
        f.kind = QStringLiteral("mixin");
        f.suspectIsFile = true;
        f.suspectEnabled = true;
        f.suspectUpdateKnown = true;
        f.canGoBack = true;
        f.modsOn = 40;
        QCOMPARE(CrashLadder::order(f), QStringList({ "update", "goBack", "fix", "hunt" }));
        f.suspectUpdateKnown = false;
        f.suspectCanLook = true;
        f.canUndoUpdate = true;
        QCOMPARE(CrashLadder::order(f), QStringList({ "undo", "look", "goBack", "fix", "hunt" }));
    }

    void aSuspectThatIsNoFileLeadsToTheSearch()
    {
        CrashLadder::Facts f;
        f.kind = QStringLiteral("mixin");
        f.modsOn = 40;
        QCOMPARE(CrashLadder::order(f), QStringList({ "hunt" }));
        // One mod cannot be searched among.
        f.modsOn = 1;
        QVERIFY(CrashLadder::order(f).isEmpty());
        // Nor is there anything to search for when the driver crashed.
        f.kind = QStringLiteral("driver");
        f.modsOn = 40;
        QVERIFY(CrashLadder::order(f).isEmpty());
    }

    void aMemberGetsTheNoteSecondAndASearchLeftHalfWayComesFirst()
    {
        CrashLadder::Facts f;
        f.kind = QStringLiteral("mixin");
        f.suspectIsFile = true;
        f.suspectEnabled = true;
        f.modsOn = 40;
        f.member = true;
        QCOMPARE(CrashLadder::order(f), QStringList({ "fix", "note", "hunt" }));
        f.searchPaused = true;
        QCOMPARE(CrashLadder::order(f), QStringList({ "resume", "note", "fix" }));
    }

    void memoryGoesUpInWholeStepsAndNeverPastTheCeiling()
    {
        QCOMPARE(CrashLadder::raisedMemory(2048, 4096, 12288), 4096);
        QCOMPARE(CrashLadder::raisedMemory(4096, 8192, 12288), 8192);
        QCOMPARE(CrashLadder::raisedMemory(8192, 8192, 12288), 10240);
        QCOMPARE(CrashLadder::raisedMemory(11264, 8192, 12288), 12288);
        QCOMPARE(CrashLadder::raisedMemory(12288, 8192, 12288), 0);
        QCOMPARE(CrashLadder::loweredMemory(14336, 8192), 8192);
        QCOMPARE(CrashLadder::loweredMemory(4096, 8192), 0);
    }

    void javaReleasesAndBundledModules()
    {
        QCOMPARE(CrashLadder::javaMajorOf(QStringLiteral("IMPLEMENTOR=\"Microsoft\"\nJAVA_VERSION=\"21.0.7\"\n")), 21);
        QCOMPARE(CrashLadder::javaMajorOf(QStringLiteral("JAVA_VERSION=\"1.8.0_402\"")), 8);
        QCOMPARE(CrashLadder::javaMajorOf(QStringLiteral("nothing here")), 0);
        const QStringList ids{ "c2me", "sodium", "create", "create_sa" };
        QCOMPARE(CrashLadder::bundledIn(QStringLiteral("c2me_client_uncapvd"), ids), QStringLiteral("c2me"));
        QCOMPARE(CrashLadder::bundledIn(QStringLiteral("create_sa_compat"), ids), QStringLiteral("create_sa"));
        QVERIFY(CrashLadder::bundledIn(QStringLiteral("sodiumextra"), ids).isEmpty());
        QVERIFY(CrashLadder::bundledIn(QStringLiteral("fabric-rendering-v1"), ids).isEmpty());
    }

    // ---- The search ---------------------------------------------------------

    void unitsKeepWhatIsNeededFirstAndPairsTogether()
    {
        const QList<QStringList> units = unitsOf(pack(12));
        int api = -1, cloth = -1, pair = -1;
        for (int i = 0; i < units.size(); i++) {
            if (units[i].contains(QStringLiteral("fabric-api-0.107.0+1.21.1.jar")))
                api = i;
            if (units[i].contains(QStringLiteral("cloth-config-15.0.140-fabric.jar")))
                cloth = i;
            if (units[i].contains(QStringLiteral("trinkets-3.10.0.jar")))
                pair = i;
        }
        QVERIFY(api >= 0 && cloth > api);
        QCOMPARE(units[pair].size(), 2);
        QVERIFY(units[pair].contains(QStringLiteral("cardinal-components-api-6.1.1.jar")));
    }

    void oneModAmongThreeHundredInAboutTenTests()
    {
        const QList<Mod> mods = pack(300);
        const QString culprit = QStringLiteral("some-mod-187-fabric-5.0.jar");
        const State state = play(mods, [&culprit](const QSet<QString>& on) { return on.contains(culprit); });
        QCOMPARE(state.phase, Phase::Found);
        QCOMPARE(culprits(state), QStringList({ culprit }));
        const int units = static_cast<int>(unitsOf(mods).size());
        QVERIFY2(state.tests <= static_cast<int>(std::ceil(std::log2(units))) + 2, qPrintable(QString::number(state.tests)));
    }

    void aLibraryCanBeTheCulprit()
    {
        const QString culprit = QStringLiteral("cloth-config-15.0.140-fabric.jar");
        const State state = play(pack(60), [&culprit](const QSet<QString>& on) { return on.contains(culprit); });
        QCOMPARE(culprits(state), QStringList({ culprit }));
    }

    void twoModsTogether()
    {
        const QString a = QStringLiteral("some-mod-12-fabric-5.1.jar");
        const QString b = QStringLiteral("some-mod-200-fabric-4.2.jar");
        const State state = play(pack(300), [&](const QSet<QString>& on) { return on.contains(a) && on.contains(b); });
        QCOMPARE(state.phase, Phase::Found);
        QStringList found = culprits(state);
        found.sort();
        QCOMPARE(found, QStringList({ a, b }));
        QVERIFY(state.tests <= 22);
    }

    void threeModsTogether()
    {
        const QStringList three{ QStringLiteral("some-mod-3-fabric-3.3.jar"), QStringLiteral("some-mod-90-fabric-6.2.jar"), QStringLiteral("some-mod-141-fabric-1.9.jar") };
        const State state = play(pack(150), [&](const QSet<QString>& on) { return on.contains(three[0]) && on.contains(three[1]) && on.contains(three[2]); });
        QCOMPARE(state.phase, Phase::Found);
        QStringList found = culprits(state);
        found.sort();
        QStringList want = three;
        want.sort();
        QCOMPARE(found, want);
    }

    void aCrashThatWentAwayEndsWithNothingChanged()
    {
        const State state = play(pack(80), [](const QSet<QString>&) { return false; });
        QCOMPARE(state.phase, Phase::WentAway);
        QVERIFY(culprits(state).isEmpty());
        // Halving all the way down, then everything on once.
        QVERIFY(state.tests <= 9);
    }

    void answersThatDisagreeEndInsteadOfGoingRound()
    {
        auto* random = QRandomGenerator::global();
        for (int run = 0; run < 40; run++) {
            const State state = play(pack(120), [random](const QSet<QString>&) { return random->bounded(2) == 0; }, 200);
            QVERIFY(over(state));
            QVERIFY(state.tests < 60);
        }
    }

    void pickedUpAfterTheLauncherWasKilled()
    {
        const QList<Mod> mods = pack(300);
        const QString a = QStringLiteral("some-mod-40-fabric-5.7.jar");
        const QString b = QStringLiteral("some-mod-250-fabric-5.8.jar");
        const auto rule = [&](const QStringList& on) { return on.contains(a) && on.contains(b); };
        const State straight = play(mods, [&](const QSet<QString>& on) { return on.contains(a) && on.contains(b); });

        // Stopped after every number of answers, written to disk and read back: the same tests, the same end.
        for (int stopAt = 0; stopAt < straight.tests; stopAt++) {
            State state = begin(mods);
            for (int i = 0; i < stopAt; i++)
                answer(state, rule(onNow(state)));
            const QByteArray written = QJsonDocument(toJson(state)).toJson();
            State back = fromJson(QJsonDocument::fromJson(written).object());
            QCOMPARE(onNow(back), onNow(state));
            while (!over(back))
                answer(back, rule(onNow(back)));
            QCOMPARE(back.tests, straight.tests);
            QCOMPARE(culprits(back), culprits(straight));
        }
    }

    void anAnswerCanBeTakenBack()
    {
        State state = begin(pack(64));
        const QStringList first = onNow(state);
        answer(state, true);
        const QStringList second = onNow(state);
        QVERIFY(first != second);
        QVERIFY(takeBack(state));
        QCOMPARE(onNow(state), first);
        QCOMPARE(state.tests, 0);
        QVERIFY(!takeBack(state));
    }

    void aDependencyLearnedMidwayIsKeptFromThenOn()
    {
        QList<Mod> mods = pack(40);
        State state = begin(mods);
        answer(state, false);
        const QString needy = QStringLiteral("some-mod-30-fabric-2.8.jar");
        const QString needed = QStringLiteral("some-mod-2-fabric-2.2.jar");
        learn(state, needy, needed);
        for (int i = 0; i < 20 && !over(state); i++) {
            const QStringList on = onNow(state);
            if (on.contains(needy))
                QVERIFY(on.contains(needed));
            answer(state, on.contains(needy));
        }
        QCOMPARE(culprits(state), QStringList({ needy }));
    }

    void aJournalCutShortDoesNotSendTheSearchAstray()
    {
        QJsonObject broken = toJson(begin(pack(20)));
        broken.insert(QStringLiteral("hi"), 999);
        QCOMPARE(fromJson(broken).phase, Phase::Mixed);
        QCOMPARE(fromJson(QJsonObject()).phase, Phase::Mixed);
    }

    void aSearchLeftWhileItsTestRanStillPutsTheFilesBack()
    {
        // Another instance was opened while the test game ran: nothing could move, and the journal says so.
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QVERIFY(QDir(root.path()).mkpath(QStringLiteral("mods")));
        const QDir mods(QDir(root.path()).filePath(QStringLiteral("mods")));
        const QList<Mod> all = pack(4);
        for (int i = 0; i < all.size(); i++) {
            QFile file(mods.filePath(all.at(i).file + (i < 2 ? QStringLiteral(".disabled") : QString())));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        QFile journal(Portal::InstanceHunt::journalOf(root.path()));
        QVERIFY(journal.open(QIODevice::WriteOnly));
        journal.write(QJsonDocument(QJsonObject{ { "formatVersion", 1 }, { "applied", true }, { "state", toJson(begin(all)) } }).toJson());
        journal.close();

        QVERIFY(Portal::InstanceHunt::switched(root.path()));
        QCOMPARE(Portal::InstanceHunt::restore(root.path(), mods.path()), 2);
        QVERIFY(!Portal::InstanceHunt::switched(root.path()));
        for (const Mod& mod : all)
            QVERIFY(QFile::exists(mods.filePath(mod.file)));
        QCOMPARE(Portal::InstanceHunt::restore(root.path(), mods.path()), 0);
    }

    void aSearchOnlySwitchesFilesInItsModsFolder()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QVERIFY(QDir(root.path()).mkpath(QStringLiteral("mods")));
        const QDir mods(QDir(root.path()).filePath(QStringLiteral("mods")));
        // A file beside the mods folder that is switched off on purpose
        const QString outside = QDir(root.path()).filePath(QStringLiteral("outside.jar"));
        QFile file(outside + QStringLiteral(".disabled"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QList<Mod> all = pack(4);
        all[1].file = QStringLiteral("../outside.jar");
        QFile own(mods.filePath(all.at(0).file + QStringLiteral(".disabled")));
        QVERIFY(own.open(QIODevice::WriteOnly));
        own.close();
        QFile journal(Portal::InstanceHunt::journalOf(root.path()));
        QVERIFY(journal.open(QIODevice::WriteOnly));
        journal.write(QJsonDocument(QJsonObject{ { "formatVersion", 1 }, { "applied", true }, { "state", toJson(begin(all)) } }).toJson());
        journal.close();

        QCOMPARE(Portal::InstanceHunt::restore(root.path(), mods.path()), 1);
        QVERIFY(QFile::exists(mods.filePath(all.at(0).file)));
        QVERIFY(!QFile::exists(outside));
        QVERIFY(QFile::exists(outside + QStringLiteral(".disabled")));
    }

    // ---- How far a run got ----------------------------------------------------

    void stagesFromPlainLinesAndMarkers()
    {
        QCOMPARE(RunStage::reached(QStringLiteral("[main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.9\n")), int(RunStage::Started));
        QCOMPARE(RunStage::reached(QStringLiteral("[Render thread/INFO]: Backend library: LWJGL version 3.3.3\n")), int(RunStage::Window));
        QCOMPARE(RunStage::reached(QStringLiteral("[Render thread/INFO]: Sound engine started\n")), int(RunStage::Frame));
        QCOMPARE(RunStage::reached(QStringLiteral("[12:00:01] [Render thread/INFO]: [portal] title-screen 18234\n")), int(RunStage::Title));
        QCOMPARE(RunStage::reached(QStringLiteral("[Server thread/INFO]: Preparing spawn area: 84%\n")), int(RunStage::World));
        QVERIFY(RunStage::past(RunStage::Started, RunStage::Frame));
        QVERIFY(!RunStage::past(RunStage::Started, RunStage::Window));
        QVERIFY(!RunStage::past(RunStage::World, RunStage::World));
        QVERIFY(RunStage::past(RunStage::Title, RunStage::World));
    }

    // ---- What leaves the PC -------------------------------------------------

    void scrubbingTakesOutWhatNamesThePerson()
    {
        LogScrub::Known known;
        known.names = { QStringLiteral("KevWalsh_2009") };
        known.ids = { QStringLiteral("0a1b2c3d-4e5f-6071-8293-a4b5c6d7e8f9") };
        known.people = { QStringLiteral("Kevin Walsh"), QStringLiteral("kevin") };
        const QString log = QStringLiteral(
            "[main/INFO]: ModLauncher running: args [--username, KevWalsh_2009, --version, 1.21.1, --gameDir, C:\\Users\\Kevin Walsh\\AppData\\Roaming\\PrismLauncher\\instances\\x, "
            "--accessToken, eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0NTY3ODkwIn0.dozjgNryP4J3jVmNHl0w5N_XgL0n3I9PlFUP0THsR8U, --uuid, 0a1b2c3d4e5f60718293a4b5c6d7e8f9, --userType, msa]\n"
            "[main/INFO]: Setting user: KevWalsh_2009\n"
            "Source=union:/C:/Users/Kevin%20Walsh/AppData/Roaming/PrismLauncher/libraries/x.jar\n"
            "[Render thread/INFO]: KevWalsh_2009 joined the game, write to kevin.walsh@example.com\n"
            "[Render thread/INFO]: Loaded config from /home/kevin/.minecraft/config\n"
            "[main/INFO]: Running as kevin on KEVINS-PC\n");
        const QString out = LogScrub::scrub(log, known);
        for (const char* gone : { "KevWalsh_2009", "Kevin Walsh", "Kevin%20Walsh", "eyJhbGci", "0a1b2c3d", "kevin.walsh@", "/home/kevin" })
            QVERIFY2(!out.contains(QLatin1String(gone), Qt::CaseInsensitive), gone);
        QVERIFY(out.contains(QStringLiteral("C:\\Users\\<user>\\AppData")));
        QVERIFY(out.contains(QStringLiteral("--accessToken, <token>")));
        QVERIFY(out.contains(QStringLiteral("Setting user: <player>")));
        // The words around it stay: the log still says what it said.
        QVERIFY(out.contains(QStringLiteral("joined the game")));
        QVERIFY(out.contains(QStringLiteral("PrismLauncher\\instances\\x")));
    }

    void longLogsKeepTheirEnd()
    {
        QStringList lines;
        for (int i = 0; i < 30000; i++)
            lines.append(QStringLiteral("line %1").arg(i));
        const QString out = LogScrub::fit(lines.join(QLatin1Char('\n')), 25000);
        QVERIFY(out.split(QLatin1Char('\n')).size() <= 25000);
        QVERIFY(out.endsWith(QStringLiteral("line 29999")));
        QVERIFY(out.startsWith(QStringLiteral("line 0\n")));
        QVERIFY(out.contains(QStringLiteral("left out")));
    }
};

QTEST_GUILESS_MAIN(CrashRepairTest)

#include "CrashRepair_test.moc"
