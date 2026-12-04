// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

namespace PortalSettings {

// What a search on the settings page can find in one pane, read from the
// pane's QML source so the page can tell which panes to build for a search
// without building them all first. Only the lines that name a row are read:
// label, title, description and keywords, plus the setting keys, so the
// Changed filter can tell which panes hold a changed value.
struct PaneIndex {
    // Lower case, the words of every row, joined by spaces.
    QString text;
    // settingKey, settingKeys and key values, in the order they appear.
    QStringList keys;
};

PaneIndex indexPane(const QString& source);

}  // namespace PortalSettings
