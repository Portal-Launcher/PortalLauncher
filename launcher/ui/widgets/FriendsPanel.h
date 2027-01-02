// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Dockable friends panel of the classic window: who is online, what they are
 *  playing, whose world can be joined, what waits for an answer, and adding
 *  friends. The people come from Portal, or from Modrinth without a Portal
 *  account, the same as on the Friends page of the new window.
 */
#pragma once

#include <QAction>
#include <QDockWidget>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVariantMap>

#include <functional>

class QMenu;
class QVBoxLayout;

namespace Portal {
class ChatBackend;
class Friends;
class Sharing;
class Together;
class Window;
}  // namespace Portal

class FriendsPanel : public QDockWidget {
    Q_OBJECT
   public:
    explicit FriendsPanel(Portal::Window* backend, QWidget* parent = nullptr);

    /** Action that shows and hides the panel.
     *
     *  Not QDockWidget::toggleViewAction(): Qt disables that one unless the
     *  dock is closable, and this panel deliberately has no close or float
     *  button, which would leave the Friends button permanently greyed out.
     */
    QAction* viewAction() const { return m_viewAction; }
    void joinFriend(const QString& userId);
    // The name of somebody whose link was opened, ready to be asked.
    void addSoon(const QString& name);

   signals:
    // Something for the message bar, with a button when `key` is set.
    void said(const QString& kind, const QString& title, const QString& detail, const QString& button, const QString& key);

   protected:
    void showEvent(QShowEvent* event) override;
    bool event(QEvent* event) override;

   private slots:
    void rebuild();
    void scheduleRebuild();
    void addFriendClicked();
    void showContextMenu(const QPoint& pos);
    void itemDoubleClicked(QTreeWidgetItem* item, int column);

   private:
    struct CardButton {
        QString text;
        std::function<void()> press;
    };
    struct Card {
        QString key;
        QString title;
        QString detail;
        QList<CardButton> buttons;
        double progress = -2;  // -2 for none, below 0 while nobody knows how far
    };

    QList<Card> waiting() const;
    void rebuildCards();
    void rebuildTree();
    void showAdded(const QString& name, const QString& outcome, const QString& detail);
    void fillOptions();
    void fillFriendMenu(QMenu& menu, const QVariantMap& person);
    void addInviteMenu(QMenu& menu, const QVariantMap& person);
    void editNotes(const QVariantMap& person);
    void openProfile(const QVariantMap& person);
    /** Badge the toolbar action with what waits for an answer and new messages. */
    void updateViewAction(int attentionCount);
    bool fromPortal() const;

    QPointer<Portal::Window> m_backend;
    // Gone before the panel when Portal quits.
    QPointer<Portal::Friends> m_friends;
    Portal::Together* m_together;
    Portal::ChatBackend* m_chat;
    Portal::Sharing* m_sharing;

    QAction* m_viewAction;
    QLabel* m_headerLabel;
    QToolButton* m_messagesButton;
    QToolButton* m_refreshButton;
    QToolButton* m_menuButton;
    QPushButton* m_signInButton;
    QMenu* m_options;
    QWidget* m_cards;
    QVBoxLayout* m_cardColumn;
    QString m_cardsAre;  // what the cards say, so they are only made again when that changes
    QHash<QString, QProgressBar*> m_bars;
    QTreeWidget* m_tree;
    QLabel* m_addAnswer;
    QLineEdit* m_addEdit;
    QPushButton* m_addButton;
    QTimer m_rebuildTimer;  // coalesces bursts of presence updates into one rebuild
    QSet<QString> m_folded;
    QString m_asked;  // the name whose request is on its way
    int m_lastAttentionCount = -1;
};
