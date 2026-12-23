// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Evenings of shared worlds in somebody's Google Drive: what lies there is noise to everybody without the key, a cut
 *  costs one part, nothing half finished is ever offered, and nothing is deleted that somebody still needs.
 */
#include <QDataStream>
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

#include "FakeGoogle.h"
#include "portalaccount/Shelf.h"
#include "worldkeep/Vault.h"
#include "worldkeep/WorldSave.h"
#include "worldspace/Nbt.h"

using namespace PortalAccount;
using namespace WorldKeep;

namespace {

constexpr int kWait = 30'000;
const QString kWorld = QStringLiteral("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");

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

    FakeGoogle* google;
    QString name;
    QByteArray kept;
    QTemporaryDir dir;
    QNetworkAccessManager network;
    std::unique_ptr<GoogleDrive> drive;
    std::unique_ptr<Shelf> shelf;
};

const QStringList kBoth{ "ann", "mia" };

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
        QTRY_COMPARE_WITH_TIMEOUT(ann.shelf->status(kWorld).is, Shelf::Is::Waiting, kWait);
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
        QTRY_COMPARE_WITH_TIMEOUT(ann.shelf->status(kWorld).is, Shelf::Is::Waiting, kWait);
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

   private:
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
