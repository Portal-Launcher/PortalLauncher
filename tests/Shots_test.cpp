// SPDX-License-Identifier: GPL-3.0-only
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <sstream>

#include <io/stream_reader.h>
#include <io/stream_writer.h>
#include <tag_compound.h>
#include <tag_primitive.h>
#include <tag_string.h>

#include "GZip.h"
#include "archive/ArchiveWriter.h"
#include "logs/GameLogText.h"
#include "minecraft/NbtText.h"
#include "minecraft/World.h"
#include "minecraft/WorldBackup.h"
#include "minecraft/WorldEdit.h"
#include "shots/ShotBook.h"
#include "shots/ShotLog.h"
#include "ui/shell/InstanceScreenshots.h"
#include "worldspace/PackTighter.h"

using Shots::Book;
using Shots::LogReader;
using Shots::Place;

namespace {

bool put(const QString& path, const QByteArray& bytes)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray bytesOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QHash<QString, Place> read(const QStringList& lines)
{
    LogReader reader;
    for (const QString& line : lines)
        reader.line(line);
    return reader.finish();
}

QString shot(const QString& name)
{
    return QStringLiteral("[14:31:52] [Render thread/INFO]: [System] [CHAT] Saved screenshot as %1").arg(name);
}

const QString kOne = QStringLiteral("2026-10-02_14.31.52.png");
const QString kTwo = QStringLiteral("2026-10-02_15.00.00_1.png");

// A world as the game writes it, with things Portal has never heard of.
bool makeWorld(const QString& dir, const std::string& name, qint64 seed = 42)
{
    nbt::tag_compound data;
    data.put("LevelName", name);
    data.put("somethingNew", nbt::tag_int(7));
    data.put("RandomSeed", nbt::tag_long(seed));
    data.put("LastPlayed", nbt::tag_long(QDateTime::currentMSecsSinceEpoch()));
    nbt::tag_compound root;
    root.put("Data", std::move(data));
    std::ostringstream out;
    nbt::io::write_tag("", root, out);
    QByteArray packed;
    return GZip::zip(QByteArray::fromStdString(out.str()), packed) && put(dir + "/level.dat", packed) && put(dir + "/region/r.0.0.mca", "blocks") &&
           put(dir + "/session.lock", "x");
}

// A folder that is really somewhere else.
bool makeLink(const QString& target, const QString& link)
{
#ifdef Q_OS_WIN
    return QProcess::execute("cmd", { "/c", "mklink", "/J", QDir::toNativeSeparators(link), QDir::toNativeSeparators(target) }) == 0;
#else
    return QFile::link(target, link);
#endif
}

QString nameOf(const QString& dir, int* other = nullptr)
{
    QByteArray plain;
    if (!GZip::unzip(bytesOf(dir + "/level.dat"), plain))
        return {};
    std::istringstream in(plain.toStdString());
    auto level = nbt::io::read_compound(in);
    const auto& data = level.second->at("Data").as<nbt::tag_compound>();
    if (other)
        *other = data.at("somethingNew").as<nbt::tag_int>().get();
    return NbtText::read(data.at("LevelName").as<nbt::tag_string>().get());
}

}  // namespace

class ShotsTest : public QObject {
    Q_OBJECT

   private slots:
    void aWorldIsNamedWhenItIsSaved()
    {
        const auto found = read({ "[14:30:00] [Server thread/INFO]: Starting integrated minecraft server version 1.21.1", shot(kOne),
                                  "[14:40:00] [Server thread/INFO]: Saving chunks for level 'ServerLevel[My [old] Home]'/minecraft:overworld", shot(kTwo) });
        QCOMPARE(found.size(), 2);
        QCOMPARE(found.value(kOne), (Place{ Place::Kind::World, "My [old] Home" }));
        QCOMPARE(found.value(kTwo), found.value(kOne));
    }

    void anOldGameSaysItItsOwnWay()
    {
        const auto found = read({ "[14:30:00] [Server thread/INFO]: Starting integrated minecraft server version 1.12.2",
                                  "[14:31:52] [main/INFO] [net.minecraft.client.gui.GuiNewChat]: [CHAT] Bildschirmfoto wurde als 2026-10-02_14.31.52.png gespeichert",
                                  "[14:40:00] [Server thread/INFO]: Saving chunks for level 'Home'/overworld" });
        QCOMPARE(found.value(kOne), (Place{ Place::Kind::World, "Home" }));
    }

    void nothingIsTakenInAWorldThatWasLeft()
    {
        const auto found = read({ "[14:30:00] [Server thread/INFO]: Starting integrated minecraft server version 1.21.1",
                                  "[14:31:00] [Server thread/INFO]: Stopping server", shot(kOne),
                                  "[14:32:00] [Server thread/INFO]: Saving chunks for level 'ServerLevel[Home]'/minecraft:overworld" });
        QVERIFY(found.isEmpty());
        QVERIFY(read({ shot(kOne) }).isEmpty());
    }

    void aServerCountsOnceItLetThemIn()
    {
        const QString connecting = "[14:30:00] [Render thread/INFO]: Connecting to Play.Example.net, 25565";
        const QString hello = "[14:30:05] [Render thread/INFO]: [System] [CHAT] Welcome";
        QCOMPARE(read({ connecting, hello, shot(kOne) }).value(kOne), (Place{ Place::Kind::Server, "play.example.net" }));
        QVERIFY(read({ connecting, "[14:30:05] [Render thread/ERROR]: Couldn't connect to server", shot(kOne) }).isEmpty());
        // Another server after it is another place.
        QCOMPARE(read({ connecting, hello, "[14:50:00] [Render thread/INFO]: Connecting to other.example.net, 25565", hello, shot(kOne) }).value(kOne).name,
                 QString("other.example.net"));
        // Two servers can share an address.
        QCOMPARE(read({ "[14:30:00] [Render thread/INFO]: Connecting to play.example.net, 25570", hello, shot(kOne) }).value(kOne).name, QString("play.example.net:25570"));
        QCOMPARE(read({ "[14:30:00] [Render thread/INFO]: Connecting to 127.0.0.1, 51234", hello, shot(kOne) }).value(kOne).kind, Place::Kind::Friend);
    }

    void whatSomebodySaysIsNoPicture()
    {
        QVERIFY(read({ "[14:30:00] [Render thread/INFO]: Connecting to play.example.net, 25565", "[14:30:05] [Render thread/INFO]: [CHAT] Welcome",
                       "[14:31:52] [Render thread/INFO]: [CHAT] <Steve> Saved screenshot as " + kOne })
                    .isEmpty());
    }

    void aPackedLogIsReadWhole()
    {
        QTemporaryDir dir;
        QByteArray text = "[14:30:00] [Server thread/INFO]: Starting integrated minecraft server version 1.21.1\n";
        text += QByteArray(50'000, 'x') + '\n';
        for (int i = 0; i < 20'000; i++)
            text += "[14:30:01] [Render thread/INFO]: Something else " + QByteArray::number(i) + '\n';
        text += shot(kOne).toUtf8() + "\r\n[14:40:00] [Server thread/INFO]: Saving chunks for level 'ServerLevel[Zuhause \xc3\xa4]'/minecraft:overworld";
        QByteArray packed;
        QVERIFY(GZip::zip(text, packed));
        QVERIFY(put(dir.filePath("a.log.gz"), packed));
        QVERIFY(put(dir.filePath("latest.log"), text));
        for (const QString& name : { QString("a.log.gz"), QString("latest.log") }) {
            bool ok = false;
            const auto found = Shots::readLog(dir.filePath(name), &ok);
            QVERIFY(ok);
            QCOMPARE(found.value(kOne).name, QString::fromUtf8("Zuhause \xc3\xa4"));
        }
        bool ok = true;
        QVERIFY(Shots::readLog(dir.filePath("none.log"), &ok).isEmpty());
        QVERIFY(!ok);
    }

    // Java up to 17 writes its log in the PC's own encoding, later ones in UTF-8.
    void aLogIsReadInTheEncodingItHas()
    {
        const QString name = QStringLiteral("M\u00fchle");
        QCOMPARE(gameLogText(name.toUtf8()), name);
        // A line in another encoding changes nothing about the others.
        const QStringList lines = gameLogText(name.toUtf8() + "\nM\xFChle\n" + name.toUtf8()).split(QLatin1Char('\n'));
        QCOMPARE(lines.size(), 3);
        QCOMPARE(lines.at(0), name);
        QCOMPARE(lines.at(1), QString::fromLocal8Bit("M\xFChle"));
        QCOMPARE(lines.at(2), name);

        // As this PC writes it, which on Windows is not UTF-8.
        const QByteArray own = name.toLocal8Bit();
        if (QString::fromLocal8Bit(own) != name)
            QSKIP("this PC's encoding does not have the letter");
        QTemporaryDir dir;
        QVERIFY(put(dir.filePath("latest.log"), "[14:30:00] [Server thread/INFO]: Starting integrated minecraft server version 1.20.1\n" + shot(kOne).toUtf8() +
                                                    "\n[14:40:00] [Server thread/INFO]: Saving chunks for level 'ServerLevel[" + own + "]'/minecraft:overworld\n"));
        QCOMPARE(Shots::readLog(dir.filePath("latest.log")).value(kOne), (Place{ Place::Kind::World, name }));
    }

    // A game on an older Java writes a question mark for a letter the PC's own encoding lacks.
    void lettersThePcLacksAreQuestionMarks()
    {
        const QString house = QString::fromUtf8("\xF0\x9F\x8F\xA0");
        if (QString::fromLocal8Bit(house.toLocal8Bit()) == house)
            QSKIP("this PC's encoding has every letter");
        const qint64 taken = 2'000'000'000;
        const qint64 later = 2'500'000'000;
        const Book::World home{ "Home", "Home " + house, 1'000'000'000, "42", later };
        // Only together with the moment it was left: a question mark could be anything.
        const auto world = Book::worldOf("Home ?", taken, { home }, {}, later);
        QVERIFY(world);
        QCOMPARE(world->folder, QString("Home"));
        QVERIFY(!Book::worldOf("Home ?", taken, { home }, {}));
        QVERIFY(!Book::worldOf("House ?", taken, { home }, {}, later));
    }

    // A name that was read in the wrong encoding is asked about again, once.
    void aBrokenNameIsReadAgain()
    {
        QTemporaryDir dir;
        const QByteArray broken = "{\"formatVersion\":1,\"favorites\":[],\"places\":{\"" + kOne.toUtf8() + "\":{\"kind\":\"world\",\"name\":\"M\xEF\xBF\xBD" +
                                  "hle\"}},\"logs\":{\"latest.log\":{\"size\":5,\"modified\":6}}}";
        QVERIFY(put(dir.filePath(Book::kFile), broken));
        {
            Book book(dir.path());
            book.load();
            QVERIFY(book.logs().isEmpty());
            book.learn({}, { { "latest.log", { 5, 6 } } }, {}, {});
            QVERIFY(book.save().isEmpty());
        }
        Book book(dir.path());
        book.load();
        QCOMPARE(book.logs().size(), 1);
    }

    void aNameIsAWorldOnlyWhenThatIsCertain()
    {
        const qint64 taken = 2'000'000'000;
        const qint64 later = 2'500'000'000;
        const Book::World home{ "New World", "Home", 1'000'000'000, "42", later };
        const auto folder = [taken](const QString& name, const QList<Book::World>& worlds, const QHash<QString, QList<Book::Former>>& former = {}, qint64 ended = 0) {
            const auto world = Book::worldOf(name, taken, worlds, former, ended);
            return world ? world->folder : QString();
        };
        QCOMPARE(folder("Home", { home }), QString("New World"));
        // Two of that name; one made after the picture, one not played since, one whose age or seed nobody knows.
        QVERIFY(folder("Home", { home, { "New World (2)", "Home", 1'500'000'000, "43", later } }).isEmpty());
        QVERIFY(folder("Home", { { "New World", "Home", 3'000'000'000, "42", 3'500'000'000 } }).isEmpty());
        QVERIFY(folder("Home", { { "New World", "Home", 1'000'000'000, "42", 1'500'000'000 } }).isEmpty());
        QVERIFY(folder("Home", { { "New World", "Home", 0, "42", later } }).isEmpty());
        QVERIFY(folder("Home", { { "New World", "Home", 1'000'000'000, "", later } }).isEmpty());
        // Each name counts for the time it was the name.
        const QHash<QString, QList<Book::Former>> since{ { "New World", { { "Old", taken + 1 } } } };
        const QHash<QString, QList<Book::Former>> before{ { "New World", { { "Old", taken - 1 } } } };
        QCOMPARE(folder("Old", { home }, since), QString("New World"));
        QVERIFY(folder("Home", { home }, since).isEmpty());
        QVERIFY(folder("Old", { home }, before).isEmpty());
        QCOMPARE(folder("Home", { home, { "New World (2)", "Old", 1'000'000'000, "43", later } }, before), QString("New World"));
        // Half of all worlds were called this once, most of them long deleted.
        const Book::World fresh{ "New World", "New World", 1'000'000'000, "42", later };
        QVERIFY(folder("New World", { fresh }).isEmpty());
        QVERIFY(folder("New World", { fresh }, {}, later + 86'400'000).isEmpty());
        QCOMPARE(folder("New World", { fresh }, {}, later + 60'000), QString("New World"));
        QVERIFY(folder("Neue Welt (3)", { { "x", "Neue Welt (3)", 1'000'000'000, "42", later } }).isEmpty());
        // So was one that is gone now.
        QVERIFY(!Book::worldOf("Home", taken, { home }, {}, 0, { "Home" }));
        QVERIFY(!Book::worldOf("Home", taken, { home }, {}, later - 86'400'000, { "Home" }));
        QVERIFY(Book::worldOf("Home", taken, { home }, {}, later - 60'000, { "Home" }).has_value());
    }

    void theLogSaysWhenTheWorldWasLeft()
    {
        const QString start = "[Server thread/INFO]: Starting integrated minecraft server version 1.21.1";
        const QString saving = "[Server thread/INFO]: Saving chunks for level 'ServerLevel[Home]'/minecraft:overworld";
        const QString picture = "[Render thread/INFO]: [CHAT] Saved screenshot as ";
        // Saved before the picture, twice after it (over midnight), and then another world.
        auto found = read({ "[23:40:00] " + start, "[23:45:00] " + saving, "[23:50:00] " + picture + kOne, "[23:55:00] " + saving, "[00:10:00] [Server thread/INFO]: Stopping server",
                            "[00:10:02] " + saving, "[00:20:00] " + start, "[00:30:00] " + picture + kTwo, "[00:31:00] " + saving });
        QCOMPARE(found.value(kOne).stayed, qint64(20 * 60'000 + 2'000));
        QCOMPARE(found.value(kTwo).stayed, qint64(60'000));
        // Named only by the save after it, and the way some loaders write the time.
        found = read({ "[22Dec2026 14:00:00.123] " + start, "[22Dec2026 14:01:00.123] " + picture + kOne, "[22Dec2026 14:03:00.123] " + saving });
        QCOMPARE(found.value(kOne).stayed, qint64(2 * 60'000));
        found = read({ start, picture + kOne, saving });
        QCOMPARE(found.value(kOne).stayed, qint64(-1));
    }

    void aWorldThatWasSeenAndIsGoneMakesItsNameUnsure()
    {
        QTemporaryDir dir;
        const Book::World old{ "Castle", "Castle", 1'000'000, "1", 900'000'000 };
        const Book::World gone{ "Castle (2)", "Castle", 400'000'000, "2", 500'000'000 };
        const QHash<QString, qint64> pictures{ { kOne, 450'000'000 }, { kTwo, 899'000'000 } };
        {
            Book book(dir.path());
            QVERIFY(book.met({ old, gone }));
            QVERIFY(!book.met({ old, gone }));
            QVERIFY(book.save().isEmpty());
        }
        Book book(dir.path());
        book.load();
        book.learn({ { kOne, { Place::Kind::World, "Castle", 50'000'000 } }, { kTwo, { Place::Kind::World, "Castle", 1'000'000 } } }, {}, pictures, { old });
        QCOMPARE(book.kept(kOne).place.name, QString("Castle"));
        QVERIFY(book.kept(kOne).folder.isEmpty());
        QCOMPARE(book.kept(kTwo).folder, QString("Castle"));
        // With both there the name alone does not say which, and nothing is guessed.
        Book both(dir.filePath("both"));
        both.learn({ { kOne, { Place::Kind::World, "Castle", 50'000'000 } } }, {}, pictures, { old, gone });
        QVERIFY(both.kept(kOne).folder.isEmpty());
    }

    void whatIsKnownOutlivesTheLogsAndTheName()
    {
        QTemporaryDir dir;
        const Book::World home{ "home", "Home", 1000, "42", 7'000'000 };
        const QHash<QString, qint64> pictures{ { "sub/" + kOne, 5'000'000 }, { kTwo, 6'000'000 } };
        {
            Book book(dir.path());
            book.load();
            book.learn({ { kOne, { Place::Kind::World, "Home" } }, { kTwo, { Place::Kind::Server, "play.example.net" } } }, { { "latest.log", { 10, 20 } } }, pictures, { home });
            book.star({ kTwo }, true);
            QVERIFY(book.save().isEmpty());
        }
        Book book(dir.path());
        book.load();
        QCOMPARE(book.kept("sub/" + kOne).folder, QString("home"));
        QCOMPARE(book.kept("sub/" + kOne).seed, QString("42"));
        QCOMPARE(book.kept(kTwo).place.name, QString("play.example.net"));
        QVERIFY(book.starred(kTwo));
        QCOMPARE(book.logs().value("latest.log"), (Book::Stamp{ 10, 20 }));
        // Said again differently later: what was certain then stays.
        book.learn({ { kOne, { Place::Kind::World, "Other" } } }, {}, pictures, { home });
        QCOMPARE(book.kept("sub/" + kOne).place.name, QString("Home"));
        // The same file name in two folders could be either.
        Book other(dir.filePath("other"));
        other.learn({ { kOne, { Place::Kind::World, "Home" } } }, {}, { { kOne, 5'000'000 }, { "sub/" + kOne, 5'000'000 } }, { home });
        QCOMPARE(other.kept(kOne).place.kind, Place::Kind::None);
    }

    void aPrivateServerIsNotWrittenDown()
    {
        QTemporaryDir dir;
        const QHash<QString, qint64> pictures{ { kOne, 5'000'000 }, { kTwo, 6'000'000 } };
        const QHash<QString, Place> said{ { kOne, { Place::Kind::Server, "secret.example.net:25570" } }, { kTwo, { Place::Kind::Server, "play.example.net" } } };
        const auto hidden = [](const QString& address) { return address.startsWith("secret."); };
        const QString file = dir.filePath(Book::kFile);
        Book open(dir.path(), [](const QString&) { return false; });
        open.load();
        open.learn(said, {}, pictures, {});
        QVERIFY(open.save().isEmpty());
        const QByteArray before = bytesOf(file);
        QVERIFY(before.contains("secret"));

        // Made private since.
        Book book(dir.path(), hidden);
        book.load();
        QVERIFY(book.hideServers());
        QVERIFY(!book.hideServers());
        QVERIFY(book.save().isEmpty());
        QVERIFY(!bytesOf(file).contains("secret"));

        // Not to be read at first, and there again when it is saved.
        QVERIFY(QFile::remove(file) && QDir().mkdir(file));
        Book late(dir.path(), hidden);
        late.load();
        QVERIFY(!late.hideServers());
        QVERIFY(QDir().rmdir(file) && put(file, before));
        QVERIFY(late.save().isEmpty());
        QVERIFY(!bytesOf(file).contains("secret"));
        QCOMPARE(late.kept(kTwo).place.name, QString("play.example.net"));

        // Learnt just before a save.
        QVERIFY(QFile::remove(file));
        Book fresh(dir.path(), hidden);
        fresh.load();
        fresh.learn(said, {}, pictures, {});
        QVERIFY(fresh.save().isEmpty());
        QVERIFY(!bytesOf(file).contains("secret"));

        Book again(dir.path(), hidden);
        again.load();
        QCOMPARE(again.kept(kOne).place, (Place{ Place::Kind::Server, QString() }));
        QCOMPARE(again.kept(kTwo).place.name, QString("play.example.net"));
        // The log still says it, and it is still private.
        again.learn(said, {}, pictures, {});
        QVERIFY(again.kept(kOne).place.name.isEmpty());
    }

    void aServerThatIsNotPrivateAnyMoreGetsItsPicturesBack()
    {
        QTemporaryDir dir;
        const QHash<QString, qint64> pictures{ { kOne, 5'000'000 }, { kTwo, 6'000'000 } };
        const QHash<QString, Place> said{ { kOne, { Place::Kind::Server, "secret.example.net" } }, { kTwo, { Place::Kind::Server, "other.example.net" } } };
        const QHash<QString, Book::Stamp> logs{ { "latest.log", { 10, 20 } } };
        {
            Book book(dir.path(), [](const QString&) { return true; });
            book.learn(said, logs, pictures, {});
            QVERIFY(book.save().isEmpty());
        }
        QVERIFY(!bytesOf(dir.filePath(Book::kFile)).contains("example"));

        // One of the two is not private any more. The logs are asked again, also those the file knows.
        Book book(dir.path(), [](const QString& address) { return address.startsWith("other."); });
        book.readAgain();
        book.load();
        QVERIFY(book.logs().isEmpty());
        QCOMPARE(book.kept(kOne).place, (Place{ Place::Kind::Server, QString() }));
        book.learn(said, logs, pictures, {});
        QCOMPARE(book.kept(kOne).place.name, QString("secret.example.net"));
        QVERIFY(book.kept(kTwo).place.name.isEmpty());
        QCOMPARE(book.logs().size(), 1);
        QVERIFY(book.save().isEmpty());
        QVERIFY(!bytesOf(dir.filePath(Book::kFile)).contains("other.example"));
    }

    void theChosenPictureStaysWithItsWorld()
    {
        QTemporaryDir dir;
        {
            Book book(dir.path());
            book.pictured("Home", "42", "sub/" + kOne);
            book.pictured("Island", "7", kTwo);
            book.pictured("Island", "7", {});
            QVERIFY(book.save().isEmpty());
        }
        Book book(dir.path());
        book.load();
        QCOMPARE(book.pictureOf("Home", "42"), QString("sub/" + kOne));
        QVERIFY(book.pictureOf("Home", "43").isEmpty());
        QVERIFY(book.pictureOf("Island", "7").isEmpty());
    }

    void aWorldThatTookTheFolderIsAnotherOne()
    {
        QTemporaryDir dir;
        const QString game = dir.filePath("minecraft");
        QVERIFY(put(game + "/screenshots/" + kOne, "x"));
        const QString said = QString::fromLatin1(R"({"formatVersion":1,"places":{"%1":{"kind":"world","name":"Home","folder":"Home","seed":"42"}}})").arg(kOne);
        QVERIFY(put(dir.filePath(Book::kFile), said.toUtf8()));
        const auto place = [&] {
            Portal::InstanceScreenshots shots;
            shots.look(dir.path(), game);
            (void)QTest::qWaitFor([&shots] { return !shots.places().isEmpty() && !shots.loading(); });
            return shots.places().isEmpty() ? QVariantMap() : shots.places().first().toMap();
        };
        // Called something else by now, and still the same world.
        QVERIFY(makeWorld(game + "/saves/Home", "Castle", 42));
        QCOMPARE(place().value("key").toString(), Portal::InstanceScreenshots::worldKey("Home"));
        QCOMPARE(place().value("name").toString(), QString("Castle"));
        // Deleted, and a new one was made in its place.
        QVERIFY(makeWorld(game + "/saves/Home", "Castle", 43));
        QVERIFY(place().value("key").toString() != Portal::InstanceScreenshots::worldKey("Home"));
        QCOMPARE(place().value("name").toString(), QString("Home"));
        QVERIFY(place().value("folder").toString().isEmpty());
    }

    void twoPagesOfAnInstanceKeepOneBook()
    {
        QTemporaryDir dir;
        const QString game = dir.filePath("minecraft");
        QVERIFY(put(game + "/screenshots/" + kOne, "x"));
        QVERIFY(put(game + "/screenshots/" + kTwo, "xy"));
        {
            Portal::InstanceScreenshots home;
            home.look(dir.path(), game);
            {
                Portal::InstanceScreenshots page;
                page.look(dir.path(), game);
                QVERIFY(QTest::qWaitFor([&] { return page.count() == 2 && home.count() == 2; }));
                page.favorite({ kOne }, true);
                QVERIFY(home.favorites().contains(kOne));
            }
            // Home was there before the star, and writes after it.
            home.favorite({ kTwo }, true);
        }
        Book book(dir.path());
        book.load();
        QVERIFY(book.starred(kOne));
        QVERIFY(book.starred(kTwo));
    }

    void aCopiedCoverIsTheSamePicture()
    {
        QTemporaryDir dir;
        QVERIFY(put(dir.filePath("a.png"), "picture"));
        QVERIFY(put(dir.filePath("copy.png"), "picture"));
        QVERIFY(put(dir.filePath("b.png"), "another picture"));
        const auto url = [&dir](const QString& name) { return QUrl::fromLocalFile(dir.filePath(name)); };
        QVERIFY(Portal::InstanceScreenshots::samePicture(url("a.png"), url("copy.png")));
        QVERIFY(!Portal::InstanceScreenshots::samePicture(url("a.png"), url("b.png")));
        QVERIFY(!Portal::InstanceScreenshots::samePicture(url("a.png"), url("gone.png")));
        QVERIFY(!Portal::InstanceScreenshots::samePicture(url("a.png"), QUrl()));
    }

    void aLaterFileIsLeftAlone()
    {
        QTemporaryDir dir;
        const QByteArray later = R"({"formatVersion":2,"favorites":["a.png"],"albums":["Castle"]})";
        QVERIFY(put(dir.filePath(Book::kFile), later));
        Book book(dir.path());
        book.load();
        QVERIFY(book.starred("a.png"));
        book.star({ "b.png" }, true);
        QVERIFY(book.later());
        QCOMPARE(book.save(), QString());
        QCOMPARE(bytesOf(dir.filePath(Book::kFile)), later);
    }

    void aDeletedInstanceStaysDeleted()
    {
        QTemporaryDir dir;
        const QString root = dir.filePath("instance");
        QVERIFY(QDir().mkpath(root));
        Book book(root);
        book.load();
        book.star({ "a.png" }, true);
        QVERIFY(QDir(root).removeRecursively());
        QCOMPARE(book.save(), QString());
        QVERIFY(!QFileInfo::exists(root));
    }

    void aNewNameChangesNothingElse()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("New World");
        QVERIFY(makeWorld(world, "Home"));
        const QString name = QString::fromUtf8("Zuhause \xf0\x9f\x8f\xa0");
        QCOMPARE(WorldEdit::setName(world, name), QString());
        int other = 0;
        QCOMPARE(nameOf(world, &other), name);
        QCOMPARE(other, 7);
        QVERIFY(QFileInfo::exists(world));
        // A damaged one is left as it is.
        QVERIFY(put(world + "/level.dat", "not a level"));
        QVERIFY(!WorldEdit::setName(world, "Other").isEmpty());
        QCOMPARE(bytesOf(world + "/level.dat"), QByteArray("not a level"));
    }

    void aDuplicateIsWholeOrNotThere()
    {
        QTemporaryDir dir;
        QVERIFY(makeWorld(dir.filePath("New World"), "Home"));
        QString made;
        QCOMPARE(WorldEdit::duplicate(dir.path(), "New World", "Home copy", &made), QString());
        QCOMPARE(made, QString("Home copy"));
        QCOMPARE(nameOf(dir.filePath(made)), QString("Home copy"));
        QCOMPARE(nameOf(dir.filePath("New World")), QString("Home"));
        QCOMPARE(bytesOf(dir.filePath(made + "/region/r.0.0.mca")), QByteArray("blocks"));
        QVERIFY(!QFileInfo::exists(dir.filePath(made + "/session.lock")));
        // One that cannot be named leaves nothing behind.
        QVERIFY(put(dir.filePath("New World/level.dat"), "broken"));
        QVERIFY(!WorldEdit::duplicate(dir.path(), "New World", "Another").isEmpty());
        QCOMPARE(QDir(dir.path()).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name), (QStringList{ "Home copy", "New World" }));
    }

    void aCopyInAnotherInstanceIsWholeOrNotThere()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("one/saves/New World");
        const QString other = dir.filePath("two/saves");
        const auto there = [&other] { return QDir(other).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name); };
        QVERIFY(makeWorld(world, "Home"));
        QCOMPARE(WorldEdit::copyTo(world, other, "New World"), QString());
        QCOMPARE(there(), QStringList{ "New World" });
        // It keeps the name the game shows.
        QCOMPARE(nameOf(other + "/New World"), QString("Home"));
        QCOMPARE(bytesOf(other + "/New World/region/r.0.0.mca"), QByteArray("blocks"));
        {
            // The way a game holds a world.
            const WorldSpace::WorldHold open(world);
            QVERIFY(open.held());
            QVERIFY(!WorldEdit::copyTo(world, other, "New World").isEmpty());
        }
        QCOMPARE(there(), QStringList{ "New World" });
        // The same for a folder that is dropped on the page.
        World dropped{ QFileInfo(world) };
        dropped.loadMetadata();
        QVERIFY(dropped.install(other));
        QCOMPARE(there(), (QStringList{ "Home", "New World" }));
    }

    // ".ZIP" is what Windows and older programs call it.
    void everyWorldInAZipIsFound()
    {
        QTemporaryDir dir;
        QVERIFY(makeWorld(dir.filePath("one"), "First"));
        QVERIFY(makeWorld(dir.filePath("two"), "Second"));
        QVERIFY(makeWorld(dir.filePath("old"), "Backup a mod keeps"));
        const QString file = dir.filePath("Both.ZIP");
        {
            MMCZip::ArchiveWriter zip(file);
            QVERIFY(zip.open().has_value());
            QVERIFY(zip.addFile("saves/a/backups/old/level.dat", bytesOf(dir.filePath("old/level.dat"))).has_value());
            QVERIFY(zip.addFile("saves/a/level.dat", bytesOf(dir.filePath("one/level.dat"))).has_value());
            QVERIFY(zip.addFile("saves/a/region/r.0.0.mca", QByteArray("land of the first")).has_value());
            QVERIFY(zip.addFile("saves/b/level.dat", bytesOf(dir.filePath("two/level.dat"))).has_value());
            QVERIFY(zip.addFile("saves/b/region/r.0.0.mca", QByteArray("land of the second")).has_value());
            QVERIFY(zip.close().has_value());
        }
        QList<World> worlds = World::worldsIn(QFileInfo(file));
        QCOMPARE(worlds.size(), 2);
        const QString saves = dir.filePath("saves");
        for (World& world : worlds)
            QVERIFY(world.install(saves));
        QCOMPARE(bytesOf(saves + "/First/region/r.0.0.mca"), QByteArray("land of the first"));
        QCOMPARE(bytesOf(saves + "/Second/region/r.0.0.mca"), QByteArray("land of the second"));
        QCOMPARE(QDir(saves).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 2);

        QVERIFY(put(dir.filePath("none.zip"), "not a zip"));
        QVERIFY(World::worldsIn(QFileInfo(dir.filePath("none.zip"))).isEmpty());
        QCOMPARE(World::worldsIn(QFileInfo(dir.filePath("two"))).size(), 1);
    }

    void aWorldGoesWholeOrStaysWhole()
    {
        QTemporaryDir dir;
        const QString saves = dir.filePath("saves");
        QVERIFY(makeWorld(saves + "/Home", "Home"));
        const auto there = [&saves] { return QDir(saves).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot); };
#ifdef Q_OS_WIN
        {
            // Another program reads a file near the end of it: nothing before that one may be gone.
            QFile held(saves + "/Home/region/r.0.0.mca");
            QVERIFY(held.open(QIODevice::ReadOnly));
            QVERIFY(!WorldEdit::deleteWhole(saves + "/Home"));
            QCOMPARE(there(), QStringList{ "Home" });
            QCOMPARE(nameOf(saves + "/Home"), QString("Home"));
        }
#endif
        QVERIFY(WorldEdit::deleteWhole(saves + "/Home"));
        QCOMPARE(there(), QStringList());
    }

    void aWorldWithALinkInItIsNotCopied()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("saves/New World");
        QVERIFY(makeWorld(world, "Home"));
        QVERIFY(!WorldEdit::linked(world));
        QVERIFY(put(dir.filePath("elsewhere/map.dat"), "shared"));
        QVERIFY(QDir().mkpath(world + "/data"));
        if (!makeLink(dir.filePath("elsewhere"), world + "/data/maps"))
            QSKIP("No links can be made here.");
        QVERIFY(WorldEdit::linked(world));
        QVERIFY(!WorldEdit::duplicate(dir.filePath("saves"), "New World", "Copy").isEmpty());
        QCOMPARE(QDir(dir.filePath("saves")).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{ "New World" });
        QCOMPARE(bytesOf(dir.filePath("elsewhere/map.dat")), QByteArray("shared"));
    }

    void aWorldTheGameOpenedMeanwhileIsNotSaved()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("New World");
        QVERIFY(makeWorld(world, "Home"));
        const WorldEdit::Before before(world);
        QVERIFY(!before.touched());
        const QString zip = dir.filePath("Home.zip");
        const auto asked = [&before] { return before.touched() ? QStringLiteral("opened") : QString(); };
        QString error;
        QVERIFY(WorldBackup::zipTo(world, zip, &error, asked));
        const QByteArray good = bytesOf(zip);
        QVERIFY(!good.isEmpty());
        // The game writes the lock anew when it opens a world.
        QFile lock(world + "/session.lock");
        QVERIFY(lock.open(QIODevice::ReadWrite));
        QVERIFY(lock.setFileTime(QDateTime::currentDateTime().addSecs(5), QFileDevice::FileModificationTime));
        lock.close();
        QVERIFY(before.touched());
        QVERIFY(!WorldBackup::zipTo(world, zip, &error, asked));
        QCOMPARE(error, QString("opened"));
        // The one from before is still there, and nothing half made.
        QCOMPARE(bytesOf(zip), good);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files), QStringList{ "Home.zip" });
    }

    void aWorldsPictureCanGoBack()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("w");
        QVERIFY(makeWorld(world, "Home"));
        QImage wide(320, 180, QImage::Format_RGB32);
        wide.fill(Qt::red);
        QByteArray before;
        QCOMPARE(WorldEdit::setPicture(world, wide, &before), QString());
        QVERIFY(before.isEmpty());
        const QImage first(world + "/icon.png");
        QCOMPARE(first.size(), QSize(64, 64));
        const QByteArray firstBytes = bytesOf(world + "/icon.png");
        wide.fill(Qt::blue);
        QCOMPARE(WorldEdit::setPicture(world, wide, &before), QString());
        QCOMPARE(before, firstBytes);
        QCOMPARE(WorldEdit::putPictureBack(world, before), QString());
        QCOMPARE(bytesOf(world + "/icon.png"), firstBytes);
        QCOMPARE(WorldEdit::putPictureBack(world, {}), QString());
        QVERIFY(!QFileInfo::exists(world + "/icon.png"));
        QVERIFY(!WorldEdit::setPicture(world, QImage()).isEmpty());
    }
};

QTEST_GUILESS_MAIN(ShotsTest)

#include "Shots_test.moc"
