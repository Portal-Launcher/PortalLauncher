// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

class FriendsPanel;
class MessagesDialog;
class QDialog;
class QMainWindow;
class SharedWorldsDialog;
class StatsDialog;

namespace Portal {
class Window;
}

/** What the classic window opens where the new one goes to a page: its own dialogs, the settings, the window of an instance.
 *  It also hears what the parts behind both windows have to ask, and asks it.
 */
class ClassicPages : public QObject {
    Q_OBJECT

   public:
    ClassicPages(Portal::Window* backend, FriendsPanel* friends, QMainWindow* window);

    void open(const QString& page, const QVariantMap& args = {});
    // A button in the message bar. False when it is none of these, and whoever put it there hears of it.
    bool pressed(const QString& key);
    // A message in the bar went away unanswered.
    void left(const QString& key);

    void showStats();
    void showMessages();
    void showSharedWorlds(const QString& id = {});
    void findPlayer();

   signals:
    // The dialog for new instances, with a pack in it.
    void packWanted(const QString& url, const QMap<QString, QString>& extra);
    void skinsWanted();

   private:
    void hearFriends();
    void hearGame();
    void hearWorlds();
    void mention();

    void showFriends();
    void showProfile(const QString& id, const QString& name);
    void showInstance(const QString& id, const QString& tab);
    void showSettings(const QString& section);
    void showProject(const QVariantMap& args);
    void openLink(const QString& kind, const QString& id);
    void askLaunch(const QVariantMap& question);
    void fixLaunch(const QString& fix, const QString& instanceId);
    void onlyInPortal(const QString& what);

    Portal::Window* m_backend;
    FriendsPanel* m_friends;
    QMainWindow* m_window;

    QPointer<StatsDialog> m_stats;
    QPointer<MessagesDialog> m_messages;
    QPointer<SharedWorldsDialog> m_worlds;
    QPointer<QDialog> m_joinMods;
    QPointer<QDialog> m_finder;
    QHash<QString, QPointer<QDialog>> m_profiles;

    // Questions of a start that were answered somewhere else before they were on the screen.
    QSet<QString> m_over;
    // Said yes to hosting a world: once the service has that, the question where it goes comes by itself.
    QString m_placing;
    // Who was told already that Portal sends how it is used.
    QString m_helpSaid;
    QTimer m_mention;
};
