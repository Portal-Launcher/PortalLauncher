// SPDX-License-Identifier: GPL-3.0-only
#include "LibraryView.h"

#include <algorithm>
#include <utility>

namespace Portal {

ItemSource* LibraryView::s_source = nullptr;

LibraryView::LibraryView(QObject* parent) : LibraryView(s_source, parent) {}

LibraryView::LibraryView(ItemSource* source, QObject* parent) : QAbstractListModel(parent), m_source(source)
{
    m_collator.setNumericMode(true);
    m_collator.setCaseSensitivity(Qt::CaseInsensitive);

    // Several inputs often change in the same turn of the event loop (typing
    // in the filter while the window resizes); apply them once for all.
    m_timer.setSingleShot(true);
    m_timer.setInterval(0);
    connect(&m_timer, &QTimer::timeout, this, &LibraryView::run);
    connectSource();
    collect();
    layout();
}

void LibraryView::connectSource()
{
    if (!m_source)
        return;
    connect(m_source, &ItemSource::invalidated, this, [this] { schedule(Everything); });
    connect(m_source, &ItemSource::itemAdded, this, &LibraryView::addItem);
    connect(m_source, &ItemSource::itemRemoving, this, &LibraryView::removeItem);
}

void LibraryView::setSearch(const QString& search)
{
    if (m_search == search)
        return;
    m_search = search;
    emit inputsChanged();
    schedule(Everything);
}

void LibraryView::setSort(const QString& sort)
{
    if (m_sort == sort)
        return;
    m_sort = sort;
    emit inputsChanged();
    schedule(Everything);
}

void LibraryView::setFilter(const QString& filter)
{
    if (m_filter == filter)
        return;
    m_filter = filter;
    emit inputsChanged();
    schedule(Everything);
}

void LibraryView::setGrouped(bool grouped)
{
    if (m_grouped == grouped)
        return;
    m_grouped = grouped;
    emit inputsChanged();
    schedule(Layout);
}

void LibraryView::setColumns(int columns)
{
    columns = std::max(1, columns);
    if (m_columns == columns)
        return;
    m_columns = columns;
    emit inputsChanged();
    schedule(Layout);
}

void LibraryView::schedule(Pending level)
{
    m_pending = std::max(m_pending, level);
    m_timer.start();
}

void LibraryView::flush()
{
    m_timer.stop();
    run();
}

void LibraryView::run()
{
    const Pending level = std::exchange(m_pending, Nothing);
    if (level == Nothing)
        return;
    if (level == Everything)
        collect();
    layout();
}

// What an instance is sorted and filtered by, read once.
LibraryView::Key LibraryView::makeKey(Listed* item) const
{
    Key key;
    key.item = item;
    key.guard = item->object();
    key.id = item->id();
    key.name = item->name();
    key.version = item->mcVersion();
    key.group = item->group();
    if (m_sort == QLatin1String("name")) {
        key.text = m_collator.sortKey(key.name);
    } else if (m_sort == QLatin1String("version")) {
        key.unknownVersion = item->kind() == Listed::Kind::Unknown;
        key.text = m_collator.sortKey(key.version);
    } else if (m_sort == QLatin1String("playtime")) {
        key.number = item->playedSeconds();
    } else if (m_sort == QLatin1String("created")) {
        key.number = item->created();
    } else {
        key.number = item->lastPlayed();
    }
    return key;
}

bool LibraryView::passes(const Key& key) const
{
    Listed* item = key.item;
    if (m_filter == QLatin1String("pinned") && !item->pinned())
        return false;
    if (m_filter == QLatin1String("modded") && item->kind() != Listed::Kind::Modded)
        return false;
    if (m_filter == QLatin1String("vanilla") && item->kind() != Listed::Kind::Vanilla)
        return false;
    if (m_filter == QLatin1String("shared") && !item->shared())
        return false;
    if (m_filter == QLatin1String("updates") && !item->hasUpdate())
        return false;
    if (m_words.isEmpty())
        return true;
    const QString hay = (key.name + QLatin1Char(' ') + key.version + QLatin1Char(' ') + item->loader() + QLatin1Char(' ') + key.group).toLower();
    for (const QString& word : m_words) {
        if (!hay.contains(word))
            return false;
    }
    return true;
}

// The order the library is shown in.
bool LibraryView::before(const Key& a, const Key& b) const
{
    if (m_sort == QLatin1String("name"))
        return a.text->compare(*b.text) < 0;
    if (m_sort == QLatin1String("version")) {
        // Newest first, and the ones whose version is not known last.
        if (a.unknownVersion != b.unknownVersion)
            return !a.unknownVersion;
        return a.text->compare(*b.text) > 0;
    }
    return a.number > b.number;
}

// Reads every instance, filters and sorts them.
void LibraryView::collect()
{
    m_sorted.clear();
    if (!m_source)
        return;
    m_words = m_search.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);

    const QList<Listed*> all = m_source->items();
    m_sorted.reserve(all.size());
    for (Listed* item : all) {
        Key key = makeKey(item);
        if (passes(key))
            m_sorted.append(std::move(key));
    }
    std::stable_sort(m_sorted.begin(), m_sorted.end(), [this](const Key& a, const Key& b) { return before(a, b); });
}

// An instance came back or was made: it goes where it belongs, with no need to
// look at the others again.
void LibraryView::addItem(Listed* item)
{
    if (!m_source)
        return;
    const Key key = makeKey(item);
    m_added.insert(key.id);
    m_removed.remove(key.id);
    if (passes(key)) {
        const auto at = std::upper_bound(m_sorted.begin(), m_sorted.end(), key, [this](const Key& a, const Key& b) { return before(a, b); });
        m_sorted.insert(at, key);
    }
    schedule(Layout);
}

// Said while the instance still exists: it is let go of at once, so nothing
// here can point at it after it is deleted.
void LibraryView::removeItem(Listed* item)
{
    const auto at = std::find_if(m_sorted.begin(), m_sorted.end(), [item](const Key& key) { return key.item == item; });
    if (at != m_sorted.end()) {
        const QString id = at->id;
        if (QObject* object = at->guard.data())
            emit itemLeaving(object);
        m_removed.insert(id);
        m_added.remove(id);
        m_sorted.erase(at);
    }
    schedule(Layout);
}

// Cuts the sorted list into rows and hands the difference to the list.
void LibraryView::layout()
{
    QList<Row> rows;
    QList<Slot> flat;
    QStringList names;
    if (m_source) {
        auto chunk = [&](const QList<int>& members) {
            for (qsizetype i = 0; i < members.size(); i += m_columns) {
                Row row;
                for (qsizetype j = i; j < std::min<qsizetype>(i + m_columns, members.size()); j++) {
                    const Key& key = m_sorted.at(members.at(j));
                    row.items.append({ key.guard, key.item });
                    flat.append({ key.guard, key.item });
                    names.append(key.name);
                }
                rows.append(std::move(row));
            }
        };

        // Where each group's cards start in `flat`, for the covers.
        QList<qsizetype> groupAt;
        const QVariantList groups = m_source->groups();
        if (m_grouped && groups.size() > 1) {
            QHash<QString, QList<int>> byGroup;
            for (int i = 0; i < m_sorted.size(); i++)
                byGroup[m_sorted.at(i).group].append(i);
            for (const QVariant& value : groups) {
                QVariantMap group = value.toMap();
                const QList<int> members = byGroup.value(group.value("name").toString());
                if (members.isEmpty())
                    continue;
                group["count"] = static_cast<int>(members.size());
                Row header;
                header.header = true;
                header.group = group;
                rows.append(std::move(header));
                if (!group.value("collapsed").toBool()) {
                    groupAt.append(flat.size());
                    chunk(members);
                }
            }
        } else {
            groupAt.append(0);
            QList<int> members;
            members.reserve(m_sorted.size());
            for (int i = 0; i < m_sorted.size(); i++)
                members.append(i);
            chunk(members);
        }

        // Covers: each card keeps the picture its name picks unless that would sit
        // next to the same picture, or repeat inside its group.
        // With no stock pictures there is nothing to hand out, and asking every card what it shows is not free.
        QList<CoverPicker::Card> cards;
        const bool pictures = m_source->covers().count() > 0;
        cards.reserve(pictures ? flat.size() : 0);
        int group = 0;
        for (qsizetype i = 0; pictures && i < flat.size(); i++) {
            while (group + 1 < groupAt.size() && i >= groupAt.at(group + 1))
                group++;
            cards.append({ names.at(i), flat.at(i).item->usesDefaultCover(), group });
        }
        const QList<int> picks = m_source->covers().assign(cards, m_columns);
        const QStringList art = m_source->covers().names();
        for (qsizetype i = 0; i < picks.size(); i++) {
            if (picks.at(i) >= 0 && flat.at(i).alive())
                flat.at(i).item->setDefaultArt(art.at(picks.at(i)));
        }
    }
    apply(std::move(rows), std::move(flat));
}

void LibraryView::apply(QList<Row> next, QList<Slot> flat)
{
    auto same = [](const Row& a, const Row& b) {
        if (a.header != b.header || a.group != b.group || a.items.size() != b.items.size())
            return false;
        for (qsizetype i = 0; i < a.items.size(); i++) {
            if (a.items.at(i).item != b.items.at(i).item || a.items.at(i).guard != b.items.at(i).guard)
                return false;
        }
        return true;
    };

    const qsizetype oldCount = m_rows.size();
    const qsizetype newCount = next.size();
    qsizetype prefix = 0;
    while (prefix < std::min(oldCount, newCount) && same(m_rows.at(prefix), next.at(prefix)))
        prefix++;
    qsizetype suffix = 0;
    while (suffix < std::min(oldCount, newCount) - prefix && same(m_rows.at(oldCount - 1 - suffix), next.at(newCount - 1 - suffix)))
        suffix++;
    const qsizetype oldMiddle = oldCount - prefix - suffix;
    const qsizetype newMiddle = newCount - prefix - suffix;

    const qsizetype moved = m_added.size() + m_removed.size();
    const bool membershipOnly = moved > 0 && moved <= 3;
    const bool changed = oldMiddle > 0 || newMiddle > 0;
    if (changed)
        emit aboutToApply(membershipOnly);

    // Rows in the middle that stay the same kind are changed in place, which is
    // what a card sliding into the slot before it looks like from here. A row
    // that turns into the other kind is replaced, so the list builds the right
    // delegate for it; whatever is left over is removed or inserted.
    const qsizetype common = std::min(oldMiddle, newMiddle);
    for (qsizetype i = 0; i < common; i++) {
        const qsizetype at = prefix + i;
        if (m_rows.at(at).header == next.at(at).header) {
            m_rows[at] = next.at(at);
            continue;
        }
        beginRemoveRows(QModelIndex(), static_cast<int>(at), static_cast<int>(at));
        m_rows.removeAt(at);
        endRemoveRows();
        beginInsertRows(QModelIndex(), static_cast<int>(at), static_cast<int>(at));
        m_rows.insert(at, next.at(at));
        endInsertRows();
    }
    // One notice for the whole stretch is cheaper than one per row, and the list
    // only reads the rows it has on screen.
    if (common > 0)
        emit dataChanged(index(static_cast<int>(prefix)), index(static_cast<int>(prefix + common - 1)));
    if (oldMiddle > common) {
        const qsizetype from = prefix + common;
        const qsizetype to = prefix + oldMiddle - 1;
        beginRemoveRows(QModelIndex(), static_cast<int>(from), static_cast<int>(to));
        m_rows.erase(m_rows.begin() + from, m_rows.begin() + to + 1);
        endRemoveRows();
    }
    if (newMiddle > common) {
        const qsizetype from = prefix + common;
        const qsizetype to = prefix + newMiddle - 1;
        beginInsertRows(QModelIndex(), static_cast<int>(from), static_cast<int>(to));
        for (qsizetype i = from; i <= to; i++)
            m_rows.insert(i, next.at(i));
        endInsertRows();
    }

    m_flat = std::move(flat);
    m_flatIndex.clear();
    m_rowOfItem.clear();
    m_rowOfId.clear();
    m_rowOfGroup.clear();
    for (qsizetype i = 0; i < m_flat.size(); i++)
        m_flatIndex.insert(m_flat.at(i).guard.data(), static_cast<int>(i));
    for (int r = 0; r < m_rows.size(); r++) {
        const Row& row = m_rows.at(r);
        if (row.header) {
            m_rowOfGroup.insert(row.group.value("name").toString(), r);
            continue;
        }
        for (const Slot& slot : row.items) {
            if (!slot.alive())
                continue;
            m_rowOfItem.insert(slot.guard.data(), r);
            m_rowOfId.insert(slot.item->id(), r);
        }
    }

    QVariantList entered;
    if (membershipOnly) {
        for (const Slot& slot : std::as_const(m_flat)) {
            if (slot.alive() && m_added.contains(slot.item->id()))
                entered.append(QVariant::fromValue(slot.guard.data()));
        }
    }
    m_added.clear();
    m_removed.clear();

    if (changed || !entered.isEmpty())
        emit shownChanged();
    if (!entered.isEmpty())
        emit itemsEntered(entered);
}

int LibraryView::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant LibraryView::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Row& row = m_rows.at(index.row());
    switch (role) {
        case KindRole:
            return row.header ? QStringLiteral("header") : QStringLiteral("cards");
        case GroupRole:
            return row.group;
        case TokenRole: {
            // The instances in the row, so it differs whenever they do.
            QString token;
            for (const Slot& slot : row.items) {
                if (slot.alive())
                    token += QString::number(reinterpret_cast<quintptr>(slot.guard.data()), 16) + QLatin1Char(',');
            }
            return token;
        }
    }
    return {};
}

QHash<int, QByteArray> LibraryView::roleNames() const
{
    return { { KindRole, "kind" }, { GroupRole, "group" }, { TokenRole, "token" } };
}

QObject* LibraryView::cardAt(int row, int column) const
{
    if (row < 0 || row >= m_rows.size() || column < 0)
        return nullptr;
    const Row& r = m_rows.at(row);
    return column < r.items.size() ? r.items.at(column).guard.data() : nullptr;
}

QObject* LibraryView::flatAt(int index) const
{
    return index >= 0 && index < m_flat.size() ? m_flat.at(index).guard.data() : nullptr;
}

int LibraryView::flatIndexOf(QObject* item) const
{
    return item ? m_flatIndex.value(item, -1) : -1;
}

bool LibraryView::contains(QObject* item) const
{
    return item && m_flatIndex.contains(item);
}

int LibraryView::rowOf(QObject* item) const
{
    return item ? m_rowOfItem.value(item, -1) : -1;
}

int LibraryView::rowOfId(const QString& instanceId) const
{
    return m_rowOfId.value(instanceId, -1);
}

int LibraryView::rowOfGroup(const QString& group) const
{
    return m_rowOfGroup.value(group, -1);
}

QVariantMap LibraryView::rowInfo(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return {};
    const Row& r = m_rows.at(row);
    QStringList names;
    QString firstId;
    for (const Slot& slot : r.items) {
        if (!slot.alive())
            continue;
        if (firstId.isEmpty())
            firstId = slot.item->id();
        names.append(slot.item->name());
    }
    return { { "kind", r.header ? QStringLiteral("header") : QStringLiteral("cards") },
             { "group", r.group.value("name").toString() },
             { "firstId", firstId },
             { "names", names } };
}

}  // namespace Portal
