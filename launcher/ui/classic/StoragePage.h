// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QPointer>
#include <QWidget>

#include "ui/pages/BasePage.h"

class QCheckBox;
class QLabel;
class QPushButton;
class QTreeWidget;

namespace Portal {
class Storage;
}

/** What Portal keeps on the disk, and what can go: a page of the settings window. */
class StoragePage : public QWidget, public BasePage {
    Q_OBJECT

   public:
    explicit StoragePage(QWidget* parent = nullptr);

    QString displayName() const override { return tr("Storage"); }
    QIcon icon() const override { return QIcon::fromTheme("viewfolder"); }
    QString id() const override { return "storage"; }
    bool shouldDisplay() const override;
    void openedImpl() override;

   private:
    void fillParts();
    void fillInstances();
    void fillStore();
    void updateButtons();
    void clear();

    QPointer<Portal::Storage> m_storage;
    QLabel* m_total;
    QPushButton* m_measure;
    QTreeWidget* m_parts;
    QTreeWidget* m_instances;
    QPushButton* m_archive;
    QPushButton* m_restore;
    QPushButton* m_bin;
    QLabel* m_said;
    QLabel* m_store;
    QPushButton* m_share;
    QPushButton* m_check;
    QCheckBox* m_tidy;
};
