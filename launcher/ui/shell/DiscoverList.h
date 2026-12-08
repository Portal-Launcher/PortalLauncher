// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace Portal {

// The rows of a Discover search. Each row is one hit, read by delegates as
// `modelData`, and the list only ever grows or starts over, so scrolling
// through hundreds of results never rebuilds what is already on screen.
class DiscoverList : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

   public:
    explicit DiscoverList(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    enum Roles { HitRole = Qt::UserRole + 1 };

    int rowCount(const QModelIndex& parent = QModelIndex()) const override { return parent.isValid() ? 0 : static_cast<int>(m_rows.size()); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return { { HitRole, "modelData" } }; }

    int count() const { return static_cast<int>(m_rows.size()); }
    // The same shape a ListModel gives: an object with `modelData`.
    Q_INVOKABLE QVariantMap get(int row) const;
    const QVariantMap& hitAt(int row) const { return m_rows.at(row); }

    void reset();
    void append(const QList<QVariantMap>& hits);
    // A row that was already shown learned something (it is on both sites).
    void replace(int row, const QVariantMap& hit);
    // The row of the hit with this id, or -1.
    int rowOf(const QString& id) const;
    // Takes away the rows `drop` says to; returns how many went.
    int removeWhere(const std::function<bool(const QVariantMap&)>& drop);

   signals:
    void countChanged();

   private:
    QList<QVariantMap> m_rows;
};

}  // namespace Portal
