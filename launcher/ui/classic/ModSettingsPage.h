// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include "ui/pages/BasePage.h"

class BaseInstance;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace Portal {
class InstanceModSettings;
}

/** The settings files of the mods, one value a row, as a page of the instance window. */
class ModSettingsPage : public QWidget, public BasePage {
    Q_OBJECT

   public:
    explicit ModSettingsPage(BaseInstance* instance, QWidget* parent = nullptr);

    QString displayName() const override { return tr("Mod Settings"); }
    QIcon icon() const override;
    QString id() const override { return "mod-settings"; }
    bool shouldDisplay() const override;
    void openedImpl() override;
    void closedImpl() override;

   private:
    void build();
    void fillMods();
    void fillRows();
    void fillRow(int row);
    void showState();
    void showChosen();
    int chosen() const;
    void say(const QString& problem);

    QString m_id;
    Portal::InstanceModSettings* m_settings = nullptr;
    QTimer m_typed;
    QHash<int, QTreeWidgetItem*> m_rows;

    QComboBox* m_mods = nullptr;
    QLineEdit* m_search = nullptr;
    QCheckBox* m_changed = nullptr;
    QLabel* m_note = nullptr;
    QTreeWidget* m_tree = nullptr;
    QLabel* m_about = nullptr;
    QPushButton* m_reset = nullptr;
    QPushButton* m_undo = nullptr;
    QPushButton* m_open = nullptr;
};
