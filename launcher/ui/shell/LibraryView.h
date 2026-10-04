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
class LibraryView : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY inputsChanged)
    Q_PROPERTY(QString sort READ sort WRITE setSort NOTIFY inputsChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY inputsChanged)
    Q_PROPERTY(bool grouped READ grouped WRITE setGrouped NOTIFY inputsChanged)
    Q_PROPERTY(int columns READ columns WRITE setColumns NOTIFY inputsChanged)
    Q_PROPERTY(QAbstractItemModel* rows READ rows CONSTANT)
    Q_PROPERTY(int rowTotal READ rowTotal NOTIFY shownChanged)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY shownChanged)

   public:
    enum Role { KindRole = Qt::UserRole + 1, GroupRole, TokenRole };

    // The one a QML-made view reads from.
    static void setSource(ItemSource* source) { s_source = source; }

    explicit LibraryView(QObject* parent = nullptr);
    explicit LibraryView(ItemSource* source, QObject* parent = nullptr);

    QString search() const { return m_search; }
    void setSearch(const QString& search);
    QString sort() const { return m_sort; }
    void setSort(const QString& sort);
    QString filter() const { return m_filter; }
    void setFilter(const QString& filter);
    bool grouped() const { return m_grouped; }
    void setGrouped(bool grouped);
    int columns() const { return m_columns; }
    void setColumns(int columns);

    QAbstractItemModel* rows() { return this; }
    int rowTotal() const { return static_cast<int>(m_rows.size()); }
    int matchCount() const { return static_cast<int>(m_flat.size()); }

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
    enum Pending { Nothing = 0, Layout = 1, Everything = 2 };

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

    static ItemSource* s_source;

    QPointer<ItemSource> m_source;
    QString m_search;
    QString m_sort = QStringLiteral("lastPlayed");
    QString m_filter = QStringLiteral("all");
    bool m_grouped = true;
    int m_columns = 4;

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
};

}  // namespace Portal
