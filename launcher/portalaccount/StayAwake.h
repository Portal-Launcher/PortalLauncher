// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>

#include <memory>

namespace PortalAccount {

// Keeps this PC from falling asleep by itself while others depend on it: a friend is in the world here, or an evening is
// on its way to one. Only the sleep that comes from nobody touching the PC: the screen still goes dark, and whoever closes
// the lid or picks Sleep gets it. Ends with the program, however that ends.
class StayAwake : public QObject {
    Q_OBJECT

   public:
    explicit StayAwake(QObject* parent = nullptr);
    ~StayAwake() override;

    // `why` is what the system shows to somebody who asks what keeps it awake.
    void set(bool on, const QString& why);
    bool on() const { return m_on; }

   private:
    struct Held;
    void hold(const QString& why);
    void release();

    bool m_on = false;
    std::unique_ptr<Held> m_held;
};

}  // namespace PortalAccount
