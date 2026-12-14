// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - Modrinth Shared Instances support
 *
 *  Creates a new local instance for a shared instance the user was invited
 *  to. The actual content download happens through ModrinthSharedSyncTask
 *  (run right after creation, and before every launch).
 */
#pragma once

#include <QJsonObject>

#include <memory>

#include "InstanceTask.h"
#include "minecraft/MinecraftInstance.h"

class ModrinthSharedJoinTask : public InstanceTask {
    Q_OBJECT
   public:
    /** remoteVersion: the latest-version JSON from the shared-instances service. */
    ModrinthSharedJoinTask(const QString& sharedInstanceId, const QString& instanceName, const QJsonObject& remoteVersion);
    ~ModrinthSharedJoinTask() override = default;

   protected:
    void executeTask() override;
    // Writes the instance into the staging folder. Apart from executeTask so a test can run it
    // without the rest of the launcher (fetching the game's files needs the application).
    std::unique_ptr<MinecraftInstance> createInstance(QString* error);

   private:
    std::unique_ptr<MinecraftInstance> m_instance;
    QString m_sharedInstanceId;
    QJsonObject m_remoteVersion;
};
