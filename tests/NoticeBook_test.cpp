// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "notices/NoticeBook.h"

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
};

QTEST_GUILESS_MAIN(NoticeBookTest)

#include "NoticeBook_test.moc"
