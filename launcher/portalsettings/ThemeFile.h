// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QColor>
#include <QString>

namespace PortalSettings {

// A look somebody saved to pass on: one small JSON file, "<name>.portaltheme". It holds values
// and nothing else: which look, which accent, how big. A file from somebody else is not trusted,
// so it is read strictly: anything it says beyond what is written here and the whole file is
// turned down, and nothing in it is ever a path or something to run.
struct SharedTheme {
    QString name;
    QString author;
    // "dark", "light" or "system"
    QString theme = QStringLiteral("dark");
    QColor accent;
    // Interface size in percent, 0 when the file leaves it alone.
    int scale = 0;

    bool operator==(const SharedTheme& other) const = default;
};

struct ThemeRead {
    bool ok = false;
    SharedTheme theme;
    // For the person, when it is not ok.
    QString problem;
};

inline constexpr qint64 kThemeFileMaxBytes = 16 * 1024;
inline constexpr int kThemeNameMax = 60;
inline const QString kThemeFileEnding = QStringLiteral(".portaltheme");

QByteArray writeTheme(const SharedTheme& theme);
ThemeRead parseTheme(const QByteArray& bytes);
// The classic launcher's theme.json. Only its name and two of its colours are taken: the
// highlight becomes the accent, and a pale window makes it the light look.
ThemeRead parseClassicTheme(const QByteArray& bytes);

// A file somebody picked, or a folder with one theme file right in it (a .portaltheme, or the
// classic theme.json). A folder is never searched deeper, and a link in it that leads out of it
// is not followed. Reads the disk: for a worker thread.
ThemeRead readThemeAt(const QString& path);

// A name that can be shown: no control characters, no line ends, not longer than fits.
QString cleanThemeName(const QString& name);
// "My look.portaltheme"
QString themeFileName(const QString& name);

}  // namespace PortalSettings
