// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

namespace PortalSettings {

// Portal's help lives at portallauncher.com/help, one article per slug. The launcher's older
// windows still ask for help by Prism Launcher's page names ("Java-settings", "Worlds"), and
// those pages belong to Prism's wiki, not to Portal. These turn such a name into the Portal
// article that answers the same question, or into the help home when no article does.

// The slugs of the articles on portallauncher.com/help that the launcher links to.
const QStringList& helpArticles();

// The Portal article for a page name: a Prism page name, or an article slug as it is.
// Empty when there is no article for it; the help home is the place to go then.
QString helpArticle(const QString& pageId);

// Where a help button goes: `page` with %1 filled in by the article, or `home` without one.
QString helpUrl(const QString& home, const QString& page, const QString& pageId);

}  // namespace PortalSettings
