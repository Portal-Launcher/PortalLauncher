// SPDX-License-Identifier: GPL-3.0-only
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTest>

#include "GZip.h"
#include "modkeep/RegionEdit.h"
#include "modkeep/ModKeep.h"
#include "worldspace/Region.h"

using namespace ModKeep;
using namespace WorldSpace;

namespace {

bool lost(const QByteArray& id, const Spaces& away)
{
    return away.contains(id.left(id.indexOf(':')));
}

// What the game does with a chunk it loads and saves without the mods: their blocks are air, and a list leaves out what
// cannot be read.
void forget(Tag* tag, const Spaces& away)
{
    if (tag->type == Type::List) {
        const bool palette = !tag->items.empty() && tag->items.front().find("Name") && !tag->items.front().find("id");
        if (palette) {
            for (Tag& state : tag->items) {
                if (!lost(state.textAt("Name"), away))
                    continue;
                state = Tag::compound();
                state.set("Name", Tag::text("minecraft:air"));
            }
            return;
        }
        std::erase_if(tag->items, [&](const Tag& item) {
            const Tag* dropped = item.textAt("id") == "minecraft:item" ? item.find("Item") : nullptr;
            const bool stack = item.find("count") || item.find("Count");
            return lost(item.textAt("id"), away) || (dropped && mentions(*dropped, away)) || (stack && mentions(item, away));
        });
        for (Tag& item : tag->items)
            forget(&item, away);
        if (tag->items.empty())
            tag->of = Type::End;
        return;
    }
    std::erase_if(tag->fields, [&](const auto& field) { return field.second.type == Type::Compound && lost(field.second.textAt("id"), away); });
    for (auto& [name, field] : tag->fields)
        forget(&field, away);
}

Tag number(int value) { return Tag::integer(value); }

Tag stack(int slot, const QByteArray& id)
{
    Tag out = Tag::compound();
    out.set("Slot", Tag::byte(static_cast<qint8>(slot)));
    out.set("id", Tag::text(id));
    out.set("count", number(3));
    return out;
}

Tag chunk(int version = 3955)
{
    Tag palette = Tag::list(Type::Compound);
    for (const char* name : { "minecraft:air", "minecraft:stone", "create:shaft", "create:depot", "minecraft:chest" }) {
        Tag state = Tag::compound();
        state.set("Name", Tag::text(name));
        if (QByteArray(name) == "create:shaft") {
            Tag how = Tag::compound();
            how.set("axis", Tag::text("x"));
            state.set("Properties", how);
        }
        palette.items.push_back(state);
    }
    // All stone, but for these.
    QByteArray longs;
    for (int l = 0; l < 256; l++) {
        quint64 value = 0;
        for (int i = 0; i < 16; i++) {
            const int cell = l * 16 + i;
            value |= static_cast<quint64>(cell == 5 || cell == 6 || cell == 4095 ? 2 : cell == 7 ? 3 : cell == 8 ? 4 : 1) << (4 * i);
        }
        for (int b = 7; b >= 0; b--)
            longs.append(static_cast<char>(value >> (8 * b)));
    }
    Tag data;
    data.type = Type::LongArray;
    data.raw = longs;
    Tag states = Tag::compound();
    states.set("palette", palette);
    states.set("data", data);
    Tag section = Tag::compound();
    section.set("Y", Tag::byte(-4));
    section.set("block_states", states);
    Tag sections = Tag::list(Type::Compound);
    sections.items.push_back(section);

    const auto tile = [](const QByteArray& id, int x) {
        Tag out = Tag::compound();
        out.set("id", Tag::text(id));
        out.set("x", number(x));
        out.set("y", number(-64));
        out.set("z", number(0));
        return out;
    };
    Tag depot = tile("create:depot", 7);
    depot.set("HeldItem", stack(0, "create:cogwheel"));
    Tag chest = tile("minecraft:chest", 8);
    Tag items = Tag::list(Type::Compound);
    items.items = { stack(0, "minecraft:dirt"), stack(4, "create:wrench") };
    chest.set("Items", items);
    Tag tiles = Tag::list(Type::Compound);
    tiles.items = { depot, chest };

    Tag out = Tag::compound();
    out.set("DataVersion", number(version));
    out.set("sections", sections);
    out.set("block_entities", tiles);
    out.set("isLightOn", Tag::byte(1));
    return out;
}

// The name of the block in each place, and everything with an id, so that it does not matter in which order things are.
QStringList facts(const Tag& chunk)
{
    QStringList out;
    const Tag* body = &chunk;
    for (const Tag& section : body->find("sections")->items) {
        const Tag* states = section.find("block_states");
        const Tag* palette = states ? states->find("palette") : nullptr;
        const Tag* data = states ? states->find("data") : nullptr;
        if (!palette)
            continue;
        const int bits = std::max(4, static_cast<int>(std::bit_width(palette->items.size() - 1)));
        const int each = 64 / bits;
        std::vector<size_t> said;
        for (const Tag& state : palette->items)
            said.push_back(state.textAt("Name").endsWith("air") ? 0 : qHash(writeTree(state), 1));
        std::vector<size_t> all;
        for (int i = 0; i < 4096; i++) {
            const auto value = data ? (qFromBigEndian<quint64>(data->raw.constData() + i / each * 8) >> (i % each * bits)) & ((quint64(1) << bits) - 1) : 0;
            all.push_back(said.at(value));
        }
        const QByteArrayView bytes(reinterpret_cast<const char*>(all.data()), static_cast<qsizetype>(all.size() * sizeof(size_t)));
        out.append(QStringLiteral("%1 %2").arg(section.numberAt("Y")).arg(QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Md5).toHex())));
    }
    const Tag* tiles = body->find("block_entities");
    for (const Tag& tile : tiles ? tiles->items : std::vector<Tag>()) {
        const Tag* items = tile.find("Items");
        out.append(QString::fromLatin1(tile.textAt("id")) + QString::number(tile.numberAt("x")) + QLatin1Char(' ') + QString::number(tile.numberAt("y")) + QLatin1Char(' ') + QString::number(tile.numberAt("z")));
        for (const Tag& item : items && items->type == Type::List ? items->items : std::vector<Tag>())
            out.append(out.last() + QLatin1Char('>') + QString::fromLatin1(writeTree(item).toHex()));
    }
    out.sort();
    return out;
}

QByteArray zipped(const QList<std::pair<QByteArray, QByteArray>>& files)
{
    QByteArray out;
    QByteArray index;
    const auto n = [](QByteArray* to, quint32 v, int size) { for (int i = 0; i < size; i++) to->append(static_cast<char>(v >> (8 * i))); };
    for (const auto& [name, data] : files) {
        const auto at = static_cast<quint32>(out.size());
        const auto size = static_cast<quint32>(data.size());
        n(&out, 0x04034b50, 4), n(&out, 20, 2), n(&out, 0, 8), n(&out, 0, 4), n(&out, size, 4), n(&out, size, 4);
        n(&out, static_cast<quint32>(name.size()), 2), n(&out, 0, 2);
        out += name + data;
        n(&index, 0x02014b50, 4), n(&index, 20, 4), n(&index, 0, 8), n(&index, 0, 4), n(&index, size, 4), n(&index, size, 4);
        n(&index, static_cast<quint32>(name.size()), 2), n(&index, 0, 12), n(&index, at, 4);
        index += name;
    }
    const auto start = static_cast<quint32>(out.size());
    out += index;
    n(&out, 0x06054b50, 4), n(&out, 0, 4), n(&out, static_cast<quint32>(files.size()), 2), n(&out, static_cast<quint32>(files.size()), 2);
    n(&out, static_cast<quint32>(index.size()), 4), n(&out, start, 4), n(&out, 0, 2);
    return out;
}

Tag treeIn(const QString& region, int index)
{
    QFile file(region);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray bytes = file.readAll();
    return *readTree(unpackChunk(storedChunk(bytes, RegionHead::from(bytes, bytes.size())->table[static_cast<size_t>(index)])).bytes);
}

}  // namespace

class ModKeepTest : public QObject {
    Q_OBJECT

   private slots:
    void tree()
    {
        const QByteArray bytes = writeTree(chunk(), "name");
        QByteArray name;
        const auto back = readTree(bytes, &name);
        QVERIFY(back);
        QCOMPARE(writeTree(*back, name), bytes);
        for (qsizetype cut = 0; cut < bytes.size(); cut += 7)
            QVERIFY(!readTree(QByteArrayView(bytes).first(cut)));
    }

    void thereAndBack()
    {
        const Spaces away{ "create" };
        const Tag before = chunk();
        Count count;
        Tag kept = keepChunk(before, away, &count);
        QCOMPARE(count.blocks, 4);
        QCOMPARE(count.things, 1);

        // Nobody was there meanwhile: nothing to do, and nothing twice.
        Tag same = before;
        Tag keptSame = kept;
        Count none;
        QVERIFY(!giveChunk(&same, &keptSame, {}, &none));
        QVERIFY(isEmpty(keptSame));
        QVERIFY(same == before);

        Tag played = before;
        forget(&played, away);
        QVERIFY(facts(played) != facts(before));
        // Still away: all of it stays kept.
        Tag waiting = kept;
        Tag untouched = played;
        QVERIFY(!giveChunk(&untouched, &waiting, away, &none));
        QVERIFY(!isEmpty(waiting));
        QVERIFY(giveChunk(&played, &kept, {}, &none));
        QCOMPARE(facts(played), facts(before));
        QVERIFY(isEmpty(kept));
        QCOMPARE(none.blocks, 4);
    }

    void builtOver()
    {
        const Spaces away{ "create" };
        const Tag before = chunk();
        Count count;
        Tag kept = keepChunk(before, away, &count);
        Tag played = before;
        forget(&played, away);
        // Somebody put stone where the depot was, and something else into the chest.
        for (Tag& state : played.find("sections")->items[0].find("block_states")->find("palette")->items) {
            if (&state == &played.find("sections")->items[0].find("block_states")->find("palette")->items[3])
                state.set("Name", Tag::text("minecraft:bricks"));
        }
        played.find("block_entities")->items[0].find("Items")->items.push_back(stack(4, "minecraft:gold_ingot"));
        Count given;
        QVERIFY(giveChunk(&played, &kept, {}, &given));
        QCOMPARE(given.blocks, 3);
        const QStringList now = facts(played);
        QVERIFY(now.filter("create:depot").isEmpty());
        // The wrench has no place yet, so it waits.
        QVERIFY(!isEmpty(kept));
    }

    void newerGame()
    {
        Count count;
        Tag kept = keepChunk(chunk(), { "create" }, &count);
        Tag newer = chunk(4189);
        forget(&newer, { "create" });
        QVERIFY(!giveChunk(&newer, &kept, {}, &count));
        QVERIFY(!isEmpty(kept));
    }

    void wholeWorld()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("game/saves/New World");
        QVERIFY(QDir().mkpath(world + "/region"));
        const QString region = world + "/region/r.0.-1.mca";
        const Tag before = chunk();
        Tag plain = chunk();
        forget(&plain, { "create" });
        QVERIFY(putChunks(region, { { 3, writeTree(before) }, { 900, writeTree(plain) } }));
        Tag player = Tag::compound();
        Tag pockets = Tag::list(Type::Compound);
        pockets.items = { stack(1, "create:wrench"), stack(2, "minecraft:dirt") };
        player.set("Inventory", pockets);
        QDir().mkpath(world + "/playerdata");
        const QString playerFile = world + "/playerdata/a.dat";
        const auto save = [](const QString& path, const Tag& tag) {
            QByteArray packed;
            GZip::zip(writeTree(tag), packed);
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(packed) == packed.size();
        };
        QFile lock(world + "/session.lock");
        QVERIFY(lock.open(QIODevice::WriteOnly));
        QVERIFY(save(playerFile, player) && save(world + "/level.dat", Tag::compound()));

        QCOMPARE(keep(world, { { "create", "Create" } }).count.blocks, 4);
        QVERIFY(hasKept(world));
        QVERIFY(treeIn(region, 3) == before);

        Tag played = before;
        forget(&played, { "create" });
        QVERIFY(putChunks(region, { { 3, writeTree(played) } }));
        Tag emptied = player;
        forget(&emptied, { "create" });
        // The slot is taken, so it goes into another one.
        emptied.find("Inventory")->items.push_back(stack(1, "minecraft:stick"));
        QVERIFY(save(playerFile, emptied));

        // Another mod is back, this one is not.
        QVERIFY(!give(world, { "other" }).count.any());
        const Outcome back = give(world, { "create" });
        QCOMPARE(back.count.blocks, 4);
        QCOMPARE(back.count.things, 2);
        QCOMPARE(back.names, QStringList{ "Create" });
        QCOMPARE(facts(treeIn(region, 3)), facts(before));
        QVERIFY(treeIn(region, 900) == plain);
        QVERIFY(!hasKept(world));
        QFile file(playerFile);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const Tag now = *readTree(*unpackDat(file.readAll()));
        QCOMPARE(now.find("Inventory")->items.size(), 3U);
        QCOMPARE(now.find("Inventory")->items[2].numberAt("Slot"), 9);
    }

    void modGoesAndComesBack()
    {
        QTemporaryDir dir;
        const QString game = dir.filePath("game");
        const QString world = game + "/saves/World";
        QVERIFY(QDir().mkpath(world + "/region") && QDir().mkpath(game + "/mods"));
        const QString region = world + "/region/r.0.0.mca";
        const Tag before = chunk();
        QVERIFY(putChunks(region, { { 0, writeTree(before) } }));
        const auto save = [](const QString& path, const QByteArray& bytes) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
        };
        QVERIFY(save(world + "/level.dat", writeTree(Tag::compound())));
        const QByteArray create = zipped({ { "assets/create/blockstates/shaft.json", "{}" }, { "assets/create/blockstates/depot.json", "{}" } });
        const QByteArray other = zipped({ { "assets/other/blockstates/a.json", "{}" } });
        const QString jar = game + "/mods/create-6.jar";
        QVERIFY(save(jar, create) && save(game + "/mods/other.jar", other));
        const auto start = [&](const QString& mark) { return lookAfter(dir.path(), game, game + "/mods", mark); };

        // The first start only notes what there is. A newer version is the same mod.
        QVERIFY(start("1").headline.isEmpty());
        QVERIFY(QFile::rename(jar, game + "/mods/create-7.jar"));
        QVERIFY(start("2").headline.isEmpty());
        QVERIFY(!hasKept(world));

        QVERIFY(QFile::rename(game + "/mods/create-7.jar", jar + ".disabled"));
        const Looked gone = start("3");
        QCOMPARE(gone.reports.size(), 1);
        QVERIFY(!gone.reports.first().warning && !gone.headline.isEmpty());
        QVERIFY(hasKept(world));
        Tag played = before;
        forget(&played, { "create" });
        QVERIFY(putChunks(region, { { 0, writeTree(played) } }));
        QVERIFY(start("3").reports.isEmpty());

        // Something else changes first.
        QVERIFY(QFile::remove(game + "/mods/other.jar"));
        QVERIFY(start("4").headline.isEmpty());
        QVERIFY(hasKept(world));
        QVERIFY(QFile::rename(jar + ".disabled", jar));
        QCOMPARE(start("5").reports.size(), 1);
        QCOMPARE(facts(treeIn(region, 0)), facts(before));
        QVERIFY(!hasKept(world));
    }

    // A whole world with mods in it: PORTAL_KEEP=<a COPY of a world, it is written to> and PORTAL_KEEP_SPACES=create,ae2
    void copiedWorld()
    {
        const QString world = qEnvironmentVariable("PORTAL_KEEP");
        if (world.isEmpty())
            QSKIP("no world given");
        QHash<QByteArray, QString> away;
        for (const QString& space : qEnvironmentVariable("PORTAL_KEEP_SPACES").split(','))
            away.insert(space.toUtf8(), space);
        const Spaces spaces(away.keyBegin(), away.keyEnd());
        QElapsedTimer clock;
        clock.start();
        const Outcome kept = keep(world, away);
        qInfo("kept %d blocks, %d things, %d creatures, %d unread, in %lld ms", kept.count.blocks, kept.count.things, kept.count.creatures, kept.unread, clock.restart());
        QVERIFY(!kept.failed && !kept.busy);
        QHash<QString, QHash<int, QStringList>> was;
        int chunks = 0;
        for (QDirIterator files(world, { "r.*.mca" }, QDir::Files, QDirIterator::Subdirectories); files.hasNext();) {
            const QString path = files.next();
            if (QFileInfo(path).dir().dirName() != "region")
                continue;
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray bytes = file.readAll();
            file.close();
            const auto head = RegionHead::from(bytes, bytes.size());
            QHash<int, QByteArray> changed;
            for (int i = 0; head && i < CHUNKS; i++) {
                if (!head->table[static_cast<size_t>(i)].there())
                    continue;
                const Unpacked one = unpackChunk(storedChunk(bytes, head->table[static_cast<size_t>(i)]));
                if (!mentions(one.bytes, spaces))
                    continue;
                Tag tree = *readTree(one.bytes);
                if (writeTree(tree) != one.bytes)
                    QFAIL("a chunk does not come out as it went in");
                was[path][i] = facts(tree);
                forget(&tree, spaces);
                changed.insert(i, writeTree(tree));
                chunks++;
            }
            if (!changed.isEmpty())
                QVERIFY(putChunks(path, changed));
        }
        clock.restart();
        const Outcome back = give(world, spaces);
        qInfo("%d chunks forgotten; put back %d blocks, %d things, %d creatures, %d unread, in %lld ms", chunks, back.count.blocks, back.count.things, back.count.creatures, back.unread, clock.elapsed());
        int different = 0;
        for (auto file = was.cbegin(); file != was.cend(); ++file) {
            QFile region(file.key());
            QVERIFY(region.open(QIODevice::ReadOnly));
            const QByteArray bytes = region.readAll();
            const auto head = RegionHead::from(bytes, bytes.size());
            for (auto one = file->cbegin(); one != file->cend(); ++one) {
                const QStringList now = facts(*readTree(unpackChunk(storedChunk(bytes, head->table[static_cast<size_t>(one.key())])).bytes));
                if (now == *one)
                    continue;
                if (different++ < 3) {
                    const QSet<QString> a(one->cbegin(), one->cend());
                    const QSet<QString> b(now.cbegin(), now.cend());
                    qInfo("%s %d: missing %s / extra %s", qPrintable(file.key()), one.key(), qPrintable(QStringList((a - b).values()).join("; ").left(400)), qPrintable(QStringList((b - a).values()).join("; ").left(400)));
                }
            }
        }
        QCOMPARE(different, 0);
        QCOMPARE(back.count.blocks, kept.count.blocks);
    }
};

QTEST_GUILESS_MAIN(ModKeepTest)
#include "ModKeep_test.moc"
