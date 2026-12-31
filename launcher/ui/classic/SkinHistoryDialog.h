// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>

class QLabel;
class QListWidget;
class QPushButton;

namespace Portal {
class WardrobeBackend;
}

/** Every skin this account has worn, to put one back into the list of skins. */
class SkinHistoryDialog : public QDialog {
    Q_OBJECT

   public:
    explicit SkinHistoryDialog(Portal::WardrobeBackend* wardrobe, QWidget* parent = nullptr);
    ~SkinHistoryDialog() override;

    // The picture that was picked.
    QString file() const;

   private:
    void fill();

    Portal::WardrobeBackend* m_wardrobe;
    QLabel* m_note;
    QListWidget* m_list;
    QPushButton* m_use;
};
