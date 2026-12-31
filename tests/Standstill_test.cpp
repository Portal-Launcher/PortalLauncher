// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "crashfix/Standstill.h"
#include "logs/CrashAnalyzer.h"

namespace {

// A second for each number from `from` to `to`, with this many pictures in it.
QByteArray seconds(int from, int to, int pictures)
{
    QByteArray out;
    for (int second = from; second < to; second++)
        out += QByteArray::number(second * 1000) + ' ' + QByteArray::number(pictures) + (pictures > 0 ? " 10.00 12.00 15.00\n" : " 0.00 0.00 0.00\n");
    return out;
}

const QByteArray kStart = "# portal-frames 1 jvm-start-epoch-ms=1790000000000\n# marker title-screen 60000\n";

QList<Runtime::ModFile> folder()
{
    Runtime::ModFile file;
    file.fileName = QStringLiteral("lithostitched-1.21.1-1.4.jar");
    Runtime::ModSays says;
    says.id = QStringLiteral("lithostitched");
    says.name = QStringLiteral("Lithostitched");
    says.version = QStringLiteral("1.4");
    file.says.mods.insert(QStringLiteral("fabric"), { says });
    file.says.packages = { QStringLiteral("dev/worldgen/lithostitched/worldgen") };
    return { file };
}

const QStringList kWaiting{ QStringLiteral("Full thread dump OpenJDK 64-Bit Server VM (21.0.7+6-LTS mixed mode, sharing):"),
                            QString(),
                            QStringLiteral("\"Render thread\" #1 [18652] prio=10 os_prio=2 cpu=41203.12ms elapsed=812.44s tid=0x000001f4 nid=18652 runnable  [0x000000d1]"),
                            QStringLiteral("   java.lang.Thread.State: RUNNABLE"),
                            QStringLiteral("\tat java.util.HashMap.get(java.base@21.0.7/HashMap.java:564)"),
                            QStringLiteral("\tat dev.worldgen.lithostitched.worldgen.Finder.search(Finder.java:88)"),
                            QStringLiteral("\t- locked <0x00000006c1d2f0a8> (a java.lang.Object)"),
                            QStringLiteral("\tat net.minecraft.class_310.method_1523(class_310.java:1285)"),
                            QString(),
                            QStringLiteral("\"Server thread\" #88 prio=8 waiting on condition"),
                            QStringLiteral("   java.lang.Thread.State: WAITING (parking)"),
                            QStringLiteral("\tat jdk.internal.misc.Unsafe.park(java.base@21.0.7/Native Method)") };

}  // namespace

// A game whose picture stands still.
class StandstillTest : public QObject {
    Q_OBJECT

   private slots:
    void aMinuteWithoutAPictureInAWorld()
    {
        Standstill::Meter meter;
        meter.feed(kStart + "# world 70000\n" + seconds(70, 200, 90));
        QCOMPARE(meter.still(), 0);
        QVERIFY(!meter.stuck());
        meter.feed(seconds(200, 250, 0));
        QVERIFY(!meter.stuck());
        // In pieces that end in the middle of a line.
        const QByteArray more = seconds(250, 262, 0);
        for (qsizetype i = 0; i < more.size(); i += 5)
            meter.feed(more.mid(i, 5));
        QVERIFY(meter.stuck());
        QCOMPARE(meter.still(), 62);
        // The picture is back.
        meter.feed(seconds(262, 263, 3));
        QCOMPARE(meter.still(), 0);
        QVERIFY(!meter.stuck());
    }

    void loadingTakesItsTime()
    {
        // Starting a pack is nobody's trouble, however long it takes.
        Standstill::Meter start;
        start.feed("# portal-frames 1 jvm-start-epoch-ms=1790000000000\n" + seconds(5, 10, 30) + seconds(10, 600, 0));
        QVERIFY(!start.stuck());
        // Into a world: three minutes.
        Standstill::Meter world;
        world.feed(kStart + seconds(60, 100, 90) + "# world 100000\n" + seconds(100, 220, 0));
        QVERIFY(!world.stuck());
        world.feed(seconds(220, 285, 0));
        QVERIFY(world.stuck());
        // The PC slept: the hours in between were not a freeze.
        Standstill::Meter slept;
        slept.feed(kStart + "# world 70000\n" + seconds(70, 200, 90) + seconds(9000, 9010, 0));
        QVERIFY(!slept.stuck());
        QVERIFY(slept.still() < 15);
    }

    void theModItWaitsIn()
    {
        const CrashTrace::Owners owners(folder());
        const Standstill::Place place = Standstill::placeIn(kWaiting, owners);
        QVERIFY(place.known);
        QVERIFY(!place.onScreen);
        QCOMPARE(place.mod, QStringLiteral("Lithostitched"));
        QCOMPARE(place.file, QStringLiteral("lithostitched-1.21.1-1.4.jar"));
        QCOMPARE(place.frames.size(), 3);
        // No mod of this folder, no name.
        const Standstill::Place nobody = Standstill::placeIn(kWaiting, CrashTrace::Owners({}));
        QVERIFY(nobody.known);
        QVERIFY(nobody.mod.isEmpty());
        QVERIFY(!Standstill::placeIn({}, owners).known);
    }

    void aHiddenWindowIsNoFreeze()
    {
        const Standstill::Place place = Standstill::placeIn({ QStringLiteral("\"Render thread\" #1 prio=10 runnable"), QStringLiteral("   java.lang.Thread.State: RUNNABLE"),
                                                              QStringLiteral("\tat org.lwjgl.glfw.GLFW.glfwSwapBuffers(GLFW.java:5122)"), QStringLiteral("\tat com.mojang.blaze3d.systems.RenderSystem.flipFrame(RenderSystem.java:221)") },
                                                            CrashTrace::Owners(folder()));
        QVERIFY(place.known);
        QVERIFY(place.onScreen);
    }

    void whatIsKeptReadsLikeACrash()
    {
        const Standstill::Place place = Standstill::placeIn(kWaiting, CrashTrace::Owners(folder()));
        const QString report = Standstill::reportOf(place, 74, kWaiting, QDateTime(QDate(2026, 12, 19), QTime(20, 26, 11)));
        const QList<CrashAnalyzer::Finding> findings = CrashAnalyzer::analyze(report, folder());
        QVERIFY(!findings.isEmpty());
        QCOMPARE(findings.first().kind, QStringLiteral("froze"));
        QCOMPARE(findings.first().culpritFile, QStringLiteral("lithostitched-1.21.1-1.4.jar"));
        // Where it waited is not why.
        QVERIFY(!findings.first().namedCause);
        // Without an answer from the game it still says what happened, and names nobody.
        const QList<CrashAnalyzer::Finding> silent = CrashAnalyzer::analyze(Standstill::reportOf({}, 74, {}, QDateTime::currentDateTime()), folder());
        QCOMPARE(silent.first().kind, QStringLiteral("froze"));
        QVERIFY(silent.first().culprits.isEmpty());
    }
};

QTEST_GUILESS_MAIN(StandstillTest)

#include "Standstill_test.moc"
