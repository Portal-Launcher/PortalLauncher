// SPDX-License-Identifier: GPL-3.0-only
#include <QSet>
#include <QTest>

#include "ui/shell/ShellCovers.h"

using Portal::CoverPicker;

namespace {

QStringList artNames(int count)
{
    QStringList names;
    for (int i = 0; i < count; i++)
        names.append(QStringLiteral("art-%1").arg(i));
    return names;
}

// Instance names the way a real library has them: similar, numbered, long.
QStringList instanceNames(int count)
{
    QStringList names;
    for (int i = 0; i < count; i++)
        names.append(i % 3 == 0 ? QStringLiteral("Survival %1").arg(i) : i % 3 == 1 ? QStringLiteral("Fabric 1.21.%1").arg(i % 5) : QStringLiteral("Create pack %1").arg(i));
    return names;
}

QList<CoverPicker::Card> cardsFor(const QStringList& names, int group = 0)
{
    QList<CoverPicker::Card> cards;
    for (const QString& name : names)
        cards.append({ name, true, group });
    return cards;
}

}  // namespace

class ShellCoversTest : public QObject {
    Q_OBJECT

   private slots:
    void base_isStablePerName()
    {
        const CoverPicker picker(artNames(20));
        const int first = picker.base(QStringLiteral("Cherry Grove SMP"));
        for (int i = 0; i < 5; i++)
            QCOMPARE(picker.base(QStringLiteral("Cherry Grove SMP")), first);
        // A second picker with the same pictures agrees, so a cover does not change between runs.
        QCOMPARE(CoverPicker(artNames(20)).base(QStringLiteral("Cherry Grove SMP")), first);
        QVERIFY(first >= 0 && first < 20);
        QCOMPARE(picker.baseName(QStringLiteral("Cherry Grove SMP")), QStringLiteral("art-%1").arg(first));
    }

    void base_spreadsSimilarNames()
    {
        const CoverPicker picker(artNames(20));
        QSet<int> seen;
        for (int i = 0; i < 200; i++)
            seen.insert(picker.base(QStringLiteral("Pack %1").arg(i)));
        // Names that differ by one digit must not all land on the same few pictures.
        QVERIFY2(seen.size() >= 15, qPrintable(QStringLiteral("only %1 of 20 pictures used").arg(seen.size())));
    }

    void empty_picker_picksNothing()
    {
        const CoverPicker none;
        QCOMPARE(none.base(QStringLiteral("x")), -1);
        QVERIFY(none.baseName(QStringLiteral("x")).isEmpty());
        const QList<int> picks = none.assign(cardsFor({ QStringLiteral("a"), QStringLiteral("b") }), 4);
        QCOMPARE(picks, (QList<int>{ -1, -1 }));
    }

    void assign_noNeighboursAlike_data()
    {
        QTest::addColumn<int>("columns");
        QTest::addColumn<int>("count");
        QTest::newRow("grid of 4, 1200 cards") << 4 << 1200;
        QTest::newRow("grid of 3, 500 cards") << 3 << 500;
        QTest::newRow("grid of 7, 100 cards") << 7 << 100;
        QTest::newRow("list of 1, 300 cards") << 1 << 300;
        QTest::newRow("grid of 4, 5 cards") << 4 << 5;
    }

    void assign_noNeighboursAlike()
    {
        QFETCH(int, columns);
        QFETCH(int, count);
        const CoverPicker picker(artNames(20));
        const QList<int> picks = picker.assign(cardsFor(instanceNames(count)), columns);
        QCOMPARE(picks.size(), count);
        for (int i = 0; i < count; i++) {
            QVERIFY(picks.at(i) >= 0 && picks.at(i) < 20);
            if (i % columns != 0)
                QVERIFY2(picks.at(i) != picks.at(i - 1), qPrintable(QStringLiteral("card %1 matches the one on its left").arg(i)));
            if (i >= columns)
                QVERIFY2(picks.at(i) != picks.at(i - columns), qPrintable(QStringLiteral("card %1 matches the one above").arg(i)));
        }
    }

    void assign_noRepeatInAGroupThatFits()
    {
        const CoverPicker picker(artNames(20));
        // Twenty cards in a grid of 4: five rows, and no picture twice anywhere in the group.
        const QList<int> picks = picker.assign(cardsFor(instanceNames(20)), 4);
        QCOMPARE(QSet<int>(picks.begin(), picks.end()).size(), 20);
        // Fewer cards than pictures, a very different shape.
        const QList<int> few = picker.assign(cardsFor(instanceNames(11)), 5);
        QCOMPARE(QSet<int>(few.begin(), few.end()).size(), 11);
    }

    void assign_groupsStartOver()
    {
        const CoverPicker picker(artNames(20));
        QList<CoverPicker::Card> cards = cardsFor(instanceNames(8), 0);
        cards.append(cardsFor(instanceNames(8), 1));
        const QList<int> picks = picker.assign(cards, 4);
        // Each group is checked on its own...
        QCOMPARE(QSet<int>(picks.begin(), picks.begin() + 8).size(), 8);
        QCOMPARE(QSet<int>(picks.begin() + 8, picks.end()).size(), 8);
        // ...and the first card of the second group is the same pick it would get as the first card of a library.
        QCOMPARE(picks.at(8), picker.assign(cardsFor(instanceNames(8)), 4).at(0));
    }

    void assign_customCoversAreSkipped()
    {
        const CoverPicker picker(artNames(20));
        QList<CoverPicker::Card> cards = cardsFor(instanceNames(6));
        cards[1].usesDefault = false;
        cards[4].usesDefault = false;
        const QList<int> picks = picker.assign(cards, 3);
        QCOMPARE(picks.at(1), -1);
        QCOMPARE(picks.at(4), -1);
        // The card under a custom one only has the others to avoid.
        QVERIFY(picks.at(0) >= 0 && picks.at(2) >= 0 && picks.at(3) >= 0);
        QVERIFY(picks.at(3) != picks.at(0));
    }

    void assign_isStableWhenNothingChanges()
    {
        const CoverPicker picker(artNames(20));
        const QList<CoverPicker::Card> cards = cardsFor(instanceNames(60));
        QCOMPARE(picker.assign(cards, 4), picker.assign(cards, 4));
    }

    void assign_aCardKeepsItsPickWhenNothingClashes()
    {
        const CoverPicker picker(artNames(20));
        // A group of one has nothing to clash with: the pick is the name's own.
        const QList<int> alone = picker.assign(cardsFor({ QStringLiteral("Only one") }), 4);
        QCOMPARE(alone.at(0), picker.base(QStringLiteral("Only one")));
    }

    void assign_fewPicturesStillSeparateNeighbours()
    {
        // With only three pictures a grid of 4 cannot avoid every repeat, but the
        // side-by-side ones must still differ whenever it is possible.
        const CoverPicker picker(artNames(3));
        const QList<int> picks = picker.assign(cardsFor(instanceNames(40)), 4);
        for (int i = 1; i < picks.size(); i++) {
            if (i % 4 != 0)
                QVERIFY(picks.at(i) != picks.at(i - 1));
        }
    }

    void coverCopy_eachPictureGetsItsOwnName()
    {
        const QByteArray first("first picture");
        const QByteArray second("second picture");
        const QString a = Portal::coverCopyName(QStringLiteral("My Pack"), QStringLiteral("PNG"), first);
        // The same picture finds the same file, so choosing it again copies nothing new.
        QCOMPARE(Portal::coverCopyName(QStringLiteral("My Pack"), QStringLiteral("png"), first), a);
        // A different picture with the same extension does not take the place of the first.
        QVERIFY(Portal::coverCopyName(QStringLiteral("My Pack"), QStringLiteral("png"), second) != a);
        QVERIFY(Portal::coverCopyName(QStringLiteral("Other"), QStringLiteral("png"), first) != a);
        QVERIFY(a.startsWith(QStringLiteral("My Pack-")));
        QVERIFY(a.endsWith(QStringLiteral(".png")));
    }

    void coverCopy_ownerIsReadBack()
    {
        const QString name = Portal::coverCopyName(QStringLiteral("pack-1.21"), QStringLiteral("jpg"), QByteArray("bytes"));
        QCOMPARE(Portal::coverCopyOwner(name), QStringLiteral("pack-1.21"));
        // Copies named the older way, and anything else in the folder, belong to no one.
        QCOMPARE(Portal::coverCopyOwner(QStringLiteral("pack-1.21.png")), QString());
        QCOMPARE(Portal::coverCopyOwner(QStringLiteral("pack-ABCDEF012345.png")), QString());
        QCOMPARE(Portal::coverCopyOwner(QStringLiteral("-abcdef012345.png")), QString());
    }

    void iconCopy_sameFileNameDifferentPicture()
    {
        const QString packA = Portal::iconCopyKey(QStringLiteral("icon"), QByteArray("pack A's icon"));
        const QString packB = Portal::iconCopyKey(QStringLiteral("icon"), QByteArray("pack B's icon"));
        // Two pictures both called icon.png are kept apart.
        QVERIFY(packA != packB);
        // The same picture chosen again finds the icon already kept.
        QCOMPARE(Portal::iconCopyKey(QStringLiteral("icon"), QByteArray("pack A's icon")), packA);
        QVERIFY(packA.startsWith(QStringLiteral("icon-")));
    }
};

QTEST_GUILESS_MAIN(ShellCoversTest)

#include "ShellCovers_test.moc"
