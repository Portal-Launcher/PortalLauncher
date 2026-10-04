// SPDX-License-Identifier: GPL-3.0-only
#include <QElapsedTimer>
#include <QPointer>
#include <QSet>
#include <QSignalSpy>
#include <QTest>

#include <memory>

#include "ui/shell/LibraryView.h"
#include "ui/shell/ShellListed.h"

using namespace Portal;

namespace {

// An instance without a launcher behind it.
class FakeItem : public QObject, public Listed {
   public:
    FakeItem(const QString& id, const QString& name, QObject* parent = nullptr) : QObject(parent), m_id(id), m_name(name) {}

    QObject* object() override { return this; }
    QString id() const override { return m_id; }
    QString name() const override { return m_name; }
    QString mcVersion() const override { return version; }
    QString loader() const override { return kindValue == Kind::Modded ? QStringLiteral("Fabric") : kindValue == Kind::Vanilla ? QStringLiteral("Vanilla") : QString(); }
    Kind kind() const override { return kindValue; }
    QString group() const override { return groupName; }
    bool pinnedValue = false;
    bool pinned() const override { return pinnedValue; }
    bool shared() const override { return sharedValue; }
    bool hasUpdate() const override { return updateValue; }
    double lastPlayed() const override { return lastPlayedValue; }
    double created() const override { return createdValue; }
    double playedSeconds() const override { return playedValue; }
    bool usesDefaultCover() const override { return defaultCover; }
    void setDefaultArt(const QString& art) override { arts.append(art); }

    QString version = QStringLiteral("1.21.1");
    Kind kindValue = Kind::Vanilla;
    QString groupName;
    bool sharedValue = false;
    bool updateValue = false;
    double lastPlayedValue = 0;
    double createdValue = 0;
    double playedValue = 0;
    bool defaultCover = true;
    QStringList arts;

   private:
    QString m_id;
    QString m_name;
};

class FakeSource : public ItemSource {
   public:
    FakeSource() : m_covers(arts()) {}

    QList<Listed*> items() const override
    {
        QList<Listed*> out;
        for (FakeItem* item : list)
            out.append(item);
        return out;
    }
    QVariantList groups() const override
    {
        QVariantList out;
        for (const QString& name : groupNames) {
            out.append(QVariantMap{ { "name", name },
                                    { "title", name.isEmpty() ? QStringLiteral("Ungrouped") : name },
                                    { "count", 0 },
                                    { "icon", "folder" },
                                    { "color", "" },
                                    { "collapsed", collapsed.contains(name) } });
        }
        return out;
    }
    const CoverPicker& covers() const override { return m_covers; }

    FakeItem* add(const QString& name, const QString& group = QString())
    {
        auto* item = new FakeItem(QStringLiteral("id-%1").arg(m_next++), name, &owner);
        item->groupName = group;
        list.append(item);
        return item;
    }
    // What Library does when an instance goes away: say so first, then delete it.
    void remove(FakeItem* item)
    {
        emit itemRemoving(item);
        list.removeAll(item);
        delete item;
    }

    static QStringList arts()
    {
        QStringList names;
        for (int i = 0; i < 20; i++)
            names.append(QStringLiteral("art-%1").arg(i));
        return names;
    }

    QObject owner;
    QList<FakeItem*> list;
    QStringList groupNames{ QString() };
    QSet<QString> collapsed;

   private:
    CoverPicker m_covers;
    int m_next = 0;
};

int cardsInRow(LibraryView& view, int row)
{
    int count = 0;
    while (view.cardAt(row, count))
        count++;
    return count;
}

// All names in reading order.
QStringList shownNames(LibraryView& view)
{
    QStringList out;
    for (int i = 0; i < view.matchCount(); i++) {
        auto* item = dynamic_cast<FakeItem*>(view.flatAt(i));
        out.append(item ? item->name() : QStringLiteral("<gone>"));
    }
    return out;
}

QString kindOf(LibraryView& view, int row)
{
    return view.data(view.index(row), LibraryView::KindRole).toString();
}

}  // namespace

class ShellLibraryViewTest : public QObject {
    Q_OBJECT

   private slots:
    void emptyLibrary()
    {
        FakeSource source;
        LibraryView view(&source);
        QCOMPARE(view.rowTotal(), 0);
        QCOMPARE(view.matchCount(), 0);
        QCOMPARE(view.rowCount(), 0);
        QVERIFY(view.flatAt(0) == nullptr);
        QCOMPARE(view.rowOfId("nothing"), -1);
    }

    void oneInstance()
    {
        FakeSource source;
        source.add("Solo");
        LibraryView view(&source);
        QCOMPARE(view.rowTotal(), 1);
        QCOMPARE(kindOf(view, 0), QStringLiteral("cards"));
        QCOMPARE(view.matchCount(), 1);
        QCOMPARE(shownNames(view), QStringList{ "Solo" });
        QCOMPARE(view.cardAt(0, 0) != nullptr && view.cardAt(0, 1) == nullptr, true);
    }

    void chunking_data()
    {
        QTest::addColumn<int>("count");
        QTest::addColumn<int>("columns");
        QTest::addColumn<int>("rows");
        QTest::addColumn<int>("lastRow");
        QTest::newRow("none") << 0 << 4 << 0 << 0;
        QTest::newRow("one") << 1 << 4 << 1 << 1;
        QTest::newRow("exactly a row") << 4 << 4 << 1 << 4;
        QTest::newRow("one over") << 5 << 4 << 2 << 1;
        QTest::newRow("1,200 in 4") << 1200 << 4 << 300 << 4;
        QTest::newRow("1,200 in 7") << 1200 << 7 << 172 << 3;
        QTest::newRow("1,200 in a list") << 1200 << 1 << 1200 << 1;
    }

    void chunking()
    {
        QFETCH(int, count);
        QFETCH(int, columns);
        QFETCH(int, rows);
        QFETCH(int, lastRow);
        FakeSource source;
        for (int i = 0; i < count; i++)
            source.add(QStringLiteral("Instance %1").arg(i, 4, 10, QLatin1Char('0')));
        LibraryView view(&source);
        view.setColumns(columns);
        view.flush();
        QCOMPARE(view.rowTotal(), rows);
        QCOMPARE(view.matchCount(), count);
        if (rows > 0) {
            QCOMPARE(cardsInRow(view, rows - 1), lastRow);
            for (int r = 0; r + 1 < rows; r++)
                QCOMPARE(cardsInRow(view, r), columns);
        }
    }

    void filters()
    {
        FakeSource source;
        FakeItem* pinned = source.add("Pinned one");
        pinned->pinnedValue = true;
        FakeItem* modded = source.add("Modded one");
        modded->kindValue = Listed::Kind::Modded;
        source.add("Vanilla one");
        FakeItem* shared = source.add("Shared one");
        shared->sharedValue = true;
        FakeItem* updated = source.add("Updated one");
        updated->updateValue = true;
        FakeItem* unknown = source.add("Unreadable one");
        unknown->kindValue = Listed::Kind::Unknown;
        LibraryView view(&source);

        auto shownWith = [&](const QString& filter) {
            view.setFilter(filter);
            view.flush();
            QStringList names = shownNames(view);
            names.sort();
            return names;
        };
        QCOMPARE(shownWith("all").size(), 6);
        QCOMPARE(shownWith("pinned"), QStringList{ "Pinned one" });
        QCOMPARE(shownWith("modded"), QStringList{ "Modded one" });
        // An instance whose version file cannot be read is neither modded nor vanilla.
        QCOMPARE(shownWith("vanilla"), (QStringList{ "Pinned one", "Shared one", "Updated one", "Vanilla one" }));
        QCOMPARE(shownWith("shared"), QStringList{ "Shared one" });
        QCOMPARE(shownWith("updates"), QStringList{ "Updated one" });
    }

    void search()
    {
        FakeSource source;
        source.add("Cherry Grove SMP")->groupName = "Friends";
        FakeItem* fabric = source.add("Daily driver");
        fabric->kindValue = Listed::Kind::Modded;
        fabric->version = "1.20.4";
        source.add("Plain 1.21.1");
        source.groupNames = { QString(), "Friends" };
        LibraryView view(&source);

        auto find = [&](const QString& text) {
            view.setSearch(text);
            view.flush();
            QStringList names = shownNames(view);
            names.sort();
            return names;
        };
        QCOMPARE(find("cherry"), QStringList{ "Cherry Grove SMP" });
        QCOMPARE(find("CHERRY smp"), QStringList{ "Cherry Grove SMP" });  // every word, any order, any case
        QCOMPARE(find("friends"), QStringList{ "Cherry Grove SMP" });     // the group counts
        QCOMPARE(find("fabric"), QStringList{ "Daily driver" });          // so does the loader
        QCOMPARE(find("1.20"), QStringList{ "Daily driver" });            // and the version
        QCOMPARE(find("cherry daily"), QStringList{});
        QCOMPARE(find("   "), (QStringList{ "Cherry Grove SMP", "Daily driver", "Plain 1.21.1" }));
        QCOMPARE(view.rowTotal() > 0, true);
        QCOMPARE(find("zzz").size(), 0);
        QCOMPARE(view.rowTotal(), 0);
    }

    void sorting()
    {
        FakeSource source;
        FakeItem* a = source.add("Pack 10");
        a->lastPlayedValue = 100;
        a->playedValue = 5;
        a->createdValue = 3;
        a->version = "1.20.1";
        FakeItem* b = source.add("pack 2");
        b->lastPlayedValue = 300;
        b->playedValue = 50;
        b->createdValue = 1;
        b->version = "1.21.4";
        FakeItem* c = source.add("Pack 1");
        c->lastPlayedValue = 200;
        c->playedValue = 20;
        c->createdValue = 2;
        c->version = "1.8.9";
        FakeItem* d = source.add("Broken");
        d->lastPlayedValue = 0;
        d->kindValue = Listed::Kind::Unknown;
        d->version = "Unknown version";
        LibraryView view(&source);

        auto order = [&](const QString& sort) {
            view.setSort(sort);
            view.flush();
            return shownNames(view);
        };
        QCOMPARE(order("lastPlayed"), (QStringList{ "pack 2", "Pack 1", "Pack 10", "Broken" }));
        // Numbers inside names sort as numbers, and case does not matter.
        QCOMPARE(order("name"), (QStringList{ "Broken", "Pack 1", "pack 2", "Pack 10" }));
        QCOMPARE(order("playtime"), (QStringList{ "pack 2", "Pack 1", "Pack 10", "Broken" }));
        QCOMPARE(order("created"), (QStringList{ "Pack 10", "Pack 1", "pack 2", "Broken" }));
        // Newest game first, as numbers (1.8.9 is older than 1.21.4), and an unknown version last.
        QCOMPARE(order("version"), (QStringList{ "pack 2", "Pack 10", "Pack 1", "Broken" }));
    }

    void sortIsStable()
    {
        FakeSource source;
        for (int i = 0; i < 30; i++)
            source.add(QStringLiteral("Same %1").arg(i));  // all last played 0
        LibraryView view(&source);
        const QStringList before = shownNames(view);
        view.setSort("playtime");
        view.flush();
        QCOMPARE(shownNames(view), before);
    }

    void grouping()
    {
        FakeSource source;
        source.groupNames = { QString(), "Alpha", "Beta" };
        source.add("a1", "Alpha");
        source.add("a2", "Alpha");
        source.add("b1", "Beta");
        source.add("loose");
        LibraryView view(&source);
        view.setSort("name");
        view.setColumns(4);
        view.flush();
        // Ungrouped first, as the source lists the groups; each with its header.
        QCOMPARE(view.rowTotal(), 6);
        QCOMPARE(kindOf(view, 0), QStringLiteral("header"));
        QCOMPARE(view.data(view.index(0), LibraryView::GroupRole).toMap().value("count").toInt(), 1);
        QCOMPARE(kindOf(view, 1), QStringLiteral("cards"));
        QCOMPARE(view.data(view.index(2), LibraryView::GroupRole).toMap().value("name").toString(), QStringLiteral("Alpha"));
        QCOMPARE(view.data(view.index(2), LibraryView::GroupRole).toMap().value("count").toInt(), 2);
        QCOMPARE(view.rowOfGroup("Beta"), 4);
        QCOMPARE(view.rowOf(source.list.at(2)), 5);

        // A folded group keeps its header and shows no cards.
        source.collapsed.insert("Alpha");
        emit source.invalidated();
        view.flush();
        QCOMPARE(view.rowTotal(), 5);
        QCOMPARE(view.matchCount(), 2);
        QCOMPARE(view.rowOfId(source.list.at(0)->id()), -1);

        // Grouping off: no headers.
        source.collapsed.clear();
        view.setGrouped(false);
        view.flush();
        QCOMPARE(view.rowTotal(), 1);
        QCOMPARE(kindOf(view, 0), QStringLiteral("cards"));
        QCOMPARE(view.matchCount(), 4);
    }

    void onlyOneGroupMeansNoHeaders()
    {
        FakeSource source;
        source.add("x");
        source.add("y");
        LibraryView view(&source);
        QCOMPARE(view.rowTotal(), 1);
        QCOMPARE(kindOf(view, 0), QStringLiteral("cards"));
    }

    void aSearchHidesEmptyGroups()
    {
        FakeSource source;
        source.groupNames = { QString(), "Alpha" };
        source.add("needle", "Alpha");
        source.add("hay");
        LibraryView view(&source);
        view.setSearch("needle");
        view.flush();
        QCOMPARE(view.rowTotal(), 2);
        QCOMPARE(view.data(view.index(0), LibraryView::GroupRole).toMap().value("name").toString(), QStringLiteral("Alpha"));
    }

    void detailsArrivingLate()
    {
        // The Modded filter has to hear that the facts were read after the first look.
        FakeSource source;
        FakeItem* pack = source.add("Late pack");
        pack->kindValue = Listed::Kind::Unknown;
        pack->version = "";
        LibraryView view(&source);
        view.setFilter("modded");
        view.flush();
        QCOMPARE(view.matchCount(), 0);

        pack->kindValue = Listed::Kind::Modded;
        pack->version = "1.21.1";
        emit source.invalidated();
        view.flush();
        QCOMPARE(view.matchCount(), 1);

        // The same goes for a version sort and a version search.
        FakeItem* old = source.add("Old pack");
        old->kindValue = Listed::Kind::Modded;
        old->version = "1.7.10";
        view.setFilter("all");
        view.setSort("version");
        view.flush();
        QCOMPARE(shownNames(view), (QStringList{ "Late pack", "Old pack" }));
        pack->version = "1.6.4";
        emit source.invalidated();
        view.flush();
        QCOMPARE(shownNames(view), (QStringList{ "Old pack", "Late pack" }));
    }

    void removingOneDoesNotRebuildTheRest()
    {
        FakeSource source;
        for (int i = 0; i < 200; i++)
            source.add(QStringLiteral("Instance %1").arg(i, 3, 10, QLatin1Char('0')))->lastPlayedValue = 1000 - i;
        LibraryView view(&source);
        view.setColumns(4);
        view.flush();
        QCOMPARE(view.rowTotal(), 50);

        QSignalSpy reset(&view, &QAbstractItemModel::modelReset);
        QSignalSpy removed(&view, &QAbstractItemModel::rowsRemoved);
        QSignalSpy inserted(&view, &QAbstractItemModel::rowsInserted);
        QSignalSpy changed(&view, &QAbstractItemModel::dataChanged);
        QSignalSpy leaving(&view, &LibraryView::itemLeaving);
        QSignalSpy about(&view, &LibraryView::aboutToApply);

        FakeItem* victim = source.list.at(10);
        source.remove(victim);
        view.flush();

        QCOMPARE(reset.size(), 0);
        QCOMPARE(leaving.size(), 1);
        QCOMPARE(about.size(), 1);
        QCOMPARE(about.first().first().toBool(), true);  // a pure removal, which a page may animate
        // 199 cards: the last row loses one card, the others slide up. No row appears or goes
        // except the shorter last one staying in place, so nothing is removed or inserted.
        QCOMPARE(removed.size(), 0);
        QCOMPARE(inserted.size(), 0);
        QVERIFY(changed.size() >= 1);
        // Rows before the card are not touched at all.
        QVERIFY(changed.first().at(0).value<QModelIndex>().row() >= 2);
        QCOMPARE(view.matchCount(), 199);
        QCOMPARE(view.rowTotal(), 50);
        QCOMPARE(cardsInRow(view, 49), 3);
        for (int i = 0; i < view.matchCount(); i++)
            QVERIFY(view.flatAt(i) != nullptr);
    }

    void aRowsTokenChangesWithItsCards()
    {
        FakeSource source;
        for (int i = 0; i < 8; i++)
            source.add(QStringLiteral("I%1").arg(i))->lastPlayedValue = 100 - i;
        LibraryView view(&source);
        view.setColumns(4);
        view.flush();
        const QString before = view.data(view.index(0), LibraryView::TokenRole).toString();
        const QString other = view.data(view.index(1), LibraryView::TokenRole).toString();
        QVERIFY(before != other);
        // Removing the third card of the first row changes that row's token though its first card stays.
        source.remove(source.list.at(2));
        view.flush();
        QVERIFY(view.data(view.index(0), LibraryView::TokenRole).toString() != before);
    }

    void removingTheLastCardOfARowRemovesTheRow()
    {
        FakeSource source;
        for (int i = 0; i < 9; i++)
            source.add(QStringLiteral("I%1").arg(i))->lastPlayedValue = 100 - i;
        LibraryView view(&source);
        view.setColumns(4);
        view.flush();
        QCOMPARE(view.rowTotal(), 3);
        QSignalSpy removed(&view, &QAbstractItemModel::rowsRemoved);
        source.remove(source.list.last());
        view.flush();
        QCOMPARE(view.rowTotal(), 2);
        QCOMPARE(removed.size(), 1);
    }

    void aDeletedItemIsNeverTouchedAgain()
    {
        FakeSource source;
        source.add("stays");
        FakeItem* goes = source.add("goes");
        LibraryView view(&source);
        QCOMPARE(view.matchCount(), 2);
        QPointer<QObject> guard(goes);

        // Deleted without the view being told first (a path that skips the notice).
        source.list.removeAll(goes);
        delete goes;
        QVERIFY(guard.isNull());
        // Nothing reads the dead item: rows skip it and the walking helpers return nothing.
        QCOMPARE(cardsInRow(view, 0), 1);
        QVERIFY(!view.contains(nullptr));
        emit source.invalidated();
        view.flush();
        QCOMPARE(view.matchCount(), 1);
        QCOMPARE(shownNames(view), QStringList{ "stays" });
    }

    void addingPutsTheCardWhereItBelongs()
    {
        FakeSource source;
        FakeItem* a = source.add("A");
        a->lastPlayedValue = 30;
        FakeItem* b = source.add("B");
        b->lastPlayedValue = 10;
        LibraryView view(&source);
        QCOMPARE(shownNames(view), (QStringList{ "A", "B" }));

        QSignalSpy reset(&view, &QAbstractItemModel::modelReset);
        QSignalSpy entered(&view, &LibraryView::itemsEntered);
        FakeItem* c = source.add("C");
        c->lastPlayedValue = 20;
        emit source.itemAdded(c);
        view.flush();
        QCOMPARE(shownNames(view), (QStringList{ "A", "C", "B" }));
        QCOMPARE(reset.size(), 0);
        QCOMPARE(entered.size(), 1);
        QCOMPARE(entered.first().first().toList().size(), 1);
    }

    void aBigChangeIsNotAnimated()
    {
        FakeSource source;
        for (int i = 0; i < 10; i++)
            source.add(QStringLiteral("I%1").arg(i));
        LibraryView view(&source);
        QSignalSpy about(&view, &LibraryView::aboutToApply);
        for (int i = 0; i < 6; i++) {
            FakeItem* extra = source.add(QStringLiteral("More %1").arg(i));
            emit source.itemAdded(extra);
        }
        view.flush();
        QVERIFY(about.size() >= 1);
        QCOMPARE(about.last().first().toBool(), false);
    }

    void coversDifferBesideEachOther()
    {
        FakeSource source;
        for (int i = 0; i < 40; i++)
            source.add(QStringLiteral("Survival world %1").arg(i));
        LibraryView view(&source);
        view.setColumns(4);
        view.flush();
        // Every card was handed a picture, and none shares one with the card to its left or above.
        QList<QString> art;
        for (int i = 0; i < 40; i++) {
            auto* item = dynamic_cast<FakeItem*>(view.flatAt(i));
            QVERIFY(item);
            QVERIFY(!item->arts.isEmpty());
            art.append(item->arts.last());
        }
        for (int i = 0; i < 40; i++) {
            if (i % 4 != 0)
                QVERIFY(art.at(i) != art.at(i - 1));
            if (i >= 4)
                QVERIFY(art.at(i) != art.at(i - 4));
        }
        // Twenty pictures for forty cards: all of them come into use.
        QCOMPARE(QSet<QString>(art.begin(), art.end()).size(), 20);
    }

    void rowInfoDescribesARow()
    {
        FakeSource source;
        source.add("one")->lastPlayedValue = 2;
        source.add("two")->lastPlayedValue = 1;
        LibraryView view(&source);
        const QVariantMap info = view.rowInfo(0);
        QCOMPARE(info.value("kind").toString(), QStringLiteral("cards"));
        QCOMPARE(info.value("names").toStringList(), (QStringList{ "one", "two" }));
        QCOMPARE(info.value("firstId").toString(), source.list.at(0)->id());
        QVERIFY(view.rowInfo(5).isEmpty());
    }

    void bigLibraryRebuildIsQuick()
    {
        FakeSource source;
        for (int i = 0; i < 1200; i++) {
            FakeItem* item = source.add(QStringLiteral("Instance %1 with a longer name").arg(i));
            item->lastPlayedValue = (i * 7919) % 1200;
        }
        LibraryView view(&source);
        view.setSort("name");
        QElapsedTimer timer;
        timer.start();
        view.flush();
        const qint64 sorted = timer.elapsed();
        FakeItem* victim = source.list.at(600);
        timer.restart();
        source.remove(victim);
        view.flush();
        const qint64 removal = timer.elapsed();
        qInfo() << "1,200 instances: sort by name" << sorted << "ms, removing one" << removal << "ms";
        QCOMPARE(view.matchCount(), 1199);
        // Generous: this is a guard against going back to rebuilding everything, not a benchmark.
        QVERIFY2(removal < 50, qPrintable(QStringLiteral("removing one took %1 ms").arg(removal)));
    }
};

QTEST_GUILESS_MAIN(ShellLibraryViewTest)

#include "ShellLibraryView_test.moc"
