// SPDX-License-Identifier: GPL-3.0-only
// What an archive may hold, decided from its list of contents alone. Unpacking real ones is in Unpack_test.cpp.
#include <QTest>

#include <limits>

#include "archive/ArchiveRules.h"

using namespace ArchiveRules;

namespace {

Entry file(const QString& name, qint64 size = 1)
{
    return { name, Kind::File, {}, size };
}

Entry folder(const QString& name)
{
    return { name, Kind::Folder, {}, 0 };
}

// not "link", which is a function of the system
Entry symLink(const QString& name, const QString& target)
{
    return { name, Kind::Link, target, 0 };
}

Entry hardLink(const QString& name, const QString& target)
{
    return { name, Kind::HardLink, target, 0 };
}

// Empty when the archive is taken, otherwise why not.
QString verdict(Source source, const QList<Entry>& entries)
{
    Listing listing(source);
    for (const Entry& entry : entries) {
        if (const auto added = listing.add(entry); !added)
            return added.error();
    }
    const auto done = listing.finish();
    return done ? QString() : done.error();
}

bool taken(Source source, const QList<Entry>& entries)
{
    return verdict(source, entries).isEmpty();
}

QStringList paths(const Listing& listing)
{
    QStringList out;
    for (const Place& place : listing.places())
        out.append(place.path);
    return out;
}

const QList<Source> kAll{ Source::Stranger, Source::OwnBackup, Source::Java, Source::OwnUpdate };

}  // namespace

class ArchiveRulesTest : public QObject {
    Q_OBJECT

   private slots:
    void whoeverSaysNothingGetsTheStrictestRules()
    {
        const Listing listing;
        const Listing stranger(Source::Stranger);
        QCOMPARE(listing.places().size(), stranger.places().size());
        QVERIFY(!limitsOf(Source{}).links);
        QCOMPARE(limitsOf(Source{}).entries, qsizetype(200'000));
        QCOMPARE(limitsOf(Source{}).reserve, qint64(1024) * 1024 * 1024);
    }

    void anEntryThatLeadsOutRefusesTheArchive()
    {
        for (const Source source : kAll) {
            QVERIFY(!taken(source, { file("a.txt"), file("../b.txt") }));
            QVERIFY(!taken(source, { file("a/../../b.txt") }));
            QVERIFY(!taken(source, { file("a\\..\\..\\b.txt") }));
            QVERIFY(!taken(source, { folder("..") }));
        }
    }

    void alsoOutsideTheFolderThatIsWanted()
    {
        Listing listing(Source::Stranger, "pack");
        QVERIFY(listing.add(file("pack/a.txt")));
        QVERIFY(!listing.add(file("../b.txt")));
    }

    void oddNamesAreRepaired()
    {
        Listing listing;
        QVERIFY(listing.add(file("/etc/a.txt")));
        QVERIFY(listing.add(file("./b//c.txt")));
        QVERIFY(listing.add(file("d\\e.txt")));
        QVERIFY(listing.add(file("bell\x07.txt")));
        QVERIFY(listing.finish());
        QCOMPARE(paths(listing), QStringList({ "etc/a.txt", "b/c.txt", "d/e.txt", "bell-.txt" }));
#ifdef Q_OS_WIN
        Listing windows;
        QVERIFY(windows.add(file("C:/a.txt")));
        QVERIFY(windows.add(file("a.txt:stream")));
        QVERIFY(windows.add(file("aux.txt")));
        QVERIFY(windows.add(file("con/x")));
        QCOMPARE(paths(windows), QStringList({ "C-/a.txt", "a.txt-stream", "_aux.txt", "_con/x" }));
#endif
    }

    void twoNamesThatBecomeOneRefuseTheArchive()
    {
        QVERIFY(!taken(Source::Stranger, { file("a.txt"), file("a.txt") }));
        QVERIFY(!taken(Source::Stranger, { file("a.txt"), file("./a.txt") }));
        QVERIFY(!taken(Source::Stranger, { file("a\x07.txt"), file("a-.txt") }));
        QVERIFY(!taken(Source::Stranger, { file("a"), file("a/b") }));
        QVERIFY(!taken(Source::Stranger, { file("a/b"), file("a") }));
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
        QVERIFY(!taken(Source::Stranger, { file("Mods/A.jar"), file("mods/a.jar") }));
#else
        QVERIFY(taken(Source::Stranger, { file("Mods/A.jar"), file("mods/a.jar") }));
#endif
        // a folder is often listed more than once
        QVERIFY(taken(Source::Stranger, { folder("a/"), file("a/b"), folder("a/") }));
    }

    void onlyJavaAndPortalBringLinks()
    {
        for (const Entry& one : { symLink("b", "a"), hardLink("b", "a"), Entry{ "b", Kind::Other, {}, 0 } })
            QVERIFY(!taken(Source::Stranger, { file("a"), one }));
        for (const Source source : { Source::Java, Source::OwnUpdate }) {
            QVERIFY(taken(source, { file("a"), symLink("b", "a") }));
            QVERIFY(taken(source, { file("a"), hardLink("b", "a") }));
            QVERIFY(!taken(source, { file("a"), Entry{ "b", Kind::Other, {}, 0 } }));
        }
    }

    void anOwnBackupIsUnpackedWithoutItsLinks()
    {
        Listing listing(Source::OwnBackup);
        QVERIFY(listing.add(file("World/level.dat")));
        QVERIFY(listing.add(symLink("World/datapacks", "/home/me/packs")));
        QVERIFY(listing.finish());
        QCOMPARE(listing.leftOut(), QStringList{ "World/datapacks" });
        QCOMPARE(listing.places().at(1).path, QString());
    }

    void linksStayInside()
    {
        QVERIFY(taken(Source::Java, { file("lib/libjsig.so"), symLink("lib/server/libjsig.so", "../libjsig.so") }));
        // it may lead to nothing, as long as that is inside
        QVERIFY(taken(Source::Java, { symLink("a", "not/there") }));
        QVERIFY(!taken(Source::Java, { symLink("a", "../b") }));
        QVERIFY(!taken(Source::Java, { symLink("a/b", "../../c") }));
        QVERIFY(!taken(Source::Java, { symLink("a", "/etc/passwd") }));
        QVERIFY(!taken(Source::Java, { symLink("a", "\\\\server\\share") }));
        QVERIFY(!taken(Source::Java, { symLink("a", "") }));
#ifdef Q_OS_WIN
        QVERIFY(!taken(Source::Java, { symLink("a", "C:/Windows") }));
#endif
        QVERIFY(!taken(Source::Java, { hardLink("a", "../b") }));
        QVERIFY(!taken(Source::Java, { hardLink("a", "not/there") }));
    }

    void aLinkIsFollowedThroughTheOthers()
    {
        // read as text the last one is "x"; the system would go through "x/up" and end outside
        QVERIFY(!taken(Source::Java, { folder("x"), symLink("x/up", ".."), symLink("y", "x/up/..") }));
        // the order they come in does not matter
        QVERIFY(!taken(Source::Java, { symLink("y", "x/up/.."), symLink("x/up", "..") }));
        QVERIFY(!taken(Source::Java, { symLink("a", "b"), symLink("b", "a") }));
    }

    void nothingIsWrittenThroughALink()
    {
        QVERIFY(!taken(Source::Java, { folder("d"), symLink("l", "d"), file("l/a.txt") }));
        QVERIFY(!taken(Source::Java, { file("l/a.txt"), symLink("l", "d") }));
        QVERIFY(!taken(Source::Java, { symLink("l", "d"), file("l") }));
    }

    void aHardLinkLeadsToTheFileItself()
    {
        Listing listing(Source::Java, "jdk");
        QVERIFY(listing.add(file("jdk/a")));
        QVERIFY(listing.add(hardLink("jdk/b", "jdk/a")));
        QVERIFY(listing.add(hardLink("jdk/c", "jdk/b")));
        QVERIFY(listing.finish());
        QCOMPARE(listing.places().at(1).target, QString("a"));
        QCOMPARE(listing.places().at(2).target, QString("a"));
    }

    void tooManyEntriesAreRefused()
    {
        auto add = [](Source source, int count) {
            Listing listing(source);
            for (int i = 0; i < count; i++) {
                if (!listing.add(file(QString::number(i))))
                    return false;
            }
            return true;
        };
        QVERIFY(add(Source::Stranger, 200'000));
        QVERIFY(!add(Source::Stranger, 200'001));
        QVERIFY(add(Source::OwnBackup, 200'001));
    }

    void onlyTheWantedFolderIsTaken()
    {
        Listing listing(Source::Stranger, "/pack/");
        QVERIFY(listing.add(folder("pack/")));
        QVERIFY(listing.add(file("pack/a.txt", 5)));
        QVERIFY(listing.add(file("package/b.txt", 50)));
        QVERIFY(listing.add(file("pack.txt", 500)));
        QVERIFY(listing.finish());
        QCOMPARE(paths(listing), QStringList({ "", "a.txt", "", "" }));
        QCOMPARE(listing.statedSize(), qint64(5));
        Listing odd(Source::Stranger, "My Pack!");
        QVERIFY(odd.add(file("My Pack!/a.txt")));
        QCOMPARE(paths(odd), QStringList{ "a.txt" });
    }

    void statedSizesCannotRunOver()
    {
        Listing listing;
        QVERIFY(listing.add(file("a", std::numeric_limits<qint64>::max())));
        QVERIFY(listing.add(file("b", std::numeric_limits<qint64>::max())));
        QCOMPARE(listing.statedSize(), std::numeric_limits<qint64>::max());
        QVERIFY(!Room(Source::OwnBackup, qint64(1) << 40).fits(listing.statedSize()));
    }

    void aStrangersArchiveLeavesAGigabyte()
    {
        constexpr qint64 mb = 1024 * 1024;
        constexpr qint64 gb = 1024 * mb;
        Room room(Source::Stranger, 3 * gb);
        QVERIFY(room.fits(2 * gb));
        QVERIFY(!room.fits(2 * gb + 1));
        // what is really written counts, whatever was stated
        QVERIFY(room.take(2 * gb));
        QVERIFY(!room.take(1));
        // somebody else fills the disk meanwhile
        QVERIFY(room.measured(gb));
        QVERIFY(!room.measured(gb - 1));

        // a few natives still go in when the disk is nearly full
        QVERIFY(Room(Source::Stranger, 500 * mb).fits(20 * mb));
        QVERIFY(!Room(Source::Stranger, 500 * mb).fits(100 * mb));
        QVERIFY(!Room(Source::Stranger, 10 * mb).fits(20 * mb));

        QVERIFY(Room(Source::OwnBackup, 500 * mb).fits(499 * mb));
        QVERIFY(!Room(Source::OwnBackup, 500 * mb).fits(501 * mb));
        // not known: nothing to go by
        QVERIFY(Room(Source::Stranger, -1).fits(100 * gb));
    }
};

QTEST_GUILESS_MAIN(ArchiveRulesTest)

#include "ArchiveRules_test.moc"
