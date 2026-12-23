// SPDX-License-Identifier: GPL-3.0-only
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "portalsocial/RunNotes.h"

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
};

QTEST_GUILESS_MAIN(RunNotesTest)

#include "RunNotes_test.moc"
