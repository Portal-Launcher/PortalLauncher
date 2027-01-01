// SPDX-License-Identifier: GPL-3.0-only
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "portalsocial/RunNotes.h"
#include "portalsocial/StallNotes.h"

using namespace PortalSocial;

namespace {

// Two minutes of loading, then `minutes` of a steady 100 frames a second. `odd` replaces the line of a second.
QByteArray game(int minutes, const QHash<int, QByteArray>& odd = {}, qint64 began = 1790000000000)
{
    QByteArray out = "# portal-frames 1 jvm-start-epoch-ms=" + QByteArray::number(began) + "\n# marker jvm-start 50\n";
    // Loading stands still a lot, and that is nobody's trouble.
    for (int second = 10; second < 60; second++)
        out += QByteArray::number(second * 1000) + " 1 900.00 900.00 900.00\n";
    out += "# marker title-screen 60000\n";
    for (int second = 60; second < 120 + minutes * 60; second++)
        out += odd.value(second - 120, QByteArray::number(second * 1000) + " 100 10.00 12.50 15.00\n");
    return out;
}

}  // namespace

class RunNotesTest : public QObject {
    Q_OBJECT

   private slots:
    void aGameThatRunsWell()
    {
        const Run run = runOf(game(10));
        QCOMPARE(run.at, Q_INT64_C(1790000000000));
        QCOMPARE(run.measured, 600);
        QCOMPARE(run.fps, 100);
        QCOMPARE(run.lowFps, 80);
        QCOMPARE(run.pauses, 0);
        QCOMPARE(run.longestMs, 0);
    }

    void memoryIsToldFromOtherPauses()
    {
        QHash<int, QByteArray> odd;
        // Java took most of this one.
        odd.insert(10, "# gc 130000 700 3900 4096\n130000 40 10.00 12.00 800.00\n");
        // Not of this one.
        odd.insert(20, "# gc 140000 20 3000 4096\n140000 60 10.00 12.00 400.00\n");
        // Two seconds without a frame: the whole gap stands in the line of the frame that ends it, and so does Java's part.
        odd.insert(30, "# gc 150000 900 3900 4096\n150000 0 0.00 0.00 0.00\n");
        odd.insert(31, "# gc 151000 1000 3900 4096\n151000 0 0.00 0.00 0.00\n");
        odd.insert(32, "152000 50 10.00 12.00 2300.00\n");
        // The PC slept.
        odd.insert(40, "160000 50 10.00 12.00 3600000.00\n");
        const Run run = runOf(game(10, odd));
        QCOMPARE(run.pauses, 3);
        QCOMPARE(run.memoryPauses, 2);
        QCOMPARE(run.longestMs, 2300);
    }

    void goingIntoAWorldIsNoPause()
    {
        QHash<int, QByteArray> odd;
        // Into another world: it stands still for four seconds, and a few times more while the land comes in.
        odd.insert(100, "# world 220000\n220000 0 0.00 0.00 0.00\n");
        odd.insert(103, "223000 20 10.00 12.00 3800.00\n");
        odd.insert(110, "230000 60 10.00 12.00 400.00\n");
        // Half a minute later it counts again.
        odd.insert(130, "250000 60 10.00 12.00 500.00\n");
        const Run run = runOf(game(10, odd));
        QCOMPARE(run.pauses, 1);
        QCOMPARE(run.longestMs, 500);
        QCOMPARE(run.measured, 570);
        // Nor is it one when the line of the world comes with the very frame that ends it.
        QHash<int, QByteArray> quick;
        quick.insert(100, "# world 220000\n220000 50 10.00 12.00 700.00\n");
        QCOMPARE(runOf(game(10, quick)).pauses, 0);
    }

    void tooShortOrBrokenSaysNothing()
    {
        QCOMPARE(runOf({}).measured, 0);
        QCOMPARE(runOf(game(0)).measured, 0);
        QCOMPARE(runOf("nonsense\n1 2 3\n# gc x y z w\n-5 1 1 1 1\n").measured, 0);
        Run run;
        QVERIFY(!Run::fromJson({ { QStringLiteral("at"), 5 } }, run));
        QVERIFY(Run::fromJson({ { QStringLiteral("at"), 1790000000000.0 }, { QStringLiteral("measured"), 60 }, { QStringLiteral("pauses"), 3 }, { QStringLiteral("memoryPauses"), 9 }, { QStringLiteral("fps"), -4 } }, run));
        QCOMPARE(run.memoryPauses, 3);
        QCOMPARE(run.fps, 0);
    }

    void theLastGamesAreKept()
    {
        const QTemporaryDir root;
        const auto play = [&root](const QByteArray& frames) {
            QFile file(RunNotes::framesPath(root.path()));
            return file.open(QIODevice::WriteOnly) && file.write(frames) == frames.size();
        };
        QVERIFY(play(game(10)));
        {
            // While it runs it is looked at and left alone.
            RunNotes notes(root.path());
            notes.gather(true);
            QCOMPARE(notes.runs().size(), 1);
            QVERIFY(QFile::exists(RunNotes::framesPath(root.path())));
            notes.gather(false);
            QCOMPARE(notes.runs().size(), 1);
        }
        QVERIFY(!QFile::exists(RunNotes::framesPath(root.path())));
        for (int i = 1; i <= RunNotes::Kept + 4; i++) {
            QVERIFY(play(game(1, {}, 1790000000000 + i * 1000)));
            RunNotes notes(root.path());
            notes.gather(false);
        }
        const RunNotes notes(root.path());
        QCOMPARE(notes.runs().size(), RunNotes::Kept);
        const RunSum sum = lastRuns(notes.runs());
        QCOMPARE(sum.minutes, 5);
        QCOMPARE(sum.fps, 100);
        RunNotes::forget(root.path());
        QVERIFY(RunNotes(root.path()).runs().isEmpty());
        QCOMPARE(lastRuns({}).minutes, 0);
    }

    void whatChangedStandsWithTheGame()
    {
        const QTemporaryDir root;
        const auto play = [&root](int i, const RunWith& with) {
            QFile file(RunNotes::framesPath(root.path()));
            if (!file.open(QIODevice::WriteOnly) || file.write(game(5, {}, 1790000000000 + i * 1000)) <= 0)
                return;
            file.close();
            RunNotes notes(root.path());
            notes.gather(false, with);
        };
        const RunWith first{ { QStringLiteral("mod:Sodium"), QStringLiteral("0.6.1") }, { QStringLiteral("memory"), QStringLiteral("4096") } };
        RunWith second = first;
        second.insert(QStringLiteral("mod:Distant Horizons"), QStringLiteral("2.3"));
        play(1, first);
        play(2, first);
        play(3, second);
        // Nobody says what this one was played with: something may have changed, for it and for the one after it.
        play(4, {});
        play(5, first);
        const RunNotes notes(root.path());
        QCOMPARE(notes.runs().size(), 5);
        QCOMPARE(notes.runs().at(0).changes, 0);
        QCOMPARE(notes.runs().at(1).changes, 0);
        QCOMPARE(notes.runs().at(2).changed, QStringList{ QStringLiteral("mod:Distant Horizons") });
        QCOMPARE(notes.runs().at(3).changes, 1);
        QVERIFY(notes.runs().at(3).changed.isEmpty());
        QCOMPARE(notes.runs().at(4).changes, 1);
        QCOMPARE(notes.with(), first);
    }

    void theModItFrozeInIsNamed()
    {
        const auto jar = [](const QString& file, const QString& id, const QString& name, const QString& package) {
            ::Runtime::ModFile one;
            one.fileName = file;
            ::Runtime::ModSays says;
            says.id = id;
            says.name = name;
            one.says.mods.insert(QStringLiteral("fabric"), { says });
            one.says.packages.insert(package);
            return one;
        };
        const CrashTrace::Owners owners({ jar(QStringLiteral("waystones.jar"), QStringLiteral("waystones"), QStringLiteral("Waystones"), QStringLiteral("net/blay09/mods/waystones")),
                                          jar(QStringLiteral("wrapper.jar"), QStringLiteral("wrapper"), QStringLiteral("Wrapper"), QStringLiteral("dev/wrapper")) });
        const QByteArray mine = "net.minecraft.class_1.a,net.blay09.mods.waystones.Finder.search,net.minecraft.class_310.method_1523";
        const QByteArray game = "net.minecraft.class_1.a,net.minecraft.class_310.method_1523";
        const QByteArray around = "net.minecraft.class_1.a,net.minecraft.class_1.b,net.minecraft.class_1.c,net.minecraft.class_1.d,net.minecraft.class_1.e,net.minecraft.class_1.f,"
                                  "net.minecraft.class_310.wrapOperation$abc000$wrapper$tick";
        QByteArray text = "# portal-frames 1 jvm-start-epoch-ms=1790000000000\n# marker title-screen 60000\n";
        text += "# stall 90000 900 " + mine + "\n";  // still loading
        text += "# world 200000\n# stall 205000 900 " + mine + "\n";
        text += "# stall 300000 400 " + mine + " " + mine + " " + game + "\n";
        text += "# stall 310000 400 " + mine + " " + game + "\n";  // no more than half
        text += "# stall 320000 800 " + mine + "\n# gc 320500 700 3900 4096\n";  // Java's memory
        text += "# stall 330000 400 " + around + "\n";
        text += "# stall 340000\n# stall x y z\n";
        const QList<Stall> stalls = stallsOf(text);
        QCOMPARE(stalls.size(), 3);
        QCOMPARE(modIn(stalls.at(0), owners), QStringLiteral("Waystones"));
        QCOMPARE(modIn(stalls.at(1), owners), QString());
        QCOMPARE(modIn(stalls.at(2), owners), QString());
        QCOMPARE(blame(stalls, owners), (QMap<QString, int>{ { QStringLiteral("Waystones"), 1 } }));

        Run run;
        run.at = 1790000000000;
        run.measured = 600;
        run.pauses = 9;
        run.stoodIn = { { QStringLiteral("Waystones"), 4 }, { QStringLiteral("Wrapper"), 1 } };
        Run back;
        QVERIFY(Run::fromJson(run.toJson(), back));
        QCOMPARE(back, run);
        QCOMPARE(stoodIn({ run })->mod, QStringLiteral("Waystones"));
        run.pauses = 20;
        QVERIFY(!stoodIn({ run }));
        QVERIFY(!stoodIn({}));
    }

    void slowerSinceNeedsGamesOnBothSides()
    {
        const auto run = [](int i, int fps, const QStringList& changed = {}, int measured = 1200) {
            Run one;
            one.at = 1790000000000 + i * Q_INT64_C(86400000);
            one.measured = measured;
            one.fps = fps;
            one.changed = changed;
            one.changes = static_cast<int>(changed.size());
            return one;
        };
        const QStringList mod{ QStringLiteral("mod:Distant Horizons") };
        const QList<Run> slower{ run(1, 120), run(2, 118), run(3, 122), run(4, 80, mod), run(5, 84), run(6, 82) };
        const auto shift = shiftIn(slower);
        QVERIFY(shift.has_value());
        QCOMPARE(shift->since, slower.at(3).at);
        QCOMPARE(shift->before, 120);
        QCOMPARE(shift->after, 82);
        QCOMPARE(shift->changed, mod);
        // Two games since are too few, and so are two before.
        QVERIFY(!shiftIn(slower.mid(0, 5)));
        QVERIFY(!shiftIn(slower.mid(1)));
        // About the same.
        QVERIFY(!shiftIn({ run(1, 120), run(2, 118), run(3, 122), run(4, 110, mod), run(5, 112), run(6, 114) }));
        // Something else was changed in between, or since.
        QVERIFY(!shiftIn({ run(1, 120), run(2, 118), run(3, 122, mod), run(4, 80, mod), run(5, 84), run(6, 82) }));
        QVERIFY(!shiftIn(slower + QList<Run>{ run(7, 60, { QStringLiteral("render") }, 90) }));
        // No change at all is nothing to name.
        QVERIFY(!shiftIn({ run(1, 120), run(2, 118), run(3, 122), run(4, 80), run(5, 84), run(6, 82) }));
        QVERIFY(!shiftIn({}));
    }
};

QTEST_GUILESS_MAIN(RunNotesTest)

#include "RunNotes_test.moc"
