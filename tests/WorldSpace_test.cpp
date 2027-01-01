// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#include <QtEndian>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <memory>

#include "minecraft/WorldEdit.h"
#include "worldspace/ChunkLook.h"
#include "worldspace/MapBook.h"
#include "worldspace/HeavyPlaces.h"
#include "worldspace/Nbt.h"
#include "worldspace/WhereLeft.h"
#include "worldspace/PackTighter.h"
#include "worldspace/Region.h"
#include "worldspace/WorldFiles.h"
#include "worldspace/WorldScan.h"

using namespace WorldSpace;

namespace {

// Writes just enough of Minecraft's format to make worlds to read.
class Writer {
   public:
    QByteArray out;

    Writer() { tag(Nbt::Compound, ""); }
    void end() { out.append('\0'); }
    void tag(Nbt::Type type, const char* name)
    {
        out.append(static_cast<char>(type));
        text(name);
    }
    void text(const char* value)
    {
        const auto size = static_cast<qsizetype>(qstrlen(value));
        big<quint16>(static_cast<quint16>(size));
        out.append(value, size);
    }
    void integer(const char* name, qint32 value)
    {
        tag(Nbt::Int, name);
        big(value);
    }
    void number(const char* name, qint64 value)
    {
        tag(Nbt::Long, name);
        big(value);
    }
    void byte(const char* name, int value)
    {
        tag(Nbt::Byte, name);
        out.append(static_cast<char>(value));
    }
    void string(const char* name, const char* value)
    {
        tag(Nbt::String, name);
        text(value);
    }
    void list(const char* name, Nbt::Type of, qint32 many)
    {
        tag(Nbt::List, name);
        out.append(static_cast<char>(of));
        big(many);
    }
    template <typename T>
    void big(T value)
    {
        char bytes[sizeof(T)];
        qToBigEndian(value, bytes);
        out.append(bytes, sizeof(T));
    }
};

// Stone from the bottom to y 15, and one layer of `top` on y 16; the way it is stored since 1.18.
QByteArray chunk(const char* top, qint64 lived, int chests = 0)
{
    Writer w;
    w.integer("DataVersion", 3955);
    w.string("Status", "minecraft:full");
    w.number("InhabitedTime", lived);
    w.list("sections", Nbt::Compound, 2);
    w.byte("Y", 0);
    w.tag(Nbt::Compound, "block_states");
    w.list("palette", Nbt::Compound, 1);
    w.string("Name", "minecraft:stone");
    w.end();
    w.end();
    w.end();
    w.byte("Y", 1);
    w.tag(Nbt::Compound, "block_states");
    w.list("palette", Nbt::Compound, 2);
    w.string("Name", "minecraft:air");
    w.end();
    w.string("Name", top);
    w.end();
    w.tag(Nbt::LongArray, "data");
    w.big<qint32>(256);
    // Four bits each, sixteen in a long: the first 16 longs are the lowest layer.
    for (int i = 0; i < 256; i++)
        w.big<quint64>(i < 16 ? 0x1111111111111111ULL : 0);
    w.end();
    w.end();
    w.list("block_entities", Nbt::Compound, chests);
    for (int i = 0; i < chests; i++) {
        w.string("id", "minecraft:chest");
        w.end();
    }
    w.end();
    return w.out;
}

using Chunks = QHash<int, QByteArray>;

// Those in `broken` are there and cannot be read.
void writeRegion(const QString& path, const Chunks& chunks, const QList<int>& broken = {})
{
    QDir().mkpath(QFileInfo(path).path());
    QByteArray head(8192, '\0');
    QByteArray body;
    QList<int> order = chunks.keys();
    std::sort(order.begin(), order.end());
    for (const int index : order) {
        QByteArray packed = qCompress(chunks.value(index)).mid(4);
        if (broken.contains(index))
            packed = QByteArray(packed.size(), 'x');
        QByteArray stored(5, '\0');
        qToBigEndian<quint32>(static_cast<quint32>(packed.size() + 1), stored.data());
        stored[4] = 2;
        stored += packed;
        const auto sectors = static_cast<quint32>((stored.size() + 4095) / 4096);
        stored.resize(sectors * 4096, '\0');
        qToBigEndian<quint32>((static_cast<quint32>(2 + body.size() / 4096) << 8) | sectors, head.data() + index * 4);
        body += stored;
    }
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(head + body);
}

void writeFile(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

// Everything in a folder, to see that nothing was touched.
QHash<QString, QByteArray> all(const QString& folder)
{
    QHash<QString, QByteArray> out;
    QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile file(it.next());
        if (file.open(QIODevice::ReadOnly))
            out.insert(it.filePath(), file.readAll());
    }
    return out;
}

RegionFile regionFile(const QString& path)
{
    const QFileInfo info(path);
    return { regionPlace(info.fileName()).value_or(RegionPlace{}), path, info.size(), info.lastModified().toMSecsSinceEpoch() };
}

}  // namespace

class WorldSpaceTest : public QObject {
    Q_OBJECT

   private slots:
    void readsNames()
    {
        QCOMPARE(regionPlace(u"r.-1.4.mca"), (RegionPlace{ -1, 4 }));
        QVERIFY(!regionPlace(u"r.0.0.mcr"));
        QVERIFY(!regionPlace(u"r.0.0.mca.bak"));
        QVERIFY(!regionPlace(u"c.1.2.mcc"));
        QCOMPARE(regionName({ -3, 0 }), QStringLiteral("r.-3.0.mca"));
    }

    void oneHallIsOnePlace()
    {
        QList<Heavy> chunks;
        for (int x = 0; x < 3; x++)
            for (int z = 0; z < 3; z++)
                chunks.append({ -4 + x, 7 + z, 100 * 1024, 200, "minecraft:chest", 150 });
        chunks.append({ 40, 40, 300 * 1024, 90, "minecraft:hopper", 80 });
        chunks.append({ 80, 80, 5 * 1024, 0, {}, 0 });
        const auto places = placesOf(chunks, 6 * 1024);
        QCOMPARE(places.size(), 2);
        QCOMPARE(places.at(0).bytes, 900 * 1024);
        QCOMPARE(places.at(0).chunks, 9);
        QCOMPARE(places.at(0).chunkX, -4);
        QCOMPARE(places.at(0).deep, 3);
        QCOMPARE(places.at(0).mostCount, 1350);
        QCOMPARE(places.at(1).chunkX, 40);
        // Where all are alike, none is the heaviest.
        QVERIFY(placesOf(chunks, 200 * 1024).isEmpty());
        QVERIFY(placesOf({}, 0).isEmpty());
    }

    void closesGapsAndNothingElse()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("World");
        const QString path = world + "/region/r.0.0.mca";
        Chunks chunks;
        for (int i = 0; i < 40; i++)
            chunks.insert(i * 7, chunk("minecraft:grass_block", i));
        writeRegion(path, chunks);
        if (QTest::currentTestFailed())
            return;
        const QByteArray tight = all(world).value(path);
        // The same chunks with holes between them, the last first, and a tail nobody uses.
        const auto head = RegionHead::from(tight, tight.size());
        QVERIFY(head);
        QByteArray loose = tight.first(8192);
        for (int i = 0; i < CHUNKS; i++)
            qToBigEndian<quint32>(static_cast<quint32>(1700000000 + i), loose.data() + 4096 + i * 4);
        for (int i = CHUNKS - 1; i >= 0; i--) {
            const auto& slot = head->table[static_cast<size_t>(i)];
            if (!slot.there())
                continue;
            loose.append(QByteArray(3 * 4096, 'g'));
            qToBigEndian<quint32>((static_cast<quint32>(loose.size() / 4096) << 8) | slot.sectors, loose.data() + i * 4);
            loose.append(tight.mid(slot.first * 4096, slot.sectors * 4096));
        }
        loose.append(QByteArray(20 * 4096, 'g'));
        writeFile(path, loose);
        writeFile(world + "/session.lock", "x");

        qint64 saved = 0;
        // With a second name it is somebody's copy too.
        const QString twin = dir.filePath("twin.mca");
        std::error_code code;
        std::filesystem::create_hard_link(path.toStdString(), twin.toStdString(), code);
        if (!code) {
            QCOMPARE(packRegion(path, &saved), Packing::Guarded);
            QVERIFY(QFile::remove(twin));
        }
        const QDateTime when = QFileInfo(path).lastModified();
        const std::atomic_bool go{ false };
        const Packed done = packWorld(world, go);
        QCOMPARE(done.end, Packed::End::Whole);
        QCOMPARE(done.files, 1);
        const QByteArray now = all(world).value(path);
        QCOMPARE(done.saved, loose.size() - now.size());
        QCOMPARE(now.size(), tight.size());
        QVERIFY(sameChunks(loose, now));
        QCOMPARE(QFileInfo(path).lastModified(), when);
        // Nothing left beside it, the lock file as it was, and a second time there is nothing to do.
        QCOMPARE(all(world).size(), 2);
        QCOMPARE(all(world).value(world + "/session.lock"), QByteArray("x"));
        QCOMPARE(packWorld(world, go).files, 0);
        QCOMPARE(lockOf(world), Lock::Free);
    }

    // A dimension somebody keeps in another place is not looked into, nor written to.
    void whatALinkLeadsToIsNotTheWorld()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("World");
        writeRegion(world + "/region/r.0.0.mca", { { 0, chunk("minecraft:grass_block", 1) } });
        writeRegion(dir.filePath("elsewhere/region/r.0.0.mca"), { { 0, chunk("minecraft:netherrack", 1) } });
        if (QTest::currentTestFailed())
            return;
#ifdef Q_OS_WIN
        // A folder link needs no rights there.
        QCOMPARE(QProcess::execute("cmd", { "/c", "mklink", "/J", QDir::toNativeSeparators(world + "/DIM-1"), QDir::toNativeSeparators(dir.filePath("elsewhere")) }), 0);
#else
        QVERIFY(QFile::link(dir.filePath("elsewhere"), world + "/DIM-1"));
#endif
        const Content content = contentOf(world);
        QVERIFY(content.whole);
        QCOMPARE(content.files, 1);
        QCOMPARE(content.dimensions.size(), 1);
        // The link goes before the folder it is in is cleared away.
        QVERIFY(QDir().rmdir(world + "/DIM-1") || QFile::remove(world + "/DIM-1"));
    }

    // The power went while a region was packed, on a drive that takes the old name away before it writes the new one.
    void nothingLeftBesideIsLost()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("World");
        const QString path = world + "/region/r.0.0.mca";
        const QString beside = path + ".portal-pack";
        writeRegion(path, { { 0, chunk("minecraft:grass_block", 1) }, { 5, chunk("minecraft:sand", 1) } });
        writeFile(world + "/session.lock", "x");
        if (QTest::currentTestFailed())
            return;
        const QByteArray land = all(world).value(path);
        const std::atomic_bool go{ false };

        // The region is gone: what lies beside it is the region.
        QVERIFY(QFile::rename(path, beside));
        packWorld(world, go);
        QCOMPARE(all(world).value(path), land);
        QVERIFY(!QFileInfo::exists(beside));

        // Cut off while it was written: the region is whole and that goes.
        writeFile(beside, land.first(land.size() / 2));
        packWorld(world, go);
        QCOMPARE(all(world).value(path), land);
        QVERIFY(!QFileInfo::exists(beside));

        // The game made new land in its place. The old land is only beside it, so both stay as they are.
        writeRegion(path, { { 0, chunk("minecraft:grass_block", 2) } });
        const QByteArray anew = all(world).value(path);
        writeFile(beside, land);
        packWorld(world, go);
        QCOMPARE(all(world).value(path), anew);
        QCOMPARE(all(world).value(beside), land);
    }

    void leavesAWorldAloneItCannotBeSureOf()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("World");
        const QString path = world + "/region/r.0.0.mca";
        writeRegion(path, { { 0, chunk("minecraft:grass_block", 1) }, { 5, chunk("minecraft:sand", 1) } });
        if (QTest::currentTestFailed())
            return;
        QByteArray region = all(world).value(path) + QByteArray(64 * 4096, 'g');
        const std::atomic_bool go{ false };

        // Two chunks in one place
        QByteArray twice = region;
        std::copy_n(twice.constData(), 4, twice.data() + 9 * 4);
        QVERIFY(withoutGaps(twice).isEmpty());
        // One that is listed past the end, and one whose length cannot be
        QByteArray past = region;
        qToBigEndian<quint32>((9000U << 8) | 1U, past.data() + 9 * 4);
        QVERIFY(withoutGaps(past).isEmpty());
        QByteArray wrong = region;
        qToBigEndian<quint32>(0x7fffffffU, wrong.data() + 2 * 4096);
        QVERIFY(withoutGaps(wrong).isEmpty());
        writeFile(path, wrong);

        // Without a lock file a game could not be told from none.
        QCOMPARE(packWorld(world, go).end, Packed::End::WorldOpen);
        writeFile(world + "/session.lock", "x");
        {
            const WorldHold mine(world);
            QVERIFY(mine.held());
            QCOMPARE(lockOf(world), Lock::Held);
            // Whoever wants to rename or copy it asks this way, and is told the same.
            QVERIFY(WorldEdit::inUse(world));
            QCOMPARE(packWorld(world, go).end, Packed::End::WorldOpen);
            QVERIFY(!WorldHold(world).held());
        }
        QVERIFY(!WorldEdit::inUse(world));
        QCOMPARE(packWorld(world, go).leftAlone, 1);
        QCOMPARE(all(world).value(path), wrong);
        // Told to stop, it does nothing.
        writeFile(path, region);
        const std::atomic_bool halt{ true };
        QCOMPARE(packWorld(world, halt).end, Packed::End::Stopped);
        QCOMPARE(all(world).value(path), region);
    }

    void looksFromAbove()
    {
        Blocks blocks;
        ChunkReader reader(blocks);
        const QByteArray bytes = chunk("minecraft:sand", 7200, 20);
        const ChunkLook& look = reader.read(bytes);
        QVERIFY(look.good);
        QVERIFY(look.finished);
        QCOMPARE(look.dataVersion, 3955);
        QCOMPARE(look.lived, 7200);
        QCOMPARE(look.blockEntities, 20);
        QCOMPARE(look.most, QByteArray("minecraft:chest"));
        QCOMPARE(look.height[0], qint16(16));
        QCOMPARE(look.height[255], qint16(16));
        // Sand is yellow, not blue.
        QVERIFY(qRed(look.colour[17]) > qBlue(look.colour[17]));
    }

    // However a chunk is cut or bent, reading it ends and says it is no good or gives something sane.
    void neverTripsOverDamage()
    {
        Blocks blocks;
        ChunkReader reader(blocks);
        const QByteArray bytes = chunk("minecraft:grass_block", 100, 3);
        for (qsizetype cut = 0; cut < bytes.size(); cut += 7)
            QVERIFY(!reader.read(QByteArrayView(bytes).first(cut)).good);
        QByteArray bent = bytes;
        for (qsizetype i = 0; i < bent.size(); i += 5) {
            const char was = bent.at(i);
            bent[i] = static_cast<char>(was ^ 0x7f);
            reader.read(bent);
            bent[i] = was;
        }
    }

    void sortsWhatAWorldIs()
    {
        QTemporaryDir dir;
        const QDir world(dir.path());
        writeRegion(world.filePath("region/r.0.0.mca"), { { 0, chunk("minecraft:sand", 0) } });
        writeRegion(world.filePath("DIM-1/region/r.0.0.mca"), { { 0, chunk("minecraft:netherrack", 0) } });
        writeRegion(world.filePath("dimensions/aether/the_aether/region/r.1.0.mca"), { { 0, chunk("aether:holystone", 0) } });
        writeFile(world.filePath("entities/r.0.0.mca"), QByteArray(8192, '\0'));
        writeFile(world.filePath("data/DistantHorizons.sqlite"), QByteArray(5000, 'd'));
        writeFile(world.filePath("playerdata/a.dat"), QByteArray(300, 'p'));
        writeFile(world.filePath("level.dat"), "nothing");
        const Content content = contentOf(dir.path());
        QVERIFY(content.whole);
        QCOMPARE(content.dimensions.size(), 3);
        QStringList ids;
        for (const Dimension& one : content.dimensions)
            ids.append(one.id);
        QVERIFY(ids.contains("minecraft:overworld"));
        QVERIFY(ids.contains("minecraft:the_nether"));
        QVERIFY(ids.contains("aether:the_aether"));
        QCOMPARE(content.kinds[static_cast<size_t>(Kind::FarView)], 5000);
        QCOMPARE(content.kinds[static_cast<size_t>(Kind::Players)], 300);
        QCOMPARE(content.farView, QStringList{ "data/DistantHorizons.sqlite" });
        // Nothing is counted twice or left out.
        qint64 sum = 0;
        for (const qint64 one : content.kinds)
            sum += one;
        QCOMPARE(sum, content.bytes);
        qint64 real = 0;
        for (const QByteArray& bytes : all(dir.path()))
            real += bytes.size();
        QCOMPARE(content.bytes, real);
    }

    void tellsAnOpenWorld()
    {
        QTemporaryDir dir;
        QCOMPARE(lockOf(dir.path()), Lock::Free);
        writeFile(dir.filePath("session.lock"), "\xe2\x98\x83");
        QCOMPARE(lockOf(dir.path()), Lock::Free);
    }

    void keepsAMap()
    {
        QTemporaryDir dir;
        QTemporaryDir cache;
        const QString path = dir.filePath("region/r.0.0.mca");
        writeRegion(path, { { 0, chunk("minecraft:sand", 2400) }, { 33, chunk("minecraft:water", 0, 40) }, { 66, chunk("minecraft:stone", 0) } }, { 66 });
        Blocks blocks;
        const RegionLook look = lookAt(regionFile(path), blocks, nullptr);
        QVERIFY(look.good);
        QCOMPARE(look.chunks, 3);
        QCOMPARE(look.damaged, 1);
        QVERIFY(qAlpha(look.land.pixel(3, 3)) == 255);
        QVERIFY(qAlpha(look.land.pixel(200, 200)) == 0);
        {
            MapBook book(cache.path());
            book.put(0, regionFile(path), look);
        }
        // Another start of Portal finds it again.
        MapBook book(cache.path());
        QVERIFY(book.recall(0, regionFile(path)));
        const QImage tile = book.tile(0, Layer::Land, 0, 0, 0);
        QCOMPARE(tile.size(), QSize(512, 512));
        QVERIFY(qAlpha(tile.pixel(3, 3)) > 200);
        QCOMPARE(qAlpha(tile.pixel(200, 200)), 0);
        QVERIFY(!book.tile(0, Layer::Land, 3, 0, 0).isNull());
        QVERIFY(book.tile(0, Layer::Land, 0, 5, 5).isNull());
        const auto fact = book.factAt(0, 1, 1);
        QVERIFY(fact);
        QCOMPARE(fact->lived, 0);
        QCOMPARE(book.factAt(0, 0, 0)->lived, 120);
        QVERIFY((book.factAt(0, 2, 2)->flags & ChunkFact::Damaged) != 0);
        QVERIFY(!book.factAt(0, 9, 9));
        QVERIFY(!book.factAt(0, -1, -1));
        // The file changed: what was kept does not count any more.
        writeRegion(path, { { 0, chunk("minecraft:sand", 2400) }, { 1, chunk("minecraft:sand", 0) }, { 2, chunk("minecraft:sand", 0) }, { 3, chunk("minecraft:sand", 0) } });
        QVERIFY(!book.recall(0, regionFile(path)));
        // Until it is read again the map shows how it was, and an outline does not go over that.
        QVERIFY(qAlpha(book.tile(0, Layer::Land, 0, 0, 0).pixel(3, 3)) > 200);
        QVERIFY(!book.outline(0, regionFile(path)));
    }

    // The shape and the sizes are there before any chunk is read, and give way to what is read.
    void outlinesFirst()
    {
        QTemporaryDir dir;
        QTemporaryDir cache;
        const QString path = dir.filePath("region/r.0.0.mca");
        writeRegion(path, { { 0, chunk("minecraft:sand", 2400) }, { 33, chunk("minecraft:water", 0, 40) } });
        MapBook book(cache.path());
        QVERIFY(book.tile(0, Layer::Land, 0, 0, 0).isNull());
        QVERIFY(book.outline(0, regionFile(path)));
        const QImage first = book.tile(0, Layer::Land, 0, 0, 0);
        QCOMPARE(qAlpha(first.pixel(8, 8)), 255);
        QCOMPARE(qAlpha(first.pixel(200, 200)), 0);
        QVERIFY(!book.tile(0, Layer::Size, 3, 0, 0).isNull());
        QVERIFY(!book.outline(0, regionFile(path)));
        Blocks blocks;
        book.put(0, regionFile(path), lookAt(regionFile(path), blocks, nullptr));
        QVERIFY(book.tile(0, Layer::Land, 0, 0, 0).pixel(8, 8) != first.pixel(8, 8));
        // Nothing can be said about these.
        QVERIFY(!book.outline(0, regionFile(dir.filePath("region/r.4.4.mca"))));
        writeFile(dir.filePath("region/r.5.5.mca"), "not a region");
        QVERIFY(!book.outline(0, regionFile(dir.filePath("region/r.5.5.mca"))));
    }

    // The list of files alone puts a world on the map, and whatever is known later takes its place.
    void shapeWithoutOpening()
    {
        QTemporaryDir cache;
        MapBook book(cache.path());
        RegionFile file;
        file.place = { 0, 0 };
        file.path = QStringLiteral("nowhere/r.0.0.mca");
        file.size = 4096;
        QVERIFY(!book.sketch(0, file));
        file.size = 6 * 1024 * 1024;
        QVERIFY(book.sketch(0, file));
        QVERIFY(!book.sketch(0, file));
        QCOMPARE(qAlpha(book.tile(0, Layer::Land, 0, 0, 0).pixel(200, 200)), 255);
        QVERIFY(!book.tile(0, Layer::Size, 3, 0, 0).isNull());
        // Its true edge comes over it.
        QTemporaryDir dir;
        const QString path = dir.filePath("region/r.0.0.mca");
        writeRegion(path, { { 0, chunk("minecraft:sand", 2400) } });
        QVERIFY(book.outline(0, regionFile(path)));
        QCOMPARE(qAlpha(book.tile(0, Layer::Land, 0, 0, 0).pixel(200, 200)), 0);
        QVERIFY(!book.sketch(0, regionFile(path)));
    }

    // A world that was drawn is all there from one file, and what that file does not say comes from the regions' own.
    void opensAgainFromOneFile()
    {
        QTemporaryDir dir;
        QTemporaryDir cache;
        QStringList paths;
        for (int x = 0; x < 3; x++) {
            paths.append(dir.filePath(QStringLiteral("region/r.%1.0.mca").arg(x)));
            writeRegion(paths.last(), { { 0, chunk("minecraft:sand", 200) }, { 33, chunk("minecraft:stone", 20, 30) } });
        }
        QImage before;
        {
            MapBook book(cache.path());
            Blocks blocks;
            for (const QString& path : std::as_const(paths))
                book.put(0, regionFile(path), lookAt(regionFile(path), blocks, nullptr));
            // As far away as the one file goes; any closer the regions' own are asked.
            before = book.tile(0, Layer::Size, 4, 0, 0);
            book.save();
        }
        // Emptied, so an answer can only come from the one file.
        const QString own = cache.filePath("0/0.0.map");
        QVERIFY(QFile::exists(own));
        writeFile(own, "");
        {
            MapBook book(cache.path());
            RegionLook look;
            QVERIFY(book.known(0, { 0, 0 }));
            QVERIFY(!book.sketch(0, regionFile(paths.first())));
            QVERIFY(book.recall(0, regionFile(paths.first()), &look));
            QVERIFY(look.good);
            QCOMPARE(look.chunks, 2);
            QVERIFY(!look.heavy.isEmpty());
            QCOMPARE(book.tile(0, Layer::Size, 4, 0, 0), before);
            // A file that changed is read again, and shown as it was until then.
            RegionFile later = regionFile(paths.at(1));
            later.modified += 5000;
            QVERIFY(!book.recall(0, later));
            QVERIFY(!book.tile(0, Layer::Land, 0, 1, 0).isNull());
        }
        // A region whose own file is damaged shows from afar, and is read again the next time.
        {
            MapBook book(cache.path());
            QVERIFY(book.known(0, { 0, 0 }));
            QVERIFY(!book.tile(0, Layer::Land, 0, 0, 0).isNull());
        }
        QVERIFY(!QFile::exists(own));
        QVERIFY(!MapBook(cache.path()).known(0, { 0, 0 }));
        // Any length the file is cut to: no crash, and the regions' own files answer.
        QFile one(cache.filePath("overview"));
        QVERIFY(one.open(QIODevice::ReadOnly));
        const QByteArray whole = one.readAll();
        one.close();
        for (qsizetype length = 0; length < whole.size(); length += std::max<qsizetype>(1, whole.size() / 40)) {
            writeFile(cache.filePath("overview"), whole.first(length));
            MapBook book(cache.path());
            QVERIFY(book.recall(0, regionFile(paths.at(2))));
        }
    }

    // A dimension keeps its pictures when another one outgrows it and their order changes.
    void dimensionsKeepTheirOwn()
    {
        QTemporaryDir dir;
        QTemporaryDir cache;
        const QString path = dir.filePath("region/r.0.0.mca");
        writeRegion(path, { { 0, chunk("minecraft:sand", 200) } });
        {
            MapBook book(cache.path());
            book.setNames({ "", "DIM-1" });
            Blocks blocks;
            book.put(1, regionFile(path), lookAt(regionFile(path), blocks, nullptr));
            book.save();
        }
        for (const bool overview : { true, false }) {
            if (!overview)
                QVERIFY(QFile::remove(cache.filePath("overview")));
            MapBook book(cache.path());
            book.setNames({ "", "dimensions/a/b", "DIM-1" });
            QVERIFY(!book.known(1, { 0, 0 }));
            QVERIFY(!book.recall(1, regionFile(path)));
            QCOMPARE(book.known(2, { 0, 0 }), overview);
            QVERIFY(book.recall(2, regionFile(path)));
        }
    }

    // The folder of a deleted world, or of one that was taken back to an older state.
    void theMapOfAnotherWorldGoes()
    {
        QTemporaryDir dir;
        QTemporaryDir cache;
        const QString home = dir.filePath("region/r.0.0.mca");
        const QString away = dir.filePath("region/r.-3.7.mca");
        writeRegion(home, { { 0, chunk("minecraft:sand", 200) } });
        writeRegion(away, { { 0, chunk("minecraft:sand", 20 * 36000) } });
        Blocks blocks;
        {
            MapBook book(cache.path());
            // Written by a Portal that did not say whose it is: it stays.
            book.put(0, regionFile(home), lookAt(regionFile(home), blocks, nullptr));
            book.put(0, regionFile(away), lookAt(regionFile(away), blocks, nullptr));
            book.save();
        }
        {
            MapBook book(cache.path());
            book.belongsTo(42);
            QVERIFY(book.known(0, { -3, 7 }));
            book.only(0, { { 0, 0 } });
            QVERIFY(book.known(0, { 0, 0 }));
            QVERIFY(!book.known(0, { -3, 7 }));
            QVERIFY(!book.recall(0, regionFile(away)));
            QCOMPARE(book.longest(0)->chunkX, 0);
            book.save();
        }
        {
            MapBook book(cache.path());
            book.belongsTo(42);
            QVERIFY(book.known(0, { 0, 0 }));
            QVERIFY(!book.known(0, { -3, 7 }));
        }
        MapBook book(cache.path());
        book.belongsTo(43);
        QVERIFY(!book.known(0, { 0, 0 }));
        QVERIFY(!book.recall(0, regionFile(home)));
        QVERIFY(book.tile(0, Layer::Land, 0, 0, 0).isNull());
    }

    void wordsSizesLikeThePages()
    {
        QLocale::setDefault(QLocale::c());
        QCOMPARE(sizeWord(134025216), QStringLiteral("134 MB"));
        QCOMPARE(sizeWord(6100000000), QStringLiteral("6.1 GB"));
        QCOMPARE(sizeWord(3400000), QStringLiteral("3.4 MB"));
        QCOMPARE(sizeWord(55000), QStringLiteral("55 KB"));
        QCOMPARE(sizeWord(1), QStringLiteral("1 KB"));
        QCOMPARE(sizeWord(0), QStringLiteral("0 KB"));
    }

    void scansAndTouchesNothing()
    {
        QTemporaryDir dir;
        QTemporaryDir cache;
        for (int x = -2; x < 2; x++)
            writeRegion(dir.filePath(QStringLiteral("region/r.%1.0.mca").arg(x)), { { 0, chunk("minecraft:sand", 20) }, { 5, chunk("minecraft:stone", 20, 30) } });
        writeFile(dir.filePath("session.lock"), "x");
        const auto before = all(dir.path());
        for (int turn = 0; turn < 2; turn++) {
            WorldScan scan(dir.path(), {}, cache.filePath("world-maps"));
            QSignalSpy listed(&scan, &WorldScan::listed);
            QSignalSpy ended(&scan, &WorldScan::ended);
            QSignalSpy ready(&scan, &WorldScan::regionReady);
            scan.start();
            QVERIFY(ended.wait(20000));
            QCOMPARE(listed.size(), 1);
            // Once each, and once more for those whose outline came first.
            QTRY_VERIFY(ready.size() >= 4);
            QVERIFY(scan.finished());
            QCOMPARE(scan.totals(0).chunks, 8);
            QCOMPARE(scan.totals(0).regions, 4);
            QVERIFY(!scan.totals(0).heavy.isEmpty());
        }
        QCOMPARE(all(dir.path()), before);
    }

    // Closing the map waits for nobody, and what was reading ends by itself.
    void goesAwayInTheMiddle()
    {
        QTemporaryDir dir;
        QTemporaryDir cache;
        for (int x = 0; x < 12; x++)
            writeRegion(dir.filePath(QStringLiteral("region/r.%1.0.mca").arg(x)), { { 0, chunk("minecraft:sand", 20) } });
        for (int turn = 0; turn < 8; turn++) {
            auto scan = std::make_unique<WorldScan>(dir.path(), QStringList(), cache.filePath("world-maps"));
            scan->start();
            QTest::qWait(turn * 4);
            if (turn % 2 == 0)
                scan->pause();
            scan.reset();
        }
        QThreadPool::globalInstance()->waitForDone();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    void namesWhereSomebodyStayedLongest()
    {
        QTemporaryDir dir;
        QTemporaryDir cache;
        const QString first = dir.filePath("region/r.0.0.mca");
        const QString second = dir.filePath("region/r.-2.1.mca");
        writeRegion(first, { { 0, chunk("minecraft:sand", 20 * 600) } });
        writeRegion(second, { { 0, chunk("minecraft:sand", 20 * 60) }, { 33, chunk("minecraft:sand", 20 * 36000) } });
        MapBook book(cache.path());
        Blocks blocks;
        QVERIFY(!book.longest(0));
        book.put(0, regionFile(first), lookAt(regionFile(first), blocks, nullptr));
        book.put(0, regionFile(second), lookAt(regionFile(second), blocks, nullptr));
        const auto most = book.longest(0);
        QVERIFY(most);
        QCOMPARE(most->chunkX, -64 + 1);
        QCOMPARE(most->chunkZ, 32 + 1);
        // Kept in one byte, so it is about ten hours.
        QVERIFY2(std::abs(most->seconds - 36000) < 2000, qPrintable(QString::number(most->seconds)));
        QVERIFY(!book.longest(1));
    }

    // Stopped anywhere, and going on, it counts every region once.
    void stopsAndGoesOn()
    {
        QTemporaryDir dir;
        QTemporaryDir cache;
        for (int x = 0; x < 12; x++)
            writeRegion(dir.filePath(QStringLiteral("region/r.%1.0.mca").arg(x)), { { 0, chunk("minecraft:sand", 20) } });
        WorldScan scan(dir.path(), {}, cache.filePath("world-maps"));
        QSignalSpy listed(&scan, &WorldScan::listed);
        scan.start();
        QVERIFY(listed.wait(20000));
        for (int i = 0; i < 6 && !scan.finished(); i++) {
            scan.pause();
            scan.start();
            QTest::qWait(1);
        }
        QTRY_VERIFY_WITH_TIMEOUT(scan.finished(), 20000);
        QCOMPARE(scan.totals(0).regions, 12);
        QCOMPARE(scan.totals(0).chunks, 12);
    }

    void remembersWhatYouWereDoing()
    {
        Writer w;
        w.list("Pos", Nbt::Double, 3);
        for (const double value : { -0.5, 64.0, 200.75 })
            w.big(value);
        w.string("Dimension", "minecraft:overworld");
        w.integer("SelectedItemSlot", 2);
        w.integer("XpLevel", 31);
        w.list("Inventory", Nbt::Compound, 4);
        const auto item = [&w](int slot, const char* id) {
            w.byte("Slot", slot);
            w.string("id", id);
            w.integer("count", 1);
        };
        item(20, "minecraft:dirt");
        w.end();
        item(3, "create:wrench");
        w.end();
        item(2, "minecraft:diamond_pickaxe");
        w.tag(Nbt::Compound, "components");
        w.string("minecraft:custom_name", R"({"text":"Digger"})");
        w.end();
        w.end();
        item(0, "minecraft:torch");
        w.end();
        w.tag(Nbt::Compound, "respawn");
        w.string("dimension", "minecraft:the_nether");
        w.tag(Nbt::IntArray, "pos");
        w.big<qint32>(3);
        for (const qint32 value : { 10, 70, -20 })
            w.big(value);
        w.end();
        w.end();
        const WhereLeft left = whereLeftFrom(w.out);
        QVERIFY(left.valid);
        QCOMPARE(left.here, (WhereLeft::Spot{ "minecraft:overworld", -1, 64, 200 }));
        QCOMPARE(left.bed, (WhereLeft::Spot{ "minecraft:the_nether", 10, 70, -20 }));
        QVERIFY(left.death.dimension.isEmpty());
        QCOMPARE(left.held.name, QStringLiteral("Digger"));
        QCOMPARE(left.bar.size(), 2);
        QCOMPARE(left.bar.at(0).id, QStringLiteral("minecraft:torch"));
        QCOMPARE(left.level, 31);
        // Half a file is nothing at all.
        QVERIFY(!whereLeftFrom(w.out.first(w.out.size() / 2)).valid);
    }

    void knowsWhereYouStood()
    {
        const auto place = [](Writer& w) {
            w.list("Pos", Nbt::Double, 3);
            for (const double value : { 100.5, 64.0, -200.25 })
                w.big(value);
        };
        // The dimension by its number before 1.16, by its id since then.
        for (const bool old : { true, false }) {
            Writer w;
            w.tag(Nbt::Compound, "Data");
            w.string("LevelName", "Home");
            w.tag(Nbt::Compound, "Player");
            if (old)
                w.integer("Dimension", -1);
            else
                w.string("Dimension", "minecraft:the_nether");
            place(w);
            w.end();
            w.end();
            w.end();
            const LevelFacts facts = levelFrom(w.out);
            QVERIFY(facts.valid);
            QCOMPARE(facts.name, QStringLiteral("Home"));
            QCOMPARE(facts.playerDimension, QStringLiteral("minecraft:the_nether"));
            QCOMPARE(facts.playerX, 100.5);
            QCOMPARE(facts.playerZ, -200.25);
        }

        // Since 26.1 the world only says whose it is, and their things lie beside it.
        QTemporaryDir world;
        const QUuid who(QStringLiteral("069a79f4-44e9-4726-a5be-fca90e38aaf5"));
        Writer level;
        level.tag(Nbt::Compound, "Data");
        level.tag(Nbt::IntArray, "singleplayer_uuid");
        level.big<qint32>(4);
        level.out.append(who.toRfc4122());
        level.end();
        level.end();
        writeFile(world.filePath("level.dat"), level.out);
        QVERIFY(readLevel(world.path()).playerDimension.isEmpty());
        Writer player;
        player.string("Dimension", "minecraft:the_end");
        place(player);
        player.end();
        writeFile(world.filePath("players/data/069a79f4-44e9-4726-a5be-fca90e38aaf5.dat"), player.out);
        const LevelFacts facts = readLevel(world.path());
        QCOMPARE(facts.player, who);
        QCOMPARE(facts.playerDimension, QStringLiteral("minecraft:the_end"));
        QCOMPARE(facts.playerX, 100.5);
    }
};

QTEST_GUILESS_MAIN(WorldSpaceTest)
#include "WorldSpace_test.moc"
