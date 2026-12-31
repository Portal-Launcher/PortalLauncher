// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "crashfix/CrashTrace.h"
#include "logs/CrashAnalyzer.h"

using namespace CrashTrace;

namespace {

::Runtime::ModFile mod(const char* file, const char* id, const char* name, const char* version, const QStringList& packages, bool on = true)
{
    ::Runtime::ModFile out;
    out.fileName = QString::fromLatin1(file);
    out.on = on;
    ::Runtime::ModSays says;
    says.id = QString::fromLatin1(id);
    says.name = QString::fromLatin1(name);
    says.version = QString::fromLatin1(version);
    out.says.mods.insert(QStringLiteral("fabric.mod.json"), { says });
    out.says.packages = QSet<QString>(packages.cbegin(), packages.cend());
    return out;
}

QList<::Runtime::ModFile> folder()
{
    const QString shared = QStringLiteral("com/eliotlash/mclib");
    return { mod("fabric-api-0.107.0+1.21.1.jar", "fabric-api", "Fabric API", "0.107.0", { "net/fabricmc/fabric/api/event", "net/fabricmc/fabric/impl/base" }),
             mod("iris-fabric-1.8.0+mc1.21.1.jar", "iris", "Iris", "1.8.0", { "net/irisshaders/iris", "net/irisshaders/iris/pipeline" }),
             mod("sodium-fabric-0.6.2+mc1.21.1.jar", "sodium", "Sodium", "0.6.2", { "net/caffeinemc/mods/sodium/client" }),
             mod("supplementaries-1.21.1-3.1.jar", "supplementaries", "Supplementaries", "3.1", { "net/mehvahdjukaar/supplementaries/common", "net/mehvahdjukaar/supplementaries/common/block", "net/mehvahdjukaar/supplementaries/common/items", shared }),
             mod("geckolib-fabric-1.21.1-4.6.jar", "geckolib", "GeckoLib", "4.6", { "software/bernie/geckolib", shared }) };
}

// A Fabric crash report: the loader writes no mod names into the lines.
QString fabricReport()
{
    return QStringLiteral(
        "---- Minecraft Crash Report ----\n"
        "// Oops.\n\n"
        "Time: 2026-12-19 20:14:03\n"
        "Description: Ticking block entity\n\n"
        "java.lang.RuntimeException: Exception while ticking\n"
        "\tat knot//net.minecraft.class_2818$class_5563.method_31703(class_2818.java:700)\n"
        "\tat knot//net.fabricmc.fabric.impl.base.event.ArrayBackedEvent.invoke(ArrayBackedEvent.java:40)\n"
        "\tat java.base/java.lang.Thread.run(Thread.java:1583)\n"
        "Caused by: java.lang.NullPointerException: Cannot invoke \"net.minecraft.class_1799.method_7960()\" because \"stack\" is null\n"
        "\tat java.base/java.util.Objects.requireNonNull(Objects.java:233)\n"
        "\tat knot//net.mehvahdjukaar.supplementaries.common.block.tiles.JarBlockTile.lambda$tick$4(JarBlockTile.java:84)\n"
        "\tat knot//net.minecraft.class_2818$class_5563.method_31703(class_2818.java:689)\n"
        "\t... 12 more\n\n\n"
        "A detailed walkthrough of the error, its code path and all known details is as follows:\n"
        "---------------------------------------------------------------------------------------\n\n"
        "-- Head --\n"
        "Stacktrace:\n"
        "\tat knot//net.irisshaders.iris.pipeline.Elsewhere.run(Elsewhere.java:1)\n");
}

}  // namespace

class CrashTraceTest : public QObject {
    Q_OBJECT

   private slots:
    void aReportIsReadWithItsCauses()
    {
        const QString text = fabricReport();
        const QList<Trace> crash = crashIn(text);
        QCOMPARE(crash.size(), 2);
        QCOMPARE(crash[0].error, QStringLiteral("java.lang.RuntimeException"));
        QCOMPARE(crash[1].error, QStringLiteral("java.lang.NullPointerException"));
        // The walkthrough underneath tells the same lines again and is not read.
        QCOMPARE(crash[0].frames.size() + crash[1].frames.size(), 6);
        const Frame& tile = crash[1].frames[1];
        QCOMPARE(tile.owner, QStringLiteral("net.mehvahdjukaar.supplementaries.common.block.tiles.JarBlockTile"));
        QCOMPARE(tile.method, QStringLiteral("lambda$tick$4"));
        QVERIFY(text.mid(tile.at).startsWith(QLatin1String("\tat knot//net.mehvahdjukaar")));
    }

    void aModIsKnownByTheCodeItsJarHolds()
    {
        const Owners owners(folder());
        QCOMPARE(owners.ofClass(QStringLiteral("net.caffeinemc.mods.sodium.client.render.SodiumWorldRenderer")), QStringLiteral("sodium-fabric-0.6.2+mc1.21.1.jar"));
        // Two jars carry this library: neither is named.
        QVERIFY(owners.ofClass(QStringLiteral("com.eliotlash.mclib.Parser")).isEmpty());
        QVERIFY(owners.ofClass(QStringLiteral("net.minecraft.class_310")).isEmpty());
        QVERIFY(owners.ofClass(QStringLiteral("some.other.Thing")).isEmpty());

        const Place place = placeOf(crashIn(fabricReport()), owners);
        QCOMPARE(place.mod, QStringLiteral("Supplementaries"));
        QCOMPARE(place.file, QStringLiteral("supplementaries-1.21.1-3.1.jar"));
    }

    void aModSwitchedOffIsOnlyMeantWhenNothingElseFits()
    {
        QList<::Runtime::ModFile> mods{ mod("sodium-old.jar", "sodium", "Sodium", "0.6.1", { "net/caffeinemc/mods/sodium/client" }, false),
                                        mod("sodium-new.jar", "sodium", "Sodium", "0.6.2", { "net/caffeinemc/mods/sodium/client" }) };
        const QString owner = QStringLiteral("net.caffeinemc.mods.sodium.client.render.Thing");
        QCOMPARE(Owners(mods).ofClass(owner), QStringLiteral("sodium-new.jar"));
        mods.removeLast();
        QCOMPARE(Owners(mods).ofClass(owner), QStringLiteral("sodium-old.jar"));
    }

    void aMixinWritesWhoseItIs()
    {
        const QString text = QStringLiteral(
            "Description: Rendering overlay\n\n"
            "java.lang.IllegalStateException: Buffer is closed\n"
            "\tat knot//net.minecraft.class_757.handler$zfe000$iris$onRender(class_757.java:2210)\n"
            "\tat knot//net.minecraft.class_757.method_3192(class_757.java:810)\n");
        const Place place = placeOf(crashIn(text), Owners(folder()));
        QCOMPARE(place.mod, QStringLiteral("Iris"));
    }

    void anErrorTheGameWentOnAfterIsNoCrash()
    {
        QVERIFY(crashIn(QStringLiteral("[20:14:03] [Render thread/WARN]: Could not load a texture\n"
                                       "java.io.FileNotFoundException: sodium:textures/missing.png\n"
                                       "\tat net.caffeinemc.mods.sodium.client.Textures.load(Textures.java:3)\n"
                                       "[20:15:00] [Render thread/INFO]: Stopping!\n"))
                    .isEmpty());
    }

    void theLogAloneIsReadFromWhereItFellOver()
    {
        const QList<Trace> crash = crashIn(QStringLiteral(
            "[20:14:01] [Render thread/ERROR]: Something small\n"
            "java.lang.IllegalArgumentException: not this one\n"
            "\tat net.irisshaders.iris.Iris.small(Iris.java:3)\n"
            "[20:14:03] [Render thread/FATAL]: Unreported exception thrown!\n"
            "java.lang.NullPointerException: null\r\n"
            "\tat knot//net.caffeinemc.mods.sodium.client.render.SodiumWorldRenderer.setup(SodiumWorldRenderer.java:3) ~[sodium-fabric-0.6.2+mc1.21.1.jar:?]\r\n"
            "[20:14:04] [Render thread/INFO]: more\n"
            "\tat net.irisshaders.iris.Iris.later(Iris.java:3)\n"));
        QCOMPARE(crash.size(), 1);
        QCOMPARE(crash[0].frames.size(), 1);
        QCOMPARE(crash[0].frames[0].jar, QStringLiteral("sodium-fabric-0.6.2+mc1.21.1.jar"));
    }

    void whatIsMissingIsReadInEveryForm_data()
    {
        QTest::addColumn<QString>("error");
        QTest::addColumn<QString>("message");
        QTest::addColumn<QString>("what");
        QTest::newRow("new Java") << "java.lang.NoSuchMethodError" << "'void net.foo.Bar.baz(int, java.lang.String)'" << "net.foo.Bar.baz";
        QTest::newRow("new Java, a constructor") << "java.lang.NoSuchMethodError" << "'void net.foo.Bar.<init>(int)'" << "net.foo.Bar.<init>";
        QTest::newRow("Java 8") << "java.lang.NoSuchMethodError" << "net.foo.Bar.baz(Ljava/lang/String;)V" << "net.foo.Bar.baz";
        QTest::newRow("a class") << "java.lang.NoClassDefFoundError" << "net/foo/Bar" << "net.foo.Bar";
        QTest::newRow("a class that broke earlier") << "java.lang.NoClassDefFoundError" << "Could not initialize class net.foo.Bar" << "";
        QTest::newRow("a field") << "java.lang.NoSuchFieldError" << "Class net.foo.Bar does not have member field 'int FOO'" << "net.foo.Bar.FOO";
        QTest::newRow("another error") << "java.lang.NullPointerException" << "net.foo.Bar.baz" << "";
    }
    void whatIsMissingIsReadInEveryForm()
    {
        QFETCH(QString, error);
        QFETCH(QString, message);
        QTEST(missingName(error, message), "what");
    }

    void twoModsThatDoNotFitAreBothNamed()
    {
        const QString text = QStringLiteral(
            "---- Minecraft Crash Report ----\nDescription: Initializing game\n\n"
            "java.lang.NoSuchMethodError: 'void net.caffeinemc.mods.sodium.client.render.chunk.RenderSectionManager.markGraphDirty(int)'\n"
            "\tat knot//net.irisshaders.iris.pipeline.IrisRenderingPipeline.<init>(IrisRenderingPipeline.java:120)\n"
            "\tat knot//net.minecraft.class_310.method_1523(class_310.java:1200)\n");
        const auto findings = CrashAnalyzer::analyze(text, folder());
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].kind, QStringLiteral("mismatch"));
        QVERIFY(findings[0].title.contains(QStringLiteral("Iris")) && findings[0].title.contains(QStringLiteral("Sodium")));
        QCOMPARE(findings[0].culprits, QStringList({ "iris", "sodium" }));
        QCOMPARE(findings[0].culpritFile, QStringLiteral("iris-fabric-1.8.0+mc1.21.1.jar"));
        // The log cannot say which of the two is wrong.
        QVERIFY(!findings[0].namedCause);
        QVERIFY(findings[0].line.contains(QStringLiteral("NoSuchMethodError")));
    }

    void aModMadeForAnotherMinecraft()
    {
        const auto findings = CrashAnalyzer::analyze(QStringLiteral(
            "---- Minecraft Crash Report ----\nDescription: Unexpected error\n\n"
            "java.lang.NoSuchFieldError: Class net.minecraft.class_1802 does not have member field 'net.minecraft.class_1792 field_8687'\n"
            "\tat knot//net.mehvahdjukaar.supplementaries.common.items.Keys.<clinit>(Keys.java:12)\n"), folder());
        QCOMPARE(findings.size(), 1);
        QVERIFY(findings[0].title.contains(QStringLiteral("Supplementaries")));
        QVERIFY(findings[0].explanation.contains(QStringLiteral("Minecraft")));
    }

    void aFabricCrashSaysWhereItHappened()
    {
        const auto findings = CrashAnalyzer::analyze(fabricReport(), folder());
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].kind, QStringLiteral("inside"));
        QCOMPARE(findings[0].culprits, QStringList{ QStringLiteral("supplementaries") });
        QVERIFY(!findings[0].namedCause);
        QVERIFY(findings[0].line.startsWith(QStringLiteral("at knot//net.mehvahdjukaar")));
    }

    void theGeneralWordNeverStandsBeforeTheOneThatNamesAMod()
    {
        // A mixin failed without a name, and the lines lead to a mod.
        const auto findings = CrashAnalyzer::analyze(QStringLiteral(
            "---- Minecraft Crash Report ----\nDescription: Initializing game\n\n"
            "java.lang.RuntimeException: Mixin transformation of net.minecraft.class_761 failed\n"
            "\tat knot//net.irisshaders.iris.Iris.onEarlyInitialize(Iris.java:30)\n"
            "Caused by: org.spongepowered.asm.mixin.transformer.throwables.MixinTransformerError: An unexpected critical error was encountered\n"
            "\tat org.spongepowered.asm.mixin.transformer.MixinProcessor.applyMixins(MixinProcessor.java:392)\n"), folder());
        QCOMPARE(findings.size(), 2);
        QCOMPARE(findings[0].culprits, QStringList{ QStringLiteral("iris") });
        QVERIFY(findings[1].culprits.isEmpty());
    }

    void whatTheLoaderSaysNeedsNoTrail()
    {
        const auto findings = CrashAnalyzer::analyze(QStringLiteral(
            "[20:14:03] [main/ERROR]: Could not execute entrypoint stage 'client' due to errors, provided by 'sodium' at 'net.caffeinemc.mods.sodium.SodiumMod'!\n"
            "java.lang.RuntimeException: Could not execute entrypoint stage 'client' due to errors, provided by 'sodium'!\n"
            "\tat net.fabricmc.loader.impl.FabricLoaderImpl.lambda$invokeEntrypoints$2(FabricLoaderImpl.java:409)\n"
            "Caused by: java.lang.IllegalStateException: No\n"
            "\tat knot//net.caffeinemc.mods.sodium.client.SodiumClient.start(SodiumClient.java:9)\n"), folder());
        QCOMPARE(findings.size(), 1);
        QVERIFY(findings[0].namedCause);
        QVERIFY(findings[0].title.startsWith(QStringLiteral("Sodium")));
    }

    void theSameCrashHasTheSameSignature()
    {
        const auto text = [](int line, const char* made) {
            return QStringLiteral("Description: Ticking entity\n\n"
                                  "java.lang.NullPointerException: null\n"
                                  "\tat knot//net.mehvahdjukaar.supplementaries.common.Thing.lambda$tick$%1(Thing.java:%2)\n"
                                  "\tat knot//net.minecraft.class_1297.handler$%3$supplementaries$onTick(class_1297.java:%2)\n"
                                  "\tat knot//net.mehvahdjukaar.supplementaries.common.Thing$$Lambda/0x000001f4a%2.run(Unknown Source)\n")
                .arg(line % 7)
                .arg(line)
                .arg(QLatin1String(made));
        };
        const auto of = [](const QString& log) { return signature(QStringLiteral("inside"), QStringLiteral("supplementaries"), crashIn(log)); };
        QCOMPARE(of(text(84, "zfe000")), of(text(91, "bcd000")));
        QVERIFY(of(text(84, "zfe000")).contains(QStringLiteral("Thing.lambda$tick")));
        QVERIFY(of(text(84, "zfe000")) != of(fabricReport()));
    }
};

QTEST_GUILESS_MAIN(CrashTraceTest)

#include "CrashTrace_test.moc"
