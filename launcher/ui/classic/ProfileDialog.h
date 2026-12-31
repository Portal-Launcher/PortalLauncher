// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>
#include <QVariantMap>

class QDialogButtonBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;
class QTextBrowser;
class QTreeWidget;

namespace Portal {
class PeopleBackend;
class Window;
}

/** Somebody's profile, or your own: what the service says this player may see of them, and nothing about what it left out. */
class ProfileDialog : public QDialog {
    Q_OBJECT

   public:
    ProfileDialog(Portal::Window* backend, const QString& id, const QString& name, QWidget* parent = nullptr);

    QString person() const { return m_id; }

   signals:
    void profileWanted(const QString& id, const QString& name);
    void settingsWanted();

   private:
    void fill();
    void fillAbout(const QVariantMap& profile);
    void fillComments(const QVariantMap& profile);
    void fillButtons(const QVariantMap& profile);
    void editWords();
    void report();

    Portal::Window* m_backend;
    Portal::PeopleBackend* m_people;
    QString m_id;
    QString m_name;
    bool m_own;
    QVariantMap m_shown;

    QLabel* m_face;
    QLabel* m_title;
    QLabel* m_under;
    QLabel* m_state;
    QTabWidget* m_tabs;
    QTextBrowser* m_about;
    QTreeWidget* m_stats;
    QTreeWidget* m_packs;
    QWidget* m_commentsTab;
    QTextBrowser* m_comments;
    QPlainTextEdit* m_comment;
    QPushButton* m_post;
    QDialogButtonBox* m_buttons;
    QPushButton* m_friend;
    QPushButton* m_follow;
    QPushButton* m_message;
    QPushButton* m_edit;
    QPushButton* m_report;
};

/** Finds any Minecraft player by name; their profile opens when there is one. */
class FindPlayerDialog : public QDialog {
    Q_OBJECT

   public:
    explicit FindPlayerDialog(Portal::PeopleBackend* people, QWidget* parent = nullptr);
};
