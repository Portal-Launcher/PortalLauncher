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

}  // namespace Portal
