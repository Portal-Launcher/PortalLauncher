// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QString>
#include <QTreeWidget>
#include <QVariantMap>

#include "StringUtils.h"

/** How the classic window's own pages read and say what the backends know. */
namespace Classic {

inline QString word(const QVariantMap& map, const char* name)
{
    return map.value(QLatin1String(name)).toString();
}
inline double number(const QVariantMap& map, const char* name)
{
    return map.value(QLatin1String(name)).toDouble();
}

inline QString count(double n)
{
    return QLocale().toString(static_cast<qlonglong>(n));
}

inline QString size(double bytes)
{
    return StringUtils::humanReadableFileSize(static_cast<qint64>(bytes));
}

// "12 h 5 min", "34 min", "under a minute"
inline QString played(double seconds)
{
    const auto minutes = static_cast<qlonglong>(seconds / 60);
    if (minutes < 1)
        return seconds > 0 ? QCoreApplication::translate("Classic", "under a minute") : QCoreApplication::translate("Classic", "0 min");
    if (minutes < 60)
        return QCoreApplication::translate("Classic", "%1 min").arg(minutes);
    if (minutes % 60 == 0 || minutes >= 6000)
        return QCoreApplication::translate("Classic", "%1 h").arg(QLocale().toString(minutes / 60));
    return QCoreApplication::translate("Classic", "%1 h %2 min").arg(QLocale().toString(minutes / 60)).arg(minutes % 60);
}

// Minecraft counts in centimetres.
inline QString distance(double cm)
{
    if (cm >= 100000)
        return QCoreApplication::translate("Classic", "%1 km").arg(QLocale().toString(cm / 100000, 'f', cm < 10000000 ? 1 : 0));
    return QCoreApplication::translate("Classic", "%1 m").arg(QLocale().toString(cm / 100, 'f', 0));
}

inline QString day(double ms)
{
    return ms > 0 ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(ms)).date(), QLocale::ShortFormat) : QString();
}

// A row that sorts by the numbers behind its words.
class Row : public QTreeWidgetItem {
   public:
    using QTreeWidgetItem::QTreeWidgetItem;

    void set(int column, const QString& text, double value)
    {
        setText(column, text);
        setData(column, Qt::UserRole + 1, value);
        setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
    }
    bool operator<(const QTreeWidgetItem& other) const override
    {
        const int column = treeWidget() ? treeWidget()->sortColumn() : 0;
        const QVariant mine = data(column, Qt::UserRole + 1);
        const QVariant theirs = other.data(column, Qt::UserRole + 1);
        if (mine.isValid() && theirs.isValid())
            return mine.toDouble() < theirs.toDouble();
        return QString::localeAwareCompare(text(column), other.text(column)) < 0;
    }
};

}  // namespace Classic
