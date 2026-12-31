// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>
#include <QHash>
#include <QVariantMap>

class QComboBox;
class QGroupBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QTreeWidget;

namespace Portal {
class SharedWorlds;
class Window;
}

/** Worlds friends keep going together: who has each one open, who is in it, its earlier saves, and what can be done next. */
class SharedWorldsDialog : public QDialog {
    Q_OBJECT

   public:
    explicit SharedWorldsDialog(Portal::Window* backend, QWidget* parent = nullptr);

    void showWorld(const QString& id);

    // Says what something means for the others before it happens, and does it on a yes. `extra` is the save it is about.
    static void ask(Portal::SharedWorlds* worlds, const QString& id, const QString& what, QWidget* parent, const QVariantMap& extra = {});
    // In which instance it is played.
    static void askPlace(Portal::SharedWorlds* worlds, const QString& id, const QVariantList& options, QWidget* parent);

   private:
    void fill();
    void fillOne();
    void act(const QString& key);
    QString chosen() const;

    Portal::Window* m_backend;
    Portal::SharedWorlds* m_worlds;
    QVariantMap m_world;
    // The saves before the newest one of the world on show.
    QVariantList m_past;
    QString m_pastOf;

    QTreeWidget* m_list;
    QGroupBox* m_side;
    QLabel* m_state;
    QLabel* m_detail;
    QProgressBar* m_bar;
    QTreeWidget* m_people;
    QTreeWidget* m_saves;
    QPushButton* m_go;
    QPushButton* m_other;
    QPushButton* m_restore;
    QPushButton* m_leave;
};

/** Shares one of the player's own worlds with friends. */
class ShareWorldDialog : public QDialog {
    Q_OBJECT

   public:
    explicit ShareWorldDialog(Portal::SharedWorlds* worlds, QWidget* parent = nullptr);

   private:
    void fillWorlds();
    void updateButton();

    Portal::SharedWorlds* m_worlds;
    QComboBox* m_instance;
    QComboBox* m_world;
    QTreeWidget* m_friends;
    QList<std::pair<QString, QComboBox*>> m_may;
    QPushButton* m_share;
};

/** The Google Drive shared worlds are kept in, and the worlds that ended and still lie there. */
class DriveDialog : public QDialog {
    Q_OBJECT

   public:
    explicit DriveDialog(Portal::SharedWorlds* worlds, QWidget* parent = nullptr);

    static void stopBack(Portal::SharedWorlds* worlds, const QString& id, QWidget* parent);

   private:
    void fill();
    void leave();
    void remove();
    QVariantMap chosen() const;

    Portal::SharedWorlds* m_worlds;
    QLabel* m_state;
    QPushButton* m_connect;
    QGroupBox* m_ended;
    QTreeWidget* m_list;
    QPushButton* m_get;
    QPushButton* m_before;
    QPushButton* m_delete;
};
