// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFrame>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>

class QAction;
class QLabel;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace Portal {
class PortalUpdate;
class Window;
}  // namespace Portal

/** What waits for the player, as a list under the Notifications button of the
 *  classic window: the same rows the bell of the new window has, and Portal's
 *  own update above them.
 */
class NoticeList : public QFrame {
    Q_OBJECT

   public:
    NoticeList(Portal::Window* backend, QWidget* parent);

    // The button that opens it, with how many of them are new.
    QAction* action() const { return m_action; }
    void popUp(const QRect& button);

   protected:
    void hideEvent(QHideEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

   private:
    void refresh();
    void fill();
    void fillUpdate();
    void place();
    QWidget* makeRow(const QVariantMap& row);
    QPixmap picture(const QVariantMap& row) const;
    void press(const QVariantMap& row);
    void updateAction();

    QPointer<Portal::Window> m_backend;
    Portal::PortalUpdate* m_update;
    QAction* m_action;
    QTimer m_soon;
    QRect m_button;
    int m_counted = -1;

    QScrollArea* m_scroll;
    QWidget* m_body = nullptr;

    // Portal's update is changed in place: while it downloads it says something new several times a second.
    QWidget* m_updateBox;
    QLabel* m_updateTitle;
    QLabel* m_updateText;
    QProgressBar* m_updateBar;
    QPushButton* m_updateGo;
    QPushButton* m_updateOther;
    QPushButton* m_updateNotes;
};
