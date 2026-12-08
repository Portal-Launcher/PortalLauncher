// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverList.h"

namespace Portal {

QVariant DiscoverList::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size() || role != HitRole)
        return {};
    return m_rows.at(index.row());
}

QVariantMap DiscoverList::get(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return {};
    return { { QStringLiteral("modelData"), m_rows.at(row) } };
}

void DiscoverList::reset()
{
    if (m_rows.isEmpty())
        return;
    beginResetModel();
    m_rows.clear();
    endResetModel();
    emit countChanged();
}

void DiscoverList::append(const QList<QVariantMap>& hits)
{
    if (hits.isEmpty())
        return;
    beginInsertRows(QModelIndex(), static_cast<int>(m_rows.size()), static_cast<int>(m_rows.size() + hits.size() - 1));
    m_rows.append(hits);
    endInsertRows();
    emit countChanged();
}

void DiscoverList::replace(int row, const QVariantMap& hit)
{
    if (row < 0 || row >= m_rows.size())
        return;
    m_rows[row] = hit;
    const QModelIndex at = index(row);
    emit dataChanged(at, at, { HitRole });
}

int DiscoverList::rowOf(const QString& id) const
{
    for (qsizetype i = 0; i < m_rows.size(); i++) {
        if (m_rows.at(i).value(QStringLiteral("id")).toString() == id)
            return static_cast<int>(i);
    }
    return -1;
}

int DiscoverList::removeWhere(const std::function<bool(const QVariantMap&)>& drop)
{
    int gone = 0;
    // From the back, one row at a time, so the rows that stay keep their delegates.
    for (qsizetype i = m_rows.size() - 1; i >= 0; i--) {
        if (!drop(m_rows.at(i)))
            continue;
        beginRemoveRows(QModelIndex(), static_cast<int>(i), static_cast<int>(i));
        m_rows.removeAt(i);
        endRemoveRows();
        gone++;
    }
    if (gone > 0)
        emit countChanged();
    return gone;
}

}  // namespace Portal
