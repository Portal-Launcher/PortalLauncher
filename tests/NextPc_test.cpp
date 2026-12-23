// SPDX-License-Identifier: GPL-3.0-only
#include <QBuffer>
#include <QImage>
#include <QJsonArray>
#include <QTest>

#include "minecraft/sync/SyncAccount.h"
#include "minecraft/sync/SyncRules.h"
#include "portalaccount/SavedPacks.h"
#include "wardrobe/SkinImports.h"
#include "wardrobe/WardrobeKept.h"

namespace Packs = PortalAccount::SavedPacks;
namespace Kept = Wardrobe::OnAccount;

namespace {

QByteArray skin(QRgb color)
{
    QImage image(64, 64, QImage::Format_ARGB32);
    image.fill(color);
    QByteArray out;
    QBuffer buffer(&out);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return out;
}

Sync::SharedValue shared(const QString& file, const QString& key, const QString& value)
{
    Sync::SharedValue one;
    one.file = file;
    one.key = key;
    one.value.value = value;
    return one;
}

QJsonObject entry(double played, double size = 1000, bool byItself = true)
{
    return { { "blob", QString(64, 'a') }, { "auto", byItself }, { "played", played }, { "size", size } };
}

}  // namespace

// What a player made on one PC, on its way to the next: the reckoning, without a launcher or a service.
class NextPcTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- the game's options

    void onlyWhatIsAboutThePlayerTravels()
    {
        using namespace Sync;
        QCOMPARE(OnAccount::fieldOf(Files::Options, "key_key.jump"), QString("key_key.jump"));
        QVERIFY(!OnAccount::fieldOf(Files::Options, "lang").isEmpty());
        QVERIFY(OnAccount::fieldOf(Files::Options, "renderDistance").isEmpty());
        QVERIFY(OnAccount::fieldOf(Files::Options, "touchscreen").isEmpty());
        QVERIFY(OnAccount::fieldOf(Files::Options, "lastServer").isEmpty());
        QVERIFY(OnAccount::fieldOf(Files::Sodium, WholeFileKey).isEmpty());
        QVERIFY(OnAccount::fieldOf(Files::Servers, WholeFileKey).isEmpty());

        const QJsonObject all = OnAccount::fields({ shared(Files::Options, "key_key.jump", "key.keyboard.space"), shared(Files::Options, "renderDistance", "32"),
                                                    shared(Files::Options, "lang", "de_de\nkey_key.jump:none") });
        QCOMPARE(all, (QJsonObject{ { "key_key.jump", "key.keyboard.space" } }));
    }

    void whatComesBackIsLookedAtFirst()
    {
        using namespace Sync;
        const QDateTime now = QDateTime::fromMSecsSinceEpoch(1'000'000).toUTC();
        const QJsonObject fields{ { "key_key.jump", "key.keyboard.a" }, { "renderDistance", "64" }, { "lang", 7 }, { "key_key.drop", "a\nb" }, { "future.kind", "x" } };
        const QJsonObject at{ { "key_key.jump", 9'000'000.0 } };
        const QList<SharedValue> got = OnAccount::values(fields, at, fields.keys(), "Laptop", now);
        QCOMPARE(got.size(), 1);
        QCOMPARE(got.first().key, QString("key_key.jump"));
        QCOMPARE(got.first().value.sourceId, AccountSource);
        // A clock that runs ahead does not win for ever.
        QCOMPARE(got.first().value.updatedAt, now);
    }

    void aNoCountsForThatValueOnly()
    {
        const QJsonObject here{ { "a", "1" }, { "b", "1" } };
        const QJsonObject there{ { "a", "1" }, { "b", "2" }, { "c", "3" } };
        QCOMPARE(Sync::OnAccount::differing(here, there, {}), (QStringList{ "b", "c" }));
        QCOMPARE(Sync::OnAccount::differing(here, there, QJsonObject{ { "b", "2" }, { "c", "0" } }), (QStringList{ "c" }));
    }

    void serversAreAddedAndNeverTakenOff()
    {
        ServersDat::Entry open;
        open.name = "Friends";
        open.address = "Play.Example.net";
        ServersDat::Entry hidden;
        hidden.name = "Secret";
        hidden.address = "192.0.2.7";
        hidden.hidden = true;
        const QJsonObject all = Sync::OnAccount::serverFields({ open, hidden }, { "old.example.net", "play.example.net" });
        QCOMPARE(all.keys(), (QStringList{ "old.example.net", "play.example.net" }));
        QVERIFY(all.value("old.example.net").isNull());

        QJsonObject changed = all;
        changed.insert("other.example.net", QJsonObject{ { "address", "elsewhere.example.net" }, { "name", "Not what it says" } });
        const QList<ServersDat::Entry> add = Sync::OnAccount::serversToAdd(changed);
        QCOMPARE(add.size(), 1);
        QCOMPARE(add.first().address, QString("Play.Example.net"));
    }

    // ---- instances saved by themselves

    void savesWhatIsPlayed()
    {
        const qint64 now = 1'000 * Packs::kDay;
        QList<Packs::Instance> all{ { "once", now, 600 }, { "long ago", now - 61 * Packs::kDay, 90'000 }, { "never", 0, 90'000 }, { "some", now, 7'200 }, { "most", now - Packs::kDay, 80'000 } };
        const QList<Packs::Instance> worth = Packs::worthSaving(all, now);
        QCOMPARE(worth.size(), 2);
        QCOMPARE(worth.first().id, QString("most"));
        for (int i = 0; i < 40; ++i)
            all.append({ QString::number(i), now, 10'000 });
        QCOMPARE(Packs::worthSaving(all, now).size(), Packs::kMost);
    }

    void firstRoundsAreSpread()
    {
        QSet<qint64> hours;
        for (int i = 0; i < 200; ++i) {
            const qint64 at = Packs::firstRound(QString::number(i), 5'000);
            QVERIFY(at >= 5'000 && at < 5'000 + 7 * Packs::kDay);
            QCOMPARE(at, Packs::firstRound(QString::number(i), 5'000));
            QVERIFY(Packs::firstRound(QString::number(i), 0, 3) < 3 * Packs::kDay);
            hours.insert(at);
        }
        QVERIFY(hours.size() > 80);
    }

    void aMarkChangesWithWhatItIsMadeOf()
    {
        const QString mark = Packs::mark({ "mods/a.jar 1", "mods/b.jar 2" }, "1.21.1", "fabric", "0.16");
        QCOMPARE(Packs::mark({ "mods/b.jar 2", "mods/a.jar 1" }, "1.21.1", "fabric", "0.16"), mark);
        QVERIFY(Packs::mark({ "mods/b.jar 3", "mods/a.jar 1" }, "1.21.1", "fabric", "0.16") != mark);
        QVERIFY(Packs::mark({ "mods/a.jar 1", "mods/b.jar 2" }, "1.21.1", "fabric", "0.17") != mark);
    }

    void dropsOnlyWhatItSavedItself()
    {
        const qint64 now = 1'000 * Packs::kDay;
        QJsonObject all{ { "hand", entry(1, 1000, false) }, { "gone", entry(2) }, { "just gone", entry(3) }, { "not mine", entry(4) } };
        const QJsonObject mine{ { "hand", "1" }, { "gone", "2" }, { "just gone", "3" } };
        const QJsonObject since{ { "hand", 1.0 }, { "gone", static_cast<double>(now - 31 * Packs::kDay) }, { "just gone", static_cast<double>(now - Packs::kDay) } };
        QCOMPARE(Packs::toDrop(all, mine, since, now), QStringList{ "gone" });
        QCOMPARE(Packs::roomTaken(all), qint64(3000));
    }

    // ---- the wardrobe

    void theSameSkinIsOneSkin()
    {
        const auto free = [](const QString&) { return false; };
        const QString pic = Wardrobe::pictureDigest(skin(qRgba(200, 30, 30, 255)));
        QCOMPARE(Kept::freshSkinId(pic, "Mine", free), Kept::freshSkinId(pic, "Other name", free));
        const QString first = Kept::freshSkinId(pic, "Mine", free);
        const auto taken = [&first](const QString& id) { return id == first; };
        const QString copy = Kept::freshSkinId(pic, "Mine copy", taken);
        QVERIFY(copy != first);
        QCOMPARE(copy, Kept::freshSkinId(pic, "Mine Copy", taken));
        QCOMPARE(Kept::skinOf(Kept::skinField(first)), first);
        QVERIFY(Kept::outfitOf(Kept::skinField(first)).isEmpty());
    }

    void aPictureIsWhatItSays()
    {
        const QByteArray red = skin(qRgba(200, 30, 30, 255));
        const QByteArray blue = skin(qRgba(30, 30, 200, 255));
        const QString redPic = Wardrobe::pictureDigest(red);
        const QString bluePic = Wardrobe::pictureDigest(blue);
        const QByteArray both = Kept::bundle({ { redPic, red }, { bluePic, blue } });
        QCOMPARE(Kept::pictureIn(both, bluePic), blue);
        QCOMPARE(Kept::pictureIn(red, redPic), red);
        QVERIFY(Kept::pictureIn(red, bluePic).isEmpty());
        QVERIFY(Kept::pictureIn(Kept::bundle({ { redPic, blue } }), redPic).isEmpty());
        QVERIFY(Kept::pictureIn("not a file of ours", redPic).isEmpty());
        QVERIFY(Kept::pictureIn("{\"format\":2,\"pictures\":{}}", redPic).isEmpty());
    }

    void favouritesAlwaysGoAlong()
    {
        QList<Kept::Skin> all;
        for (int i = 0; i < 10; ++i)
            all.append({ QString::number(i), i == 0 || i == 9, i });
        QStringList chosen = Kept::chosen(all, 3);
        chosen.sort();
        QCOMPARE(chosen, (QStringList{ "0", "7", "8", "9" }));
    }

    void leavesANewerPortalsSkinsAlone()
    {
        QVERIFY(Kept::readable(Kept::gone()));
        QVERIFY(Kept::readable(QJsonObject{ { "name", "Steve" }, { "pic", "x" } }));
        QVERIFY(!Kept::readable(QJsonObject{ { "name", "Steve" }, { "model3d", "x" } }));
        QVERIFY(!Kept::readable(QJsonValue("text")));
    }
};

QTEST_GUILESS_MAIN(NextPcTest)

#include "NextPc_test.moc"
