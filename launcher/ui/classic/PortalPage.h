// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QPointer>
#include <QWidget>

#include "ui/pages/BasePage.h"

class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QListWidget;
class QPushButton;

namespace Portal {
class ChatBackend;
class Friends;
class PeopleBackend;
class Together;
class Window;
}

/** The Portal account in the settings window: signing in, who sees what, friends, and what is sent.
 *  Everything here is kept with the account, so it holds at once and does not wait for OK.
 */
class PortalPage : public QWidget, public BasePage {
    Q_OBJECT

   public:
    explicit PortalPage(QWidget* parent = nullptr);

    QString displayName() const override { return tr("Portal Account"); }
    QIcon icon() const override { return QIcon::fromTheme("launcher"); }
    QString id() const override { return "portal"; }
    bool shouldDisplay() const override;
    void openedImpl() override;

   private:
    QWidget* makeAccount();
    QWidget* makeProfile();
    QWidget* makeFriends();
    QWidget* makePrivacy();
    void fill();
    void fillProfile();
    void setAudience(const QString& part, const QString& who, QComboBox* box);
    void removeAccount();

    Portal::Window* m_backend;
    QPointer<Portal::Together> m_together;
    QPointer<Portal::PeopleBackend> m_people;
    QPointer<Portal::ChatBackend> m_chat;
    QPointer<Portal::Friends> m_friends;

    QCheckBox* m_use = nullptr;
    QLabel* m_state = nullptr;
    QPushButton* m_retry = nullptr;
    QPushButton* m_website = nullptr;
    QPushButton* m_elsewhere = nullptr;
    QPushButton* m_delete = nullptr;
    QLabel* m_modrinth = nullptr;
    QPushButton* m_modrinthButton = nullptr;
    QWidget* m_profileTab = nullptr;
    QHash<QString, QComboBox*> m_parts;
    QWidget* m_tell = nullptr;
    QWidget* m_friendsTab = nullptr;
    QCheckBox* m_presence = nullptr;
    QCheckBox* m_requests = nullptr;
    QCheckBox* m_messages = nullptr;
    QComboBox* m_world = nullptr;
    QListWidget* m_blocked = nullptr;
    QPushButton* m_unblock = nullptr;
    QWidget* m_privacyTab = nullptr;
    QCheckBox* m_keepSettings = nullptr;
    QCheckBox* m_stats = nullptr;
    QPushButton* m_forget = nullptr;
    QCheckBox* m_help = nullptr;
    QCheckBox* m_names = nullptr;
};
