// SPDX-License-Identifier: GPL-3.0-only
#include "AppearanceValues.h"

#include <QRegularExpression>
#include <QStringList>

#include <algorithm>

namespace PortalSettings {

QString defaultAccent()
{
    return QStringLiteral("#b46cff");
}

QString cleanTheme(const QString& saved)
{
    const QString theme = saved.trimmed().toLower();
    if (theme == QLatin1String("light") || theme == QLatin1String("system"))
        return theme;
    return QStringLiteral("dark");
}

bool themeIsDark(const QString& theme, bool systemDark)
{
    const QString clean = cleanTheme(theme);
    if (clean == QLatin1String("system"))
        return systemDark;
    return clean == QLatin1String("dark");
}

QColor cleanAccent(const QString& saved)
{
    QString text = saved.trimmed();
    // Six hex digits without the leading mark is how people tend to paste one.
    static const QRegularExpression bareHex(QStringLiteral("^[0-9a-fA-F]{6}$"));
    if (bareHex.match(text).hasMatch())
        text.prepend(QLatin1Char('#'));
    QColor color = QColor::fromString(text);
    if (!color.isValid())
        color = QColor::fromString(defaultAccent());
    color.setAlpha(255);
    return color;
}

int cleanScale(int percent)
{
    const int held = std::clamp(percent, kScaleMin, kScaleMax);
    // To the nearest step, halves going up.
    return std::clamp(((held + kScaleStep / 2) / kScaleStep) * kScaleStep, kScaleMin, kScaleMax);
}

QString cleanLibraryView(const QString& saved)
{
    const QString view = saved.trimmed().toLower();
    return view == QLatin1String("list") || view == QLatin1String("compact") ? view : QStringLiteral("grid");
}

QString widgetThemeFor(bool dark, const QString& current)
{
    // The launcher's own widget themes, by which look they belong to. A theme somebody
    // made themselves is not in either list, so it is replaced too: nobody can say what it looks like.
    static const QStringList darkOnes = { QStringLiteral("portal"), QStringLiteral("dark") };
    static const QStringList lightOnes = { QStringLiteral("bright") };
    if ((dark ? darkOnes : lightOnes).contains(current))
        return QString();
    return dark ? QStringLiteral("portal") : QStringLiteral("bright");
}

}  // namespace PortalSettings
