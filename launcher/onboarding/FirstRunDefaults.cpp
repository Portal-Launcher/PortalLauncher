// SPDX-License-Identifier: GPL-3.0-only
#include "FirstRunDefaults.h"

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

}  // namespace Onboarding
