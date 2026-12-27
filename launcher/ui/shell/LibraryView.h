// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QCollator>
#include <QCollatorSortKey>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <optional>

#include "ShellListed.h"

namespace Portal {

// A filtered, sorted, grouped view of the library, cut into rows so a plain
// ListView can virtualize a grid that has section headers. It is the model:
// `rows` is the view itself, and a change to the library reaches the list as
// the smallest set of inserted, removed and changed rows it can find, so one
// instance going away does not rebuild a thousand others.
//
// Roles of a row: kind ("header" or "cards"), group (for a header), and token,
// which is different whenever the cards in a row are. The cards themselves are
// read with cardAt(row, column), so a delegate that depends on token asks again
// when its row changes.
//
// Filters are words in a list. Words of one kind widen each other (two loaders
// show both), words of different kinds narrow (Fabric and 1.21.1 shows Fabric
// instances on 1.21.1). The kinds: "modded" and "vanilla"; "loader:<name>";
// "version:<version>"; and the flags "pinned", "updates", "shared", "never"
// (never played) and "attention", each a kind of its own.
//
// The selection lives here too, by instance id, over the instances shown: what
// the filter hides is let go of, so nothing acts on what is out of sight.
class LibraryView : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY inputsChanged)
    Q_PROPERTY(QString sort READ sort WRITE setSort NOTIFY inputsChanged)
    // One filter word, "all" for none and "custom" for more than one. Setting it replaces `filters`.
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY inputsChanged)
    Q_PROPERTY(QStringList filters READ filters WRITE setFilters NOTIFY inputsChanged)
    Q_PROPERTY(bool grouped READ grouped WRITE setGrouped NOTIFY inputsChanged)
    Q_PROPERTY(int columns READ columns WRITE setColumns NOTIFY inputsChanged)
    Q_PROPERTY(QAbstractItemModel* rows READ rows CONSTANT)
    Q_PROPERTY(int rowTotal READ rowTotal NOTIFY shownChanged)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY shownChanged)
    // What the search and the filters let through, folded groups included (matchCount leaves those out).
    Q_PROPERTY(int foundCount READ foundCount NOTIFY shownChanged)
    // What there is to filter by, counted over the whole library, so a filter never offers an empty answer:
    // [{ key, kind, label, count }], kind "flag", "kind", "loader" or "version", versions newest first.
    Q_PROPERTY(QVariantList facets READ facets NOTIFY facetsChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    // Goes up with every change to the selection, for bindings that ask isSelected().
    Q_PROPERTY(int selectionRevision READ selectionRevision NOTIFY selectionChanged)

   public:
    enum Role { KindRole = Qt::UserRole + 1, GroupRole, TokenRole };

    // The one a QML-made view reads from.
    static void setSource(ItemSource* source) { s_source = source; }

    explicit LibraryView(QObject* parent = nullptr);
    explicit LibraryView(ItemSource* source, QObject* parent = nullptr);

    QString search() const { return m_search; }
    void setSearch(const QString& search);
    // the model's own sort(column, order) stays in sight next to the property
    using QAbstractListModel::sort;
    QString sort() const { return m_sort; }
    void setSort(const QString& sort);
    QString filter() const;
    void setFilter(const QString& filter);
    QStringList filters() const { return m_filters; }
    void setFilters(const QStringList& filters);
    bool grouped() const { return m_grouped; }
    void setGrouped(bool grouped);
    int columns() const { return m_columns; }
    void setColumns(int columns);

    QAbstractItemModel* rows() { return this; }
    int rowTotal() const { return static_cast<int>(m_rows.size()); }
    int matchCount() const { return static_cast<int>(m_flat.size()); }
    int foundCount() const { return static_cast<int>(m_sorted.size()); }
    QVariantList facets() const { return m_facets; }
    int selectedCount() const { return static_cast<int>(m_selected.size()); }
    int selectionRevision() const { return m_selectionRevision; }

    Q_INVOKABLE bool hasFilter(const QString& word) const { return m_filters.contains(word); }
    Q_INVOKABLE void toggleFilter(const QString& word);
    Q_INVOKABLE void clearFilters();

    // Clicks: no modifier picks only this one, Ctrl adds or takes it away, Shift takes
    // everything from the last one picked to this one (and keeps the rest with Ctrl).
    Q_INVOKABLE void select(QObject* item, int modifiers = 0);
    Q_INVOKABLE void setSelected(QObject* item, bool on);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE bool isSelected(QObject* item) const;
    // In the order they are shown.
    Q_INVOKABLE QVariantList selectedItems() const;
    // A band dragged over the grid: rows and columns of the cards it covers, ends included.
    // beginBand keeps what was selected when `add` is true (Ctrl held), else starts empty.
    Q_INVOKABLE void beginBand(bool add);
    Q_INVOKABLE void bandTo(int row0, int column0, int row1, int column1);
    Q_INVOKABLE void endBand();

    // Groups in an order of the person's own: `order` first in that order, the rest by name after.
    static QStringList orderGroups(QStringList names, const QStringList& order);
    // The order after `name` is moved to place `to` among `shown`.
    static QStringList moveInOrder(QStringList shown, const QString& name, int to);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The instance in a column of a row of cards, or null.
    Q_INVOKABLE QObject* cardAt(int row, int column) const;
    // The shown instances in reading order, for keyboard walking.
    Q_INVOKABLE QObject* flatAt(int index) const;
    Q_INVOKABLE int flatIndexOf(QObject* item) const;
    Q_INVOKABLE bool contains(QObject* item) const;
    // The row of cards an instance is in, or -1.
    Q_INVOKABLE int rowOf(QObject* item) const;
    Q_INVOKABLE int rowOfId(const QString& instanceId) const;
    Q_INVOKABLE int rowOfGroup(const QString& group) const;
    // { kind, group, firstId, names } of one row, for a script and for remembering a place.
    Q_INVOKABLE QVariantMap rowInfo(int row) const;

    // Applies what is waiting right now instead of at the end of the event turn.
    void flush();

   signals:
    // An input (search, sort, filter, grouping, columns) is about to change what is shown.
    void inputsChanged();
    // The rows changed; rowTotal and matchCount may have too.
    void shownChanged();
    // An instance that was shown is going away, said while it still exists.
    void itemLeaving(QObject* item);
    // Just before the rows change. `membershipOnly` is true when it is only
    // because a few instances came or went, which is when a page may animate it.
    void aboutToApply(bool membershipOnly);
    // Instances that appeared in this change, when only a few did.
    void itemsEntered(const QVariantList& items);
    void facetsChanged();
    void selectionChanged();

   private:
    struct Slot {
        QPointer<QObject> guard;
        Listed* item = nullptr;
        bool alive() const { return !guard.isNull(); }
    };
    // What a row of the list is made of.
    struct Row {
        bool header = false;
        QVariantMap group;
        QList<Slot> items;
    };
    // What the view reads about an instance once per rebuild.
    struct Key {
        Listed* item = nullptr;
        QPointer<QObject> guard;
        QString id;
        QString name;
        QString version;
        QString group;
        double number = 0;
        bool unknownVersion = false;
        std::optional<QCollatorSortKey> text;
    };
    enum Pending { Nothing = 0, Layout = 1, Counts = 2, Everything = 3 };

    void schedule(Pending level);
    void run();
    void collect();
    void layout();
    void apply(QList<Row> next, QList<Slot> flat);
    void addItem(Listed* item);
    void removeItem(Listed* item);
    Key makeKey(Listed* item) const;
    bool passes(const Key& key) const;
    bool before(const Key& a, const Key& b) const;
    void connectSource();
    void countFacets(const QList<Listed*>& all);
    QString idOf(QObject* item) const;
    void selectionTouched();

    static ItemSource* s_source;

    QPointer<ItemSource> m_source;
    QString m_search;
    QString m_sort = QStringLiteral("lastPlayed");
    QStringList m_filters;
    // The filter words by kind: words of one kind widen, kinds narrow.
    QHash<QString, QSet<QString>> m_facetSets;
    QVariantList m_facets;
    bool m_grouped = true;
    int m_columns = 4;

    QSet<QString> m_selected;
    QString m_anchor;
    QSet<QString> m_bandBase;
    int m_selectionRevision = 0;

    QStringList m_words;
    QCollator m_collator;
    QList<Key> m_sorted;
    QList<Row> m_rows;
    QList<Slot> m_flat;
    QHash<QObject*, int> m_flatIndex;
    QHash<QObject*, int> m_rowOfItem;
    QHash<QString, int> m_rowOfId;
    QHash<QString, int> m_rowOfGroup;
    QSet<QString> m_added;
    QSet<QString> m_removed;
    Pending m_pending = Nothing;
    QTimer m_timer;
    QTimer m_nothingFound;  // a search that found nothing, until it counts as one
    bool m_nothingCounted = false;
};

}  // namespace Portal
