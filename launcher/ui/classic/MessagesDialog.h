// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>

class QLabel;
class QListWidget;
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QTextBrowser;
class QToolButton;

namespace Portal {
class ChatBackend;
class Window;
}

/** Messages between friends: everybody you wrote with on the left, the conversation on the right.
 *  What there is to say about them is ChatBackend's, as in the new window.
 */
class MessagesDialog : public QDialog {
    Q_OBJECT

   public:
    explicit MessagesDialog(Portal::Window* backend, QWidget* parent = nullptr);

   signals:
    void profileWanted(const QString& id, const QString& name);

   protected:
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void reject() override;

   private:
    void fillTalks();
    void fillLines();
    void fillFoot();
    void turn();
    void send();
    void look();
    void linkPressed(const QUrl& url);
    void fillMenu();
    void report();

    Portal::Window* m_backend;
    Portal::ChatBackend* m_chat;
    // Whose words are in the field.
    QString m_peer;
    QString m_linesAre;
    bool m_atEnd = true;

    QListWidget* m_talks;
    QStackedWidget* m_side;
    QLabel* m_name;
    QToolButton* m_more;
    QMenu* m_menu;
    QTextBrowser* m_lines;
    QLabel* m_note;
    QPlainTextEdit* m_field;
    QPushButton* m_send;
};
