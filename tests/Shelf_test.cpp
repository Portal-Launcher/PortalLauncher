// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Evenings of shared worlds in somebody's Google Drive: what lies there is noise to everybody without the key, a cut
 *  costs one part, nothing half finished is ever offered, and nothing is deleted that somebody still needs.
 */
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <memory>
#include <optional>

#include "FakeGoogle.h"
#include "portalaccount/Shelf.h"
#include "worldkeep/Vault.h"
#include "worldkeep/WorldSave.h"
#include "worldspace/Nbt.h"

#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#endif

using namespace PortalAccount;
using namespace WorldKeep;

namespace {

constexpr int kWait = 30'000;
constexpr qint64 kDay = 24LL * 60 * 60 * 1000;
const QString kWorld = QStringLiteral("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");

qint64 nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}
QByteArray noise(int seed, qsizetype size)
{
    QRandomGenerator random(static_cast<quint32>(seed));
    QByteArray out(size, Qt::Uninitialized);
    for (char& one : out)
        one = static_cast<char>(random.generate());
    return out;
}
void put(const QString& path, const QByteArray& bytes)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

// One PC: its saves, and the Google account it is connected to, if any.
struct Pc {
    Pc(FakeGoogle* google, const QString& account, const QString& name) : google(google), name(name), kept(account.isEmpty() ? QByteArray() : FakeGoogle::connectedAs(account)) { start(); }
    void start()
    {
        drive = std::make_unique<GoogleDrive>(&network, google->project(), GoogleDrive::Store{ [this] { return kept; }, [this](const QByteArray& bytes) { kept = bytes; } });
        shelf = std::make_unique<Shelf>(drive.get());
        shelf->open(dir.path() + "/notes", name);
    }
    void cut()
    {
        shelf.reset();
        drive.reset();
    }
    // An evening: the world as it is in `files`, on top of the one before.
    Kept evening(const QMap<QString, QByteArray>& files)
    {
        // No world is without it.
        if (!files.contains("level.dat") && !QFileInfo::exists(dir.path() + "/world/level.dat"))
            put(dir.path() + "/world/level.dat", "a level");
        for (auto it = files.cbegin(); it != files.cend(); ++it)
            put(dir.path() + "/world/" + it.key(), it.value());
        SaveList about;
        about.world = kWorld;
        about.number = static_cast<int>(saves().size()) + 1;
        const auto before = saves();
        if (!before.isEmpty())
            about.before = before.first().mark;
        const auto made = makeSave(dir.path() + "/world", dir.path() + "/saves", about, before.isEmpty() ? std::nullopt : std::optional(before.first()), false);
        if (!made)
            qWarning() << made.error();
        return made ? made->save : Kept();
    }
    QList<Kept> saves() const { return savesIn(dir.path() + "/saves"); }
    QStringList placesOf(const Kept& save) const { return { shelf->placeOf(kWorld, save.mark) }; }
    bool puts(const Kept& save, const QStringList& people)
    {
        if (!QTest::qWaitFor([&] { return shelf->ready(); }, kWait))
            return false;
        shelf->put({ kWorld, "Skyhold", save, people });
        if (!QTest::qWaitFor([&] { return shelf->holds(kWorld, save.mark, people); }, kWait))
            return false;
        shelf->told(kWorld, save.mark);
        return true;
    }
    // Empty when it was fetched and is the very same.
    QString gets(const Kept& save, const QStringList& places)
    {
        QSignalSpy got(shelf.get(), &Shelf::got);
        QSignalSpy missed(shelf.get(), &Shelf::missed);
        if (!QTest::qWaitFor([&] { return shelf->ready(); }, kWait))
            return "not ready";
        shelf->get({ kWorld, save.list.number, save.mark, places, saves(), dir.path() + "/incoming" });
        if (!QTest::qWaitFor([&] { return got.size() + missed.size() > 0; }, kWait))
            return "no answer";
        if (!missed.isEmpty())
            return missed.first().at(2).value<Shelf::Miss>() == Shelf::Miss::Lost ? "lost" : "later";
        const auto made = putTogether(got.first().at(2).toByteArray(), saves(), dir.path() + "/incoming", dir.path() + "/saves");
        return !made ? made.error() : made->mark == save.mark ? QString() : "another one";
    }

    // Of one's own copy. Nothing when it came, or when nothing was said.
    std::optional<Shelf::Miss> misses(const Kept& save, const QStringList& places, bool own)
    {
        QSignalSpy got(shelf.get(), &Shelf::got);
        QSignalSpy missed(shelf.get(), &Shelf::missed);
        shelf->get({ kWorld, save.list.number, save.mark, places, {}, dir.path() + "/incoming", true, own });
        if (!QTest::qWaitFor([&] { return got.size() + missed.size() > 0; }, kWait) || missed.isEmpty())
            return std::nullopt;
        return missed.first().at(2).value<Shelf::Miss>();
    }

    FakeGoogle* google;
    QString name;
    QByteArray kept;
    QTemporaryDir dir;
    QNetworkAccessManager network;
    std::unique_ptr<GoogleDrive> drive;
    std::unique_ptr<Shelf> shelf;
};

const QStringList kBoth{ "ann", "mia" };

// A file no program can read for as long as this is there, as when a virus scanner has it.
struct Held {
    explicit Held(const QString& path) : path(path)
    {
#ifdef Q_OS_WIN
        _wsopen_s(&file, reinterpret_cast<const wchar_t*>(path.utf16()), _O_RDONLY | _O_BINARY, _SH_DENYRW, _S_IREAD);
#else
        QFile::setPermissions(path, {});
#endif
    }
    ~Held()
    {
#ifdef Q_OS_WIN
        if (file >= 0)
            _close(file);
#else
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
#endif
    }
    QString path;
    int file = -1;
};

}  // namespace

class ShelfTest : public QObject {
    Q_OBJECT

   private slots:
    void onlyTheKeyOpensIt()
    {
        const QByteArray key = freshKey();
        const QByteArray shut = sealed(key, 7, "about", "a tower");
        QCOMPARE(opened(key, 7, "about", shut).value_or(QByteArray()), QByteArray("a tower"));
        QVERIFY(!opened(key, 8, "about", shut));
        QVERIFY(!opened(key, 7, "other", shut));
        QVERIFY(!opened(freshKey(), 7, "about", shut));
        for (qsizetype i = 0; i < shut.size(); i++) {
            QByteArray bent = shut;
            bent[i] = static_cast<char>(bent.at(i) ^ 1);
            QVERIFY(!opened(key, 7, "about", bent));
        }
        // The same words never look the same twice.
        QVERIFY(sealedAlone(key, "about", "a tower") != sealedAlone(key, "about", "a tower"));
        const Place place{ "file-1_x", "0-resource" };
        const QByteArray mark(kMark, 'm');
        const QString word = writePlace(key, kWorld, mark, place);
        QCOMPARE(readPlace(key, kWorld, mark, word), std::optional(place));
        QVERIFY(!readPlace(key, kWorld, QByteArray(kMark, 'n'), word));
        QVERIFY(!readPlace(freshKey(), kWorld, mark, word));
        QVERIFY(!word.contains("file"));
        QVERIFY(!isPlaceId("../etc"));
        QVERIFY(!isPlaceId("a?alt=media"));
    }

    void aPackIsTheSameEveryTime()
    {
        FakeGoogle google;
        Pc ann(&google, {}, "ann1");
        const Kept save = ann.evening({ { "region/r.0.0.mca", noise(1, 900'000) }, { "data/a.txt", "a hut" } });
        const auto packs = packUp(save.list, {});
        QCOMPARE(packs.size(), 1);
        PackReader whole(packs.first(), kWorld, { save });
        const QByteArray all = whole.read(0, packs.first().bytes());
        QCOMPARE(all.size(), packs.first().bytes());
        QCOMPARE(QCryptographicHash::hash(all, QCryptographicHash::Md5), PackReader(packs.first(), kWorld, { save }).sum());
        // Any stretch of it, also across pieces.
        for (const qint64 from : { 0LL, 1LL, 262'143LL, 262'160LL, 700'001LL }) {
            PackReader again(packs.first(), kWorld, { save });
            QCOMPARE(again.read(from, 100'000), all.mid(from, 100'000));
        }
        QVERIFY(packUp(save.list, packs).isEmpty());
    }

    void aCoversNumbersAreNotBelieved()
    {
        FakeGoogle google;
        Pc ann(&google, {}, "ann1");
        const Kept save = ann.evening({ { "region/r.0.0.mca", noise(1, 600'000) } });
        auto packs = packUp(save.list, {});
        QCOMPARE(packs.size(), 1);
        packs.first().id = "file_1-abcdefgh";
        const QByteArray key = freshKey();
        const QByteArray about = "portal cover " + kWorld.toLatin1() + ' ' + save.mark;
        const auto cover = [&](const QByteArray& list, quint32 sizes) {
            const Pack& one = packs.first();
            QByteArray plain;
            QDataStream out(&plain, QIODevice::WriteOnly);
            out.setVersion(QDataStream::Qt_6_0);
            out << quint32(0x504b4331) << list << quint32(1) << one.id.toLatin1() << one.resource.toLatin1() << one.key << one.pieces.join() << sizes;
            for (const int size : one.sizes)
                out << qint32(size);
            return sealedAlone(key, about, plain);
        };
        const QByteArray list = writeList(save.list);
        const quint32 pieces = static_cast<quint32>(packs.first().sizes.size());
        // As it should be, and the same as this launcher writes.
        const auto good = readCover(key, kWorld, save.mark, cover(qCompress(list), pieces));
        QVERIFY(good);
        QCOMPARE(good->list, list);
        QCOMPARE(good->packs.first().sizes, packs.first().sizes);
        QVERIFY(readCover(key, kWorld, save.mark, writeCover(key, kWorld, save.mark, { list, packs })));
        for (const quint32 wrong : { 0u, pieces - 1, pieces + 1, 0x7fffffffu, 0xfffffff0u, 0xffffffffu })
            QVERIFY(!readCover(key, kWorld, save.mark, cover(qCompress(list), wrong)));
        // It says it is sixteen bytes long, and gets longer than any list may be.
        QByteArray longer = qCompress(QByteArray(kLongestList + 1, 'x'));
        qToBigEndian<quint32>(16, longer.data());
        QVERIFY(longer.size() < 1'000'000);
        QVERIFY(!readCover(key, kWorld, save.mark, cover(longer, pieces)));
        // What unpacks it stops at the end it was given.
        const QByteArray packed = qCompress(QByteArray(1'000'000, 'x')).mid(4);
        QVERIFY(!WorldSpace::inflated(packed, 999'999));
        QCOMPARE(WorldSpace::inflated(packed, 1'000'000).value_or(QByteArray()).size(), 1'000'000);
    }

    // Where an upload goes on is written down on the drive, and this player's token goes there.
    void anUploadGoesOnAtGoogleOnly()
    {
        FakeGoogle google;
        FakeGoogle stranger;
        Pc ann(&google, "ann", "ann1");
        const QString own = google.project().api.toString();
        const QString place = stranger.project().api.toString() + "/session/1";
        const QStringList elsewhere{ place, QString(own).replace("http://", "https://") + "/session/1", QString(own).replace("http://", "http://a@") + "/session/1", "/session/1", QString() };
        for (const QString& location : elsewhere) {
            QList<GoogleDrive::Trouble> said;
            QObject ctx;
            const auto hear = [&said](const GoogleDrive::Answer& answer) { said.append(answer.trouble); };
            ann.drive->reached(&ctx, location, 10, hear);
            ann.drive->part(&ctx, location, "0123456789", 0, 10, hear);
            QTRY_COMPARE_WITH_TIMEOUT(said.size(), 2, kWait);
            QCOMPARE(said, QList<GoogleDrive::Trouble>(2, GoogleDrive::Trouble::Gone));
        }
        QVERIFY(stranger.asked.isEmpty());
        QVERIFY(google.asked.filter(QStringLiteral("session")).isEmpty());
    }

    void connecting()
    {
        FakeGoogle google;
        Pc ann(&google, {}, "ann1");
        QCOMPARE(ann.drive->state(), GoogleDrive::State::None);
        QUrl opened;
        ann.drive->connectNow([&](const QUrl& url) { opened = url; });
        const QUrlQuery query(opened);
        QCOMPARE(query.queryItemValue("scope", QUrl::FullyDecoded), QStringLiteral("https://www.googleapis.com/auth/drive.file"));
        QCOMPARE(query.queryItemValue("code_challenge_method"), QStringLiteral("S256"));
        const QString back = query.queryItemValue("redirect_uri", QUrl::FullyDecoded);
        QVERIFY(back.startsWith("http://127.0.0.1:"));
        const auto visit = [&](const QString& what) {
            QNetworkReply* reply = ann.network.get(QNetworkRequest(QUrl(back + what)));
            QSignalSpy done(reply, &QNetworkReply::finished);
            done.wait(kWait);
            reply->deleteLater();
            return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        };
        // Some other program that knocks, with a code of its own.
        QCOMPARE(visit("/?code=mallory&state=guessed"), 404);
        QCOMPARE(ann.drive->state(), GoogleDrive::State::Connecting);
        QCOMPARE(visit("/?code=ann&state=" + query.queryItemValue("state")), 200);
        QTRY_COMPARE_WITH_TIMEOUT(ann.drive->state(), GoogleDrive::State::Connected, kWait);
        QCOMPARE(ann.drive->address(), QStringLiteral("ann@example.com"));
        // It is there again after a start, and gone when it is taken back at Google.
        ann.cut();
        ann.start();
        QVERIFY(ann.drive->connected());
        google.revoked = true;
        GoogleDrive::Trouble trouble = GoogleDrive::Trouble::None;
        ann.drive->room(this, [&](const GoogleDrive::Answer& answer, qint64) { trouble = answer.trouble; });
        QTRY_COMPARE_WITH_TIMEOUT(trouble, GoogleDrive::Trouble::SignedOut, kWait);
        QCOMPARE(ann.drive->state(), GoogleDrive::State::Lost);
        QCOMPARE(ann.drive->address(), QStringLiteral("ann@example.com"));
        ann.drive->disconnectHere();
        QCOMPARE(ann.drive->state(), GoogleDrive::State::None);
        QVERIFY(ann.kept.isEmpty());
    }

    void stoppedInTheBrowser()
    {
        FakeGoogle google;
        Pc ann(&google, {}, "ann1");
        QUrl opened;
        ann.drive->connectNow([&](const QUrl& url) { opened = url; });
        const QUrlQuery query(opened);
        QNetworkReply* reply = ann.network.get(QNetworkRequest(QUrl(query.queryItemValue("redirect_uri", QUrl::FullyDecoded) + "/?error=access_denied&state=" + query.queryItemValue("state"))));
        QTRY_COMPARE_WITH_TIMEOUT(ann.drive->state(), GoogleDrive::State::None, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(reply->isFinished(), kWait);
        QVERIFY(reply->readAll().contains("Not connected"));
        reply->deleteLater();
    }

    void anEveningGoesThereAndBack()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Pc mia(&google, {}, "mia1");
        const QByteArray key = freshKey();
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready() && mia.shelf->ready(), kWait);
        ann.shelf->setKey(kWorld, key);
        const QByteArray region = noise(1, 3'000'000);
        const Kept first = ann.evening({ { "region/r.0.0.mca", region }, { "level.dat", "Ann's hut" } });
        QVERIFY(ann.puts(first, kBoth));
        QCOMPARE(ann.shelf->bytes(kWorld), google.of("ann", "pack").first().bytes.size());
        // Noise to whoever finds it: no piece of the world, no name of it. (Whole words: three letters turn up in megabytes of noise by themselves.)
        for (const auto& [id, file] : google.files) {
            QVERIFY(!file.bytes.contains(region.mid(1000, 32)));
            QVERIFY(!file.bytes.contains("Ann's hut") && !file.bytes.contains("region/r.0.0.mca") && !file.name.contains("Skyhold"));
            // Only what friends need can be read by link, and never the key.
            QCOMPARE(file.shared, file.properties["portal"].toString() == "pack" || file.properties["portal"].toString() == "cover");
        }
        QCOMPARE(google.of("ann", "key").size(), 1);

        // Without the key Mia has a word that says nothing.
        mia.shelf->setKey(kWorld, freshKey());
        QCOMPARE(mia.gets(first, ann.placesOf(first)), QStringLiteral("lost"));
        mia.shelf->setKey(kWorld, key);
        QCOMPARE(mia.gets(first, ann.placesOf(first)), QString());

        // The next evening costs what it changed, up and down.
        const qint64 before = google.uploaded;
        QByteArray built = region;
        built.replace(300'000, 5, "tower");
        const Kept second = ann.evening({ { "region/r.0.0.mca", built } });
        QVERIFY(ann.puts(second, kBoth));
        QVERIFY2(google.uploaded - before < 400'000, qPrintable(QString::number(google.uploaded - before)));
        QCOMPARE(mia.gets(second, ann.placesOf(second)), QString());
        // The one before is still there for whoever is in the middle of it.
        QCOMPARE(google.of("ann", "cover").size(), 2);

        // Another PC of hers finds the key by itself.
        Pc other(&google, "ann", "ann2");
        QTRY_VERIFY_WITH_TIMEOUT(other.shelf->ready(), kWait);
        std::optional<Shelf::Found> found;
        other.shelf->lookForKey(kWorld, printOf(freshKey()), [&](Shelf::Found now) { found = now; });
        QTRY_COMPARE_WITH_TIMEOUT(found, std::optional(Shelf::Found::No), kWait);
        other.shelf->lookForKey(kWorld, printOf(key), [&](Shelf::Found now) { found = now; });
        QTRY_COMPARE_WITH_TIMEOUT(found, std::optional(Shelf::Found::Yes), kWait);
        QCOMPARE(other.shelf->key(kWorld), key);
    }

    void aCutCostsOnePart()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready(), kWait);
        ann.shelf->setKey(kWorld, freshKey());
        ann.shelf->setGently(true);  // parts of one MB
        const Kept save = ann.evening({ { "region/r.0.0.mca", noise(2, 5'000'000) } });
        google.partsLeft = 2;
        QSignalSpy placed(ann.shelf.get(), &Shelf::placed);
        ann.shelf->put({ kWorld, "Skyhold", save, kBoth });
        QTRY_COMPARE_WITH_TIMEOUT(google.partsLeft, 0, kWait);
        QTest::qWait(300);
        // Nothing half finished is offered to anybody.
        QCOMPARE(placed.size(), 0);
        QVERIFY(ann.shelf->placeOf(kWorld, save.mark).isEmpty());
        QCOMPARE(google.uploaded, 2 * 1024 * 1024);
        ann.cut();
        google.partsLeft = -1;
        ann.start();
        QVERIFY(ann.puts(save, kBoth));
        QCOMPARE(google.of("ann", "pack").size(), 1);
        // The two parts were not sent again.
        const qint64 whole = google.of("ann", "pack").first().bytes.size();
        QVERIFY(google.uploaded - whole < 100'000);
    }

    void playedBeforeTheFirstWasUp()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Pc mia(&google, {}, "mia1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready() && mia.shelf->ready(), kWait);
        const QByteArray key = freshKey();
        ann.shelf->setKey(kWorld, key);
        mia.shelf->setKey(kWorld, key);
        ann.shelf->setGently(true);  // parts of one MB
        QByteArray region = noise(12, 5'000'000);
        const Kept first = ann.evening({ { "region/r.0.0.mca", region } });
        google.partsLeft = 2;
        ann.shelf->put({ kWorld, "Skyhold", first, kBoth });
        QTRY_COMPARE_WITH_TIMEOUT(google.partsLeft, 0, kWait);
        QTest::qWait(300);
        // Most of what was begun is in the next evening too, but not all of it.
        region.replace(4'600'000, 5, "tower");
        const Kept second = ann.evening({ { "region/r.0.0.mca", region } });
        google.partsLeft = -1;
        ann.shelf->setGently(false);
        QVERIFY(ann.puts(second, kBoth));
        QCOMPARE(mia.gets(second, ann.placesOf(second)), QString());
    }

    void aSaveThatCantBeRead()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready(), kWait);
        ann.shelf->setKey(kWorld, freshKey());
        const Kept save = ann.evening({ { "region/r.0.0.mca", noise(13, 600'000) } });
        QVERIFY(QFile::remove(save.world() + "/region/r.0.0.mca"));
        // It is brought again whenever something changed, as long as it is the newest.
        const Shelf::Job job{ kWorld, "Skyhold", save, kBoth };
        connect(ann.shelf.get(), &Shelf::changed, this, [&ann, job] { ann.shelf->put(job); });
        ann.shelf->put(job);
        // It waits from the start, so what counts is that it was tried.
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->status(kWorld).failing && ann.shelf->status(kWorld).is == Shelf::Is::Waiting, kWait);
        const qsizetype asked = google.asked.size();
        QTest::qWait(2000);
        QCOMPARE(google.asked.size(), asked);
        disconnect(ann.shelf.get(), nullptr, this, nullptr);
    }

    void whatJustArrivedIsNotThrownAway()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready(), kWait);
        ann.shelf->setKey(kWorld, freshKey());
        const Kept save = ann.evening({ { "region/r.0.0.mca", noise(14, 600'000) } });
        // It is there, and then something goes wrong.
        google.linksDown = true;
        ann.shelf->put({ kWorld, "Skyhold", save, kBoth });
        // It waits from the start, so what counts is that it was tried.
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->status(kWorld).failing && ann.shelf->status(kWorld).is == Shelf::Is::Waiting, kWait);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        const QString id = google.of("ann", "pack").first().id;
        google.linksDown = false;
        ann.shelf->again();
        QVERIFY(ann.puts(save, kBoth));
        QCOMPARE(google.of("ann", "pack").size(), 1);
        QCOMPARE(google.of("ann", "pack").first().id, id);
        QTest::qWait(300);
        ann.cut();

        const QDir notes(ann.dir.path() + "/notes");
        const QStringList names = notes.entryList({ "*.shelf" });
        QCOMPARE(names.size(), 1);
        const QString note = notes.filePath(names.first());
        const auto read = [&note] {
            QFile file(note);
            return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
        };
        QJsonObject json = read();
        QCOMPARE(json["packs"].toArray().size(), 1);
        QCOMPARE(json["trash"].toArray().size(), 0);
        // What Portal wrote down wrongly before puts itself right.
        json["trash"] = QJsonArray{ QJsonObject{ { "id", id }, { "after", 1 } } };
        put(note, QJsonDocument(json).toJson());
        ann.start();
        QTRY_VERIFY_WITH_TIMEOUT(!read().isEmpty() && read()["trash"].toArray().isEmpty(), kWait);
        QVERIFY(google.files.contains(id));
        QVERIFY(ann.shelf->holds(kWorld, save.mark, kBoth));
    }

    void somebodyIsTakenOff()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Pc tom(&google, {}, "tom1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready() && tom.shelf->ready(), kWait);
        const QByteArray key = freshKey();
        ann.shelf->setKey(kWorld, key);
        tom.shelf->setKey(kWorld, key);
        const Kept save = ann.evening({ { "region/r.0.0.mca", noise(3, 600'000) } });
        QVERIFY(ann.puts(save, kBoth));
        // Tom comes in later, and may know the same place from then on.
        ann.shelf->put({ kWorld, "Skyhold", save, { "ann", "mia", "tom" } });
        const QStringList old = ann.placesOf(save);
        const qint64 before = google.uploaded;
        QVERIFY(!ann.shelf->holds(kWorld, save.mark, kBoth));
        QVERIFY(ann.puts(save, kBoth));
        QVERIFY(google.uploaded - before < 100'000);
        QTRY_COMPARE_WITH_TIMEOUT(google.of("ann", "cover").size(), 1, kWait);
        QCOMPARE(tom.gets(save, old), QStringLiteral("lost"));
        QCOMPARE(tom.gets(save, ann.placesOf(save)), QString());
    }

    void whatDoesNotFit()
    {
        FakeGoogle google;
        google.room = 2'500'000'000;
        Pc ann(&google, "ann", "ann1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready(), kWait);
        ann.shelf->setKey(kWorld, freshKey());
        google.room = 1'000'000'000;
        const Kept save = ann.evening({ { "region/r.0.0.mca", noise(4, 600'000) } });
        ann.shelf->put({ kWorld, "Skyhold", save, kBoth });
        QTRY_COMPARE_WITH_TIMEOUT(ann.shelf->status(kWorld).is, Shelf::Is::Full, kWait);
        QVERIFY(ann.shelf->status(kWorld).missing > 1'000'000'000);
        QCOMPARE(google.uploaded, 0);
        google.room = -1;
        ann.shelf->again();
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->holds(kWorld, save.mark, kBoth), kWait);
        QCOMPARE(ann.shelf->status(kWorld).is, Shelf::Is::Nothing);
    }

    void anAccountThatMayNotShare()
    {
        FakeGoogle google;
        google.noLinks = true;
        Pc ann(&google, "ann", "ann1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready(), kWait);
        ann.shelf->setKey(kWorld, freshKey());
        ann.shelf->put({ kWorld, "Skyhold", ann.evening({ { "level.dat", "x" } }), kBoth });
        QTRY_COMPARE_WITH_TIMEOUT(ann.shelf->status(kWorld).is, Shelf::Is::Refused, kWait);
    }

    void brokenThereOrNotThere()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Pc bob(&google, "bob", "bob1");
        Pc mia(&google, {}, "mia1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready() && bob.shelf->ready() && mia.shelf->ready(), kWait);
        const QByteArray key = freshKey();
        for (Pc* one : { &ann, &bob, &mia })
            one->shelf->setKey(kWorld, key);
        const Kept save = ann.evening({ { "region/r.0.0.mca", noise(5, 900'000) } });
        QVERIFY(ann.puts(save, kBoth));
        const QStringList hers = ann.placesOf(save);
        // Google is down: that is no reason to call it lost.
        google.down = true;
        QCOMPARE(mia.gets(save, hers), QStringLiteral("later"));
        google.down = false;
        // One bit is another.
        bend(google, "ann");
        QCOMPARE(mia.gets(save, hers), QStringLiteral("lost"));
        // Somebody else has it whole, and it comes from there. The broken one is passed over.
        QCOMPARE(bob.gets(save, hers), QStringLiteral("lost"));
        const auto copied = bob.evening({ { "region/r.0.0.mca", noise(5, 900'000) } });
        QCOMPARE(copied.list.files.last().pieces, save.list.files.last().pieces);
        QVERIFY(bob.puts(save, kBoth));
        QCOMPARE(mia.gets(save, hers + bob.placesOf(save)), QString());
    }

    void deletedByHand()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready(), kWait);
        ann.shelf->setKey(kWorld, freshKey());
        const QByteArray region = noise(6, 600'000);
        QVERIFY(ann.puts(ann.evening({ { "region/r.0.0.mca", region } }), kBoth));
        // Somebody tidied their Drive. The next evening notices, and brings all of it again.
        google.files.erase(google.of("ann", "pack").first().id);
        const Kept second = ann.evening({ { "level.dat", "second" } });
        QVERIFY(ann.puts(second, kBoth));
        qint64 there = 0;
        for (const auto& one : google.of("ann", "pack"))
            there += one.bytes.size();
        QVERIFY(there > region.size());
    }

    void onlyItsOwnFilesGo()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Pc other(&google, "ann", "ann2");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready() && other.shelf->ready(), kWait);
        const QByteArray key = freshKey();
        ann.shelf->setKey(kWorld, key);
        other.shelf->setKey(kWorld, key);
        const Kept save = ann.evening({ { "region/r.0.0.mca", noise(7, 600'000) } });
        const Kept same = other.evening({ { "region/r.0.0.mca", noise(7, 600'000) } });
        QVERIFY(ann.puts(save, kBoth));
        QVERIFY(other.puts(same, kBoth));
        QCOMPARE(google.of("ann", "pack").size(), 2);
        std::optional<bool> gone;
        google.down = true;
        ann.shelf->clear([&](bool all) { gone = all; });
        QTRY_COMPARE_WITH_TIMEOUT(gone, std::optional(false), kWait);
        google.down = false;
        gone.reset();
        ann.shelf->clear([&](bool all) { gone = all; });
        QTRY_COMPARE_WITH_TIMEOUT(gone, std::optional(true), kWait);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        QCOMPARE(google.of("ann", "cover").size(), 1);
        QCOMPARE(google.of("ann", "pack").first().properties["maker"].toString(), QStringLiteral("ann2"));
        QCOMPARE(ann.shelf->bytes(kWorld), 0);
        // A world that is over takes its files with it.
        other.shelf->leave(kWorld, 0);
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty() && google.of("ann", "cover").isEmpty() && google.of("ann", "key").isEmpty(), kWait);
    }

    // ---- a world that ended

    void whatEndedCanBeHadBack()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 30 * kDay);
        QVERIFY(!QTest::currentTestFailed());
        QTest::qWait(500);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        // After a restart, on a PC that has nothing of it any more.
        ann.cut();
        QVERIFY(removeFolder(ann.dir.path() + "/saves"));
        ann.start();
        QTRY_COMPARE_WITH_TIMEOUT(ann.shelf->lying().size(), 1, kWait);
        Shelf::Lying lying = ann.shelf->lying().constFirst();
        QCOMPARE(lying.about.name, QStringLiteral("Skyhold"));
        QCOMPARE(lying.about.instance, QStringLiteral("pack"));
        QCOMPARE(lying.about.game["minecraft"].toString(), QStringLiteral("1.21.1"));
        QCOMPARE(lying.address, QStringLiteral("ann@example.com"));
        QVERIFY(lying.connected);
        QVERIFY(lying.until > nowMs() + 29 * kDay && lying.until <= nowMs() + 30 * kDay);
        QVERIFY(lying.bytes > 0);
        QCOMPARE(lying.saves.constFirst().mark, save.mark);
        // The sign-in ran out, and then the Drive is disconnected: getting it takes neither.
        google.revoked = true;
        ann.drive->disconnectHere();
        lying = ann.shelf->lying().constFirst();
        QVERIFY(!lying.connected);
        QCOMPARE(lying.address, QStringLiteral("ann@example.com"));
        QCOMPARE(ann.gets(save, { lying.saves.constFirst().place }), QString());
        QCOMPARE(ann.shelf->lying().size(), 1);
        QVERIFY(ann.shelf->held().isEmpty());
    }

    void itGoesOnItsDay()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 4000);
        QVERIFY(!QTest::currentTestFailed());
        QTest::qWait(1000);
        QCOMPARE(google.of("ann", "cover").size(), 1);
        QCOMPARE(google.of("ann", "key").size(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty() && google.of("ann", "cover").isEmpty() && google.of("ann", "key").isEmpty(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->lying().isEmpty() && ann.shelf->key(kWorld).isEmpty(), kWait);
        // Nothing of it stays on this PC either.
        ann.cut();
        QVERIFY(QDir(ann.dir.path() + "/notes").entryList(QDir::Files).isEmpty());
    }

    // Said again, by the service or by another start, the day stays the one it was.
    void theDayDoesNotMove()
    {
        FakeGoogle google;
        // So that it shows when the day is by Google's clock.
        google.now = nowMs() - 5 * kDay;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 30 * kDay);
        QVERIFY(!QTest::currentTestFailed());
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->lying().constFirst().until < nowMs() + 26 * kDay, kWait);
        const qint64 until = ann.shelf->lying().constFirst().until;
        ann.shelf->leave(kWorld, nowMs() + 60 * kDay);
        QCOMPARE(ann.shelf->lying().constFirst().until, until);
        ann.cut();
        ann.start();
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready(), kWait);
        ann.shelf->leave(kWorld, nowMs() + 60 * kDay);
        QCOMPARE(ann.shelf->lying().constFirst().until, until);
    }

    void aClockThatIsWrongTakesNothing()
    {
        // This PC is ten days ahead of Google.
        FakeGoogle google;
        google.now = nowMs() - 10 * kDay;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 2000);
        QVERIFY(!QTest::currentTestFailed());
        QTest::qWait(4000);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        QCOMPARE(ann.shelf->lying().size(), 1);
        // The day has come at Google as well.
        google.now += kDay;
        ann.shelf->again();
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty(), kWait);

        // This one was years behind when the world ended, so its day was over before it began.
        FakeGoogle later;
        later.now = nowMs() + 400 * kDay;
        Pc mia(&later, "mia", "mia1");
        ended(mia, save, nowMs() + 30 * kDay);
        QVERIFY(!QTest::currentTestFailed());
        QTRY_VERIFY_WITH_TIMEOUT(mia.shelf->lying().constFirst().until > nowMs() + 429 * kDay, kWait);
        QCOMPARE(later.of("mia", "pack").size(), 1);
    }

    // It is five days behind. The thirty days are thirty all the same.
    void aClockThatIsBehindShortensNothing()
    {
        FakeGoogle google;
        google.now = nowMs() + 5 * kDay;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 30 * kDay);
        QVERIFY(!QTest::currentTestFailed());
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->lying().constFirst().until > nowMs() + 34 * kDay, kWait);
        QCOMPARE(google.of("ann", "pack").size(), 1);
    }

    // Google answers and doesn't say what time it is: then nobody knows that the day has come.
    void withoutGooglesTimeNothingGoes()
    {
        FakeGoogle google;
        google.timeless = true;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 1000);
        QVERIFY(!QTest::currentTestFailed());
        QTest::qWait(3000);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        QCOMPARE(ann.shelf->lying().size(), 1);
        QVERIFY(ann.shelf->lying().constFirst().until > nowMs() - 100);
        google.timeless = false;
        ann.shelf->again();
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty(), kWait);
    }

    // Its day is over already when it is written down: a clock that jumped, or a PC that slept. That isn't the player saying
    // now, so it takes Google's time as well.
    void aDayThatIsOverAlready()
    {
        FakeGoogle google;
        google.timeless = true;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, -5000);
        QVERIFY(!QTest::currentTestFailed());
        QTest::qWait(2000);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        QCOMPARE(google.of("ann", "cover").size(), 1);
        QCOMPARE(ann.shelf->lying().size(), 1);
        google.timeless = false;
        ann.shelf->again();
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty(), kWait);
    }

    // The player asked for it and doesn't have it yet, however long that takes and however often Portal starts.
    void whatIsWantedHasNoDay()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 2000);
        QVERIFY(!QTest::currentTestFailed());
        const Shelf::Wish wish{ "pack", "once" };
        ann.shelf->want(kWorld, wish);
        QTest::qWait(4000);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        ann.cut();
        google.asked.clear();
        ann.start();
        // Google is asked about it, and its day is long over.
        QTRY_VERIFY_WITH_TIMEOUT(google.asked.contains("GET /drive/v3/files"), kWait);
        QTest::qWait(1000);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        QCOMPARE(ann.shelf->wanted().size(), 1);
        QVERIFY(ann.shelf->wanted().constFirst().wish == wish);
        QCOMPARE(ann.shelf->lying().constFirst().saves.constFirst().mark, save.mark);
        // Stopped after its day it doesn't go at once.
        ann.shelf->want(kWorld, {}, kDay);
        QTest::qWait(1500);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        QVERIFY(ann.shelf->lying().constFirst().until > nowMs() + kDay - 60'000);
        ann.shelf->leave(kWorld, 0);
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty() && ann.shelf->lying().isEmpty(), kWait);
    }

    // Another Portal with the same notes was asked for it, and this one hears of it before it deletes anything.
    void anotherLauncherWantsIt()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 5000);
        QVERIFY(!QTest::currentTestFailed());
        // Its day is written down by now.
        QTest::qWait(1000);
        Shelf other(ann.drive.get());
        other.open(ann.dir.path() + "/notes", "ann1");
        QTRY_COMPARE_WITH_TIMEOUT(other.lying().size(), 1, kWait);
        other.want(kWorld, { "pack", "once" });
        QTest::qWait(7000);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        // It is the other one's to get, and to take back.
        QVERIFY(ann.shelf->wanted().isEmpty());
        other.want(kWorld, {});
        other.stop();
        ann.shelf->again();
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty(), kWait);
    }

    // This one writes its note while another Portal wants the world: that stays in it, whatever this one wanted itself.
    void theOthersWishStaysInTheNote()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 30 * kDay);
        QVERIFY(!QTest::currentTestFailed());
        QTest::qWait(500);
        const auto wantedOnTheDrive = [&] {
            Shelf third(ann.drive.get());
            third.open(ann.dir.path() + "/notes", "ann1");
            if (!QTest::qWaitFor([&] { return third.ready(); }, kWait))
                return qsizetype(-1);
            return third.wanted().size();
        };
        Shelf other(ann.drive.get());
        other.open(ann.dir.path() + "/notes", "ann1");
        QTRY_COMPARE_WITH_TIMEOUT(other.lying().size(), 1, kWait);
        other.want(kWorld, { "pack", "theirs" });
        QTest::qWait(500);
        ann.shelf->isOwn(kWorld, "/own", save.list.number, save.mark, 1);
        QTest::qWait(500);
        QCOMPARE(wantedOnTheDrive(), 1);
        ann.shelf->want(kWorld, { "pack", "ours" });
        QTest::qWait(500);
        ann.shelf->want(kWorld, {}, kDay);
        QTest::qWait(500);
        QCOMPARE(wantedOnTheDrive(), 1);
        other.want(kWorld, {});
        QTest::qWait(500);
        QCOMPARE(wantedOnTheDrive(), 0);
        other.stop();
    }

    // Stopped on a PC whose clock is twenty days ahead of Google's: the fifteen days it had left are still fifteen.
    void stoppedWithAClockThatIsAhead()
    {
        FakeGoogle google;
        google.now = nowMs() - 20 * kDay;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 15 * kDay);
        QVERIFY(!QTest::currentTestFailed());
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->lying().constFirst().until < nowMs(), kWait);
        const qint64 until = ann.shelf->lying().constFirst().until;
        ann.shelf->want(kWorld, { "pack", "once" });
        QTest::qWait(500);
        google.asked.clear();
        ann.shelf->want(kWorld, {}, kDay);
        // At no moment by this PC's clock, and Google is asked at once.
        QCOMPARE(ann.shelf->lying().constFirst().until, until);
        QTRY_VERIFY_WITH_TIMEOUT(google.asked.contains("GET /drive/v3/files"), kWait);
        QTest::qWait(1000);
        QCOMPARE(ann.shelf->lying().constFirst().until, until);
        google.now += 14 * kDay;
        ann.shelf->again();
        QTest::qWait(1500);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        google.now += 2 * kDay;
        ann.shelf->again();
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty(), kWait);
    }

    // And on one whose clock is behind: its day is over at Google, and it still stays the day that was promised.
    void stoppedWithAClockThatIsBehind()
    {
        FakeGoogle google;
        google.now = nowMs() + 20 * kDay;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 60'000);
        QVERIFY(!QTest::currentTestFailed());
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->lying().constFirst().until > nowMs() + 19 * kDay, kWait);
        ann.shelf->want(kWorld, { "pack", "once" });
        google.now += 2 * 60 * 60 * 1000;
        ann.shelf->want(kWorld, {}, kDay);
        const auto until = [&] {
            const auto lying = ann.shelf->lying();
            return lying.isEmpty() ? 0 : lying.constFirst().until;
        };
        QTRY_VERIFY_WITH_TIMEOUT(until() > google.now + kDay - 60'000, kWait);
        QTest::qWait(1000);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        // Portal closed in between, it is a day all the same.
        ann.cut();
        ann.start();
        QTRY_VERIFY_WITH_TIMEOUT(until() > google.now + kDay - 60'000, kWait);
        google.now += 2 * kDay;
        ann.shelf->again();
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty(), kWait);
    }

    // It lies in two accounts and is wanted back. Emptying the one that is connected takes nothing away in the other, and
    // it is still wanted from there.
    void oneOfTwoAccountsIsEmptied()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready(), kWait);
        ann.shelf->setKey(kWorld, freshKey());
        const Kept save = ann.evening({ { "region/r.0.0.mca", noise(12, 600'000) } });
        QVERIFY(ann.puts(save, kBoth));
        ann.kept = FakeGoogle::connectedAs("work");
        ann.drive->reload();
        QVERIFY(ann.puts(save, kBoth));
        ann.shelf->leave(kWorld, nowMs() + 30 * kDay, { "Skyhold", {}, "pack" });
        const Shelf::Wish wish{ "pack", "once" };
        ann.shelf->want(kWorld, wish);
        QVERIFY(ann.shelf->wantedElsewhere(kWorld));
        std::optional<bool> gone;
        ann.shelf->clear([&](bool all) { gone = all; });
        QTRY_COMPARE_WITH_TIMEOUT(gone, std::optional(true), kWait);
        QVERIFY(google.of("work", "pack").isEmpty() && google.of("work", "cover").isEmpty());
        QCOMPARE(google.of("ann", "pack").size(), 1);
        QCOMPARE(ann.shelf->wanted().size(), 1);
        QVERIFY(ann.shelf->wanted().constFirst().wish == wish);
        // And one that lies only in the other isn't touched at all.
        gone.reset();
        ann.shelf->clear([&](bool all) { gone = all; });
        QTRY_COMPARE_WITH_TIMEOUT(gone, std::optional(true), kWait);
        QCOMPARE(ann.shelf->wanted().size(), 1);
        QCOMPARE(ann.shelf->lying().size(), 1);
        QVERIFY(!ann.shelf->key(kWorld).isEmpty());
    }

    // They have it, and its day is over.
    void itGoesOnceTheyHaveIt()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 2000);
        QVERIFY(!QTest::currentTestFailed());
        ann.shelf->want(kWorld, { "pack", "once" });
        QTest::qWait(4000);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        ann.shelf->want(kWorld, {});
        QVERIFY(ann.shelf->wanted().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty() && ann.shelf->lying().isEmpty(), kWait);
    }

    // Somebody deleted all of it in Google Drive itself. Nothing is said about it any more.
    void deletedThereByHand()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 30 * kDay);
        QVERIFY(!QTest::currentTestFailed());
        QTest::qWait(500);
        // Down isn't gone.
        google.down = true;
        ann.shelf->again();
        QTest::qWait(500);
        QCOMPARE(ann.shelf->lying().size(), 1);
        google.down = false;
        google.files.clear();
        ann.shelf->again();
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->lying().isEmpty() && ann.shelf->key(kWorld).isEmpty(), kWait);
        ann.cut();
        QVERIFY(QDir(ann.dir.path() + "/notes").entryList(QDir::Files).isEmpty());
    }

    // Why one's own copy didn't come decides whether an older one is taken for it.
    void onlyGoneIsGone()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready(), kWait);
        ann.shelf->setKey(kWorld, freshKey());
        const Kept first = ann.evening({ { "region/r.0.0.mca", noise(9, 600'000) } });
        QVERIFY(ann.puts(first, kBoth));
        const Kept second = ann.evening({ { "region/r.0.0.mca", noise(10, 600'000) } });
        QVERIFY(ann.puts(second, kBoth));
        ann.shelf->leave(kWorld, nowMs() + 30 * kDay, { "Skyhold", {}, "pack" });
        Shelf::Lying lying = ann.shelf->lying().constFirst();
        QCOMPARE(lying.saves.size(), 2);
        QCOMPARE(lying.saves.constFirst().mark, second.mark);
        QCOMPARE(lying.saves.constFirst().at, playedAt(second));
        QVERIFY(lying.saves.constFirst().connected);
        const QStringList places{ lying.saves.constFirst().place };
        // Google is down.
        google.down = true;
        QVERIFY(ann.misses(second, places, true) == Shelf::Miss::Later);
        google.down = false;
        // Google answers and says no. That isn't the line.
        google.closed = true;
        QVERIFY(ann.misses(second, places, true) == Shelf::Miss::Refused);
        google.closed = false;
        // It came, and it isn't what was put there.
        bend(google, "ann");
        QVERIFY(ann.misses(second, places, true) == Shelf::Miss::Broken);
        bend(google, "ann");
        QCOMPARE(ann.shelf->lying().constFirst().saves.size(), 2);
        // Its link was switched off. The account it lies in still opens it, and without that nobody can say that it is gone.
        for (auto& [id, file] : google.files)
            file.shared = false;
        QVERIFY(ann.misses(second, places, false) == Shelf::Miss::Shut);
        QCOMPARE(ann.shelf->lying().constFirst().saves.size(), 2);
        QVERIFY(!ann.misses(second, places, true));
        // Now it is gone, and it is known that there was a newer one.
        auto covers = google.of("ann", "cover");
        QCOMPARE(covers.size(), 2);
        google.files.erase(covers.at(covers.at(0).order > covers.at(1).order ? 0 : 1).id);
        QVERIFY(ann.misses(second, places, true) == Shelf::Miss::Gone);
        lying = ann.shelf->lying().constFirst();
        QCOMPARE(lying.saves.size(), 1);
        QCOMPARE(lying.saves.constFirst().mark, first.mark);
        QCOMPARE(lying.newest, second.list.number);
        // That one is a world of theirs now, and the row can say from when.
        ann.shelf->isOwn(kWorld, "/own", first.list.number, first.mark, 1234567);
        lying = ann.shelf->lying().constFirst();
        QCOMPARE(lying.ownNumber, first.list.number);
        QCOMPARE(lying.ownAt, qint64(1234567));
        QCOMPARE(lying.own, QStringLiteral("/own"));
    }

    void itGoesOnAfterAll()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 3000);
        QVERIFY(!QTest::currentTestFailed());
        ann.shelf->stay(kWorld);
        QVERIFY(ann.shelf->lying().isEmpty());
        QTest::qWait(4000);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        QVERIFY(ann.shelf->holds(kWorld, save.mark, kBoth));
        // Also when it only shows by the next evening that comes.
        ann.shelf->leave(kWorld, nowMs() + 3000);
        ann.shelf->put({ kWorld, "Skyhold", save, kBoth });
        ann.cut();
        ann.start();
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready(), kWait);
        QTest::qWait(4000);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        QVERIFY(ann.shelf->lying().isEmpty());
    }

    // Google doesn't answer, and the power goes. It is deleted all the same once it can be.
    void deletedBeforeItsDay()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 30 * kDay);
        QVERIFY(!QTest::currentTestFailed());
        google.down = true;
        ann.shelf->leave(kWorld, 0);
        QVERIFY(ann.shelf->lying().isEmpty());
        QTest::qWait(500);
        ann.cut();
        QCOMPARE(google.of("ann", "pack").size(), 1);
        google.down = false;
        ann.start();
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty() && google.of("ann", "cover").isEmpty() && google.of("ann", "key").isEmpty(), kWait);
    }

    // It ended while this Drive was not connected. Its day counts from then, and it goes when the Drive is back.
    void endedWithoutTheDrive()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->ready(), kWait);
        ann.shelf->setKey(kWorld, freshKey());
        const Kept save = ann.evening({ { "region/r.0.0.mca", noise(8, 600'000) } });
        QVERIFY(ann.puts(save, kBoth));
        const QByteArray was = ann.kept;
        ann.drive->disconnectHere();
        ann.shelf->leave(kWorld, nowMs() + 1500, { "Skyhold", {}, "pack" });
        QCOMPARE(ann.shelf->lying().size(), 1);
        QTest::qWait(2500);
        // Its day is over, and it can still be had: nobody has deleted it.
        QCOMPARE(ann.shelf->lying().size(), 1);
        QCOMPARE(google.of("ann", "pack").size(), 1);
        ann.kept = was;
        ann.drive->reload();
        QTRY_VERIFY_WITH_TIMEOUT(google.of("ann", "pack").isEmpty(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(ann.shelf->lying().isEmpty(), kWait);
    }

    // A note that can't be read when Portal starts isn't one that says nothing: written over, the way back would be gone.
    void aNoteSomebodyElseHasOpen()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 30 * kDay);
        QVERIFY(!QTest::currentTestFailed());
        ann.cut();
        const QStringList notes = QDir(ann.dir.path() + "/notes").entryList({ "*.shelf" }, QDir::Files);
        QCOMPARE(notes.size(), 1);
        auto held = std::make_unique<Held>(ann.dir.path() + "/notes/" + notes.first());
        if (QFile file(held->path); file.open(QIODevice::ReadOnly))
            QSKIP("this account reads everything");
        ann.start();
        QTest::qWait(2500);
        QVERIFY(!ann.shelf->ready());
        held.reset();
        QTRY_COMPARE_WITH_TIMEOUT(ann.shelf->lying().size(), 1, kWait);
        QCOMPARE(ann.shelf->lying().constFirst().saves.constFirst().mark, save.mark);
    }

    // For whoever deletes what lies there: what it is, and which world of the player's own was made from it.
    void whatLiesThereByName()
    {
        FakeGoogle google;
        Pc ann(&google, "ann", "ann1");
        Kept save;
        ended(ann, save, 30 * kDay);
        QVERIFY(!QTest::currentTestFailed());
        QCOMPARE(ann.shelf->held().size(), 1);
        QVERIFY(ann.shelf->held().constFirst().ended);
        QCOMPARE(ann.shelf->held().constFirst().mark, save.mark);
        // One from an older save doesn't count.
        ann.shelf->isOwn(kWorld, "/older", save.list.number - 1, "older", 1);
        QVERIFY(ann.shelf->held().constFirst().own.isEmpty());
        ann.shelf->isOwn(kWorld, "/own", save.list.number, save.mark, 2);
        QCOMPARE(ann.shelf->held().constFirst().own, QStringLiteral("/own"));
        QCOMPARE(ann.shelf->held().constFirst().ownMark, save.mark);
        ann.cut();
        ann.start();
        QTRY_COMPARE_WITH_TIMEOUT(ann.shelf->held().size(), 1, kWait);
        QCOMPARE(ann.shelf->held().constFirst().own, QStringLiteral("/own"));
        // Everything there goes, this one as well.
        std::optional<bool> gone;
        ann.shelf->clear([&](bool all) { gone = all; });
        QTRY_COMPARE_WITH_TIMEOUT(gone, std::optional(true), kWait);
        QVERIFY(google.of("ann", "pack").isEmpty() && google.of("ann", "cover").isEmpty() && google.of("ann", "key").isEmpty());
        QVERIFY(ann.shelf->lying().isEmpty());
    }

   private:
    // An evening that went up, and then the world ended. Its day comes so long after that, however slow the upload was.
    static void ended(Pc& pc, Kept& save, qint64 in)
    {
        QTRY_VERIFY_WITH_TIMEOUT(pc.shelf->ready(), kWait);
        pc.shelf->setKey(kWorld, freshKey());
        save = pc.evening({ { "region/r.0.0.mca", noise(9, 600'000) } });
        QVERIFY(pc.puts(save, kBoth));
        pc.shelf->leave(kWorld, nowMs() + in, { "Skyhold", QJsonObject{ { "minecraft", "1.21.1" } }, "pack" });
        QCOMPARE(pc.shelf->lying().size(), 1);
    }
    // Every pack of theirs, so whichever is read first is bent.
    static void bend(FakeGoogle& google, const QString& owner)
    {
        for (auto& [id, file] : google.files) {
            if (file.owner == owner && file.properties["portal"].toString() == "pack")
                file.bytes[100] = static_cast<char>(file.bytes.at(100) ^ 1);
        }
    }
};

QTEST_GUILESS_MAIN(ShelfTest)

#include "Shelf_test.moc"
