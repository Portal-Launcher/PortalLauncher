// SPDX-License-Identifier: GPL-3.0-only
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QPointer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <QtEndian>

#include "GZip.h"
#include "portalaccount/KeepLink.h"
#include "worldkeep/HostPlayer.h"
#include "worldkeep/KeepTalk.h"
#include "worldkeep/KeptWorld.h"
#include "worldkeep/WorldSave.h"
#include "worldspace/Nbt.h"
#include "worldspace/PackTighter.h"

using namespace WorldKeep;
using WorldSpace::Nbt;

namespace {

const QString kAnn = QStringLiteral("11111111-2222-3333-4444-555555555555");
const QString kMia = QStringLiteral("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee");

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
        big<quint16>(static_cast<quint16>(qstrlen(value)));
        out.append(value);
    }
    void integer(const char* name, qint32 value)
    {
        tag(Nbt::Int, name);
        big(value);
    }
    void string(const char* name, const char* value)
    {
        tag(Nbt::String, name);
        text(value);
    }
    void uuid(const char* name, const QString& value)
    {
        tag(Nbt::IntArray, name);
        big<qint32>(4);
        out += QUuid::fromString(value).toRfc4122();
    }
    template <typename T>
    void big(T value)
    {
        char bytes[sizeof(T)];
        qToBigEndian(value, bytes);
        out.append(bytes, sizeof(T));
    }
};

// What somebody carries, as far as this test looks at it.
void belongings(Writer& w, const QString& uuid, int emeralds, int version)
{
    w.integer("DataVersion", version);
    w.uuid("UUID", uuid);
    w.integer("Emeralds", emeralds);
}

QByteArray playerFile(const QString& uuid, int emeralds, int version = 3955)
{
    Writer w;
    belongings(w, uuid, emeralds, version);
    w.end();
    return w.out;
}

QByteArray levelWith(const QString& host, int emeralds, int version = 3955)
{
    Writer w;
    w.tag(Nbt::Compound, "Data");
    w.string("LevelName", "Skyhold");
    w.integer("DataVersion", version);
    if (!host.isEmpty()) {
        w.tag(Nbt::Compound, "Player");
        belongings(w, host, emeralds, version);
        w.end();
    }
    w.integer("GameType", 0);
    w.end();
    w.end();
    return w.out;
}

int emeraldsIn(QByteArrayView bytes)
{
    const qsizetype at = bytes.indexOf(QByteArrayView("Emeralds"));
    return at < 0 ? -1 : qFromBigEndian<qint32>(bytes.data() + at + 8);
}

void put(const QString& path, const QByteArray& bytes)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
}

QByteArray get(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void putPacked(const QString& path, const QByteArray& bytes)
{
    QByteArray packed;
    QVERIFY(GZip::zip(bytes, packed));
    put(path, packed);
}

QByteArray getPacked(const QString& path)
{
    return WorldSpace::unpackDat(get(path)).value_or(QByteArray());
}

// A region with some chunks; `letter` is what they are full of.
QByteArray region(int chunks, char letter)
{
    QByteArray head(8192, '\0');
    QByteArray body;
    for (int i = 0; i < chunks; i++) {
        Writer w;
        w.tag(Nbt::ByteArray, "Blocks");
        w.big<qint32>(9000);
        w.out += QByteArray(9000, letter);
        w.end();
        QByteArray stored(5, '\0');
        qToBigEndian<quint32>(static_cast<quint32>(w.out.size() + 1), stored.data());
        stored[4] = 3;
        stored += w.out;
        const auto sectors = static_cast<quint32>((stored.size() + 4095) / 4096);
        stored.resize(sectors * 4096, '\0');
        qToBigEndian<quint32>((static_cast<quint32>(2 + body.size() / 4096) << 8) | sectors, head.data() + i * 4);
        body += stored;
    }
    return head + body;
}

void makeWorld(const QString& world)
{
    putPacked(world + "/level.dat", levelWith(kAnn, 5));
    putPacked(world + "/playerdata/" + kAnn + ".dat", playerFile(kAnn, 5));
    putPacked(world + "/playerdata/" + kMia + ".dat", playerFile(kMia, 7));
    put(world + "/region/r.0.0.mca", region(60, 'a'));
    put(world + "/region/r.1.0.mca", region(3, 'b'));
    put(world + "/data/empty.txt", {});
    put(world + "/session.lock", "x");
}

QMap<QString, QByteArray> contentOf(const QString& folder)
{
    QMap<QString, QByteArray> out;
    QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (!path.endsWith("session.lock"))
            out.insert(QDir(folder).relativeFilePath(path), get(path));
    }
    return out;
}

SaveList about()
{
    SaveList list;
    list.world = QStringLiteral("w1");
    list.number = 1;
    return list;
}

// One PC with an instance.
struct Pc {
    QTemporaryDir dir;
    QString worlds = dir.filePath("minecraft/saves");
    QString home = dir.filePath("shared-worlds/w1");
    QString note = dir.filePath("data/w1.json");
    KeptWorld kept() const { return KeptWorld(note, home, worlds); }
};

// The way a save goes over the wire, without the wire.
std::expected<Kept, QString> send(const Kept& save, const KeptWorld& to)
{
    const auto list = readList(get(save.folder + "/list"));
    if (!list)
        return std::unexpected(list.error());
    const PieceSource source({ save });
    for (const QByteArray& piece : missingPieces(*list, to.all(), to.incoming())) {
        if (!keepPiece(to.incoming(), piece, source.read(piece)))
            return std::unexpected(QStringLiteral("piece"));
    }
    return putTogether(get(save.folder + "/list"), to.all(), to.incoming(), to.saves());
}

KeepTaker::Ask askFor(const Kept& save, const KeptWorld& to)
{
    return { save.list.world, save.list.number, save.mark, to.all(), to.incoming(), to.saves(), {}, false, 1LL << 40 };
}

// The two talk until neither has anything to say, or `most` messages went over. False when one of them hung up.
bool converse(KeepTalk& giver, KeepTalk& taker, int most = 1 << 20)
{
    for (int i = 0; i < most;) {
        const QByteArray asks = taker.next();
        if (!asks.isEmpty() && (asks.size() > kLongestMessage || !giver.hear(asks)))
            return false;
        const QByteArray gives = giver.next();
        if (!gives.isEmpty() && (gives.size() > kLongestMessage || !taker.hear(gives)))
            return false;
        i += (asks.isEmpty() ? 0 : 1) + (gives.isEmpty() ? 0 : 1);
        if (asks.isEmpty() && gives.isEmpty())
            return true;
    }
    return true;
}

KeptWorld::Taken taking(const QByteArray& from, int number, int turn = 1)
{
    return { turn, QByteArray(16, static_cast<char>('0' + turn)), from, number, false };
}

}  // namespace

class WorldKeepTest : public QObject {
    Q_OBJECT

   private slots:
    void aSaveIsTheWorldAndStaysIt()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("World");
        makeWorld(world);
        put(world + "/mods/tool.exe", "x");
        const auto one = makeSave(world, dir.filePath("saves"), about(), std::nullopt, true);
        QVERIFY2(one, qPrintable(one ? QString() : one.error()));
        QVERIFY2(one->damage.isEmpty(), qPrintable(one->damage.join(' ')));
        QCOMPARE(one->stays, QStringList{ "mods/tool.exe" });
        QCOMPARE(verify(one->save), QString());
        auto want = contentOf(world);
        want.remove("mods/tool.exe");
        QCOMPARE(contentOf(one->save.world()), want);

        // An evening in one corner of it.
        put(world + "/region/r.1.0.mca", region(4, 'c'));
        SaveList next = about();
        next.number = 2;
        next.before = one->save.mark;
        const auto two = makeSave(world, dir.filePath("saves"), next, one->save, false);
        QVERIFY(two);
        QCOMPARE(two->fresh, qint64(region(4, 'c').size()));
        QCOMPARE(contentOf(one->save.world()), want);
        QCOMPARE(verify(one->save), QString());
        QCOMPARE(verify(two->save), QString());
        const auto all = savesIn(dir.filePath("saves"));
        QCOMPARE(all.size(), 2);
        QCOMPARE(all.first().mark, two->save.mark);
        // The same evening kept twice is one save.
        const auto again = makeSave(world, dir.filePath("saves"), next, one->save, false);
        QVERIFY(again);
        QCOMPARE(again->save.mark, two->save.mark);
        QCOMPARE(savesIn(dir.filePath("saves")).size(), 2);
    }

    void aHalfWorldIsNamed()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("World");
        makeWorld(world);
        const auto one = makeSave(world, dir.filePath("saves"), about(), std::nullopt, true);
        QVERIFY(one);
        const auto kept = [&](bool thorough) {
            SaveList next = about();
            next.number = 2;
            return makeSave(world, dir.filePath("saves"), next, one->save, thorough);
        };
        // The end of the file never reached the drive.
        put(world + "/region/r.0.0.mca", region(60, 'a').first(8192 + 40 * 4096));
        QVERIFY(!kept(false)->damage.isEmpty());
        // It did, but as nothing.
        QByteArray zeros = region(60, 'a');
        std::fill(zeros.begin() + 8192, zeros.end(), '\0');
        put(world + "/region/r.0.0.mca", zeros);
        QVERIFY(!kept(false)->damage.isEmpty());
        // One chunk is broken inside, which is only seen by unpacking it.
        QByteArray inside = region(60, 'a');
        inside[8192 + 4] = 2;
        put(world + "/region/r.0.0.mca", inside);
        QVERIFY(!kept(true)->damage.isEmpty());
        put(world + "/region/r.0.0.mca", region(60, 'a'));
        QVERIFY(kept(true)->damage.isEmpty());
        QVERIFY(QFile::remove(world + "/region/r.1.0.mca"));
        QVERIFY(!kept(false)->damage.isEmpty());
        put(world + "/region/r.1.0.mca", region(3, 'b'));
        put(world + "/playerdata/" + kMia + ".dat", "nothing");
        QVERIFY(!kept(false)->damage.isEmpty());
        putPacked(world + "/playerdata/" + kMia + ".dat", playerFile(kMia, 7));
        put(world + "/level.dat", QByteArray(400, '\0'));
        QVERIFY(!kept(false)->damage.isEmpty());
        // Whatever it was, the first save is as it was.
        QCOMPARE(verify(one->save), QString());
    }

    void anOpenWorldIsLeftAlone()
    {
        QTemporaryDir dir;
        const QString world = dir.filePath("World");
        makeWorld(world);
        const WorldSpace::WorldHold hold(world);
        QVERIFY(hold.held());
        QVERIFY(!makeSave(world, dir.filePath("saves"), about(), std::nullopt, false));
    }

    void aStrangersListIsNotBelieved_data()
    {
        QTest::addColumn<QString>("path");
        for (const char* path : { "../level.dat", "/etc/passwd", "C:/x.txt", "a/../b", "region\\r.0.0.mca", "CON", "data/aux.dat", "a.exe", "datapacks/run.bat", "LEVEL.DAT", "level.dat/a",
                                  "a.library-ms", "a.searchConnector-ms", "data/b.settingcontent-ms", "a.jnlp", "a.py", "a.AppImage",
                                  "Region/r.0.0.mca/x", "session.lock", "Session.Lock", "a:b", "end.", "" })
            QTest::newRow(path) << QString::fromLatin1(path);
    }
    void aStrangersListIsNotBelieved()
    {
        QFETCH(QString, path);
        const QByteArray piece = QCryptographicHash::hash("x", QCryptographicHash::Sha256);
        SaveList list = about();
        list.files = { { "level.dat", 1, 5, { piece } }, { "region/r.0.0.mca", 1, 5, { piece } } };
        QVERIFY(readList(writeList(list)));
        QCOMPARE(*readList(writeList(list)), list);
        list.files.append({ path, 1, 5, { piece } });
        std::sort(list.files.begin(), list.files.end(), [](const SavedFile& a, const SavedFile& b) { return a.path < b.path; });
        QVERIFY(!readList(writeList(list)));
    }

    void aListHasOneMeaning()
    {
        const QByteArray piece = QCryptographicHash::hash("x", QCryptographicHash::Sha256);
        SaveList list = about();
        list.files = { { "a.dat", 1, 5, { piece } }, { "level.dat", 1, 5, { piece } } };
        const QByteArray good = writeList(list);
        QVERIFY(readList(good));
        QVERIFY(!readList(good + "x"));
        for (qsizetype i = 0; i < good.size(); i++)
            QVERIFY(!readList(QByteArrayView(good).first(i)));
        SaveList other = list;
        std::swap(other.files[0], other.files[1]);
        QVERIFY(!readList(writeList(other)));
        other = list;
        other.files[0].size = 1LL << 60;
        QVERIFY(!readList(writeList(other)));
        other = list;
        other.files[0].size = -1;
        QVERIFY(!readList(writeList(other)));
        other = list;
        other.files.removeLast();
        QVERIFY(!readList(writeList(other)));
    }

    void onlyWhatIsMissingTravels()
    {
        Pc ann;
        Pc mia;
        makeWorld(ann.worlds + "/Skyhold");
        KeptWorld hers = ann.kept();
        const auto one = hers.first(ann.worlds + "/Skyhold", about());
        QVERIFY2(one, qPrintable(one ? QString() : one.error()));
        const auto there = send(one->save, mia.kept());
        QVERIFY2(there, qPrintable(there ? QString() : there.error()));
        QCOMPARE(there->mark, one->save.mark);
        QCOMPARE(contentOf(there->world()), contentOf(one->save.world()));
        QVERIFY(missingPieces(one->save.list, mia.kept().all(), mia.kept().incoming()).isEmpty());

        // Something else than what it is called.
        QVERIFY(!keepPiece(mia.kept().incoming(), QByteArray(32, 'x'), "abc"));
        QVERIFY(!keepPiece(mia.kept().incoming(), "../../x", "abc"));

        // One damaged on the drive is asked for again, not built in.
        Pc tom;
        const QByteArray list = get(one->save.folder + "/list");
        const PieceSource source({ one->save });
        const auto all = missingPieces(one->save.list, {}, tom.kept().incoming());
        for (const QByteArray& piece : all)
            QVERIFY(keepPiece(tom.kept().incoming(), piece, source.read(piece)));
        const QString hex = QString::fromLatin1(all.first().toHex());
        put(tom.kept().incoming() + "/" + hex.first(2) + "/" + hex, "damaged");
        QVERIFY(!putTogether(list, {}, tom.kept().incoming(), tom.kept().saves()));
        QVERIFY(tom.kept().all().isEmpty());
        QCOMPARE(missingPieces(one->save.list, {}, tom.kept().incoming()), QList<QByteArray>{ all.first() });
        QVERIFY(keepPiece(tom.kept().incoming(), all.first(), source.read(all.first())));
        QVERIFY(putTogether(list, {}, tom.kept().incoming(), tom.kept().saves()));
    }

    void anEveningAtMiasAndBack()
    {
        Pc ann;
        Pc mia;
        makeWorld(ann.worlds + "/Skyhold");
        KeptWorld hers = ann.kept();
        const auto one = hers.first(ann.worlds + "/Skyhold", about());
        QVERIFY(one);
        // Until the service has it, it is where it always was.
        QCOMPARE(hers.where(), KeptWorld::Where::Home);
        QVERIFY(QFileInfo::exists(ann.worlds + "/Skyhold"));
        QCOMPARE(hers.begin(ann.worlds + "/Skyhold", one->save.mark).problem, QString());
        QVERIFY(!QFileInfo::exists(ann.worlds + "/Skyhold"));
        // The backups from before still lie under that name.
        QCOMPARE(ann.kept().folders(), QStringList{ "Skyhold" });

        KeptWorld theirs = mia.kept();
        QVERIFY(send(one->save, theirs));
        const auto opened = theirs.open(taking(one->save.mark, 1), kMia, "Skyhold");
        QVERIFY2(opened.ok(), qPrintable(opened.problem));
        QCOMPARE(theirs.where(), KeptWorld::Where::WithGame);
        // Mia has her own things, and Ann's are waiting for Ann.
        QCOMPARE(hostOf(getPacked(theirs.playing() + "/level.dat")), kMia);
        QCOMPARE(emeraldsIn(getPacked(theirs.playing() + "/level.dat")), 7);
        QCOMPARE(emeraldsIn(getPacked(theirs.playing() + "/playerdata/" + kAnn + ".dat")), 5);
        // The save is as it came.
        QCOMPARE(verify(one->save), QString());
        QCOMPARE(verify(*theirs.save(one->save.mark)), QString());

        put(theirs.playing() + "/region/r.1.0.mca", region(5, 'm'));
        const auto two = theirs.close(about(), false);
        QVERIFY2(two, qPrintable(two ? QString() : two.error()));
        QVERIFY(two->damage.isEmpty());
        QCOMPARE(two->save.list.number, 2);
        QCOMPARE(two->save.list.before, one->save.mark);
        // The service can't be reached: she can go on, and it is still one evening.
        put(theirs.playing() + "/region/r.1.0.mca", region(6, 'n'));
        const auto later = theirs.close(about(), false);
        QVERIFY(later);
        QCOMPARE(later->save.list.number, 2);
        QCOMPARE(later->save.list.before, one->save.mark);
        // A new launcher knows all of it.
        KeptWorld fresh = mia.kept();
        QCOMPARE(fresh.waiting(), (QList<QByteArray>{ two->save.mark, later->save.mark }));
        const auto away = fresh.accepted(later->save.mark);
        QCOMPARE(away.problem, QString());
        QVERIFY(!away.playedOn);
        QVERIFY(!fresh.taken());
        QCOMPARE(fresh.where(), KeptWorld::Where::Home);
        QVERIFY(QDir(mia.worlds).isEmpty());
        // The older state of the same evening is in the later one.
        const auto tidied = fresh.tidy({ one->save.mark, later->save.mark });
        QVERIFY(tidied.strangers.isEmpty());
        QCOMPARE(tidied.removed, 1);

        QVERIFY(send(later->save, hers));
        QVERIFY(hers.open(taking(later->save.mark, 2, 2), kAnn, "Skyhold").ok());
        QCOMPARE(emeraldsIn(getPacked(hers.playing() + "/level.dat")), 5);
        QCOMPARE(get(hers.playing() + "/region/r.1.0.mca"), region(6, 'n'));
    }

    void openedAgainBeforeTheAnswer()
    {
        Pc pc;
        makeWorld(pc.worlds + "/Skyhold");
        KeptWorld kept = pc.kept();
        const auto one = kept.first(pc.worlds + "/Skyhold", about());
        QVERIFY(one);
        QVERIFY(kept.begin(pc.worlds + "/Skyhold", one->save.mark).problem.isEmpty());
        QVERIFY(kept.open(taking(one->save.mark, 1), kAnn, "Skyhold").ok());
        const auto two = kept.close(about(), false);
        QVERIFY(two);
        put(kept.playing() + "/region/r.1.0.mca", region(5, 'z'));
        const auto away = kept.accepted(two->save.mark);
        QCOMPARE(away.problem, QString());
        QVERIFY(away.playedOn);
        QCOMPARE(kept.where(), KeptWorld::Where::WithGame);
        QVERIFY(kept.taken()->alone);
        QCOMPARE(kept.taken()->from, two->save.mark);
        QCOMPARE(get(kept.playing() + "/region/r.1.0.mca"), region(5, 'z'));
        QVERIFY(kept.nowTaken(4, "abc"));
        const auto three = kept.close(about(), false);
        QVERIFY(three);
        QCOMPARE(three->save.list.number, two->save.list.number + 1);
        QVERIFY(!kept.accepted(three->save.mark).playedOn);
    }

    void thePowerGoesOnTheWay()
    {
        Pc pc;
        makeWorld(pc.worlds + "/Skyhold");
        KeptWorld kept = pc.kept();
        const auto one = kept.first(pc.worlds + "/Skyhold", about());
        QVERIFY(one);
        QVERIFY(kept.begin(pc.worlds + "/Skyhold", one->save.mark).problem.isEmpty());
        // Something of a save that never got its name.
        put(kept.saves() + "/.new-1/world/level.dat", "half");
        const auto taken = taking(one->save.mark, 1);
        QVERIFY(kept.open(taken, kMia, "Skyhold").ok());
        // As if it had stopped right before the move: the note is ahead of the folder.
        QVERIFY(QDir().rename(kept.playing(), pc.home + "/played"));
        KeptWorld after = pc.kept();
        QCOMPARE(after.where(), KeptWorld::Where::Home);
        QVERIFY(after.open(taken, kMia, "Skyhold").ok());
        QCOMPARE(after.where(), KeptWorld::Where::WithGame);
        // Asked twice it is the same evening, and nothing in it is put back.
        put(after.playing() + "/region/r.1.0.mca", region(5, 'q'));
        QVERIFY(after.open(taken, kMia, "Skyhold").ok());
        QCOMPARE(get(after.playing() + "/region/r.1.0.mca"), region(5, 'q'));
        // Another taking doesn't get it.
        QVERIFY(!after.open(taking(one->save.mark, 1, 2), kMia, "Skyhold").ok());
        QVERIFY(!after.forgetTaking());
        QCOMPARE(pc.kept().all().size(), 1);

        put(pc.note, "{");
        QVERIFY(!pc.kept().readable());
        QCOMPARE(pc.kept().where(), KeptWorld::Where::Unclear);
        QVERIFY(!pc.kept().open(taken, kMia, "Skyhold").ok());
        QCOMPARE(pc.kept().tidy({ one->save.mark }).removed, 0);
    }

    void anotherWorldWithItsNameIsLeftAlone()
    {
        Pc pc;
        const QString world = pc.worlds + "/Skyhold";
        // Without a seed: a Minecraft that keeps it in a file of its own.
        const auto levelOf = [](qint64 seed) {
            Writer w;
            w.tag(Nbt::Compound, "Data");
            w.string("LevelName", "Skyhold");
            w.integer("DataVersion", 3955);
            if (seed != 0) {
                w.tag(Nbt::Long, "RandomSeed");
                w.big<qint64>(seed);
            }
            w.end();
            w.end();
            return w.out;
        };
        makeWorld(world);
        putPacked(world + "/level.dat", levelOf(7));
        KeptWorld kept = pc.kept();
        const auto one = kept.first(world, about());
        QVERIFY(one);
        QCOMPARE(kept.source("Skyhold"), KeptWorld::Source::There);
        // Its copy can't be read for a moment, so nothing is said about it, and it isn't removed.
        const QByteArray list = get(one->save.folder + "/list");
        put(one->save.folder + "/list", "x");
        QCOMPARE(kept.source("Skyhold"), KeptWorld::Source::Unclear);
        QVERIFY(!kept.callOff("Skyhold", "Skyhold").problem.isEmpty());
        put(one->save.folder + "/list", list);
        QVERIFY(kept.save(one->save.mark));
        // Played since, it is still that world.
        put(world + "/region/r.1.0.mca", region(5, 'n'));
        QCOMPARE(kept.source("Skyhold"), KeptWorld::Source::There);
        QVERIFY(QDir(world).removeRecursively());
        QCOMPARE(kept.source("Skyhold"), KeptWorld::Source::Gone);
        QVERIFY(!kept.begin(world, one->save.mark).problem.isEmpty());
        // Only one of the two seeds is known.
        putPacked(world + "/level.dat", levelOf(0));
        QCOMPARE(kept.source("Skyhold"), KeptWorld::Source::Unclear);
        const QByteArray other = levelOf(9);
        putPacked(world + "/level.dat", other);
        QCOMPARE(kept.source("Skyhold"), KeptWorld::Source::Other);
        QVERIFY(!kept.begin(world, one->save.mark).problem.isEmpty());
        // Its copy is the last one there is, so that stays when the sharing is called off.
        const auto off = kept.callOff("Skyhold", "Skyhold");
        QCOMPARE(off.problem, QString());
        QVERIFY(off.kept);
        QCOMPARE(get(pc.worlds + "/Skyhold (2)/region/r.1.0.mca"), region(3, 'b'));
        QCOMPARE(getPacked(world + "/level.dat"), other);
    }

    void begunTwiceItIsPutAwayOnce()
    {
        Pc pc;
        const QString world = pc.worlds + "/Skyhold";
        makeWorld(world);
        KeptWorld kept = pc.kept();
        const auto one = kept.first(world, about());
        QVERIFY(one);
        QCOMPARE(kept.begin(world, one->save.mark).problem, QString());
        // The power went before that was written down, and another world has its name by now.
        makeWorld(world);
        KeptWorld after = pc.kept();
        QCOMPARE(after.source("Skyhold"), KeptWorld::Source::Begun);
        QCOMPARE(after.begin(world, one->save.mark).problem, QString());
        QVERIFY(QFileInfo::exists(world + "/level.dat"));
        QVERIFY(QFileInfo::exists(pc.home + "/played/level.dat"));
        // Called off at that point, the world itself goes back as it was, whatever it was going to be called.
        const QByteArray before = get(pc.home + "/played/level.dat");
        QCOMPARE(after.callOff("Skyhold", "Our hill").problem, QString());
        QCOMPARE(get(pc.worlds + "/Skyhold (2)/level.dat"), before);
        QVERIFY(!QFileInfo::exists(pc.home + "/played"));
    }

    void whatIsGivenUpAtHome()
    {
        Pc pc;
        makeWorld(pc.worlds + "/Skyhold");
        KeptWorld kept = pc.kept();
        const auto one = kept.first(pc.worlds + "/Skyhold", about());
        QVERIFY(one);
        QVERIFY(kept.begin(pc.worlds + "/Skyhold", one->save.mark).problem.isEmpty());
        QVERIFY(kept.open(taking(one->save.mark, 1), kAnn, "Skyhold").ok());
        put(kept.playing() + "/region/r.1.0.mca", region(5, 'v'));
        const auto two = kept.close(about(), false);
        QVERIFY(two);
        // The folder is home, and the power went before the note said so: this evening is somebody's.
        QVERIFY(QDir().rename(kept.playing(), pc.home + "/played"));
        KeptWorld after = pc.kept();
        QCOMPARE(after.where(), KeptWorld::Where::Home);
        // Even with its save gone bad: the folder is the evening.
        QVERIFY(removeFolder(two->save.folder));
        const auto mine = after.giveUp("Mine");
        QCOMPARE(mine.problem, QString());
        QVERIFY(mine.own);
        QCOMPARE(get(pc.worlds + "/Mine/region/r.1.0.mca"), region(5, 'v'));
        QVERIFY(!after.taken());
        QVERIFY(after.waiting().isEmpty());
        // Nobody played in an earlier state on its way to become the newest. The save it was made from stays.
        QVERIFY(after.goBack(taking(one->save.mark, 1, 2), one->save, about()));
        const auto another = after.giveUp("Another");
        QCOMPARE(another.problem, QString());
        QVERIFY(!another.own && !another.unreadable);
        QVERIFY(!QFileInfo::exists(pc.worlds + "/Another"));
        QVERIFY(!after.taken());
        QVERIFY(after.save(one->save.mark));

        // Folder and save both gone: that is said, and nobody is told of a world that isn't there.
        QVERIFY(after.open(taking(one->save.mark, 1, 3), kAnn, "Skyhold").ok());
        put(after.playing() + "/region/r.1.0.mca", region(5, 'u'));
        const auto three = after.close(about(), false);
        QVERIFY(three);
        QVERIFY(removeFolder(after.playing()));
        QVERIFY(removeFolder(three->save.folder));
        QVERIFY(after.lost());
        const auto nothing = after.giveUp("Nothing");
        QCOMPARE(nothing.problem, QString());
        QVERIFY(!nothing.own && nothing.unreadable);
        QVERIFY(!QFileInfo::exists(pc.worlds + "/Nothing"));
    }

    void openedAndNeverPlayedLeavesNothing()
    {
        Pc pc;
        makeWorld(pc.worlds + "/Skyhold");
        KeptWorld kept = pc.kept();
        const auto one = kept.first(pc.worlds + "/Skyhold", about());
        QVERIFY(one);
        QVERIFY(kept.begin(pc.worlds + "/Skyhold", one->save.mark).problem.isEmpty());
        QVERIFY(kept.open(taking(one->save.mark, 1), kAnn, "Skyhold").ok());
        QVERIFY(kept.untouched());
        QCOMPARE(kept.putBack(), QString());
        QVERIFY(!kept.taken());
        QCOMPARE(kept.where(), KeptWorld::Where::Home);
        QVERIFY(QDir(pc.worlds).isEmpty());
        QCOMPARE(kept.all().size(), 1);
        // Once the game wrote into it, it is an evening and does not go like that.
        QVERIFY(kept.open(taking(one->save.mark, 1, 2), kAnn, "Skyhold").ok());
        put(kept.playing() + "/region/r.1.0.mca", region(5, 'w'));
        QVERIFY(!kept.untouched());
        QVERIFY(!kept.putBack().isEmpty());
        QCOMPARE(kept.where(), KeptWorld::Where::WithGame);
        QCOMPARE(get(kept.playing() + "/region/r.1.0.mca"), region(5, 'w'));
    }

    void goingBackLosesNothing()
    {
        Pc pc;
        makeWorld(pc.worlds + "/Skyhold");
        KeptWorld kept = pc.kept();
        const auto one = kept.first(pc.worlds + "/Skyhold", about());
        QVERIFY(one);
        QVERIFY(kept.begin(pc.worlds + "/Skyhold", one->save.mark).problem.isEmpty());
        QVERIFY(kept.open(taking(one->save.mark, 1), kAnn, "Skyhold").ok());
        put(kept.playing() + "/region/r.1.0.mca", region(5, 'e'));
        const auto two = kept.close(about(), false);
        QVERIFY(two);
        QVERIFY(kept.accepted(two->save.mark).problem.isEmpty());

        const auto back = kept.goBack(taking(two->save.mark, 2, 2), one->save, about());
        QVERIFY2(back, qPrintable(back ? QString() : back.error()));
        // It is the next one in the line, not the old one again.
        QCOMPARE(back->save.list.number, 3);
        QCOMPARE(back->save.list.before, two->save.mark);
        QCOMPARE(get(back->save.world() + "/region/r.1.0.mca"), region(3, 'b'));
        QCOMPARE(kept.accepted(back->save.mark).problem, QString());
        // The evening gone back from is still there, whole.
        const auto still = kept.save(two->save.mark);
        QVERIFY(still);
        QCOMPARE(verify(*still), QString());
        QCOMPARE(get(still->world() + "/region/r.1.0.mca"), region(5, 'e'));
    }

    void nothingUnknownIsRemoved()
    {
        Pc pc;
        makeWorld(pc.worlds + "/Skyhold");
        KeptWorld kept = pc.kept();
        const auto one = kept.first(pc.worlds + "/Skyhold", about());
        QVERIFY(one);
        QVERIFY(kept.begin(pc.worlds + "/Skyhold", one->save.mark).problem.isEmpty());
        QList<QByteArray> line{ one->save.mark };
        for (int i = 1; i <= 5; i++) {
            QVERIFY(kept.open(taking(line.last(), i, i), kAnn, "Skyhold").ok());
            put(kept.playing() + "/region/r.1.0.mca", region(1 + i, static_cast<char>('c' + i)));
            const auto made = kept.close(about(), false);
            QVERIFY(made);
            QVERIFY(kept.accepted(made->save.mark).problem.isEmpty());
            line.append(made->save.mark);
        }
        QCOMPARE(kept.all().size(), 6);
        // The service can't be asked: nothing goes.
        QCOMPARE(kept.tidy({}).removed, 0);
        // It doesn't know the last two: they are somebody's evenings.
        const auto part = kept.tidy(QSet<QByteArray>(line.begin(), line.begin() + 4));
        QCOMPARE(part.strangers.size(), 2);
        QCOMPARE(part.removed, 1);
        QVERIFY(kept.save(line.last()));
        const auto whole = kept.tidy(QSet<QByteArray>(line.begin(), line.end()));
        QVERIFY(whole.strangers.isEmpty());
        QCOMPARE(kept.all().size(), 3);
        QCOMPARE(verify(*kept.save(line.last())), QString());

        const auto own = kept.asOwnWorld(*kept.save(line.last()), "Tom's evening");
        QVERIFY(own);
        QCOMPARE(WorldSpace::readLevel(*own).name, QStringLiteral("Tom's evening"));
        QVERIFY(get(*own + "/region/r.1.0.mca") == region(6, 'h'));
        // It is written into by the game from now on, and the save must not hear of it.
        put(*own + "/region/r.1.0.mca", "changed");
        QCOMPARE(verify(*kept.save(line.last())), QString());

        // It can be told apart from every other world, and it is seen when something of it is missing.
        const Kept last = *kept.save(line.last());
        const QString world = last.list.world;
        const auto mine = kept.asOwnWorld(last, "Skyhold again", {}, "once");
        QVERIFY(mine);
        const auto note = readOwnNote(*mine);
        QVERIFY(note);
        QCOMPARE(note->asked, QStringLiteral("once"));
        QCOMPARE(note->number, last.list.number);
        QVERIFY(note->files.contains("region/r.1.0.mca"));
        QVERIFY(isWholeOwn(*mine, world, last.mark));
        QVERIFY(!isWholeOwn(*mine, world, QByteArray(32, 'x')));
        QVERIFY(!isWholeOwn(*mine, "another", last.mark));
        const QString fresh = QFileInfo(*mine).path() + "/Fresh";
        put(fresh + "/level.dat", get(*mine + "/level.dat"));
        QVERIFY(!isWholeOwn(fresh, world, last.mark));
        // It stays here when that world is shared itself one day.
        SaveList about;
        about.world = world;
        about.number = 1;
        QTemporaryDir other;
        const auto made = makeSave(*mine, other.path() + "/saves", about, std::nullopt, false);
        QVERIFY(made);
        QVERIFY(std::none_of(made->save.list.files.cbegin(), made->save.list.files.cend(), [](const SavedFile& one) { return one.path.contains("portal-world"); }));
        QVERIFY(QFile::remove(*mine + "/region/r.1.0.mca"));
        QVERIFY(!isWholeOwn(*mine, world, last.mark));
    }

    void theOldHostKeepsTheirThings()
    {
        // Ann hosted last. What is in level.dat is newer than her file.
        const auto parts = hostParts(levelWith(kAnn, 5), kMia, playerFile(kMia, 7));
        QVERIFY(parts);
        QCOMPARE(hostOf(parts->level), kMia);
        QCOMPARE(emeraldsIn(parts->level), 7);
        QCOMPARE(parts->lastUuid, kAnn);
        QCOMPARE(*parts->last, playerFile(kAnn, 5));
        QVERIFY(parts->level.contains("GameType"));
        // Portal's own way of writing an account, which has no dashes.
        const auto plain = hostParts(levelWith(kAnn, 5), QString(kMia).remove('-'), playerFile(kMia, 7));
        QVERIFY(plain);
        QCOMPARE(plain->level, parts->level);
        for (const QString& nobody : { QString(), QString("Mia"), QString(kMia).chopped(1), QString(kMia).replace(3, 1, "x"), QString(32, '0') })
            QCOMPARE(hostParts(levelWith(kAnn, 5), nobody, std::nullopt).error(), HostTrouble::Unreadable);
        // And back again gives what it was.
        const auto back = hostParts(parts->level, kAnn, parts->last);
        QVERIFY(back);
        QCOMPARE(back->level, levelWith(kAnn, 5));
        // The same host: nothing to do.
        QCOMPARE(hostParts(levelWith(kAnn, 5), kAnn, playerFile(kAnn, 1))->level, levelWith(kAnn, 5));
        // Somebody who was never there starts with nothing, and not with Ann's things.
        const auto fresh = hostParts(levelWith(kAnn, 5), kMia, std::nullopt);
        QVERIFY(fresh);
        QCOMPARE(emeraldsIn(fresh->level), -1);
        QCOMPARE(fresh->level, levelWith({}, 0));
        QVERIFY(fresh->last);
    }

    void whatCannotBeReadStops()
    {
        QCOMPARE(hostParts(levelWith(kAnn, 5), kMia, playerFile(kMia, 7, 3465)).error(), HostTrouble::OtherVersion);
        QCOMPARE(hostParts(levelWith(kAnn, 5), kMia, QByteArray("nothing")).error(), HostTrouble::Unreadable);
        const QByteArray level = levelWith(kAnn, 5);
        for (qsizetype i = 0; i < level.size(); i += 3)
            QCOMPARE(hostParts(QByteArrayView(level).first(i), kMia, std::nullopt).error(), HostTrouble::Unreadable);
        // Nobody's things in it: they could be anybody's.
        QCOMPARE(hostParts(levelWith(QUuid().toString(), 5), kMia, std::nullopt).error(), HostTrouble::Unreadable);
    }

    void sinceTheFileIsOnlyNamed()
    {
        Writer w;
        w.tag(Nbt::Compound, "Data");
        w.uuid("singleplayer_uuid", kAnn);
        w.integer("GameType", 0);
        w.end();
        w.end();
        const auto parts = hostParts(w.out, kMia, std::nullopt);
        QVERIFY(parts);
        QCOMPARE(hostOf(parts->level), kMia);
        QVERIFY(!parts->last);
        QCOMPARE(parts->level.size(), w.out.size());
        // Nobody has opened it by themselves yet, a world from a server.
        const auto named = hostParts(levelWith({}, 0), kMia, std::nullopt, true);
        QVERIFY(named);
        QCOMPARE(hostOf(named->level), kMia);
        QCOMPARE(hostParts(levelWith({}, 0), kMia, std::nullopt, false)->level, levelWith({}, 0));
    }

    void aNameOfItsOwn()
    {
        const QByteArray named = withName(levelWith(kAnn, 5), QStringLiteral("Mia's evening"));
        QVERIFY(named.contains("Mia's evening"));
        QVERIFY(!named.contains("Skyhold"));
        QCOMPARE(withName(named, QStringLiteral("Skyhold")), levelWith(kAnn, 5));
        QVERIFY(withName("nothing", QStringLiteral("x")).isEmpty());
    }

    void aSaveTravelsAndGoesOnWhereItStopped()
    {
        Pc ann;
        Pc mia;
        makeWorld(ann.worlds + "/Skyhold");
        // More than one part for a piece, and more than one piece for a file.
        QByteArray large;
        for (int i = 0; large.size() < 5 * kPiece + 1000; i++)
            large += QCryptographicHash::hash(QByteArray::number(i), QCryptographicHash::Sha256);
        put(ann.worlds + "/Skyhold/data/large.nbt", large);
        KeptWorld hers = ann.kept();
        const auto one = hers.first(ann.worlds + "/Skyhold", about());
        QVERIFY2(one, qPrintable(one ? QString() : one.error()));

        // The line breaks in the middle.
        qint64 before = 0;
        {
            KeepGiver giver({ one->save });
            KeepTaker taker(askFor(one->save, mia.kept()));
            QVERIFY(converse(giver, taker, 14));
            QCOMPARE(taker.state(), KeepTaker::State::Taking);
            QVERIFY(taker.done() > 0);
            QVERIFY(taker.done() < taker.total());
            before = taker.done();
        }
        KeepGiver giver({ one->save });
        KeepTaker taker(askFor(one->save, mia.kept()));
        QVERIFY(converse(giver, taker));
        QCOMPARE(taker.state(), KeepTaker::State::Whole);
        QVERIFY(taker.over());
        QVERIFY(giver.over());
        QVERIFY(giver.done() > 0);
        QCOMPARE(giver.done(), taker.done());
        QCOMPARE(giver.total(), taker.total());
        QVERIFY(taker.total() + before <= one->save.list.bytes());
        const auto there = putTogether(taker.list(), {}, mia.kept().incoming(), mia.kept().saves());
        QVERIFY2(there, qPrintable(there ? QString() : there.error()));
        QCOMPARE(there->mark, one->save.mark);
        QCOMPARE(contentOf(there->world()), contentOf(one->save.world()));

        // The next evening changed one corner, and only that travels, also while somebody plays.
        put(ann.worlds + "/Skyhold/region/r.1.0.mca", region(4, 'c'));
        SaveList next = about();
        next.number = 2;
        next.before = one->save.mark;
        const auto two = makeSave(ann.worlds + "/Skyhold", hers.saves(), next, one->save, false);
        QVERIFY(two);
        KeepGiver again(hers.all());
        KeepTaker more(askFor(two->save, mia.kept()));
        more.gently(true);
        QVERIFY(converse(again, more));
        QCOMPARE(more.state(), KeepTaker::State::Whole);
        QCOMPARE(more.done(), qint64(region(4, 'c').size()));
        QVERIFY(putTogether(more.list(), mia.kept().all(), mia.kept().incoming(), mia.kept().saves()));
    }

    void aSaveThatIsNotThereOrDoesNotFit()
    {
        Pc ann;
        Pc mia;
        makeWorld(ann.worlds + "/Skyhold");
        const auto one = ann.kept().first(ann.worlds + "/Skyhold", about());
        QVERIFY(one);
        {
            KeepGiver giver({});
            KeepTaker taker(askFor(one->save, mia.kept()));
            QVERIFY(converse(giver, taker));
            QCOMPARE(taker.state(), KeepTaker::State::NotThere);
            QVERIFY(taker.over() && giver.over());
        }
        {
            KeepGiver giver({ one->save });
            KeepTaker::Ask ask = askFor(one->save, mia.kept());
            ask.room = 1000;
            KeepTaker taker(ask);
            QVERIFY(converse(giver, taker));
            QCOMPARE(taker.state(), KeepTaker::State::NoRoom);
            QVERIFY(taker.roomMissing() > 0);
            QVERIFY(taker.over() && giver.over());
            QCOMPARE(taker.done(), 0);
        }
        // It went away while it was being sent.
        KeepGiver giver({ one->save });
        KeepTaker taker(askFor(one->save, mia.kept()));
        QVERIFY(taker.hear({}) == false);
        QVERIFY(giver.hear(taker.next()));
        QVERIFY(QDir(one->save.folder).removeRecursively());
        QVERIFY(converse(giver, taker));
        QCOMPARE(taker.state(), KeepTaker::State::NotThere);
        QVERIFY(giver.over());
        QVERIFY(mia.kept().all().isEmpty());
    }

    void aStrangerGetsAndGivesNothingElse()
    {
        Pc ann;
        Pc mia;
        makeWorld(ann.worlds + "/Skyhold");
        const auto one = ann.kept().first(ann.worlds + "/Skyhold", about());
        QVERIFY(one);
        // Asking before saying which save, for something else than what is in it, in no shape, twice, and without end.
        const QByteArray list = QByteArray(1, 'L') + one->save.mark;
        // The first in the list is empty, and an empty file has no pieces.
        const auto full = std::find_if(one->save.list.files.cbegin(), one->save.list.files.cend(), [](const auto& file) { return !file.pieces.isEmpty(); });
        QVERIFY(full != one->save.list.files.cend());
        const QByteArray piece = full->pieces.first();
        QVERIFY(!KeepGiver({ one->save }).hear(QByteArray("P") + piece));
        for (const QByteArray& bad : { QByteArray("P") + QByteArray(32, 'x'), QByteArray("P") + piece.first(31), QByteArray("P"), list, QByteArray("?"), QByteArray(),
                                       QByteArray(kLongestMessage + 1, 'P'), QByteArray("Ex"), QByteArray("T1") }) {
            KeepGiver giver({ one->save });
            QVERIFY(giver.hear(list));
            QVERIFY2(!giver.hear(bad), bad.first(std::min<qsizetype>(bad.size(), 8)).toHex().constData());
        }
        KeepGiver patient({ one->save });
        QVERIFY(patient.hear(list));
        int asked = 0;
        while (asked < 10'000 && patient.hear(QByteArray("P") + piece))
            asked++;
        QVERIFY(asked < 1000);

        // Another list than the mark says, a piece nobody asked for, one that is not what it is called.
        const auto fresh = [&] {
            auto taker = std::make_unique<KeepTaker>(askFor(one->save, mia.kept()));
            taker->next();
            return taker;
        };
        const auto number = [](quint32 value) {
            QByteArray out(4, '\0');
            qToBigEndian(value, out.data());
            return out;
        };
        QByteArray bytes = writeList(one->save.list);
        const QByteArray good = QByteArray("l") + number(static_cast<quint32>(bytes.size())) + bytes;
        QVERIFY(good.size() < kLongestMessage);
        QVERIFY(!fresh()->hear(QByteArray("p") + piece + number(1) + "x"));
        QVERIFY(!fresh()->hear(QByteArray("l") + number(0xFFFFFFFF) + "x"));
        QVERIFY(!fresh()->hear(QByteArray("l") + number(3) + "abcd"));
        QByteArray other = good;
        other[other.size() - 1] = static_cast<char>(other.back() ^ 1);
        QVERIFY(!fresh()->hear(other));
        auto taker = fresh();
        QVERIFY(taker->hear(good));
        QVERIFY(!taker->hear(QByteArray("p") + piece + number(1) + "x"));  // not asked for yet
        taker = fresh();
        QVERIFY(taker->hear(good));
        while (!taker->next().isEmpty()) {
        }
        const auto size = static_cast<quint32>(std::min(kPiece, full->size));
        QVERIFY(!taker->hear(QByteArray("p") + piece + number(size + 1) + "x"));
        QVERIFY(size < kLongestMessage - 100);
        QVERIFY(!taker->hear(QByteArray("p") + piece + number(size) + QByteArray(size, 'x')));
        QCOMPARE(taker->done(), 0);
    }

    void twoLaunchersHandAWorldOver()
    {
        using PortalAccount::KeepLink;
        if (!PortalAccount::PeerLink::supported())
            QSKIP("built without the connection library");
        Pc ann;
        Pc mia;
        makeWorld(ann.worlds + "/Skyhold");
        QByteArray large;
        for (int i = 0; large.size() < 12 * kPiece; i++)
            large += QCryptographicHash::hash(QByteArray::number(i), QCryptographicHash::Sha256);
        put(ann.worlds + "/Skyhold/data/large.nbt", large);
        const auto one = ann.kept().first(ann.worlds + "/Skyhold", about());
        QVERIFY(one);
        const QPointer<KeepLink> gives = KeepLink::make(KeepLink::Side::Called, {}, std::make_unique<KeepGiver>(QList<Kept>{ one->save }));
        const QPointer<KeepLink> takes = KeepLink::make(KeepLink::Side::Caller, {}, std::make_unique<KeepTaker>(askFor(one->save, mia.kept())));
        connect(gives, &KeepLink::say, takes, &KeepLink::hear);
        connect(takes, &KeepLink::say, gives, &KeepLink::hear);
        QSignalSpy gave(gives, &KeepLink::ended);
        QSignalSpy took(takes, &KeepLink::ended);
        QSignalSpy moved(takes, &KeepLink::moved);
        QMetaObject::invokeMethod(gives, &KeepLink::start, Qt::QueuedConnection);
        QMetaObject::invokeMethod(takes, &KeepLink::start, Qt::QueuedConnection);
        QTRY_COMPARE_WITH_TIMEOUT(took.size(), 1, 60000);
        QTRY_COMPARE_WITH_TIMEOUT(gave.size(), 1, 60000);
        QCOMPARE(took.first().first().toString(), QString());
        QCOMPARE(gave.first().first().toString(), QString());
        const auto* taker = static_cast<KeepTaker*>(takes->talk());
        QCOMPARE(taker->state(), KeepTaker::State::Whole);
        QCOMPARE(moved.last().first().toLongLong(), taker->total());
        const auto there = putTogether(taker->list(), {}, mia.kept().incoming(), mia.kept().saves());
        QVERIFY2(there, qPrintable(there ? QString() : there.error()));
        QCOMPARE(contentOf(there->world()), contentOf(one->save.world()));
        gives->deleteLater();
        takes->deleteLater();
        QTRY_VERIFY(!gives && !takes);
    }
};

QTEST_GUILESS_MAIN(WorldKeepTest)

#include "WorldKeep_test.moc"
