// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>

#include <optional>

#include "ExportSift.h"

class QListWidget;

// The question of the classic export dialogs about files that may hold something private: they stay here unless they
// are ticked.
class ExportSiftDialog : public QDialog {
    Q_OBJECT
   public:
    // Looks through what `ask` would export, with a progress window, and asks when something was found. Nothing when
    // the person stopped it; a message has been shown when the folder could not be read.
    static std::optional<ExportSift::Answer> look(QWidget* parent, const ExportSift::Ask& ask);

   private:
    ExportSiftDialog(QWidget* parent, const SecretScan::Result& secrets);
    QSet<QString> ticked() const;

    QListWidget* m_list;
};
