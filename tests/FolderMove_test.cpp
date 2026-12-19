// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QTemporaryDir>
#include <QTest>

#include "store/FolderMove.h"

using FolderMove::Journal;
using FolderMove::Step;

// Moving the instance folder: the copy is whole before it gets its name, the old folder is never written to,
// a move that was cut off goes on or is taken back, and only what was copied is ever removed.
class FolderMoveTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_from;
    QString m_to;
    QString m_notes;

    static void write(const QString& path, const QByteArray& data)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(data);
    }

    static QByteArray read(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
    }

    // Every file below a folder with what is in it, and every folder with nothing.
    static QMap<QString, QByteArray> tree(const QString& root)
    {
        QMap<QString, QByteArray> out;
        const QDir top(root);
        QDirIterator it(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QFileInfo info(it.next());
            out.insert(top.relativeFilePath(info.absoluteFilePath()), info.isDir() ? QByteArray("<folder>") : read(info.absoluteFilePath()));
        }
        return out;
    }

    static QByteArray bytes(char letter, int count = 1000) { return QByteArray(count, letter); }

    // Ten files of a thousand bytes, two folders deep, and what else an instance folder has.
    void fill()
    {
        for (int i = 0; i < 10; i++)
            write(m_from + QStringLiteral("/Pack %1/minecraft/saves/world/region %2.mca").arg(i % 2).arg(i), bytes(static_cast<char>('a' + i)));
        write(m_from + "/Pack 0/instance.cfg", "name=Pack 0\n");
        write(m_from + "/Pack 0/.hidden", "kept too");
        write(m_from + "/Pack 1/empty.txt", QByteArray());
        QVERIFY(QDir().mkpath(m_from + "/Pack 1/minecraft/screenshots"));
    }

    Journal::Stage stage() const { return FolderMove::journal(m_notes).stage; }

   private slots:
    void init()
    {
        const QString base = m_dir.filePath(QString::fromLatin1(QTest::currentTestFunction()));
        m_from = base + "/synced/instances";
        m_to = base + "/local/instances";
        m_notes = base + "/notes";
        QVERIFY(QDir().mkpath(m_from));
        QVERIFY(QDir().mkpath(m_notes));
        FolderMove::setUnderWay(false);
    }

    void theCopyIsWholeAndTheOldFolderIsLeftAlone()
    {
        fill();
        // An old file keeps its date, and one that may not be written keeps that too.
        const QString old = m_from + "/Pack 0/minecraft/options.txt";
        write(old, "fov:90\n");
        {
            QFile file(old);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(QDateTime(QDate(2021, 6, 8), QTime(12, 0)), QFileDevice::FileModificationTime));
        }
        const QString locked = m_from + "/Pack 1/locked.dat";
        write(locked, "read only");
        QVERIFY(QFile::setPermissions(locked, QFile::ReadOwner | QFile::ReadUser));
        const auto before = tree(m_from);

        const FolderMove::Outcome outcome = FolderMove::copy(m_from, m_to, m_notes);
        QVERIFY2(outcome.ok, qPrintable(outcome.error));
        QCOMPARE(tree(m_to), before);
        QCOMPARE(tree(m_from), before);
        QVERIFY(!QFileInfo::exists(FolderMove::partOf(m_to)));
        QCOMPARE(QFileInfo(m_to + "/Pack 0/minecraft/options.txt").lastModified().date(), QDate(2021, 6, 8));
        QVERIFY(!QFileInfo(m_to + "/Pack 1/locked.dat").isWritable());

        const Journal journal = FolderMove::journal(m_notes);
        QCOMPARE(journal.stage, Journal::Placed);
        QCOMPARE(QDir(journal.from).canonicalPath(), QDir(m_from).canonicalPath());
        QCOMPARE(QDir(journal.to).canonicalPath(), QDir(m_to).canonicalPath());

        // So the folder the test made can be cleared away.
        QFile::setPermissions(locked, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
        QFile::setPermissions(m_to + "/Pack 1/locked.dat", QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
    }

    void anEmptyFolderThatIsThereCanTakeIt()
    {
        fill();
        QVERIFY(QDir().mkpath(m_to));
        QVERIFY(FolderMove::copy(m_from, m_to, m_notes).ok);
        QCOMPARE(tree(m_to), tree(m_from));
    }

    void placesThatCannotTakeIt()
    {
        fill();
        QCOMPARE(FolderMove::whyNot(m_from, m_to), QString());
        QVERIFY(!FolderMove::whyNot(m_from, QString()).isEmpty());
        QVERIFY(!FolderMove::whyNot(m_from, m_from).isEmpty());
        QVERIFY(!FolderMove::whyNot(m_from, m_from + "/inside").isEmpty());
        QVERIFY(!FolderMove::whyNot(m_from, QFileInfo(m_from).path()).isEmpty());
        QVERIFY(!FolderMove::whyNot(m_from, QFileInfo(m_to).path() + "/wow!/instances").isEmpty());
        QVERIFY(!FolderMove::whyNot(m_from + "/not there", m_to).isEmpty());

        write(m_to + "/somebody elses.txt", "x");
        QVERIFY(!FolderMove::whyNot(m_from, m_to).isEmpty());
        const FolderMove::Outcome outcome = FolderMove::copy(m_from, m_to, m_notes);
        QVERIFY(!outcome.ok);
        QVERIFY(!outcome.stopped);
        QVERIFY(!outcome.error.isEmpty());
        QCOMPARE(read(m_to + "/somebody elses.txt"), QByteArray("x"));
        QCOMPARE(stage(), Journal::None);

        // Out of one synced folder into another is no way out.
        QVERIFY(QDir().mkpath(QFileInfo(m_to).path() + "/Sky"));
        // As Windows itself would write it, with no shortened names in it.
        const QString cloud = QDir(QFileInfo(m_to).path() + "/Sky").canonicalPath();
        const QByteArray old = qgetenv("OneDrive");
        qputenv("OneDrive", QDir::toNativeSeparators(cloud).toLocal8Bit());
        const QString why = FolderMove::whyNot(m_from, cloud + "/instances");
        qputenv("OneDrive", old);
        QVERIFY(why.contains(QLatin1String("OneDrive")));
    }

    void aPlaceIsSuggested()
    {
        fill();
        const QString taken = QFileInfo(m_to).path() + "/Portal instances";
        write(taken + "/mine.txt", "x");
        QCOMPARE(FolderMove::suggest(m_from, { m_from + "/inside", m_to }), QDir::cleanPath(m_to));
        QCOMPARE(FolderMove::suggest(m_from, { taken }), QDir::cleanPath(taken + " 2"));
        QCOMPARE(FolderMove::suggest(m_from, { m_from + "/inside" }), QString());
        QCOMPARE(FolderMove::suggest(m_from, {}), QString());
    }

    void aStoppedCopyGoesOnWhereItWas()
    {
        fill();
        const auto before = tree(m_from);
        const FolderMove::Outcome first = FolderMove::copy(m_from, m_to, m_notes, [](Step step, qint64 done, qint64) {
            return !(step == Step::Copying && done >= 4000);
        });
        QVERIFY(first.stopped);
        QVERIFY(!first.ok);
        QVERIFY(!QFileInfo::exists(m_to));
        QCOMPARE(stage(), Journal::Copying);
        const auto part = tree(FolderMove::partOf(m_to));
        QVERIFY(!part.isEmpty());
        QVERIFY(part.size() < before.size());
        QCOMPARE(tree(m_from), before);

        // What is there is compared again and not taken on trust: this one has the right size and the wrong bytes.
        const QString spoiled = FolderMove::partOf(m_to) + "/Pack 0/minecraft/saves/world/region 0.mca";
        QVERIFY(QFileInfo::exists(spoiled));
        const QDateTime stamp = QFileInfo(spoiled).lastModified();
        write(spoiled, bytes('?'));
        {
            QFile file(spoiled);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(stamp, QFileDevice::FileModificationTime));
        }

        const FolderMove::Outcome second = FolderMove::copy(m_from, m_to, m_notes);
        QVERIFY2(second.ok, qPrintable(second.error));
        QCOMPARE(tree(m_to), before);
        QCOMPARE(tree(m_from), before);
        QVERIFY(!QFileInfo::exists(FolderMove::partOf(m_to)));
    }

    void whatTheOldFolderLostIsNotInTheCopy()
    {
        fill();
        QVERIFY(FolderMove::copy(m_from, m_to, m_notes, [](Step step, qint64 done, qint64) { return !(step == Step::Checking && done >= 6000); }).stopped);
        QVERIFY(QFileInfo::exists(FolderMove::partOf(m_to) + "/Pack 1/minecraft/saves/world/region 1.mca"));

        // Played in between: a world went, another came, one changed.
        QVERIFY(QDir(m_from + "/Pack 1/minecraft/saves").removeRecursively());
        write(m_from + "/Pack 1/minecraft/saves/new world/level.dat", "new");
        write(m_from + "/Pack 0/minecraft/saves/world/region 0.mca", bytes('z', 1500));
        const auto now = tree(m_from);

        const FolderMove::Outcome outcome = FolderMove::copy(m_from, m_to, m_notes);
        QVERIFY2(outcome.ok, qPrintable(outcome.error));
        QCOMPARE(tree(m_to), now);
    }

    void aFileThatChangesMeanwhileIsCopiedAgain()
    {
        fill();
        const QString busy = m_from + "/Pack 1/minecraft/saves/world/region 9.mca";
        bool changed = false;
        const FolderMove::Outcome outcome = FolderMove::copy(m_from, m_to, m_notes, [&](Step step, qint64, qint64) {
            if (step == Step::Checking && !changed) {
                changed = true;
                QFile file(busy);
                if (file.open(QIODevice::Append))
                    file.write("and more");
            }
            return true;
        });
        QVERIFY2(outcome.ok, qPrintable(outcome.error));
        QVERIFY(changed);
        QVERIFY(read(busy).endsWith("and more"));
        QCOMPARE(tree(m_to), tree(m_from));
    }

    void undoTakesOnlyTheCopy()
    {
        fill();
        const auto before = tree(m_from);
        QVERIFY(FolderMove::copy(m_from, m_to, m_notes, [](Step step, qint64 done, qint64) { return !(step == Step::Copying && done >= 4000); }).stopped);
        QVERIFY(QFileInfo::exists(FolderMove::partOf(m_to)));
        QVERIFY(FolderMove::undo(m_notes));
        QVERIFY(!QFileInfo::exists(FolderMove::partOf(m_to)));
        QVERIFY(!QFileInfo::exists(m_to));
        QCOMPARE(stage(), Journal::None);
        QCOMPARE(tree(m_from), before);

        // A whole copy that was never switched to goes the same way.
        QVERIFY(FolderMove::copy(m_from, m_to, m_notes).ok);
        QVERIFY(QFileInfo::exists(m_to));
        QVERIFY(FolderMove::undo(m_notes));
        QVERIFY(!QFileInfo::exists(m_to));
        QCOMPARE(tree(m_from), before);
        // Nothing under way: nothing to take back.
        QVERIFY(FolderMove::undo(m_notes));
    }

    void aCopyInUseIsNeverTakenBack()
    {
        fill();
        QVERIFY(FolderMove::copy(m_from, m_to, m_notes).ok);
        const Journal journal = FolderMove::journal(m_notes);
        QVERIFY(FolderMove::write(m_notes, { Journal::Switched, journal.from, journal.to }));
        QVERIFY(!FolderMove::undo(m_notes));
        QCOMPARE(tree(m_to), tree(m_from));
    }

    void withoutTheOriginalTheCopyStays()
    {
        fill();
        QVERIFY(FolderMove::copy(m_from, m_to, m_notes).ok);
        const auto copy = tree(m_to);
        QVERIFY(QDir(m_from).removeRecursively());
        QVERIFY(!FolderMove::undo(m_notes));
        QCOMPARE(tree(m_to), copy);
    }

    void aPlacedCopyIsBroughtUpToDate()
    {
        fill();
        QVERIFY(FolderMove::copy(m_from, m_to, m_notes).ok);
        // The launcher closed before it switched, and was played from the old folder since.
        write(m_from + "/Pack 0/minecraft/saves/world/region 0.mca", bytes('n', 2000));
        QVERIFY(QFile::remove(m_from + "/Pack 0/instance.cfg"));
        const FolderMove::Outcome outcome = FolderMove::copy(m_from, m_to, m_notes);
        QVERIFY2(outcome.ok, qPrintable(outcome.error));
        QCOMPARE(tree(m_to), tree(m_from));
    }

    void theOldCopyGoesFileByFile()
    {
        fill();
        QVERIFY(FolderMove::copy(m_from, m_to, m_notes).ok);
        const auto copy = tree(m_to);

        // Not before the launcher uses the new place.
        QVERIFY(!FolderMove::removeOld(m_notes).ok);
        QCOMPARE(tree(m_from), copy);

        const Journal journal = FolderMove::journal(m_notes);
        QVERIFY(FolderMove::write(m_notes, { Journal::Switched, journal.from, journal.to }));
        // Something else wrote to the old folder after the copy was made.
        write(m_from + "/Pack 0/minecraft/saves/world/region 0.mca", bytes('!', 1700));
        write(m_from + "/Pack 1/minecraft/saves/world/brand new.mca", "not in the copy");

        const FolderMove::Outcome outcome = FolderMove::removeOld(m_notes);
        QVERIFY2(outcome.ok, qPrintable(outcome.error));
        QCOMPARE(outcome.left, 1);
        const auto left = tree(m_from);
        QCOMPARE(left.value("Pack 0/minecraft/saves/world/region 0.mca"), bytes('!', 1700));
        QCOMPARE(left.value("Pack 1/minecraft/saves/world/brand new.mca"), QByteArray("not in the copy"));
        // The two files and the folders they are in, nothing else.
        QCOMPARE(left.size(), 10);
        QCOMPARE(tree(m_to), copy);
        QCOMPARE(stage(), Journal::None);
    }

    void nothingLeftMeansTheFolderGoesToo()
    {
        fill();
        QVERIFY(FolderMove::copy(m_from, m_to, m_notes).ok);
        const Journal journal = FolderMove::journal(m_notes);
        QVERIFY(FolderMove::write(m_notes, { Journal::Switched, journal.from, journal.to }));
        const FolderMove::Outcome outcome = FolderMove::removeOld(m_notes);
        QVERIFY(outcome.ok);
        QCOMPARE(outcome.left, 0);
        QVERIFY(!QFileInfo::exists(m_from));
        QVERIFY(QFileInfo::exists(m_to + "/Pack 0/instance.cfg"));
    }

    void removingStopsWhenTheNewFolderIsGone()
    {
        fill();
        QVERIFY(FolderMove::copy(m_from, m_to, m_notes).ok);
        const auto before = tree(m_from);
        const Journal journal = FolderMove::journal(m_notes);
        QVERIFY(FolderMove::write(m_notes, { Journal::Switched, journal.from, journal.to }));
        QVERIFY(QDir(m_to).removeRecursively());
        QVERIFY(!FolderMove::removeOld(m_notes).ok);
        QCOMPARE(tree(m_from), before);
    }

    void theListIsSortedAndSaysWhatIsWhat()
    {
        write(m_from + "/b/two.txt", "22");
        write(m_from + "/a.txt", "1");
        QVERIFY(QDir().mkpath(m_from + "/c"));
        QList<FolderMove::Entry> entries;
        QVERIFY(FolderMove::list(m_from, entries));
        QCOMPARE(entries.size(), 4);
        QCOMPARE(entries.at(0).path, QStringLiteral("a.txt"));
        QCOMPARE(entries.at(0).kind, FolderMove::Entry::File);
        QCOMPARE(entries.at(0).size, qint64(1));
        QCOMPARE(entries.at(1).path, QStringLiteral("b"));
        QCOMPARE(entries.at(1).kind, FolderMove::Entry::Folder);
        QCOMPARE(entries.at(2).path, QStringLiteral("b/two.txt"));
        QCOMPARE(entries.at(2).size, qint64(2));
        QCOMPARE(entries.at(3).path, QStringLiteral("c"));

        QList<FolderMove::Entry> none;
        QVERIFY(!FolderMove::list(m_from, none, [](Step, qint64, qint64) { return false; }));
    }

    void theNotesAreReadBack()
    {
        QCOMPARE(stage(), Journal::None);
        QVERIFY(FolderMove::write(m_notes, { Journal::Copying, "C:/old", "D:/new" }));
        Journal journal = FolderMove::journal(m_notes);
        QCOMPARE(journal.stage, Journal::Copying);
        QCOMPARE(journal.from, QStringLiteral("C:/old"));
        QCOMPARE(journal.to, QStringLiteral("D:/new"));
        QVERIFY(FolderMove::write(m_notes, { Journal::Switched, "C:/old", "D:/new" }));
        QCOMPARE(stage(), Journal::Switched);
        FolderMove::forget(m_notes);
        QCOMPARE(stage(), Journal::None);
        // Half a file is no move under way.
        write(m_notes + "/instance-move.json", "{\"stage\": \"copying\", \"from\": \"C:/old\"");
        QCOMPARE(stage(), Journal::None);
    }

    void aMoveUnderWayIsKnown()
    {
        QVERIFY(!FolderMove::underWay());
        FolderMove::setUnderWay(true);
        QVERIFY(FolderMove::underWay());
        FolderMove::setUnderWay(false);
        QVERIFY(!FolderMove::underWay());
    }
};

QTEST_GUILESS_MAIN(FolderMoveTest)
#include "FolderMove_test.moc"
