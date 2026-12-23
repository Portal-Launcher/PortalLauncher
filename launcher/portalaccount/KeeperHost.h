// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "Keeper.h"

namespace PortalAccount {

// What the launcher is to the Keeper: its account, its instances and the line to Portal's service.
class LauncherHost : public KeeperHost {
    Q_OBJECT
   public:
    explicit LauncherHost(QObject* parent);
    QString account() const override;
    QString device() const override;
    bool online() const override;
    bool offered() const override;
    void ask(QObject* ctx, const QJsonObject& message, const Callback& then) override;
    QString notes() const override;
    QList<Instance> instances() const override;
    Game gameOf(const QString& instanceId) const override;
    std::function<WorldNeeds()> needsOf(const QString& instanceId) const override;
    bool playing() const override;
    bool told() const override;
    GoogleDrive* drive() const override { return m_drive; }

   private:
    mutable QString m_device;
    GoogleDrive* m_drive = nullptr;
    QString m_driveOf;
};

// The permission for somebody's Google Drive goes from this PC with their account.
void forgetDriveOf(const QString& account);

}  // namespace PortalAccount
