// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>
#include <optional>

#include "portalsettings/ThemeFile.h"

namespace Portal {

class Settings;
class Window;

// Passing a look on: reads a theme somebody shared so it can be looked at before anything
// changes, applies it with a way back, and writes the current look into a file of the same kind.
// Files are read and written on a worker; the settings page only hears how it went.
class ThemeShare : public QObject {
    Q_OBJECT
    // The theme that was read and waits to be looked at: { name, author, theme, accent, scale }, or empty.
    Q_PROPERTY(QVariantMap offered READ offered NOTIFY offeredChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)

   public:
    ThemeShare(Settings* settings, QObject* parent);
    // The one of a window, made when the settings page first asks.
    static ThemeShare* of(Window* window);

    QVariantMap offered() const;
    bool busy() const { return m_busy; }
    bool canUndo() const { return m_before.has_value(); }

    // The system's own dialogs; nothing happens when the person backs out.
    Q_INVOKABLE void chooseFile();
    Q_INVOKABLE void chooseFolder();
    // A file or a folder. Ends in a new `offered`, or in `refused`.
    Q_INVOKABLE void read(const QString& path);
    Q_INVOKABLE void forget();

    // Takes the offered look into use and remembers the one before. The interface size only on request:
    // it needs a restart, and a size is a matter of eyes and screens more than of taste.
    Q_INVOKABLE void apply(bool withSize);
    Q_INVOKABLE void undo();

    // Asks where to save and writes the look in use. Ends in `saved` or `refused`.
    Q_INVOKABLE void save(const QString& name, const QString& author, bool withSize);
    Q_INVOKABLE void saveTo(const QString& file, const QString& name, const QString& author, bool withSize);

    // The look in use, as a theme.
    PortalSettings::SharedTheme current(const QString& name, const QString& author, bool withSize) const;

   signals:
    void offeredChanged();
    void busyChanged();
    void undoChanged();
    void applied(const QString& name);
    void saved(const QString& file);
    void refused(const QString& problem);

   private:
    void setBusy(bool busy);

    Settings* m_settings;
    std::optional<PortalSettings::SharedTheme> m_offered;
    std::optional<PortalSettings::SharedTheme> m_before;
    bool m_busy = false;
    int m_reading = 0;
};

}  // namespace Portal
