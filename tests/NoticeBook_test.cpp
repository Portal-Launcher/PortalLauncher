// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "notices/NoticeBook.h"
#include "notices/OnceAWhile.h"

using namespace Notices;

namespace {
constexpr qint64 T = 1'700'000'000'000;

Notice make(const QString& key, Act act = Act::See, Weight weight = Weight::Soon, const QString& stamp = QStringLiteral("1"))
{
    Notice n;
    n.key = key;
    n.stamp = stamp;
    n.act = act;
    n.weight = weight;
    n.title = QStringLiteral("About ") + key;
    return n;
}

QStringList kinds(const Book& book, const QStringList& open = {})
{
    QStringList out;
    for (const QVariant& row : book.rows(open))
        out.append(row.toMap().value(QStringLiteral("type")).toString() + QLatin1Char(':') + row.toMap().value(QStringLiteral("key")).toString());
    return out;
}
}  // namespace

class NoticeBookTest : public QObject {
    Q_OBJECT

   private slots:
    void theSameIsNeverSaidTwice()
    {
        Book book;
        QVERIFY(book.tell(make("a", Act::Fix, Weight::Now), T));
        QCOMPARE(book.say(T)->key, QStringLiteral("a"));
        QVERIFY(!book.say(T));
        // Told again, unchanged; settled and told again; and after a restart.
        QVERIFY(!book.tell(make("a", Act::Fix, Weight::Now), T + 1));
        QVERIFY(book.settle("a"));
        QVERIFY(book.tell(make("a", Act::Fix, Weight::Now), T + 2));
        QVERIFY(!book.say(T + 2));
        Book later;
        QVERIFY(later.fromJson(book.toJson()));
        QVERIFY(!later.say(T + 3));
        QCOMPARE(later.count(), 1);
        // Something new about it is news.
        QVERIFY(later.tell(make("a", Act::Fix, Weight::Now, "2"), T + 4));
        QVERIFY(later.say(T + 4).has_value());
    }

    // Suggestions 3 and 5 wait; the newer one is answered first. Only a newer one than any before is news.
    void aCountThatGoesBackIsNoNews()
    {
        const auto waiting = [](const char* newest) {
            Notice n = make("crew", Act::See, Weight::Now, newest);
            n.counts = true;
            return n;
        };
        Book book;
        QVERIFY(book.tell(waiting("5"), T));
        QVERIFY(book.say(T).has_value());
        QVERIFY(book.see());
        book.tell(waiting("3"), T + 1);
        QVERIFY(!book.say(T + 1));
        QCOMPARE(book.unseen(), 0);
        // Heard with the lower number before the file is read, and after it.
        Book early;
        QVERIFY(early.tell(waiting("3"), T + 2));
        QVERIFY(early.fromJson(book.toJson()));
        QVERIFY(!early.say(T + 2));
        QCOMPARE(early.unseen(), 0);
        Book later;
        QVERIFY(later.fromJson(book.toJson()));
        later.tell(waiting("4"), T + 3);
        QVERIFY(!later.say(T + 3));
        QVERIFY(later.tell(waiting("12"), T + 4));
        QVERIFY(later.say(T + 4).has_value());
    }

    void whatWasReadInTheListIsNotSaidAsWell()
    {
        Book book;
        QVERIFY(book.tell(make("a", Act::Fix, Weight::Now), T));
        QVERIFY(book.see());
        QVERIFY(!book.say(T + 1));
        QVERIFY(book.tell(make("a", Act::Fix, Weight::Now, "2"), T + 2));
        QVERIFY(book.say(T + 3).has_value());
    }

    void aSourceThatIsEmptyForAMomentBringsNothingBack()
    {
        Book book;
        const QList<Notice> invites{ make("i.1", Act::Answer, Weight::Now), make("i.2", Act::Answer, Weight::Soon) };
        QVERIFY(book.publish("invites", invites, T));
        QVERIFY(book.say(T).has_value());
        QVERIFY(book.see());
        QCOMPARE(book.unseen(), 0);
        QVERIFY(book.publish("invites", {}, T + 1));
        QCOMPARE(book.count(), 0);
        QVERIFY(book.publish("invites", invites, T + 2));
        QCOMPARE(book.count(), 2);
        QCOMPARE(book.unseen(), 0);
        QVERIFY(!book.say(T + 2));
        // One source never takes away what another has.
        QVERIFY(book.publish("updates", { make("u.1", Act::Update) }, T + 3));
        QVERIFY(book.publish("invites", {}, T + 4));
        QCOMPARE(book.count(), 1);
    }

    void whatIsToldOnceIsGoneOnceItWasRead()
    {
        Notice n = make("looks");
        n.once = true;
        Book first;
        QVERIFY(first.publish("looks", { n }, T));
        // Not read yet: it is there at the next start too, and no newer than it is.
        Book second;
        QVERIFY(second.fromJson(first.toJson()));
        QVERIFY(second.publish("looks", { n }, T + 5000));
        QCOMPARE(second.count(), 1);
        QCOMPARE(second.find("looks")->at, T);
        // Read: it stays while the list is open, and is not there after that.
        QVERIFY(second.see());
        second.publish("looks", { n }, T + 6000);
        QCOMPARE(second.count(), 1);
        Book third;
        QVERIFY(third.fromJson(second.toJson()));
        third.publish("looks", { n }, T + 9000);
        QCOMPARE(third.count(), 0);
        // Nor when its source is empty for a moment.
        second.publish("looks", {}, T + 7000);
        second.publish("looks", { n }, T + 7001);
        QCOMPARE(second.count(), 0);
        // Something new about it is news.
        n.stamp = QStringLiteral("2");
        QVERIFY(third.publish("looks", { n }, T + 9001));
        QCOMPARE(third.count(), 1);
    }

    void nothingIsSaidDuringAGameAndOneThingAfterwards()
    {
        Book book;
        book.setPlaying(true);
        Notice invite = make("invite", Act::Answer, Weight::Now);
        invite.ownCard = true;
        book.publish("invites", { invite }, T);
        book.tell(make("broken", Act::Fix, Weight::Now), T);
        book.tell(make("mods", Act::Update, Weight::Soon), T);
        QVERIFY(!book.say(T));
        book.setPlaying(false);
        const auto said = book.say(T + 1);
        QVERIFY(said);
        QCOMPARE(said->count, 2);
        QVERIFY(said->key.isEmpty());
        QCOMPARE(said->kind, QStringLiteral("warning"));
        QVERIFY(!book.say(T + 2));
        QCOMPARE(book.unseen(), 3);
    }

    void itsOwnCardIsEnoughOutsideAGame()
    {
        Book book;
        Notice invite = make("invite", Act::Answer, Weight::Now);
        invite.ownCard = true;
        book.publish("invites", { invite }, T);
        QVERIFY(!book.say(T));
        QCOMPARE(book.unseen(), 1);
    }

    void aSettledOneIsNotSummedUp()
    {
        Book book;
        book.setPlaying(true);
        book.tell(make("a", Act::Fix, Weight::Now), T);
        book.tell(make("b", Act::Fix, Weight::Now), T);
        book.settle("a");
        book.setPlaying(false);
        QCOMPARE(book.say(T)->key, QStringLiteral("b"));
    }

    void theListIsInTheOrderOfWhatToDo()
    {
        Book book;
        book.tell(make("know"), T);
        book.tell(make("update", Act::Update), T);
        QCOMPARE(kinds(book), (QStringList{ "head:head.update", "row:update", "head:head.see", "row:know" }));
        book.settle("know");
        // One kind of thing needs no heading.
        QCOMPARE(kinds(book), QStringList{ "row:update" });
        book.tell(make("answer", Act::Answer), T);
        QCOMPARE(kinds(book).first(), QStringLiteral("head:head.answer"));
    }

    void moreThanThreeAlikeAreOneRow()
    {
        Book book;
        const auto some = [](int many) {
            QList<Notice> all;
            for (int i = 0; i < many; i++) {
                Notice n = make(QStringLiteral("u.%1").arg(i), Act::Update);
                n.fold = QStringLiteral("updates");
                n.folded = QStringLiteral("%1 instances have updates");
                all.append(n);
            }
            return all;
        };
        book.publish("updates", some(3), T);
        QCOMPARE(book.rows({}).size(), 3);
        book.publish("updates", some(300), T);
        QCOMPARE(kinds(book), QStringList{ "fold:fold.updates" });
        QCOMPARE(book.rows({}).first().toMap().value("title").toString(), QStringLiteral("300 instances have updates"));
        QCOMPARE(book.rows({ "updates" }).size(), 301);
        QCOMPARE(book.count(), 300);
    }

    void putAwayStaysAwayUntilThereIsNews()
    {
        Book book;
        book.publish("updates", { make("u", Act::Update) }, T);
        QVERIFY(book.putAway("u"));
        QCOMPARE(book.count(), 0);
        QCOMPARE(book.unseen(), 0);
        book.publish("updates", {}, T);
        book.publish("updates", { make("u", Act::Update) }, T);
        QCOMPARE(book.count(), 0);
        book.publish("updates", { make("u", Act::Update, Weight::Soon, "2") }, T);
        QCOMPARE(book.count(), 1);
        QCOMPARE(book.unseen(), 1);
    }

    void whatIsOverGoes()
    {
        Book book;
        Notice n = make("invite", Act::Answer, Weight::Now);
        n.until = T + 100;
        book.setPlaying(true);
        book.tell(n, T);
        QCOMPARE(book.nextEnd(), T + 100);
        book.setPlaying(false);
        QVERIFY(!book.say(T + 200));
        QCOMPARE(book.count(), 0);
        QCOMPARE(book.nextEnd(), 0);
    }

    void quietOnesLightNoDotAndOwnRowsOnlyCount()
    {
        Book book;
        book.tell(make("quiet", Act::Update, Weight::Quiet), T);
        QCOMPARE(book.unseen(), 0);
        QCOMPARE(book.count(), 1);
        Notice own = make("portal", Act::Update);
        own.ownRow = true;
        book.publish("portal", { own }, T);
        QCOMPARE(book.unseen(), 1);
        QCOMPARE(book.count(), 1);
        QCOMPARE(book.rows({}).size(), 1);
    }

    void theFileNeverGrowsWithoutEnd()
    {
        Book book;
        for (int i = 0; i < 3000; i++)
            book.tell(make(QStringLiteral("k.%1").arg(i)), T + i);
        QCOMPARE(book.count(), 200);
        QVERIFY(book.find("k.2999"));
        QVERIFY(book.toJson().value("past").toObject().size() <= 2001);
    }

    void whatWasKeptGoesUnderWhatIsKnown()
    {
        Book before;
        before.tell(make("a", Act::Fix, Weight::Now), T);
        before.say(T);
        Book now;
        now.tell(make("a", Act::Fix, Weight::Now), T + 5);
        now.tell(make("b"), T + 5);
        QVERIFY(now.fromJson(before.toJson()));
        QVERIFY(!now.say(T + 6));
        QCOMPARE(now.count(), 2);
        QVERIFY(!now.fromJson({}));
        QCOMPARE(now.count(), 2);
    }

    void whatCannotWaitIsSaidDuringAGame()
    {
        Book book;
        book.setPlaying(true);
        Notice knock = make("knock.1", Act::Answer, Weight::Now);
        knock.evenPlaying = knock.ownCard = knock.answerable = true;
        knock.button = QStringLiteral("Let in");
        knock.other = QStringLiteral("Not now");
        knock.otherAction = QStringLiteral("turnAway");
        book.tell(knock, T);
        book.tell(make("broken", Act::Fix, Weight::Now), T);
        const auto said = book.say(T, false);
        QVERIFY(said);
        QCOMPARE(said->key, QStringLiteral("knock.1"));
        QCOMPARE(said->yes, QStringLiteral("Let in"));
        QCOMPARE(said->no, QStringLiteral("Not now"));
        // It is not told a second time with the rest.
        book.setPlaying(false);
        QCOMPARE(book.say(T + 1)->key, QStringLiteral("broken"));
        // Its card is up in a window that is in front, game or not.
        book.setPlaying(true);
        knock.key = QStringLiteral("knock.2");
        book.tell(knock, T);
        QVERIFY(!book.say(T + 2, true));
    }

    void aCardBehindOtherWindowsIsNoCard()
    {
        Book book;
        Notice world = make("world.mia", Act::Answer, Weight::Now);
        world.ownCard = true;
        book.tell(world, T);
        QCOMPARE(book.say(T, false)->key, QStringLiteral("world.mia"));
        QVERIFY(!book.say(T + 1, false));
    }

    void homeHasTheMostPressingFirst()
    {
        Book book;
        book.tell(make("disk", Act::Fix), T + 9);
        Notice pack = make("updates.a", Act::Update);
        pack.fold = QStringLiteral("updates");
        pack.folded = QStringLiteral("%1 instances have updates");
        Notice mods = pack;
        mods.key = QStringLiteral("updates.b");
        mods.weight = Weight::Quiet;
        book.publish("updates", { mods, pack }, T + 8);
        book.tell(make("keep.turn", Act::Answer, Weight::Now), T + 7);
        Notice mia = make("request.mia", Act::Answer, Weight::Now);
        mia.person = QStringLiteral("Mia");
        book.tell(mia, T + 6);
        book.tell(make("java", Act::Fix), T + 5);
        book.tell(make("crash.a", Act::Fix, Weight::Now), T + 4);
        book.tell(make("account", Act::Fix), T + 3);
        // None of these asks for anything that cannot wait in the bell.
        book.tell(make("ready", Act::See, Weight::Now), T + 2);
        book.tell(make("profile", Act::Answer), T + 2);
        book.tell(make("crash.b", Act::Fix, Weight::Quiet), T + 2);
        QStringList keys;
        for (const QVariant& row : book.asking())
            keys.append(row.toMap().value(QStringLiteral("key")).toString());
        QCOMPARE(keys, (QStringList{ "account", "crash.a", "request.mia", "keep.turn", "java", "updates.a", "updates.b", "disk" }));
        // Put away is put away in both places.
        QVERIFY(book.putAway("crash.a"));
        QCOMPARE(book.asking().size(), 7);
    }

    void homeMakesOneRowOfUpdates()
    {
        Book book;
        QList<Notice> updates;
        for (const char* name : { "a", "b", "c", "d" }) {
            Notice n = make(QStringLiteral("updates.") + QLatin1String(name), Act::Update, Weight::Quiet);
            n.fold = QStringLiteral("updates");
            n.folded = QStringLiteral("%1 instances have updates");
            updates.append(n);
        }
        book.publish("updates", updates, T);
        for (const char* name : { "a", "b" })
            book.tell(make(QStringLiteral("crash.") + QLatin1String(name), Act::Fix, Weight::Now), T);
        QVariantList rows = book.asking();
        QCOMPARE(rows.size(), 3);
        const QVariantMap group = rows.last().toMap();
        QCOMPARE(group.value("type").toString(), QStringLiteral("group"));
        QCOMPARE(group.value("many").toInt(), 4);
        QCOMPARE(group.value("keys").toStringList().size(), 4);
        QCOMPARE(group.value("title").toString(), QStringLiteral("4 instances have updates"));
        // Two crashes keep their own ways out; a third makes them one row.
        book.tell(make("crash.c", Act::Fix, Weight::Now), T);
        rows = book.asking();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().toMap().value("many").toInt(), 3);
    }

    void aRefusalCanBeTakenBack()
    {
        Book book;
        const QList<Notice> requests{ make("request.mia", Act::Answer, Weight::Now) };
        book.publish("requests", requests, T);
        QVERIFY(book.hold("request.mia", true));
        QCOMPARE(book.count(), 0);
        QCOMPARE(book.unseen(), 0);
        QVERIFY(!book.say(T));
        // Its source says it again meanwhile, and it stays out of sight.
        book.publish("requests", requests, T + 1);
        QCOMPARE(book.count(), 0);
        QVERIFY(book.hold("request.mia", false));
        QCOMPARE(book.count(), 1);
        QVERIFY(!book.hold("nobody", true));
    }

    void aWorldThatOpensAgainAndAgainRingsOnce()
    {
        constexpr qint64 minute = 60 * 1000;
        OnceAWhile rings(30 * minute);
        QCOMPARE(rings.since("mia", T), T);
        QCOMPARE(rings.since("mia", T + 29 * minute), T);
        QCOMPARE(rings.since("juniper", T + minute), T + minute);
        QCOMPARE(rings.since("mia", T + 30 * minute), T + 30 * minute);
        // The clock was set back.
        QCOMPARE(rings.since("mia", T), T);
    }

    void whatHoldsOnlyWhilePortalRunsIsNotKept()
    {
        Book book;
        Notice world = make("world.mia", Act::Answer, Weight::Now);
        world.passing = true;
        book.tell(world, T);
        book.tell(make("a"), T);
        Book later;
        QVERIFY(later.fromJson(book.toJson()));
        QCOMPARE(later.count(), 1);
        QVERIFY(!later.find("world.mia"));
    }

    void whatIsGoodToKnowGoesInOnePress()
    {
        Book book;
        for (int i = 0; i < 3; i++)
            book.tell(make(QStringLiteral("know.%1").arg(i)), T);
        QCOMPARE(kinds(book).first(), QStringLiteral("row:know.0"));
        book.tell(make("know.3"), T);
        QCOMPARE(kinds(book).first(), QStringLiteral("head:head.see"));
        QVERIFY(book.rows({}).first().toMap().value("clears").toBool());
        book.tell(make("broken", Act::Fix), T);
        QVERIFY(book.putAwayKnown());
        QCOMPARE(kinds(book), QStringList{ "row:broken" });
        QVERIFY(!book.putAwayKnown());
    }
};

QTEST_GUILESS_MAIN(NoticeBookTest)

#include "NoticeBook_test.moc"
