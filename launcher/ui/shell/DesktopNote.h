// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QString>

class QSystemTrayIcon;

namespace Portal {

// A message on the desktop, for while Portal is not in front. Windows and macOS show it through an icon beside the
// clock. Linux is asked directly, because many desktops there (plain GNOME) have no place for such an icon.
class DesktopNote : public QObject {
    Q_OBJECT

   public:
    explicit DesktopNote(QObject* parent = nullptr);

    // `about` comes back with the press, so that an older message still leads to its own thing. False when this desktop
    // has no way to show one.
    bool show(const QString& title, const QString& detail, const QString& about = {});
    // Also happens by itself once Portal is in front or closes: what it said is seen there.
    void takeBack();

   signals:
    void pressed(const QString& about);
    // The desktop was asked and showed nothing after all.
    void refused();

   private slots:
    void onAction(uint id, const QString& action);
    void onToken(uint id, const QString& token);
    void onClosed(uint id, uint reason);

   private:
    bool showByTray(const QString& title, const QString& detail, const QString& about);
    bool showByBus(const QString& title, const QString& detail, const QString& about);
    void closeOnBus(uint id);

    QSystemTrayIcon* m_tray = nullptr;
    // The tray has one message at a time, the bus as many as are up, by the number the desktop gave them.
    QString m_trayAbout;
    QHash<uint, QString> m_shown;
    int m_round = 0;
    bool m_listening = false;
};

}  // namespace Portal
