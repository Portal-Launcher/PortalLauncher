// SPDX-License-Identifier: GPL-3.0-only
#include "ExportSiftDialog.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include "CustomMessageBox.h"
#include "ProgressDialog.h"

namespace {

QLabel* paragraph(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

}  // namespace

ExportSiftDialog::ExportSiftDialog(QWidget* parent, const SecretScan::Result& secrets) : QDialog(parent), m_list(new QListWidget(this))
{
    setWindowTitle(tr("These may hold something private"));
    resize(560, 380);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(paragraph(tr("These files stay on this PC. Select one to include it anyway."), this));
    m_list->setAccessibleName(windowTitle());
    m_list->setWordWrap(true);
    for (const SecretScan::Found& found : secrets.found) {
        const QString why = SecretScan::why(found);
        auto* item = new QListWidgetItem(
            found.path + QLatin1Char('\n') + (found.mayBeNeeded ? tr("%1. The pack may need this file to work.").arg(why) : why), m_list);
        item->setData(Qt::UserRole, found.path);
        item->setToolTip(found.path);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
    }
    layout->addWidget(m_list, 1);
    if (!secrets.notLookedInto.isEmpty()) {
        QStringList few = secrets.notLookedInto.mid(0, 5);
        if (secrets.notLookedInto.size() > few.size())
            few.append(tr("and %n more", nullptr, static_cast<int>(secrets.notLookedInto.size() - few.size())));
        layout->addWidget(paragraph(tr("Could not look through: %1").arg(few.join(QStringLiteral(", "))), this));
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Export"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

QSet<QString> ExportSiftDialog::ticked() const
{
    QSet<QString> out;
    for (int row = 0; row < m_list->count(); row++) {
        const QListWidgetItem* item = m_list->item(row);
        if (item->checkState() == Qt::Checked)
            out.insert(item->data(Qt::UserRole).toString());
    }
    return out;
}

std::optional<ExportSift::Answer> ExportSiftDialog::look(QWidget* parent, const ExportSift::Ask& ask)
{
    ExportSift::SiftTask task(ask);
    {
        ProgressDialog progress(parent);
        progress.showSkipButton();
        progress.execWithTask(&task);
    }
    if (!task.wasSuccessful())
        return std::nullopt;
    ExportSift::Answer answer = task.takeAnswer();
    if (!answer.listed) {
        CustomMessageBox::selectable(parent, tr("Error"), tr("The instance folder could not be read."), QMessageBox::Warning)->exec();
        return std::nullopt;
    }
    if (!answer.held.isEmpty()) {
        ExportSiftDialog dialog(parent, answer.secrets);
        if (dialog.exec() != QDialog::Accepted)
            return std::nullopt;
        answer.include(dialog.ticked());
    }
    return answer;
}
