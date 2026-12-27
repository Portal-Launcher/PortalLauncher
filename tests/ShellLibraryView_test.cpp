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
    QString loader() const override { return kindValue == Kind::Modded ? loaderName : kindValue == Kind::Vanilla ? QStringLiteral("Vanilla") : QString(); }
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
    double sizeBytes() const override { return sizeValue; }
    bool needsAttention() const override { return attentionValue; }

    QString loaderName = QStringLiteral("Fabric");
    double sizeValue = -1;
    bool attentionValue = false;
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
    void wantSizes() override { sizesWanted++; }
    int sizesWanted = 0;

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

    void filterWordsWidenWithinAKindAndNarrowAcross()
    {
        FakeSource source;
        FakeItem* fabric21 = source.add("Fabric 21");
        fabric21->kindValue = Listed::Kind::Modded;
        FakeItem* fabric20 = source.add("Fabric 20");
        fabric20->kindValue = Listed::Kind::Modded;
        fabric20->version = "1.20.1";
        FakeItem* neo21 = source.add("Neo 21");
        neo21->kindValue = Listed::Kind::Modded;
        neo21->loaderName = "NeoForge";
        neo21->pinnedValue = true;
        FakeItem* plain = source.add("Plain 21");
        plain->lastPlayedValue = 5;
        FakeItem* broken = source.add("Broken");
        broken->kindValue = Listed::Kind::Unknown;
        broken->attentionValue = true;
        LibraryView view(&source);

        auto shownWith = [&](const QStringList& words) {
            view.setFilters(words);
            view.flush();
            QStringList names = shownNames(view);
            names.sort();
            return names;
        };
        QCOMPARE(shownWith({ "loader:fabric" }), (QStringList{ "Fabric 20", "Fabric 21" }));
        QCOMPARE(shownWith({ "loader:fabric", "loader:neoforge" }), (QStringList{ "Fabric 20", "Fabric 21", "Neo 21" }));
        QCOMPARE(shownWith({ "loader:fabric", "version:1.21.1" }), QStringList{ "Fabric 21" });
        QCOMPARE(shownWith({ "version:1.21.1" }), (QStringList{ "Fabric 21", "Neo 21", "Plain 21" }));
        QCOMPARE(shownWith({ "version:1.21.1", "pinned" }), QStringList{ "Neo 21" });
        // Never played: everything but the one with a last played time.
        QCOMPARE(shownWith({ "never" }).size(), 4);
        QCOMPARE(shownWith({ "attention" }), QStringList{ "Broken" });
        QCOMPARE(shownWith({ "modded", "vanilla" }).size(), 4);
        // The single-word property still speaks for one word, and for none.
        view.setFilters({ "pinned" });
        QCOMPARE(view.filter(), QStringLiteral("pinned"));
        view.setFilters({ "pinned", "never" });
        QCOMPARE(view.filter(), QStringLiteral("custom"));
        view.setFilter("all");
        QVERIFY(view.filters().isEmpty());
        view.toggleFilter("shared");
        view.toggleFilter("shared");
        QVERIFY(view.filters().isEmpty());
        // Repeats and "all" are not words.
        view.setFilters({ "pinned", "pinned", "all" });
        QCOMPARE(view.filters(), QStringList{ "pinned" });
    }

    void facetsFollowWhatComesAndGoes()
    {
        FakeSource source;
        for (int i = 0; i < 3; i++)
            source.add(QStringLiteral("Modded %1").arg(i))->kindValue = Listed::Kind::Modded;
        FakeItem* only = source.add("The only vanilla one");
        LibraryView view(&source);
        const auto count = [&view](const QString& key) {
            for (const QVariant& value : view.facets()) {
                if (value.toMap().value("key").toString() == key)
                    return value.toMap().value("count").toInt();
            }
            return 0;
        };
        QCOMPARE(count("vanilla"), 1);
        QCOMPARE(count("modded"), 3);

        source.remove(only);
        view.flush();
        QCOMPARE(count("vanilla"), 0);
        QCOMPARE(count("modded"), 3);

        FakeItem* back = source.add("Back");
        emit source.itemAdded(back);
        view.flush();
        QCOMPARE(count("vanilla"), 1);
    }

    void facetsCountTheWholeLibrary()
    {
        FakeSource source;
        for (int i = 0; i < 3; i++) {
            FakeItem* item = source.add(QStringLiteral("Fabric %1").arg(i));
            item->kindValue = Listed::Kind::Modded;
        }
        FakeItem* neo = source.add("Neo");
        neo->kindValue = Listed::Kind::Modded;
        neo->loaderName = "NeoForge";
        neo->version = "1.20.1";
        FakeItem* old = source.add("Old");
        old->version = "1.8.9";
        source.add("Unread")->kindValue = Listed::Kind::Unknown;
        LibraryView view(&source);
        view.setFilters({ "loader:neoforge" });
        view.flush();

        QHash<QString, int> counts;
        QStringList versions;
        for (const QVariant& value : view.facets()) {
            const QVariantMap facet = value.toMap();
            counts.insert(facet.value("key").toString(), facet.value("count").toInt());
            if (facet.value("kind").toString() == QLatin1String("version"))
                versions.append(facet.value("label").toString());
        }
        // Picking one loader leaves the others on offer.
        QCOMPARE(counts.value("loader:fabric"), 3);
        QCOMPARE(counts.value("loader:neoforge"), 1);
        QCOMPARE(counts.value("modded"), 4);
        QCOMPARE(counts.value("vanilla"), 1);
        QCOMPARE(counts.value("never"), 6);
        // Nothing pinned, so no pinned facet; an unreadable instance gives no version.
        QVERIFY(!counts.contains("pinned"));
        QCOMPARE(versions, (QStringList{ "1.21.1", "1.20.1", "1.8.9" }));
    }

    void sizeSortAsksForSizesAndPutsTheUnknownLast()
    {
        FakeSource source;
        source.add("Small")->sizeValue = 10;
        source.add("Unknown");
        source.add("Big")->sizeValue = 3000;
        LibraryView view(&source);
        QCOMPARE(source.sizesWanted, 0);
        view.setSort("size");
        view.flush();
        QCOMPARE(source.sizesWanted, 1);
        QCOMPARE(shownNames(view), (QStringList{ "Big", "Small", "Unknown" }));
    }

    void clicksSelect()
    {
        FakeSource source;
        for (int i = 0; i < 6; i++)
            source.add(QStringLiteral("I%1").arg(i))->lastPlayedValue = 100 - i;
        LibraryView view(&source);
        view.flush();
        QSignalSpy changed(&view, &LibraryView::selectionChanged);
        auto at = [&](int i) { return view.flatAt(i); };
        auto picked = [&] {
            QStringList names;
            for (const QVariant& value : view.selectedItems())
                names.append(dynamic_cast<FakeItem*>(value.value<QObject*>())->name());
            return names;
        };

        view.select(at(1));
        QCOMPARE(picked(), QStringList{ "I1" });
        view.select(at(3), Qt::ControlModifier);
        QCOMPARE(picked(), (QStringList{ "I1", "I3" }));
        // Shift reaches from the last one picked (I3), and replaces the rest.
        view.select(at(5), Qt::ShiftModifier);
        QCOMPARE(picked(), (QStringList{ "I3", "I4", "I5" }));
        // Ctrl and Shift together add the range to what is there.
        view.select(at(0), Qt::ControlModifier);
        view.select(at(1), Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(picked(), (QStringList{ "I0", "I1", "I3", "I4", "I5" }));
        // Ctrl on a picked one takes it away.
        view.select(at(4), Qt::ControlModifier);
        QVERIFY(!view.isSelected(at(4)));
        QCOMPARE(view.selectedCount(), 4);
        view.selectAll();
        QCOMPARE(view.selectedCount(), 6);
        view.clearSelection();
        QCOMPARE(view.selectedCount(), 0);
        QVERIFY(changed.size() >= 7);
        // Shift with nothing picked before picks just the one.
        view.select(at(2), Qt::ShiftModifier);
        QCOMPARE(picked(), QStringList{ "I2" });
    }

    void whatTheFilterHidesIsLetGo()
    {
        FakeSource source;
        FakeItem* keep = source.add("keep");
        keep->pinnedValue = true;
        FakeItem* hide = source.add("hide");
        LibraryView view(&source);
        view.selectAll();
        QCOMPARE(view.selectedCount(), 2);
        view.setFilters({ "pinned" });
        view.flush();
        QCOMPARE(view.selectedCount(), 1);
        QVERIFY(view.isSelected(keep));
        // Bringing it back into view does not select it again.
        view.setFilters({});
        view.flush();
        QVERIFY(!view.isSelected(hide));
        // A removed instance leaves the selection too.
        view.selectAll();
        source.remove(hide);
        view.flush();
        QCOMPARE(view.selectedCount(), 1);
    }

    void aBandPicksTheCardsItCovers()
    {
        FakeSource source;
        for (int i = 0; i < 12; i++)
            source.add(QStringLiteral("I%1").arg(i, 2, 10, QLatin1Char('0')))->lastPlayedValue = 100 - i;
        LibraryView view(&source);
        view.setColumns(4);
        view.flush();
        // Rows: I00-I03, I04-I07, I08-I11. A band over the middle two columns of the first two rows.
        view.beginBand(false);
        view.bandTo(0, 1, 1, 2);
        QStringList names;
        for (const QVariant& value : view.selectedItems())
            names.append(dynamic_cast<FakeItem*>(value.value<QObject*>())->name());
        QCOMPARE(names, (QStringList{ "I01", "I02", "I05", "I06" }));
        // The band shrinking gives back what it no longer covers.
        view.bandTo(0, 1, 0, 1);
        QCOMPARE(view.selectedCount(), 1);
        view.endBand();
        // With Ctrl the band adds to what was there; past the last row and column it stops at the edge.
        view.beginBand(true);
        view.bandTo(2, 3, 9, 9);
        view.endBand();
        QCOMPARE(view.selectedCount(), 2);
        QVERIFY(view.isSelected(view.flatAt(1)));
        QVERIFY(view.isSelected(view.flatAt(11)));
    }

    void groupsKeepAnOrderOfTheirOwn()
    {
        const QStringList names{ "Survival", "alpha", "Modpacks", "Zed" };
        // No order yet: by name, case ignored.
        QCOMPARE(LibraryView::orderGroups(names, {}), (QStringList{ "alpha", "Modpacks", "Survival", "Zed" }));
        // The ones placed come first, in their order; a new group goes after them by name.
        QCOMPARE(LibraryView::orderGroups(names, { "Zed", "Survival" }), (QStringList{ "Zed", "Survival", "alpha", "Modpacks" }));
        // A group in the order that no longer exists is ignored.
        QCOMPARE(LibraryView::orderGroups({ "b", "a" }, { "gone", "b" }), (QStringList{ "b", "a" }));
        QCOMPARE(LibraryView::moveInOrder({ "a", "b", "c" }, "c", 0), (QStringList{ "c", "a", "b" }));
        QCOMPARE(LibraryView::moveInOrder({ "a", "b", "c" }, "a", 9), (QStringList{ "b", "c", "a" }));
        QCOMPARE(LibraryView::moveInOrder({ "a", "b" }, "x", 0), (QStringList{ "a", "b" }));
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
