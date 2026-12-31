// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QLayout>
#include <QPushButton>
#include <QTimer>

#include "ProgressDialog.h"
#include "modplatform/modrinth/shared/ModrinthSignInTask.h"

namespace ModrinthSignIn {

inline bool prompt(QWidget* parent)
{
    ModrinthSignInTask task;
    ProgressDialog dialog(parent);
    dialog.showSkipButton(ModrinthSignInTask::tr("Cancel"));

    const QString label = ModrinthSignInTask::tr("Copy sign-in link");
    auto* copy = new QPushButton(label, &dialog);
    copy->setAutoDefault(false);
    dialog.layout()->addWidget(copy);
    QTimer reset;
    reset.setSingleShot(true);
    QObject::connect(&reset, &QTimer::timeout, copy, [copy, label] { copy->setText(label); });
    QObject::connect(copy, &QPushButton::clicked, &dialog, [&task, &reset, copy] {
        copy->setText(task.copyLink() ? ModrinthSignInTask::tr("Copied") : ModrinthSignInTask::tr("Copy failed. Try again"));
        reset.start(2000);
    });
    return dialog.execWithTask(&task) == QDialog::Accepted;
}

}  // namespace ModrinthSignIn
