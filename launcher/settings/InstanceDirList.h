// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QStringList>
#include <QVariant>

namespace InstanceDirList {

// The extra instance folders ("AdditionalInstanceDirs"). Prism 12 keeps them as JSON text;
// Portal 1.0.8 wrote a plain list, which reads back as a QStringList, or as plain text when it
// held one folder. A data folder from before the update still finds its folders with this.
inline QStringList read(const QVariant& value)
{
    if (value.typeId() == QMetaType::QStringList) {
        return value.toStringList();
    }
    const QString text = value.toString().trimmed();
    if (text.isEmpty()) {
        return {};
    }
    if (!text.startsWith(QLatin1Char('['))) {
        return { text };
    }
    QStringList dirs;
    for (const auto& entry : QJsonDocument::fromJson(text.toUtf8()).array()) {
        if (const QString dir = entry.toString(); !dir.isEmpty()) {
            dirs.append(dir);
        }
    }
    return dirs;
}

}  // namespace InstanceDirList
