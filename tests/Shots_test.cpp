// SPDX-License-Identifier: GPL-3.0-only
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>

#include <sstream>

#include <io/stream_reader.h>
#include <io/stream_writer.h>
#include <tag_compound.h>
#include <tag_primitive.h>
#include <tag_string.h>

#include "GZip.h"
#include "minecraft/NbtText.h"
#include "minecraft/WorldEdit.h"
#include "shots/ShotBook.h"
#include "shots/ShotLog.h"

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
bool makeWorld(const QString& dir, const std::string& name)
{
    nbt::tag_compound data;
    data.put("LevelName", name);
    data.put("somethingNew", nbt::tag_int(7));
    nbt::tag_compound root;
    root.put("Data", std::move(data));
    std::ostringstream out;
    nbt::io::write_tag("", root, out);
    QByteArray packed;
    return GZip::zip(QByteArray::fromStdString(out.str()), packed) && put(dir + "/level.dat", packed) && put(dir + "/region/r.0.0.mca", "blocks") &&
           put(dir + "/session.lock", "x");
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

    void aNameIsAFolderOnlyWhenThatIsCertain()
    {
        const qint64 taken = 2'000'000'000;
        const Book::World home{ "New World", "Home", 1'000'000'000 };
        QCOMPARE(Book::folderOf("Home", taken, { home }, {}), QString("New World"));
        // Two of that name; one made after the picture; one whose age nobody knows.
        QVERIFY(Book::folderOf("Home", taken, { home, { "New World (2)", "Home", 1'500'000'000 } }, {}).isEmpty());
        QVERIFY(Book::folderOf("Home", taken, { { "New World", "Home", 3'000'000'000 } }, {}).isEmpty());
        QVERIFY(Book::folderOf("Home", taken, { { "New World", "Home", 0 } }, {}).isEmpty());
        // It had that name before.
        QCOMPARE(Book::folderOf("Old", taken, { home }, { { "New World", { "Old" } } }), QString("New World"));
    }

    void whatIsKnownOutlivesTheLogsAndTheName()
    {
        QTemporaryDir dir;
        const Book::World home{ "home", "Home", 1000 };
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
