// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>

namespace Portal {

// Stands in for the runtime boost until its backend is part of the launcher. The
// settings page asks `available` and leaves the Performance section out while it
// is false; nothing else here exists yet, so nothing is invented.
class Runtime : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)

   public:
    explicit Runtime(QObject* parent = nullptr) : QObject(parent) {}

    bool available() const { return false; }
};

}  // namespace Portal
