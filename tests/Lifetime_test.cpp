// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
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

// One folder's worlds.
void read(Ledger& ledger, const QString& origin, const QList<WorldSeen>& worlds, qint64 now, bool alone = false)
{
    ledger.look({ { origin, worlds, alone } }, now);
}

Life lifeIn(const Ledger& ledger, const QString& player = kMe)
{
    return lifeOf(ledger.shares(player, false));
}

// What two PCs know, by way of the account.
Life together(const Ledger& a, const Ledger& b)
{
    QHash<QString, Share> shares;
    for (const Ledger* one : { &a, &b }) {
        const QHash<QString, Share> own = one->shares(kMe, true);
        for (auto it = own.cbegin(); it != own.cend(); ++it)
            shares.insert(it.key(), Share::fromJson(QJsonDocument::fromJson(QJsonDocument(it->toJson()).toJson()).object()));
    }
    return lifeOf(shares);
}

}  // namespace

class LifetimeTest : public QObject {
    Q_OBJECT

   private slots:
    void profileExcludesWorldClocksAndImportedCounters()
    {
        Share share;
        share.months.insert(2024 * 12, kHour);
        share.months.insert(2199 * 12, 500 * kHour);
        share.origins.insert("instance", { 90 * kHour, 91 * kHour, kHour, kHour, true, "pack" });
        share.worlds.insert("world", { 900 * kHour, "pack", {} });
        const Share sent = Share::fromJson(share.sessionsOnly().toJson());
        const Life life = lifeOf({ { "pc", sent } });
        QCOMPARE(life.total, kHour);
        QCOMPARE(life.packs.value("pack"), kHour);
        QCOMPARE(share.worlds.value("world").brought, 900 * kHour);
    }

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

    void whatIsLeftOutComesOffTheLifeAndBackAgain()
    {
        Ledger ledger = fresh();
        ledger.add(played("main", 0, 5 * kHour, kMe, 4 * kHour, kHour));
        ledger.add(played("test", 1, 3 * kHour, kMe, 2 * kHour, kHour));
        ledger.add(played("gone", 40, 2 * kHour));
        ledger.look({ instance("main", 5 * kHour, {}, "modrinth:main"), instance("test", 3 * kHour, {}, "modrinth:test"), instance("gone", 2 * kHour) }, kThen + 41 * kDay);
        read(ledger, ledger.originOf("main"), { { "w1", kMe, kHour, kThen, kThen + kDay, { { "mined", 100 } }, {} } }, kThen + 41 * kDay);
        read(ledger, ledger.originOf("test"), { { "w2", kMe, kHour, kThen, kThen + kDay, { { "mined", 40 } }, {} } }, kThen + 41 * kDay);
        // As the launcher counts: what was played here, and nothing an instance or a world only says of itself.
        const auto counted = [&](const QSet<QString>& hidden) {
            QHash<QString, Share> shares = ledger.shares(kMe, false, hidden);
            for (Share& share : shares)
                share = share.sessionsOnly();
            return lifeOf(shares);
        };
        const Life whole = counted({});
        QCOMPARE(whole.total, 10 * kHour);
        const auto without = [&](const QSet<QString>& hidden) { return lifeWithout(whole, whole, counted(hidden)); };

        const Life less = without({ "test", "gone" });
        QCOMPARE(less.total, 5 * kHour);
        QCOMPARE(less.dated, 5 * kHour);
        QCOMPARE(less.on, 4 * kHour);
        QCOMPARE(less.off, kHour);
        QCOMPARE(less.months.size(), 1);
        QVERIFY(less.packs.contains("modrinth:main"));
        QVERIFY(!less.packs.contains("modrinth:test"));
        QCOMPARE(less.counts.value("mined"), 100.0);

        // Nothing was taken out of the record, so counting it again brings all of it.
        QCOMPARE(without({}).total, whole.total);
        QCOMPARE(without({}).counts, whole.counts);
        // More of this PC in the account than there is here stays.
        Life more = whole;
        more.dated += kHour;
        QCOMPARE(lifeWithout(more, whole, counted({ "test" })).total, 8 * kHour);
    }

    void aCopyThatIsLeftOutLeavesTheOriginalsWorlds()
    {
        Ledger ledger = fresh();
        Seen a = instance("a", 0);
        told(a, ledger.look({ a }, kThen));
        Seen copy = a;
        copy.instance = QStringLiteral("copy");
        copy.uuid = QUuid::createUuidV5(QUuid(), QStringLiteral("copy")).toString(QUuid::WithoutBraces);
        ledger.look({ a, copy }, kThen);
        ledger.add(played("a", 1, 2 * kHour));
        ledger.add(played("copy", 2, kHour));
        read(ledger, ledger.originOf("a"), { { "w", kMe, kHour, kThen, kThen + kDay, { { "mined", 7 } }, {} } }, kThen + 3 * kDay);
        const Life whole = lifeIn(ledger);
        const Life less = lifeWithout(whole, whole, lifeOf(ledger.shares(kMe, false, { "copy" })));
        QCOMPARE(less.dated, 2 * kHour);
        QCOMPARE(less.counts.value("mined"), 7.0);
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
        QVERIFY(ledger.countDoubt("b", 1000 * kHour).has_value());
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
        QHash<QString, Share> shares = home.shares(kMe, true);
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
        QVERIFY(ledger.countDoubt("old", 1000 * kHour).has_value());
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
        const WorldSeen old{ "w1", kMe, 200 * kHour, kThen - 900 * kDay, kThen - kDay, { { "mined", 5000 } }, {} };
        read(ledger, origin, { old }, kThen);
        QCOMPARE(lifeIn(ledger).total, 200 * kHour);
        // The same world in a copy of the instance, and in a backup: still once, and its counts too.
        ledger.look({ instance("a", 10 * kHour), instance("b", 0) }, kThen);
        read(ledger, ledger.originOf("b"), { old }, kThen);
        QCOMPARE(lifeIn(ledger).total, 200 * kHour);
        QCOMPARE(lifeIn(ledger).counts.value("mined"), 5000.0);
        // Played on here: the history has it, the world's clock adds nothing.
        ledger.add(played("a", 1, 3 * kHour));
        WorldSeen later = old;
        later.clock += 3 * kHour;
        read(ledger, origin, { later }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(ledger).total, 203 * kHour);
    }

    void aClockThatRanTooFastAddsNothing()
    {
        Ledger ledger = fresh();
        ledger.look({ instance("a", 0) }, kThen);
        ledger.add(played("a", 1, kHour));
        // Begun here after Portal knew the instance, with /tick rate ten times as fast.
        read(ledger, ledger.originOf("a"), { { "w", kMe, 10 * kHour, kThen + kDay, kThen + kDay + kHour * 1000, {}, {} } }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(ledger).total, kHour);
    }

    void aWorldOlderThanItsYearsIsCut()
    {
        Ledger ledger = fresh();
        ledger.look({ instance("a", 0) }, kThen);
        // 500 hours between a Monday and a Tuesday.
        read(ledger, ledger.originOf("a"), { { "w", kMe, 500 * kHour, kThen - 2 * kDay, kThen - kDay, {}, {} } }, kThen);
        QCOMPARE(lifeIn(ledger).total, 25 * kHour);
    }

    void minecraftsOwnFolderGoesOnByItsClock()
    {
        Ledger ledger = fresh();
        WorldSeen world{ "w", kMe, 90 * kHour, kThen - 900 * kDay, kThen, {}, {} };
        read(ledger, "minecraft-folder", { world }, kThen, true);
        QCOMPARE(lifeIn(ledger).total, 90 * kHour);
        world.clock += 5 * kHour;
        read(ledger, "minecraft-folder", { world }, kThen + kDay, true);
        QCOMPARE(lifeIn(ledger).total, 95 * kHour);
    }

    void worldsCopiedToANewInstanceAddNothing()
    {
        const WorldSeen world{ "w", kMe, 100 * kHour, kThen - 900 * kDay, kThen - kDay, {}, {} };
        // Whichever of the two is read first, and also when only the new one is.
        for (const bool together : { true, false }) {
            Ledger ledger = fresh();
            ledger.look({ instance("a", 100 * kHour), instance("b", 0) }, kThen);
            const Folder a{ ledger.originOf("a"), { world }, false }, b{ ledger.originOf("b"), { world }, false };
            if (together) {
                ledger.look({ b, a }, kThen);
            } else {
                ledger.look({ b }, kThen);
                QCOMPARE(ledger.perhaps(kMe), 100 * kHour);
            }
            QCOMPARE(lifeIn(ledger).total, 100 * kHour);
            if (together)
                QCOMPARE(ledger.perhaps(kMe), 0);
        }
    }

    void hoursThatMayCountAlreadyAreAsked()
    {
        Ledger ledger = fresh();
        // Sixty hours in an instance that no world explains, and a world that brings two hundred.
        ledger.look({ instance("a", 60 * kHour), instance("b", 0) }, kThen);
        read(ledger, ledger.originOf("b"), { { "w", kMe, 200 * kHour, kThen - 900 * kDay, kThen - kDay, {}, {} } }, kThen);
        QCOMPARE(lifeIn(ledger).total, 200 * kHour);
        QCOMPARE(ledger.perhaps(kMe), 60 * kHour);
        Ledger again;
        QVERIFY(again.read(ledger.toBytes()));
        QVERIFY(again == ledger);
        ledger.countPerhaps(kMe);
        QCOMPARE(lifeIn(ledger).total, 260 * kHour);
        QCOMPARE(ledger.perhaps(kMe), 0);
        // One last played years before the history began was not played in it: no question.
        Ledger dated = fresh();
        dated.add(played("a", 0, 60 * kHour));
        dated.look({ instance("a", 60 * kHour), instance("b", 0) }, kThen + 4 * kDay);
        read(dated, dated.originOf("b"), { { "w", kMe, 200 * kHour, kThen - 900 * kDay, kThen - 400 * kDay, {}, {} } }, kThen + 4 * kDay);
        QCOMPARE(dated.perhaps(kMe), 0);
        QCOMPARE(lifeIn(dated).total, 260 * kHour);
    }

    void worldsMovedOutOfOneInstanceAreAskedEachForItsOwnTime()
    {
        // A hundred hours in one world, then a hundred in the next, both in "a" and both moved to "b" since.
        const WorldSeen first{ "w1", kMe, 100 * kHour, kThen, kThen + 90 * kDay, {}, {} };
        const WorldSeen second{ "w2", kMe, 100 * kHour, kThen + 91 * kDay, kThen + 181 * kDay, {}, {} };
        for (const bool deleted : { false, true }) {
            Ledger ledger = fresh();
            for (int i = 0; i < 100; ++i)
                ledger.add(played("a", i < 50 ? i : 50 + i, 2 * kHour));
            if (deleted)
                ledger.look({ instance("b", 0) }, kThen + 200 * kDay);
            else
                ledger.look({ instance("a", 200 * kHour), instance("b", 0) }, kThen + 200 * kDay);
            read(ledger, ledger.originOf("b"), { first, second }, kThen + 200 * kDay);
            QCOMPARE(lifeIn(ledger).total, 200 * kHour);
            QCOMPARE(ledger.perhaps(kMe), 200 * kHour);
            // And no hour is asked about twice.
            read(ledger, ledger.originOf("b"), { { "w3", kMe, 40 * kHour, kThen, kThen + 181 * kDay, {}, {} } }, kThen + 200 * kDay);
            QCOMPARE(ledger.perhaps(kMe), 200 * kHour);
            QCOMPARE(lifeIn(ledger).total, 240 * kHour);
        }
        // Moved to Minecraft's own folder, and counted there.
        Ledger ledger = fresh();
        ledger.look({ instance("a", 300 * kHour) }, kThen);
        read(ledger, "minecraft-folder", { { "w", kMe, 300 * kHour, kThen - 900 * kDay, kThen, {}, {} } }, kThen, true);
        QCOMPARE(lifeIn(ledger).total, 300 * kHour);
        QCOMPARE(ledger.perhaps(kMe), 300 * kHour);
    }

    void aPackThatComesBackToAnotherPcAsksToo()
    {
        Ledger home = fresh();
        Seen mine = instance("a", 100 * kHour);
        told(mine, home.look({ mine }, kThen));
        // Lent to a friend, who played fifty hours, and imported on a laptop that never had it.
        Seen back = mine;
        back.instance = QStringLiteral("back");
        back.uuid = QStringLiteral("new");
        back.counter += 50 * kHour;
        Ledger laptop = fresh({ kMe }, QStringLiteral("laptop"));
        told(back, laptop.look({ back }, kThen + kDay));
        QCOMPARE(lifeIn(laptop).total, 100 * kHour);
        QCOMPARE(laptop.doubts().size(), 1);
        QCOMPARE(laptop.doubts().first().seconds, 50 * kHour);
        QCOMPARE(together(home, laptop).total, 100 * kHour);
        laptop.add(played("back", 2, 3 * kHour));
        back.counter += 3 * kHour;
        laptop.look({ back }, kThen + 3 * kDay);
        QCOMPARE(together(home, laptop).total, 103 * kHour);
        QVERIFY(laptop.countDoubt("back", 1000 * kHour).has_value());
        QCOMPARE(together(home, laptop).total, 153 * kHour);
    }

    void whatIsPlayedBeforeTheFirstLookIsWhatTheHistorySays()
    {
        // Two hours played and eight slept through, and the counter has all ten; or a clock set right by five years.
        for (const qint64 slept : { 8 * kHour, 43800 * kHour }) {
            Ledger ledger = fresh();
            ledger.add(played("a", 1, 2 * kHour));
            Seen a = instance("a", 2 * kHour + slept);
            a.first = 0;
            a.firstAt = kThen;
            ledger.look({ a }, kThen + 2 * kDay);
            QCOMPARE(lifeIn(ledger).total, 2 * kHour);
        }
        // What it came with is from before.
        Ledger ledger = fresh();
        ledger.add(played("a", 1, 2 * kHour));
        Seen a = instance("a", 30 * kHour);
        a.first = 20 * kHour;
        a.firstAt = kThen;
        ledger.look({ a }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(ledger).total, 22 * kHour);
        // Played before it appeared here, and on its counter already.
        Ledger late = fresh();
        late.add(played("a", 0, 5 * kHour));
        a.first = 20 * kHour;
        a.counter = 20 * kHour;
        a.firstAt = kThen + kDay;
        late.look({ a }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(late).total, 20 * kHour);
    }

    void aLostRecordIsNotASecondPc()
    {
        Ledger ledger;
        ledger.onMachine("pc", { "place" });
        ledger.setPlayers({ kMe });
        QCOMPARE(ledger.pc(), QStringLiteral("place"));
        // Another PC, and back: what was played under the first name stays there.
        ledger.onMachine("other", { "elsewhere" });
        ledger.onMachine("pc", { "place" });
        QVERIFY(ledger.pc() != QLatin1String("place"));
    }

    void anOldRecordAndTheAccountAreOneLife()
    {
        const auto ownIn = [](const Ledger& ledger) { return ledger.shares(kMe, true).value(ledger.pc()); };
        // The record as a backup has it, and what the account heard since: two months more, and 200 of the 500 hours from
        // before taken back.
        Ledger old = fresh();
        Seen a = instance("a", 500 * kHour);
        told(a, old.look({ a }, kThen));
        old.add(played("a", 1, 10 * kHour));
        Share account = ownIn(old);
        account.rev += 1;
        account.origins.begin()->undated = 300 * kHour;
        account.origins.begin()->counter = 340 * kHour;
        account.origins.begin()->dated = 40 * kHour;
        account.origins.begin()->mine = 40 * kHour;
        account.months[2024 * 12 + 6] = 30 * kHour;
        QCOMPARE(lifeOf({ { "pc", account } }).total, 340 * kHour);
        // Played on after the backup was put back.
        old.add(played("a", 90, 5 * kHour));
        const Share mine = ownIn(old);
        const Share both = Share::merged(mine, account);
        QCOMPARE(Share::merged(account, ownIn(old)), both);
        QCOMPARE(lifeOf({ { "pc", both } }).total, 345 * kHour);
        // From then on the record has the account's word for it, and goes on under a new name: what is played now is not
        // for a month the account has more of already.
        const QString before = old.pc();
        QVERIFY(old.catchUp(kMe, account));
        QVERIFY(old.pc() != before);
        QCOMPARE(Ledger::pcOf(old.pc()), before);
        QVERIFY(!old.catchUp(kMe, Share()));
        QCOMPARE(ownIn(old).rev, account.rev);
        const auto all = [&] {
            QHash<QString, Share> shares = old.shares(kMe, true);
            shares[before] = Share::merged(shares.value(before), account);
            return lifeOf(shares).total;
        };
        QCOMPARE(all(), 345 * kHour);
        QCOMPARE(lifeIn(old).total, 315 * kHour);
        old.add({ "a", {}, QDateTime(QDate(2024, 7, 20), QTime(12, 0), QTimeZone::UTC).toMSecsSinceEpoch(), 2 * kHour, kMe, 0, 0 });
        QCOMPARE(all(), 347 * kHour);
        // As the account does it: neither the later nor the larger wins, they are put together.
        const auto join = [](const QJsonValue& here, const QJsonValue& there) -> QJsonValue {
            return Share::merged(Share::fromJson(here.toObject()), Share::fromJson(there.toObject())).toJson();
        };
        PortalAccount::Kept here, there;
        here.values = { { "pc", mine.toJson() } };
        here.at = { { "pc", 9e11 } };
        there.values = { { "pc", account.toJson() } };
        there.at = { { "pc", 5e11 } };
        const PortalAccount::Merged merged = PortalAccount::mergeKept(here, there, join);
        QCOMPARE(lifeOf({ { "pc", Share::fromJson(merged.result.values.value("pc").toObject()) } }).total, 345 * kHour);
        QVERIFY(merged.sendThere);
        QCOMPARE(merged.takeHere, QStringList{ "pc" });
        // Heard and said, it is still.
        const PortalAccount::Merged again = PortalAccount::mergeKept(merged.result, merged.result, join);
        QVERIFY(!again.sendThere);
        QVERIFY(again.takeHere.isEmpty());
        // What was to be forgotten since the backup is forgotten by it too.
        Share emptied;
        emptied.from = kThen + 80 * kDay;
        QVERIFY(old.catchUp(kMe, emptied));
        QCOMPARE(lifeOf(old.shares(kMe, true)).total, 5 * kHour);
    }

    void aRestoredRecordOfTwoCountsNobodysHoursTwice()
    {
        // One of them has a later state in their account; what the other's has nobody can know here.
        Ledger old = fresh({ kMe, kSister });
        old.add(played("a", 0, 2 * kHour));
        old.add(played("a", 3, 4 * kHour, kSister));
        const QString before = old.pc();
        const Share sisters = old.shares(kSister, true).value(before);
        Share account = old.shares(kMe, true).value(before);
        account.months.first() += 6 * kHour;
        QVERIFY(old.catchUp(kMe, account));
        QHash<QString, Share> hers = old.shares(kSister, true);
        hers[before] = Share::merged(hers.value(before), sisters);
        QCOMPARE(lifeOf(hers).total, 4 * kHour);
    }

    void aLostRecordGoesOnUnderAllItsNames()
    {
        // Two names on one PC, as after a backup was put back; then the record is gone, and the history is read again.
        Ledger ledger = fresh();
        ledger.add(played("a", 0, 2 * kHour));
        Share account = ledger.shares(kMe, true).value(ledger.pc());
        account.months.first() += 6 * kHour;
        QVERIFY(ledger.catchUp(kMe, account));
        ledger.add(played("a", 2, 3 * kHour));
        const QHash<QString, Share> known = ledger.shares(kMe, true);
        QCOMPARE(known.size(), 2);
        Ledger again;
        again.onMachine("pc", ledger.names());
        again.setPlayers({ kMe });
        again.add(played("a", 0, 2 * kHour));
        again.add(played("a", 2, 3 * kHour));
        QHash<QString, Share> shares = again.shares(kMe, true);
        for (auto it = known.cbegin(); it != known.cend(); ++it)
            shares[it.key()] = Share::merged(shares.value(it.key()), *it);
        QCOMPARE(shares.size(), 2);
        QCOMPARE(lifeOf(shares).total, 5 * kHour);
        // Names of another PC are not taken over by one that has its own.
        const QString own = again.pc();
        again.onMachine("pc", { "stranger" });
        QCOMPARE(again.pc(), own);
    }

    void whatIsFoundUnderANewNameCounts()
    {
        const auto ahead = [](Ledger& ledger) {
            Share account = ledger.shares(kMe, true).value(ledger.pc());
            account.months.first() += 6 * kHour;
            return account;
        };
        const auto with = [](const Ledger& ledger, const QString& name, const Share& account) {
            QHash<QString, Share> shares = ledger.shares(kMe, true);
            shares[name] = Share::merged(account, shares.value(name));
            return lifeOf(shares).total;
        };
        // A world in Minecraft's own folder is played on after the record went on under a new name.
        Ledger ledger = fresh();
        ledger.add(played("a", 1, 2 * kHour));
        read(ledger, "minecraft-folder", { { "w", kMe, 100 * kHour, kThen - 900 * kDay, kThen, {}, {} } }, kThen, true);
        const QString before = ledger.pc();
        const Share account = ahead(ledger);
        QVERIFY(ledger.catchUp(kMe, account));
        QCOMPARE(with(ledger, before, account), 108 * kHour);
        read(ledger, "minecraft-folder", { { "w", kMe, 150 * kHour, kThen - 900 * kDay, kThen + 9 * kDay, {}, {} } }, kThen + 9 * kDay, true);
        QCOMPARE(with(ledger, before, account), 158 * kHour);
        // And a question that is answered after it.
        Ledger asked = fresh();
        Seen mine = instance("a", 40 * kHour);
        asked.add(played("b", 1, 2 * kHour));
        told(mine, asked.look({ mine }, kThen));
        Seen back = mine;
        back.instance = QStringLiteral("back");
        back.uuid = QStringLiteral("new");
        back.counter += 50 * kHour;
        asked.look({ mine, back }, kThen + kDay);
        const QString name = asked.pc();
        const Share known = ahead(asked);
        QVERIFY(asked.catchUp(kMe, known));
        QCOMPARE(with(asked, name, known), 48 * kHour);
        QVERIFY(asked.countDoubt("back", 50 * kHour).has_value());
        QCOMPARE(with(asked, name, known), 98 * kHour);
    }

    void aClosedNameStillSaysWhatOnlyItKnows()
    {
        // Played a hundred hours here, so it brought nothing; then this PC's record went back to before there was that
        // world. The copy of it on another PC brought all of them.
        Share here;
        here.worlds.insert("w", { 0, {}, {} });
        here.months.insert(2024 * 12 + 5, 100 * kHour);
        here.closed = true;
        Share later;
        Share laptop;
        laptop.worlds.insert("w", { 100 * kHour, {}, {} });
        QCOMPARE(lifeOf({ { "pc", here }, { "pc-1", later }, { "laptop", laptop } }).total, 100 * kHour);
        // What this PC says now goes before what it said then.
        later.worlds.insert("w", { 30 * kHour, {}, {} });
        QCOMPARE(lifeOf({ { "pc", here }, { "pc-1", later }, { "laptop", laptop } }).total, 130 * kHour);
        QCOMPARE(lifeOf({ { "pc", here }, { "pc-1", later } }).pcs, 1);
    }

    void aRecordOlderThanItsNamesTakesThem()
    {
        Ledger ledger = fresh();
        ledger.add(played("a", 0, 2 * kHour));
        const QByteArray old = ledger.toBytes();
        Share account = ledger.shares(kMe, true).value(ledger.pc());
        account.months.first() += 6 * kHour;
        QVERIFY(ledger.catchUp(kMe, account));
        // The launcher went down before the record was written, or somebody put the old one back.
        Ledger again;
        QVERIFY(again.read(old));
        again.onMachine("pc", ledger.names());
        QCOMPARE(again.names(), ledger.names());
        QVERIFY(!again.catchUp(kMe, Share()));
        again.add(played("a", 2, 3 * kHour));
        ledger.add(played("a", 2, 3 * kHour));
        QCOMPARE(again.shares(kMe, true), ledger.shares(kMe, true));
        // What it wrote it reads.
        Ledger third;
        QVERIFY(third.read(again.toBytes()));
        QCOMPARE(third.names(), again.names());
    }

    void aMonthIsTheSameMonthInEveryZone()
    {
        // Late on the last evening of June in Chicago is July in UTC, whatever the PC's clock says.
        const QDateTime start(QDate(2024, 7, 1), QTime(1, 0), QTimeZone::UTC);
        Ledger ledger = fresh();
        ledger.add({ "a", {}, start.toMSecsSinceEpoch(), 2 * kHour, kMe, 0, 0 });
        const Share share = ledger.shares(kMe, true).value(ledger.pc());
        QCOMPARE(share.months, (QMap<int, qint64>{ { 2024 * 12 + 6, 2 * kHour } }));
        QCOMPARE(share.last, start.toMSecsSinceEpoch());
    }

    void twoPcsPutTheSameTwoTogetherAlike()
    {
        Ledger ledger = fresh();
        ledger.add(played("a", 0, 2 * kHour));
        ledger.look({ instance("a", 30 * kHour, "Skies", "modrinth:one") }, kThen);
        const Share one = ledger.shares(kMe, true).value(ledger.pc());
        Share other = one;
        other.origins.begin()->pack = QStringLiteral("modrinth:two");
        QCOMPARE(Share::merged(one, other), Share::merged(other, one));
        // The one that was played later knows what the pack is by now.
        other.last += kDay;
        QCOMPARE(Share::merged(one, other).origins.cbegin()->pack, QStringLiteral("modrinth:two"));
        QCOMPARE(Share::merged(other, one).origins.cbegin()->pack, QStringLiteral("modrinth:two"));
    }

    void twoCopiesAskAboutTheSameHoursOnce()
    {
        Ledger ledger = fresh();
        Seen mine = instance("a", 40 * kHour);
        told(mine, ledger.look({ mine }, kThen));
        // Came back with fifty hours nobody here played, and was copied here before anybody answered.
        Seen back = mine, copy = mine;
        back.instance = QStringLiteral("back");
        back.uuid = QStringLiteral("new");
        back.counter += 50 * kHour;
        copy.instance = QStringLiteral("back-copy");
        copy.uuid = QStringLiteral("newer");
        copy.counter += 50 * kHour;
        ledger.look({ mine, back, copy }, kThen + kDay);
        QCOMPARE(ledger.doubts().size(), 1);
        QVERIFY(ledger.countDoubt(ledger.doubts().first().instance, 50 * kHour).has_value());
        ledger.look({ mine, back, copy }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(ledger).total, 90 * kHour);
        QVERIFY(ledger.doubts().isEmpty());
        // Another PC says where thirty of them were played: only the rest is counted.
        Ledger part = fresh();
        told(mine, part.look({ mine }, kThen));
        part.look({ mine, back }, kThen + kDay);
        QVERIFY(part.countDoubt("back", 20 * kHour).has_value());
        QCOMPARE(lifeIn(part).total, 60 * kHour);
    }

    void worldsFromTwoInstancesTakeEachWhatOnlyItCanHave()
    {
        // "a" until the end of March, "c" after it. One world was in both, one only in "c"; both lie in "b" now.
        const WorldSeen wide{ "w1", kMe, 100 * kHour, kThen, kThen + 190 * kDay, {}, {} };
        const WorldSeen late{ "w2", kMe, 100 * kHour, kThen + 95 * kDay, kThen + 190 * kDay, {}, {} };
        for (const bool swapped : { false, true }) {
            Ledger ledger = fresh();
            const QString first = swapped ? QStringLiteral("c") : QStringLiteral("a"), second = swapped ? QStringLiteral("a") : QStringLiteral("c");
            for (int i = 0; i < 50; ++i) {
                ledger.add(played(first, i, 2 * kHour));
                ledger.add(played(second, 100 + i, 2 * kHour));
            }
            ledger.look({ instance("a", 100 * kHour), instance("c", 100 * kHour), instance("b", 0) }, kThen + 200 * kDay);
            read(ledger, ledger.originOf("b"), { wide, late }, kThen + 200 * kDay);
            QCOMPARE(lifeIn(ledger).total, 200 * kHour);
            QCOMPARE(ledger.perhaps(kMe), 200 * kHour);
        }
    }

    void aCopyAndItsOriginalAreOneAfterTheRecordIsLost()
    {
        Ledger before = fresh();
        Seen a = instance("a", 100 * kHour);
        told(a, before.look({ a }, kThen));
        Seen copy = a;
        copy.instance = QStringLiteral("copy");
        copy.uuid = QStringLiteral("other");
        before.look({ a, copy }, kThen);
        QCOMPARE(lifeIn(before).total, 100 * kHour);
        // Both say what they are; the record does not know either.
        Ledger lost = fresh();
        lost.look({ a, copy }, kThen + kDay);
        QCOMPARE(lifeIn(lost).total, 100 * kHour);
        QVERIFY(lost.doubts().isEmpty());
    }

    void anOldWorldIsOneUnderAnyNameAndVersion()
    {
        const QString seed = lineageOf(42, 0);
        Ledger ledger = fresh();
        ledger.look({ instance("a", 0) }, kThen);
        const QString a = ledger.originOf("a");
        const WorldSeen old{ seed, kMe, 80 * kHour, 0, kThen - 900 * kDay, { { "mined", 100 } }, seed };
        read(ledger, a, { old }, kThen);
        // Renamed: nothing here ever sees a name. Then opened in a version that dates things, and played on.
        WorldSeen now{ lineageOf(42, kThen + kDay), kMe, 82 * kHour, kThen + kDay, kThen + kDay, { { "mined", 140 } }, seed };
        ledger.add(played("a", 1, 2 * kHour));
        const Share before = ledger.shares(kMe, true).value(ledger.pc());
        read(ledger, a, { now }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(ledger).total, 82 * kHour);
        QCOMPARE(lifeIn(ledger).counts.value("mined"), 140.0);
        // The old state of it, put back beside it, and the account that still has it by its old name.
        read(ledger, a, { old }, kThen + 3 * kDay);
        QCOMPARE(lifeIn(ledger).total, 82 * kHour);
        QCOMPARE(lifeOf({ { "pc", Share::merged(before, ledger.shares(kMe, true).value(ledger.pc())) } }).total, 82 * kHour);
        // Both states found in one look.
        Ledger both = fresh();
        both.look({ instance("a", 0) }, kThen + 3 * kDay);
        read(both, both.originOf("a"), { old, now }, kThen + 3 * kDay);
        QCOMPARE(lifeIn(both).counts.value("mined"), 140.0);
        read(both, both.originOf("a"), { old }, kThen + 3 * kDay);
        QCOMPARE(lifeIn(both).counts.value("mined"), 140.0);
    }

    void aClockThatIsSetRightAddsNoYears()
    {
        Ledger ledger = fresh();
        Seen a = instance("a", 10 * kHour);
        told(a, ledger.look({ a }, kThen));
        // The PC's clock jumped six years in a session: the history drops it, the instance's counter has it.
        a.counter += 52560 * kHour;
        ledger.look({ a }, kThen + kDay);
        QCOMPARE(lifeIn(ledger).total, 10 * kHour);
        ledger.add(played("a", 2, 3 * kHour));
        a.counter += 3 * kHour;
        ledger.look({ a }, kThen + 3 * kDay);
        QCOMPARE(lifeIn(ledger).total, 13 * kHour);
    }

    void aPackThatComesBackBringsNobodysHours()
    {
        Ledger ledger = fresh();
        Seen mine = instance("a", 40 * kHour);
        told(mine, ledger.look({ mine }, kThen));
        // Lent to a friend, who played fifty hours in it, and imported again under a new ID.
        Seen back = mine;
        back.instance = QStringLiteral("a-back");
        back.uuid = QStringLiteral("new");
        back.counter += 50 * kHour;
        ledger.look({ mine, back }, kThen + kDay);
        QCOMPARE(lifeIn(ledger).total, 40 * kHour);
        QCOMPARE(ledger.doubts().size(), 1);
        QCOMPARE(ledger.doubts().first().seconds, 50 * kHour);
        ledger.look({ mine, back }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(ledger).total, 40 * kHour);
        // Unless they say it was them, on another PC.
        QVERIFY(ledger.countDoubt("a-back", 1000 * kHour).has_value());
        ledger.look({ mine, back }, kThen + 2 * kDay);
        QCOMPARE(lifeIn(ledger).total, 90 * kHour);
    }

    void anotherInstanceInTheSameFolderIsAnother()
    {
        Ledger ledger = fresh();
        Seen first = instance("pack", 30 * kHour, "Pack", "modrinth:one");
        ledger.look({ first }, kThen);
        ledger.add(played("pack", 1, 2 * kHour));
        // Deleted, and another pack takes its folder.
        Seen second = instance("pack", 0, "Pack", "modrinth:two");
        second.uuid = QStringLiteral("00000000-1111-4222-8333-444444444444");
        QVERIFY(ledger.knows("pack", first.uuid, {}));
        QVERIFY(!ledger.knows("pack", second.uuid, {}));
        ledger.add(played("pack", 3, 5 * kHour));
        second.counter = 5 * kHour;
        ledger.look({ second }, kThen + 4 * kDay);
        const Life life = lifeIn(ledger);
        QCOMPARE(life.total, 37 * kHour);
        QCOMPARE(life.packs.value("modrinth:one"), 32 * kHour);
        QCOMPARE(life.packs.value("modrinth:two"), 5 * kHour);
    }

    void whoIsLeftIsNotWhoPlayed()
    {
        Ledger ledger = fresh({ kMe, kSister });
        ledger.look({ instance("a", 20 * kHour) }, kThen);
        // The other account is taken off this PC.
        ledger.setPlayers({ kMe });
        QCOMPARE(lifeIn(ledger).total, 0);
        QCOMPARE(ledger.unnamed(), 20 * kHour);
        ledger.nameUnnamed(kMe);
        QCOMPARE(lifeIn(ledger).total, 20 * kHour);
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
        QHash<QString, Share> known = home.shares(kMe, true);
        const QHash<QString, Share> there = moved.shares(kMe, true);
        QCOMPARE(there.size(), 2);
        for (auto it = there.cbegin(); it != there.cend(); ++it)
            known.insert(it.key(), known.contains(it.key()) ? Share::merged(known.value(it.key()), it.value()) : it.value());
        QCOMPARE(lifeOf(known).total, 65 * kHour);
    }

    void whatWasForgottenIsNotToldAgain()
    {
        Ledger ledger = fresh();
        ledger.add(played("a", 0, 10 * kHour));
        ledger.look({ instance("a", 60 * kHour) }, kThen);
        read(ledger, ledger.originOf("a"), { { "w", kMe, 300 * kHour, kThen - 900 * kDay, kThen, { { "mined", 10 } }, {} } }, kThen);
        const Share before = ledger.shares(kMe, true).value(ledger.pc());
        ledger.forget(kMe, kThen + 2 * kDay);
        ledger.add(played("a", 3, 1 * kHour));
        const Share after = ledger.shares(kMe, true).value(ledger.pc());
        QCOMPARE(lifeOf({ { "pc", after } }).total, kHour);
        QVERIFY(lifeOf({ { "pc", after } }).counts.isEmpty());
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
        read(ledger, ledger.originOf("a"), { { "w", kSister, kHour, kThen - kDay, kThen, { { "walked", 1e8 } }, {} } }, kThen);
        ledger.dated(kMe, kThen - 700 * kDay, "nether");
        ledger.forget(kSister, kThen);
        ledger.passOver("c", "uuid-c", kThen);
        Ledger again;
        QVERIFY(again.read(ledger.toBytes()));
        QVERIFY(again == ledger);
        for (const char* bad : { "", "{}", "[]", "{\"format\":3,\"sessions\":[]}", "{\"format\":2}", "half a fi" }) {
            Ledger kept = ledger;
            QVERIFY(!kept.read(bad));
            QVERIFY(kept == ledger);
        }
        const Share share = ledger.shares(kMe, true).value(ledger.pc());
        QCOMPARE(Share::fromJson(share.toJson()), share);
    }

    // Hours that were not to count do not come back when the instance they are from is deleted.
    void notCountedStaysNotCounted()
    {
        Ledger ledger = fresh();
        QVERIFY(!ledger.passedOver("a", {}, kThen));
        QVERIFY(ledger.passOver("a", "uuid-a", kThen - kDay));
        QVERIFY(ledger.passOver("a", "uuid-a", kThen));
        QVERIFY(!ledger.passOver("a", "uuid-a", kThen - kDay));
        // Deleted, and with another instance in its folder: what was played in it still does not count.
        QVERIFY(ledger.passedOver("a", {}, kThen));
        QVERIFY(ledger.passedOver("a", "uuid-new", kThen - kDay));
        // What is played in that other one does.
        QVERIFY(!ledger.passedOver("a", "uuid-new", kThen + kDay));
        QVERIFY(!ledger.passedOver("b", {}, kThen));
        // Still there and switched on again, it says itself that its hours count.
        QVERIFY(!ledger.passedOver("a", "uuid-a", kThen));
    }

    void yearsAndFirsts()
    {
        Ledger ledger = fresh();
        // Over New Year's Eve, an hour on each side.
        const qint64 newYear = QDateTime(QDate(2025, 1, 1), QTime(0, 0), QTimeZone::UTC).toMSecsSinceEpoch();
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

    void aControllerNobodyCanReadIsNotAway()
    {
        Hands hands;
        qint64 at = 0;
        // Half an hour with a stick Portal is told nothing of, then a key, and three minutes of quiet.
        for (int i = 1; i <= 120; ++i) {
            at += Hands::kLookEvery;
            hands.look(at, Hands::kLookEvery, true, i * Hands::kLookEvery, true);
        }
        at += Hands::kLookEvery;
        hands.look(at, Hands::kLookEvery, true, 0, true);
        for (int i = 1; i <= 12; ++i) {
            at += Hands::kLookEvery;
            hands.look(at, Hands::kLookEvery, true, i * Hands::kLookEvery, true);
        }
        hands.settle(at);
        const Hands::Piece all = hands.take(0, at);
        QCOMPARE(all.off, 0);
        QCOMPARE(all.on, 12 * Hands::kLookEvery);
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
        place.custom = { { "minecraft:fly_one_cm", 1e9 }, { "minecraft:aviate_one_cm", 1e9 }, { "minecraft:play_time", 72000 } };
        const QHash<QString, double> creative = traitsOf(place);
        QCOMPARE(creative, (QHash<QString, double>{ { "placed", 4000 }, { "built", 3600 } }));
        place.mode = QStringLiteral("survival");
        QCOMPARE(traitsOf(place).value("flown"), 1e9);
        QCOMPARE(traitsOf(place).value("counted"), 3600.0);
    }

    // The owner of a world finds the same distances the game counted: nothing is left out, and nothing is in twice.
    void everyWayOfMovingCountsOnce()
    {
        GameStats::Place place;
        place.kind = QStringLiteral("world");
        place.mode = QStringLiteral("survival");
        place.custom = { { "minecraft:walk_one_cm", 7635 }, { "minecraft:sprint_one_cm", 8468 }, { "minecraft:crouch_one_cm", 40 },
                         { "minecraft:swim_one_cm", 3766 }, { "minecraft:walk_under_water_one_cm", 3239 }, { "minecraft:walk_on_water_one_cm", 1140 },
                         { "minecraft:horse_one_cm", 100 }, { "minecraft:camel_one_cm", 20 }, { "minecraft:nautilus_one_cm", 3 },
                         { "minecraft:fly_one_cm", 12391 }, { "minecraft:fall_one_cm", 900 } };
        const QHash<QString, double> counts = traitsOf(place);
        QCOMPARE(counts.value("walked"), 16143.0);
        QCOMPARE(counts.value("swum"), 8145.0);
        QCOMPARE(counts.value("ridden"), 123.0);
        QVERIFY(!counts.contains("flown"));
    }

    // What an hour brings is worked out from the hours that have counts, and those are hours: hidden with them.
    void theTimeTheCountsTookGoesWithTheHours()
    {
        Life life;
        life.total = 900 * kHour;
        life.counts = { { "mined", 5000 }, { "counted", 40.0 * kHour }, { "built", 60.0 * kHour } };
        life.packs = { { "modrinth:one", 50 * kHour } };
        life.packCounts = { { "modrinth:one", { { "mined", 3 }, { "counted", 30.0 * kHour } } } };
        const QJsonObject card = cardOf(life);
        QCOMPARE(card.value("hours").toObject().value("counted").toInteger(), 40 * kHour);
        QCOMPARE(card.value("hours").toObject().value("built").toInteger(), 60 * kHour);
        QCOMPARE(card.value("stats").toObject(), (QJsonObject{ { "mined", 5000 } }));
        const QJsonObject pack = card.value("packs").toArray().at(0).toObject();
        QCOMPARE(pack.value("counted").toInteger(), 30 * kHour);
        QCOMPARE(pack.value("stats").toObject(), (QJsonObject{ { "mined", 3 } }));
    }

    void aWorldIsKnownByItsSeedAndItsFirstDay()
    {
        QVERIFY(lineageOf(42, kThen) != lineageOf(42, kThen + kDay));
        QVERIFY(lineageOf(42, kThen) != lineageOf(43, kThen));
        QVERIFY(lineageOf(0, 0).isEmpty());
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
        life.counts.insert("counted", 3.9e8);
        life.counts.insert("built", 3.9e8);
        for (int i = 0; i < 60; ++i) {
            const QString pack = QStringLiteral("curseforge:%1").arg(1000000 + i);
            life.packs.insert(pack, (i + 1) * kHour);
            life.packCounts.insert(pack, life.counts);
        }
        for (const char* first : { "world", "diamonds", "nether", "end", "dragon", "elytra", "wither", "beacon", "netherite" })
            life.firsts.insert(first, kThen);
        const QJsonObject card = cardOf(life);
        QVERIFY(QJsonDocument(card).toJson(QJsonDocument::Compact).size() <= 10 * 1024);
        QCOMPARE(card.value("packs").toArray().size(), 12);
        QCOMPARE(card.value("firsts").toArray().size(), 9);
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
