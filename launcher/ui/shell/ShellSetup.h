// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>

namespace Portal {

// First-run setup. The launcher still runs its own setup wizard before the
// window opens, so there is nothing for the interface to do yet.
class Setup : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool needed READ needed NOTIFY neededChanged)

   public:
    explicit Setup(QObject* parent = nullptr);

    bool needed() const { return false; }

    Q_INVOKABLE void begin(const QString& kind = QString());

   signals:
    void neededChanged();
};

}  // namespace Portal
