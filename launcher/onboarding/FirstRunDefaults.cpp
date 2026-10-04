// SPDX-License-Identifier: GPL-3.0-only
#include "FirstRunDefaults.h"

#include <QGuiApplication>
#include <QHostInfo>
#include <QStyleHints>

#include "Application.h"
#include "BuildConfig.h"
#include "FileSystem.h"
#include "settings/SettingsObject.h"
#include "ui/themes/ThemeManager.h"

namespace Onboarding {

QVariantMap defaultSettings(const DefaultsFacts& facts)
{
    QVariantMap out;

    if (!facts.iconThemeValid)
        out.insert(QStringLiteral("IconTheme"), QStringLiteral("pe_colored"));
    if (!facts.appThemeValid && !facts.systemAppTheme.isEmpty())
        out.insert(QStringLiteral("ApplicationTheme"), facts.systemAppTheme);

    // Someone without a working Java gets it managed for them. A Java that
    // works is left alone: it is theirs.
    if (facts.javaDownloader && !facts.javaUsable && !facts.autoJavaDownload) {
        out.insert(QStringLiteral("AutomaticJavaDownload"), true);
        out.insert(QStringLiteral("AutomaticJavaSwitch"), true);
    }
    // Nothing is going to ask later.
    if (!facts.userAskedAboutJava)
        out.insert(QStringLiteral("UserAskedAboutAutomaticJavaDownload"), true);

    // The wizard used to note which PC the Java path was chosen on.
    if (facts.hostName != facts.lastHostName)
        out.insert(QStringLiteral("LastHostname"), facts.hostName);

    return out;
}

void applyDefaultsInsteadOfWizard()
{
    SettingsObject* settings = APPLICATION->settings();
    ThemeManager* themes = APPLICATION->themeManager();

    DefaultsFacts facts;
    facts.javaDownloader = BuildConfig.JAVA_DOWNLOADER_ENABLED;
    facts.autoJavaDownload = settings->get("AutomaticJavaDownload").toBool();
    facts.javaUsable = !FS::ResolveExecutable(settings->get("JavaPath").toString()).isNull();
    facts.userAskedAboutJava = settings->get("UserAskedAboutAutomaticJavaDownload").toBool();
    facts.appThemeValid = themes->isValidApplicationTheme(settings->get("ApplicationTheme").toString());
    facts.iconThemeValid = themes->isValidIconTheme(settings->get("IconTheme").toString());
#if defined(Q_OS_WIN32) || defined(Q_OS_MACOS)
    facts.systemAppTheme =
        QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark ? QStringLiteral("dark") : QStringLiteral("bright");
#else
    facts.systemAppTheme = QStringLiteral("system");
#endif
    facts.hostName = QHostInfo::localHostName();
    facts.lastHostName = settings->get("LastHostname").toString();

    const QVariantMap values = defaultSettings(facts);
    for (auto it = values.begin(); it != values.end(); ++it)
        settings->set(it.key(), it.value());
}

}  // namespace Onboarding
