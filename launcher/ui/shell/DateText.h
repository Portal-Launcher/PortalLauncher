// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDateTime>
#include <QLocale>
#include <QString>

/*
 * Dates the way each language writes them, for what is put together in C++. launcher/qml/Portal/Dates.js has the same for
 * the screens, and more of it: change both.
 */
namespace DateText {

enum class Style { Day, DayYear, Time };

inline QString format(Style style, const QLocale& locale)
{
    const auto pick = [style](const char* day, const char* dayYear, const char* time) {
        return QString::fromUtf8(style == Style::Day ? day : style == Style::DayYear ? dayYear : time);
    };
    switch (locale.language()) {
        case QLocale::English:
            if (locale.territory() == QLocale::UnitedStates)
                return pick("MMM d", "MMM d, yyyy", "ddd, MMM d, HH:mm");
            break;
        case QLocale::German:
            return pick("d. MMM", "d. MMM yyyy", "ddd, d. MMM, HH:mm");
        case QLocale::Portuguese:
            return pick("d 'de' MMM", "d 'de' MMM 'de' yyyy", "ddd, d 'de' MMM, HH:mm");
        case QLocale::Spanish:
        case QLocale::Russian:
        case QLocale::Malay:
            return pick("d MMM", "d MMM yyyy", "ddd, d MMM, HH:mm");
        case QLocale::Filipino:
            return pick("MMM d", "MMM d, yyyy", "ddd, MMM d, HH:mm");
        case QLocale::Japanese:
            return pick("M月d日", "yyyy年M月d日", "M月d日(ddd) HH:mm");
        case QLocale::Chinese:
            return pick("M月d日", "yyyy年M月d日", "M月d日 ddd HH:mm");
        case QLocale::Korean:
            return pick("M월 d일", "yyyy년 M월 d일", "M월 d일 (ddd) HH:mm");
        default:
            break;
    }
    return pick("d MMM", "d MMM yyyy", "ddd d MMM, HH:mm");
}

inline QString say(const QDateTime& when, Style style)
{
    const QLocale locale;
    return locale.toString(when, format(style, locale));
}
inline QString say(const QDate& day, Style style)
{
    return say(day.startOfDay(), style);
}

/// A month as a title of its own. In Russian it is another word there than within a date.
inline QString monthTitle(const QDate& day)
{
    const QLocale locale;
    const int year = day.year();
    switch (locale.language()) {
        case QLocale::Japanese:
        case QLocale::Chinese:
            return QStringLiteral("%1年%2月").arg(year).arg(day.month());
        case QLocale::Korean:
            return QStringLiteral("%1년 %2월").arg(year).arg(day.month());
        default:
            break;
    }
    QString name = locale.standaloneMonthName(day.month());
    if (!name.isEmpty())
        name[0] = name.at(0).toUpper();
    const bool of = locale.language() == QLocale::Spanish || locale.language() == QLocale::Portuguese;
    return QStringLiteral("%1 %2%3").arg(name, of ? QStringLiteral("de ") : QString()).arg(year);
}

}  // namespace DateText
