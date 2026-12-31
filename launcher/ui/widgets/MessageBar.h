// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFrame>
#include <QList>
#include <QTimer>

class QLabel;
class QPushButton;
class QToolButton;

/** One line at the bottom of the classic window that says how something went,
 *  with one button when there is something to do about it. The same messages
 *  the new window shows at its top, by the same rules (shell/Toasts.qml).
 */
class MessageBar : public QFrame {
    Q_OBJECT

   public:
    explicit MessageBar(QWidget* parent = nullptr);

    void say(const QString& kind, const QString& title, const QString& detail, const QString& button = {}, const QString& key = {});
    // Takes back every message whose key starts like this.
    void withdraw(const QString& prefix);

   signals:
    void pressed(const QString& key);
    // It went without being pressed.
    void left(const QString& key);

   protected:
    void changeEvent(QEvent* event) override;

   private:
    struct Message {
        QString kind;
        QString title;
        QString detail;
        QString button;
        QString key;
        int times = 1;

        bool same(const Message& other) const;
        bool mustBeRead() const { return key.startsWith(QLatin1String("together.help.")); }
    };

    void advance();
    void show(const Message& message);
    void tick();
    int life() const;

    QList<Message> m_waiting;
    Message m_current;
    bool m_showing = false;
    int m_left = 0;
    QTimer m_clock;

    QLabel* m_icon;
    QLabel* m_title;
    QLabel* m_detail;
    QPushButton* m_button;
    QToolButton* m_close;
};
