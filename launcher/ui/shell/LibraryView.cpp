// SPDX-License-Identifier: GPL-3.0-only
#include "LibraryView.h"

#include <QCollator>
#include <QHash>

#include <algorithm>
#include <optional>

#include "InstanceItem.h"
#include "ShellLibrary.h"

namespace Portal {

Library* LibraryView::s_library = nullptr;

LibraryView::LibraryView(QObject* parent) : QObject(parent)
{
    // Several inputs often change in the same turn of the event loop (typing
    // in the filter while the window resizes); rebuild once for all of them.
    m_timer.setSingleShot(true);
    m_timer.setInterval(0);
    connect(&m_timer, &QTimer::timeout, this, &LibraryView::rebuild);
    if (s_library)
        connect(s_library, &Library::changed, this, &LibraryView::schedule);
    rebuild();
}

void LibraryView::setSearch(const QString& search)
{
    if (m_search == search)
        return;
    m_search = search;
    emit inputsChanged();
    schedule();
}

void LibraryView::setSort(const QString& sort)
{
    if (m_sort == sort)
        return;
    m_sort = sort;
    emit inputsChanged();
    schedule();
}

void LibraryView::setFilter(const QString& filter)
{
    if (m_filter == filter)
        return;
    m_filter = filter;
    emit inputsChanged();
    schedule();
}

void LibraryView::setGrouped(bool grouped)
{
    if (m_grouped == grouped)
        return;
    m_grouped = grouped;
    emit inputsChanged();
    schedule();
}

void LibraryView::setColumns(int columns)
{
    columns = std::max(1, columns);
    if (m_columns == columns)
        return;
    m_columns = columns;
    emit inputsChanged();
    schedule();
}

void LibraryView::schedule()
{
    m_timer.start();
}

void LibraryView::rebuild()
{
    if (!s_library)
        return;

    const QStringList words = m_search.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    auto matches = [&](InstanceItem* item) {
        if (m_filter == QLatin1String("pinned") && !item->pinned())
            return false;
        if (m_filter == QLatin1String("modded") && item->loader() == QLatin1String("Vanilla"))
            return false;
        if (m_filter == QLatin1String("vanilla") && item->loader() != QLatin1String("Vanilla"))
            return false;
        if (m_filter == QLatin1String("shared") && item->shareRole().isEmpty())
            return false;
        if (m_filter == QLatin1String("updates") && item->updateCount() == 0)
            return false;
        if (words.isEmpty())
            return true;
        const QString hay = (item->name() + QLatin1Char(' ') + item->mcVersion() + QLatin1Char(' ') + item->loader() + QLatin1Char(' ') +
                             item->group())
                                .toLower();
        for (const QString& word : words) {
            if (!hay.contains(word))
                return false;
        }
        return true;
    };

    QList<InstanceItem*> list;
    for (InstanceItem* item : s_library->items()) {
        if (matches(item))
            list.append(item);
    }

    // The keys are read once per instance and then compared. Asking each instance
    // for its settings on every comparison costs tens of milliseconds at a thousand.
    struct Keyed {
        InstanceItem* item;
        double number;
        std::optional<QCollatorSortKey> text;
    };
    const bool byName = m_sort == QLatin1String("name");
    const bool byVersion = m_sort == QLatin1String("version");
    QCollator natural;
    natural.setNumericMode(true);
    natural.setCaseSensitivity(Qt::CaseInsensitive);
    QList<Keyed> keyed;
    keyed.reserve(list.size());
    for (InstanceItem* item : std::as_const(list)) {
        if (byName)
            keyed.append({ item, 0, natural.sortKey(item->name()) });
        else if (byVersion)
            keyed.append({ item, 0, natural.sortKey(item->mcVersion()) });
        else if (m_sort == QLatin1String("playtime"))
            keyed.append({ item, static_cast<double>(item->playtime()), std::nullopt });
        else if (m_sort == QLatin1String("created"))
            keyed.append({ item, item->created(), std::nullopt });
        else
            keyed.append({ item, item->lastPlayed(), std::nullopt });
    }
    std::stable_sort(keyed.begin(), keyed.end(), [&](const Keyed& a, const Keyed& b) {
        if (byName)
            return a.text->compare(*b.text) < 0;
        if (byVersion)
            return a.text->compare(*b.text) > 0;
        return a.number > b.number;
    });
    for (qsizetype i = 0; i < keyed.size(); i++)
        list[i] = keyed.at(i).item;

    QVariantList rows;
    QVariantList flat;
    QList<InstanceItem*> shown;
    auto chunk = [&](const QList<InstanceItem*>& items) {
        for (qsizetype i = 0; i < items.size(); i += m_columns) {
            QVariantList row;
            for (qsizetype j = i; j < std::min(i + m_columns, items.size()); j++)
                row.append(QVariant::fromValue(static_cast<QObject*>(items.at(j))));
            rows.append(QVariantMap{ { "kind", QStringLiteral("cards") }, { "items", row } });
        }
    };
    auto addFlat = [&](const QList<InstanceItem*>& items) {
        for (InstanceItem* item : items) {
            flat.append(QVariant::fromValue(static_cast<QObject*>(item)));
            shown.append(item);
        }
    };

    const QVariantList groups = s_library->groups();
    QHash<QString, QList<InstanceItem*>> byGroup;
    if (m_grouped && groups.size() > 1) {
        for (InstanceItem* item : std::as_const(list))
            byGroup[item->group()].append(item);
        for (const QVariant& value : groups) {
            QVariantMap group = value.toMap();
            const QString name = group.value("name").toString();
            const QList<InstanceItem*> members = byGroup.value(name);
            if (members.isEmpty())
                continue;
            group["count"] = members.size();
            rows.append(QVariantMap{ { "kind", QStringLiteral("header") }, { "group", group }, { "items", QVariantList() } });
            if (!group.value("collapsed").toBool()) {
                chunk(members);
                addFlat(members);
            }
        }
    } else {
        chunk(list);
        addFlat(list);
    }

    // Each instance picks its default cover from its name, so it stays put. Two
    // that end up side by side with the same picture get the next one along.
    QString previousArt;
    for (InstanceItem* item : std::as_const(shown)) {
        if (!item->usesDefaultCover()) {
            previousArt.clear();
            continue;
        }
        int step = 0;
        QString art = s_library->defaultArtName(item->name(), 0);
        if (art == previousArt) {
            step = 1;
            art = s_library->defaultArtName(item->name(), 1);
        }
        item->setCoverStep(step);
        previousArt = art;
    }

    m_rows = rows;
    m_flat = flat;
    emit rowsChanged();
}

}  // namespace Portal
