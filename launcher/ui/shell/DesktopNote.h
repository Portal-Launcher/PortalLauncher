// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

class QSystemTrayIcon;

namespace Portal {

// A message on the desktop, for while Portal is not in front. Windows and macOS show it through an icon beside the
// clock. Linux is asked directly, because many desktops there (plain GNOME) have no place for such an icon.
class DesktopNote : public QObject {
    Q_OBJECT

   public:
    explicit DesktopNote(QObject* parent = nullptr);

    // An answer that can be given in the message itself: what it is called here, and what its button says.
    struct Answer {
        QString id;
        QString text;
    };

    // `about` comes back with the press, so that an older message still leads to its own thing. False when this desktop
    // has no way to show one. With `answers` it stays up until takeBack(about); they are shown where the desktop has
    // buttons in its messages (Linux), and elsewhere it is a message like any other.
    bool show(const QString& title, const QString& detail, const QString& about = {}, const QList<Answer>& answers = {});
    // Also happens by itself once Portal is in front or closes: what it said is seen there.
    void takeBack();
    // Only the one about this.
    void takeBack(const QString& about);

   signals:
    void pressed(const QString& about);
    void answered(const QString& about, const QString& answer);
    // The desktop was asked and showed nothing after all.
    void refused();

   private slots:
    void onAction(uint id, const QString& action);
    void onToken(uint id, const QString& token);
    void onClosed(uint id, uint reason);

   private:
    bool showByTray(const QString& title, const QString& detail, const QString& about);
    bool showByBus(const QString& title, const QString& detail, const QString& about, const QList<Answer>& answers);
    void closeOnBus(uint id);

    QSystemTrayIcon* m_tray = nullptr;
    // The tray has one message at a time, the bus as many as are up, by the number the desktop gave them.
    QString m_trayAbout;
    QHash<uint, QString> m_shown;
    // Asked for and not answered by the desktop yet, by what they are about.
    QStringList m_asked;
    int m_round = 0;
    bool m_listening = false;
};

}  // namespace Portal
