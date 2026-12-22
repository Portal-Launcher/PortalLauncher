// SPDX-License-Identifier: GPL-3.0-only
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QTimeZone>
#include <QUuid>

#include "PlayStats.h"
#include "lifetime/Hands.h"
#include "lifetime/Ledger.h"
#include "lifetime/Traits.h"
#include "portalaccount/AccountSync.h"

using namespace Portal;
using namespace Portal::Lifetime;

namespace {

const QString kMe = QStringLiteral("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
const QString kSister = QStringLiteral("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
constexpr qint64 kHour = 3600;
constexpr qint64 kDay = 24 * kHour * 1000;
// 1 June 2024, noon UTC.
constexpr qint64 kThen = 1717243200000;

QTimeZone utc()
{
    return QTimeZone::utc();
}

Session played(const QString& instance, int day, qint64 seconds, const QString& player = kMe, qint64 on = 0, qint64 off = 0)
{
    return { instance, {}, kThen + day * kDay, seconds, player, on, off };
}

Seen instance(const QString& id, qint64 counter, const QString& name = {}, const QString& pack = {}, const QSet<QString>& worlds = {})
{
    // The launcher's own ID for an instance is a UUID, and a file that says anything else is not believed.
    return { id, QUuid::createUuidV5(QUuid(), id).toString(QUuid::WithoutBraces), {}, -1, {}, counter, name.isEmpty() ? id : name, pack, worlds };
}

// An instance that has been told what it is, as the settings keep it.
void told(Seen& seen, const QList<Mark>& marks)
{
    for (const Mark& mark : marks) {
        if (mark.instance == seen.instance) {
            seen.origin = mark.origin;
            seen.undated = mark.undated;
            seen.owner = mark.owner;
        }
    }
}

Ledger fresh(const QStringList& players = { kMe }, const QString& machine = QStringLiteral("pc"))
{
    Ledger out;
    out.onMachine(machine);
    out.setPlayers(players);
    return out;
}

Life lifeIn(const Ledger& ledger, const QString& player = kMe)
{
    return lifeOf(ledger.shares(player, utc(), false).values());
}

// What two PCs know, by way of the account.
Life together(const Ledger& a, const Ledger& b)
{
    QList<Share> shares;
    for (const Ledger* one : { &a, &b }) {
        const QHash<QString, Share> own = one->shares(kMe, utc(), true);
        for (const Share& share : own)
            shares.append(Share::fromJson(QJsonDocument::fromJson(QJsonDocument(share.toJson()).toJson()).object()));
    }
    return lifeOf(shares);
}

}  // namespace

class LifetimeTest : public QObject {
    Q_OBJECT

   private slots:
    void whatWasThereBeforeTheHistoryCountsOnce()
    {
        Ledger ledger = fresh();
        QVERIFY(ledger.add(played("a", 0, 2 * kHour)));
        ledger.look({ instance("a", 50 * kHour) }, kThen + kDay);
        const Life life = lifeIn(ledger);
        QCOMPARE(life.total, 50 * kHour);
        QCOMPARE(life.dated, 2 * kHour);
        QCOMPARE(life.undated, 48 * kHour);
    }

    void theSameSessionTwiceIsOnce()
    {
        Ledger ledger = fresh();
        QVERIFY(ledger.add(played("a", 0, kHour)));
        QVERIFY(!ledger.add(played("a", 0, kHour)));
        QVERIFY(ledger.add(played("a", 0, 2 * kHour)));
        ledger.look({ instance("a", 2 * kHour) }, kThen);
        QCOMPARE(lifeIn(ledger).total, 2 * kHour);
    }

    void aCopyAddsNothing()
    {
        Ledger ledger = fresh();
        Seen original = instance("a", 40 * kHour);
        told(original, ledger.look({ original }, kThen));
        // Copied with its play time: the settings go along, under an ID of its own.
        Seen copy = original;
        copy.instance = QStringLiteral("a-copy");
        copy.uuid = QStringLiteral("another");
        told(copy, ledger.look({ original, copy }, kThen));
        QCOMPARE(lifeIn(ledger).total, 40 * kHour);
        // Both are played on.
        ledger.add(played("a", 1, 3 * kHour));
        ledger.add(played("a-copy", 2, 5 * kHour));
        original.counter = 43 * kHour;
        copy.counter = 45 * kHour;
        ledger.look({ original, copy }, kThen + 3 * kDay);
        QCOMPARE(lifeIn(ledger).total, 48 * kHour);
        // Copied without its play time.
        Seen bare = original;
        bare.instance = QStringLiteral("a-bare");
        bare.counter = 0;
        ledger.look({ original, copy, bare }, kThen + 3 * kDay);
        QCOMPARE(lifeIn(ledger).total, 48 * kHour);
    }

    void aFolderCopiedByHandAddsNothing()
    {
        Ledger ledger = fresh();
        ledger.add(played("a", 0, 4 * kHour));
        Seen original = instance("a", 30 * kHour);
        // Before Portal ever told it what it is: only the launcher's own ID says so.
        Seen copy = original;
        copy.instance = QStringLiteral("a (2)");
        copy.counter = 28 * kHour;
        ledger.look({ original, copy }, kThen);
        QCOMPARE(lifeIn(ledger).total, 30 * kHour);
    }

    void anOldCopyIsKnownByWhereItsCounterStarts()
    {
        Ledger ledger = fresh();
        ledger.add(played("a", 0, 5 * kHour));
        ledger.add(played("a", 1, 5 * kHour));
        // Copied after the first session, when the counter stood at 25 hours, and given another name.
        ledger.look({ instance("a", 30 * kHour, "Skies", "modrinth:abc"), instance("b", 25 * kHour, "My skies", "modrinth:abc") }, kThen + kDay);
        QCOMPARE(lifeIn(ledger).total, 30 * kHour);
        QVERIFY(ledger.doubts().isEmpty());
    }

    void aCopyPlayedLongerThanItsOriginalIsKnownToo()
    {
        Ledger ledger = fresh();
        ledger.add(played("a", 0, 5 * kHour));
        ledger.add(played("a", 1, 5 * kHour));
        ledger.add(played("b", 2, 20 * kHour));
        // Twenty hours from before, ten here, and twenty more in the copy that was made after the first five.
        ledger.look({ instance("a", 30 * kHour, "Skies", "modrinth:abc"), instance("b", 45 * kHour, "My skies", "modrinth:abc") }, kThen + 3 * kDay);
        QCOMPARE(lifeIn(ledger).total, 50 * kHour);
        QVERIFY(ledger.doubts().isEmpty());
    }

    void whatOnlyLooksLikeACopyIsAsked()
    {
        Ledger ledger = fresh();
        ledger.look({ instance("a", 30 * kHour, "Skies"), instance("b", 12 * kHour, "Skies copy") }, kThen);
        QCOMPARE(lifeIn(ledger).total, 30 * kHour);
        QCOMPARE(ledger.doubts().size(), 1);
        QCOMPARE(ledger.doubts().first().seconds, 12 * kHour);
        QVERIFY(ledger.countDoubt("b").has_value());
        QCOMPARE(lifeIn(ledger).total, 42 * kHour);
        QVERIFY(ledger.doubts().isEmpty());
        ledger.look({ instance("a", 30 * kHour, "Skies"), instance("b", 12 * kHour, "Skies copy") }, kThen + kDay);
        QCOMPARE(lifeIn(ledger).total, 42 * kHour);
    }

    void deletingAnInstanceDeletesNoHours()
    {
        Ledger ledger = fresh();
        ledger.add(played("a", 0, 2 * kHour));
        ledger.look({ instance("a", 20 * kHour), instance("b", 3 * kHour) }, kThen);
        const qint64 before = lifeIn(ledger).total;
        ledger.look({ instance("b", 3 * kHour) }, kThen + kDay);
        QCOMPARE(lifeIn(ledger).total, before);
        QCOMPARE(before, 23 * kHour);
    }

    void aBackupPutBackAddsNothing()
    {
        Ledger ledger = fresh();
        ledger.add(played("a", 0, 2 * kHour));
        Seen a = instance("a", 20 * kHour);
        told(a, ledger.look({ a }, kThen));
        Seen old = a;
        ledger.add(played("a", 3, 6 * kHour));
        a.counter = 26 * kHour;
        ledger.look({ a }, kThen + 4 * kDay);
        QCOMPARE(lifeIn(ledger).total, 26 * kHour);
        // The folder as it was, under another name, and then in its old place.
        old.instance = QStringLiteral("a-restored");
        ledger.look({ old }, kThen + 5 * kDay);
        old.instance = QStringLiteral("a");
        ledger.look({ old }, kThen + 6 * kDay);
        QCOMPARE(lifeIn(ledger).total, 26 * kHour);
    }

    void twoPcsCountAnInstanceThatMovedOnce()
    {
        Ledger home = fresh();
        home.add(played("a", 0, 4 * kHour));
        Seen a = instance("a", 100 * kHour);
        told(a, home.look({ a }, kThen));
        // Exported with its play time, imported on the laptop and played there.
        PlayStats stats;
        stats.totalSeconds = a.counter;
        stats.lastLaunch = kThen;
        stats.origin = a.origin;
        stats.undated = a.undated;
        stats.owner = a.owner;
        const std::optional<PlayStats> read = PlayStats::fromJson(stats.toJson(), kThen + kDay);
        QVERIFY(read.has_value());
        Ledger laptop = fresh({ kMe }, QStringLiteral("laptop"));
        Seen there{ QStringLiteral("moved"), QStringLiteral("new"), read->origin, read->undated, read->owner, read->totalSeconds, QStringLiteral("a"), {}, {} };
        laptop.look({ there }, kThen + kDay);
        laptop.add(played("moved", 2, 7 * kHour));
        there.counter += 7 * kHour;
        laptop.look({ there }, kThen + 3 * kDay);
        home.add(played("a", 4, 1 * kHour));
        QCOMPARE(together(home, laptop).total, 108 * kHour);
        // Telling it twice changes nothing.
        QHash<QString, Share> shares = home.shares(kMe, utc(), true);
        const Share once = shares.cbegin().value();
        QCOMPARE(Share::merged(once, once), once);
    }

    void somebodyElsesPackBringsTheirHoursToNobody()
    {
        Ledger ledger = fresh();
        Seen theirs{ QStringLiteral("gift"), QStringLiteral("u"), QStringLiteral("cafe"), 300 * kHour, ownerTag(kSister), 300 * kHour, QStringLiteral("Gift"), {}, {} };
        ledger.look({ theirs }, kThen);
        QCOMPARE(lifeIn(ledger).total, 0);
        ledger.add(played("gift", 1, 2 * kHour));
        theirs.counter += 2 * kHour;
        const QList<Mark> marks = ledger.look({ theirs }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(ledger).total, 2 * kHour);
        // And it goes on saying whose they are.
        QVERIFY(marks.isEmpty());
        // A file from before Portal wrote that down is asked about.
        Seen unknown{ QStringLiteral("old"), QStringLiteral("v"), kUnknownOrigin, -1, {}, 80 * kHour, QStringLiteral("Old zip"), {}, {} };
        ledger.look({ theirs, unknown }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(ledger).total, 2 * kHour);
        QCOMPARE(ledger.doubts().size(), 1);
        QVERIFY(ledger.countDoubt("old").has_value());
        QCOMPARE(lifeIn(ledger).total, 82 * kHour);
    }

    void anExportedFileSaysNoName()
    {
        PlayStats stats;
        stats.totalSeconds = kHour;
        stats.origin = QStringLiteral("abc123");
        stats.owner = ownerTag(kMe);
        QVERIFY(!stats.toJson().contains(kMe.toUtf8()));
        // Without an owner it is somebody's, not this player's.
        const auto read = PlayStats::fromJson(R"({"format":1,"totalSeconds":3600,"origin":"abc123","undated":99999999})", kThen);
        QVERIFY(read.has_value());
        QCOMPARE(read->owner, QStringLiteral("-"));
        QCOMPARE(read->undated, kHour);
    }

    void aWorldBringsWhatWasPlayedElsewhere()
    {
        Ledger ledger = fresh();
        ledger.look({ instance("a", 10 * kHour) }, kThen);
        const QString origin = ledger.originOf("a");
        // 200 hours on its clock, of which this instance can account for ten.
        const WorldSeen old{ "w1", kMe, 200 * kHour, kThen - 900 * kDay, kThen - kDay, { { "mined", 5000 } } };
        ledger.look(origin, { old }, kThen);
        QCOMPARE(lifeIn(ledger).total, 200 * kHour);
        // The same world in a copy of the instance, and in a backup: still once, and its counts too.
        ledger.look({ instance("a", 10 * kHour), instance("b", 0) }, kThen);
        ledger.look(ledger.originOf("b"), { old }, kThen);
        QCOMPARE(lifeIn(ledger).total, 200 * kHour);
        QCOMPARE(lifeIn(ledger).counts.value("mined"), 5000.0);
        // Played on here: the history has it, the world's clock adds nothing.
        ledger.add(played("a", 1, 3 * kHour));
        WorldSeen later = old;
        later.clock += 3 * kHour;
        ledger.look(origin, { later }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(ledger).total, 203 * kHour);
    }

    void aClockThatRanTooFastAddsNothing()
    {
        Ledger ledger = fresh();
        ledger.look({ instance("a", 0) }, kThen);
        ledger.add(played("a", 1, kHour));
        // Begun here after Portal knew the instance, with /tick rate ten times as fast.
        ledger.look(ledger.originOf("a"), { { "w", kMe, 10 * kHour, kThen + kDay, kThen + kDay + kHour * 1000, {} } }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(ledger).total, kHour);
    }

    void aWorldOlderThanItsYearsIsCut()
    {
        Ledger ledger = fresh();
        ledger.look({ instance("a", 0) }, kThen);
        // 500 hours between a Monday and a Tuesday.
        ledger.look(ledger.originOf("a"), { { "w", kMe, 500 * kHour, kThen - 2 * kDay, kThen - kDay, {} } }, kThen);
        QCOMPARE(lifeIn(ledger).total, 25 * kHour);
    }

    void minecraftsOwnFolderGoesOnByItsClock()
    {
        Ledger ledger = fresh();
        WorldSeen world{ "w", kMe, 90 * kHour, kThen - 900 * kDay, kThen, {} };
        ledger.look("minecraft-folder", { world }, kThen, true);
        QCOMPARE(lifeIn(ledger).total, 90 * kHour);
        world.clock += 5 * kHour;
        ledger.look("minecraft-folder", { world }, kThen + kDay, true);
        QCOMPARE(lifeIn(ledger).total, 95 * kHour);
    }

    void twoGamesAtOnceAreOneEvening()
    {
        Ledger ledger = fresh();
        ledger.add({ "a", {}, kThen, 3 * kHour, kMe, 0, 0 });
        ledger.add({ "b", {}, kThen + kHour * 1000, 3 * kHour, kMe, 0, 0 });
        ledger.look({ instance("a", 3 * kHour), instance("b", 3 * kHour) }, kThen);
        QCOMPARE(lifeIn(ledger).total, 4 * kHour);
    }

    void hoursBelongToWhoPlayedThem()
    {
        Ledger ledger = fresh({ kMe, kSister });
        ledger.add(played("a", 0, 2 * kHour, kMe));
        ledger.add(played("a", 1, 5 * kHour, kSister));
        ledger.add(played("a", 2, 1 * kHour, {}));
        ledger.look({ instance("a", 28 * kHour) }, kThen);
        QCOMPARE(lifeIn(ledger, kMe).total, 2 * kHour);
        QCOMPARE(lifeIn(ledger, kSister).total, 5 * kHour);
        // Twenty on the counter from before, and one nobody noted.
        QCOMPARE(ledger.unnamed(), 21 * kHour);
        ledger.nameUnnamed(kMe);
        QCOMPARE(lifeIn(ledger, kMe).total, 23 * kHour);
        QCOMPARE(lifeIn(ledger, kSister).total, 5 * kHour);
        QCOMPARE(ledger.unnamed(), 0);
    }

    void aCopiedDataFolderIsNotASecondLife()
    {
        Ledger home = fresh();
        home.add(played("a", 0, 10 * kHour));
        home.look({ instance("a", 60 * kHour) }, kThen);
        // The whole data folder goes to a new PC, and both are played on.
        Ledger moved;
        QVERIFY(moved.read(home.toBytes()));
        moved.onMachine("new pc");
        QVERIFY(moved.pc() != home.pc());
        moved.add(played("a", 5, 2 * kHour));
        home.add(played("a", 6, 3 * kHour));
        QHash<QString, Share> known = home.shares(kMe, utc(), true);
        const QHash<QString, Share> there = moved.shares(kMe, utc(), true);
        QCOMPARE(there.size(), 2);
        for (auto it = there.cbegin(); it != there.cend(); ++it)
            known.insert(it.key(), known.contains(it.key()) ? Share::merged(known.value(it.key()), it.value()) : it.value());
        QCOMPARE(lifeOf(known.values()).total, 65 * kHour);
    }

    void whatWasForgottenIsNotToldAgain()
    {
        Ledger ledger = fresh();
        ledger.add(played("a", 0, 10 * kHour));
        ledger.look({ instance("a", 60 * kHour) }, kThen);
        ledger.look(ledger.originOf("a"), { { "w", kMe, 300 * kHour, kThen - 900 * kDay, kThen, { { "mined", 10 } } } }, kThen);
        const Share before = ledger.shares(kMe, utc(), true).value(ledger.pc());
        ledger.forget(kMe, kThen + 2 * kDay);
        ledger.add(played("a", 3, 1 * kHour));
        const Share after = ledger.shares(kMe, utc(), true).value(ledger.pc());
        QCOMPARE(lifeOf({ after }).total, kHour);
        QVERIFY(lifeOf({ after }).counts.isEmpty());
        // An old telling does not bring it back; on this PC the player still has it.
        QCOMPARE(Share::merged(before, after), after);
        QCOMPARE(lifeIn(ledger).total, 301 * kHour);
    }

    void itReadsWhatItWrote()
    {
        Ledger ledger = fresh({ kMe, kSister });
        ledger.add(played("a", 0, 2 * kHour, kMe, 6000, 600));
        ledger.add(played("b", 1, 2 * kHour, {}));
        ledger.look({ instance("a", 9 * kHour, "Skies"), instance("b", 5 * kHour, "Skies copy"), instance("ü", kHour) }, kThen);
        ledger.look(ledger.originOf("a"), { { "w", kSister, kHour, kThen - kDay, kThen, { { "walked", 1e8 } } } }, kThen);
        ledger.dated(kMe, kThen - 700 * kDay, "nether");
        ledger.forget(kSister, kThen);
        Ledger again;
        QVERIFY(again.read(ledger.toBytes()));
        QVERIFY(again == ledger);
        for (const char* bad : { "", "{}", "[]", "{\"format\":2,\"sessions\":[]}", "{\"format\":1}", "half a fi" }) {
            Ledger kept = ledger;
            QVERIFY(!kept.read(bad));
            QVERIFY(kept == ledger);
        }
        const Share share = ledger.shares(kMe, utc(), true).value(ledger.pc());
        QCOMPARE(Share::fromJson(share.toJson()), share);
    }

    void yearsAndFirsts()
    {
        Ledger ledger = fresh();
        // Over New Year's Eve, an hour on each side.
        const qint64 newYear = QDateTime(QDate(2025, 1, 1), QTime(0, 0), utc()).toMSecsSinceEpoch();
        ledger.add({ "a", {}, newYear - kHour * 1000, 2 * kHour, kMe, 0, 0 });
        ledger.dated(kMe, 5, "nether");  // a clock in 1970
        ledger.dated(kMe, kThen - 400 * kDay, "nether");
        ledger.dated(kMe, kThen - 500 * kDay, "nether");
        const Life life = lifeIn(ledger);
        QCOMPARE(life.years.value(2024), kHour);
        QCOMPARE(life.years.value(2025), kHour);
        QCOMPARE(life.firsts.value("nether"), kThen - 500 * kDay);
        QCOMPARE(life.since, kThen - 500 * kDay);
    }

    void copyNames_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("copy");
        QTest::newRow("copy") << "Skies copy" << true;
        QTest::newRow("bracket") << "Skies (2)" << true;
        QTest::newRow("copy of") << "Copy of Skies" << true;
        QTest::newRow("version") << "Skies v2" << true;
        QTest::newRow("sequel") << "Skies of Fire" << false;
        QTest::newRow("same") << "Skies" << false;
    }
    void copyNames()
    {
        QFETCH(QString, name);
        QTEST(copyName(name, "Skies"), "copy");
    }

    // ---- hands on and off

    void fishingWithAFarmIsAway()
    {
        Hands hands;
        qint64 at = 0;
        // Ten minutes played, forty with the hands off, ten played.
        const auto look = [&hands, &at](int minutes, bool touching) {
            for (int i = 0; i < minutes * 4; ++i) {
                at += Hands::kLookEvery;
                static qint64 untouched = 0;
                untouched = touching ? 0 : untouched + Hands::kLookEvery;
                hands.look(at, Hands::kLookEvery, true, untouched);
            }
        };
        look(10, true);
        look(40, false);
        look(10, true);
        hands.settle(at);
        const Hands::Piece all = hands.take(0, at);
        // Away until the moment something was touched again, which is one look later.
        QCOMPARE(all.off, 40 * 60 * 1000 + Hands::kLookEvery);
        QCOMPARE(all.on + all.off, 60 * 60 * 1000);
    }

    void readingAQuestBookIsPlaying()
    {
        Hands hands;
        qint64 at = 0;
        // One click every four minutes.
        for (int i = 1; i <= 80; ++i) {
            at += Hands::kLookEvery;
            hands.look(at, Hands::kLookEvery, true, (i % 16) * Hands::kLookEvery);
        }
        hands.settle(at);
        const Hands::Piece all = hands.take(0, at);
        QCOMPARE(all.off, 0);
        QCOMPARE(all.on, at);
    }

    void anotherWindowIsAwayAndSleepIsNothing()
    {
        Hands hands;
        hands.look(15000, 15000, false, 0);
        // The PC slept for an hour.
        hands.look(3615000, 3600000, true, 0);
        const Hands::Piece all = hands.take(0, 3615000);
        QCOMPARE(all.on, 0);
        QCOMPARE(all.off, 15000);
    }

    // ---- what a profile speaks of

    void standingOutIsByTheHour()
    {
        // An angler with twenty hours stands out in fish, whatever their few blocks say.
        const QStringList found = standOut({ { "fished", 400 }, { "mined", 2000 }, { "deaths", 9000 } }, 20, 3);
        QCOMPARE(found.value(0), QStringLiteral("fished"));
        QVERIFY(!found.contains("deaths"));
        QVERIFY(standOut({ { "fished", 3 } }, 1, 3).isEmpty());
    }

    void creativeIsBuildingAndNotAFeat()
    {
        GameStats::Place place;
        place.kind = QStringLiteral("world");
        place.mode = QStringLiteral("creative");
        place.totals = { { "mined", 9000 }, { "placed", 4000 } };
        place.custom = { { "minecraft:fly_one_cm", 1e9 }, { "minecraft:aviate_one_cm", 1e9 } };
        const QHash<QString, double> creative = traitsOf(place);
        QCOMPARE(creative.size(), 1);
        QCOMPARE(creative.value("placed"), 4000.0);
        place.mode = QStringLiteral("survival");
        QCOMPARE(traitsOf(place).value("flown"), 1e9);
    }

    void aWorldIsKnownByItsSeedAndItsFirstDay()
    {
        QCOMPARE(lineageOf(42, kThen, "World"), lineageOf(42, kThen, "World backup"));
        QVERIFY(lineageOf(42, kThen, "World") != lineageOf(42, kThen + kDay, "World"));
        QVERIFY(lineageOf(0, 0, "World").isEmpty());
    }

    void theCardFitsTheService()
    {
        Life life;
        life.total = 4000 * kHour;
        life.since = kThen;
        for (int year = 2011; year < 2027; ++year)
            life.years.insert(year, 250 * kHour);
        for (const char* trait : { "mined", "placed", "crafted", "walked", "flown", "sailed", "ridden", "swum", "killed", "fished", "bred", "traded", "enchanted", "slept", "jumped", "raids", "advancements", "deaths" })
            life.counts.insert(trait, 9.1e14);
        for (int i = 0; i < 60; ++i) {
            const QString pack = QStringLiteral("curseforge:%1").arg(1000000 + i);
            life.packs.insert(pack, (i + 1) * kHour);
            life.packCounts.insert(pack, life.counts);
        }
        for (const char* first : { "world", "diamonds", "nether", "end", "dragon", "elytra", "wither", "beacon", "netherite" })
            life.firsts.insert(first, kThen);
        const QJsonObject card = cardOf(life);
        QVERIFY(QJsonDocument(card).toJson(QJsonDocument::Compact).size() <= 6 * 1024);
        QCOMPARE(card.value("packs").toArray().size(), 12);
        QCOMPARE(card.value("firsts").toArray().size(), 8);
        QVERIFY(cardOf({}).isEmpty());
    }

    // ---- the account emptied it

    void anEmptiedDocumentStaysEmptied()
    {
        PortalAccount::Kept here;
        here.values = { { "pc", 1 } };
        here.at = { { "pc", 5 } };
        const PortalAccount::Kept there = PortalAccount::Kept::read(QJsonObject{ { "cleared", 9e11 } });
        QCOMPARE(there.cleared, 9e11);
        const PortalAccount::Merged merged = PortalAccount::mergeKept(here, there);
        // Every PC hears of it, also after the next one has written to it.
        QCOMPARE(PortalAccount::Kept::read(merged.result.json()).cleared, 9e11);
    }
};

QTEST_GUILESS_MAIN(LifetimeTest)

#include "Lifetime_test.moc"
