// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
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

    // False when this desktop has no way to show one.
    bool show(const QString& title, const QString& detail);
    // Also happens by itself once Portal is in front or closes: what it said is seen there.
    void takeBack();

   signals:
    void pressed();
    // The desktop was asked and showed nothing after all.
    void refused();

   private slots:
    void onAction(uint id, const QString& action);
    void onToken(uint id, const QString& token);
    void onClosed(uint id, uint reason);

   private:
    bool showByTray(const QString& title, const QString& detail);
    bool showByBus(const QString& title, const QString& detail);
    void closeOnBus(uint id);

    QSystemTrayIcon* m_tray = nullptr;
    QList<uint> m_shown;
    int m_round = 0;
    bool m_listening = false;
};

}  // namespace Portal
